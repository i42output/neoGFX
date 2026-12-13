// automation.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.

  This program is free software: you can redistribute it and / or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <neogfx/neogfx.hpp>

// (built only with the CMake option NEOGFX_AUTOMATION)

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <functional>
#include <optional>
#include <charconv>
#include <sstream>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include <neolib/file/json.hpp>
#include <neolib/io/string_packet.hpp>
#include <neolib/io/tcp_packet_stream_server.hpp>
#include <neolib/task/i_async_task.hpp>
#include <neolib/task/timer.hpp>

#include <neogfx/app/automation.hpp>
#include <neogfx/app/i_action.hpp>
#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/hid/i_mouse.hpp>
#include <neogfx/hid/keyboard.hpp>
#include <neogfx/hid/mouse.hpp>
#include <neogfx/hid/i_surface.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/hid/i_surface_window.hpp>
#include <neogfx/hid/i_window_manager.hpp>
#include <neogfx/gui/window/i_native_window.hpp>
#include <neogfx/gui/window/i_window.hpp>
#include <neogfx/gui/window/window_events.hpp>
#include <neogfx/gui/widget/i_widget.hpp>
#include <neogfx/gui/widget/i_text_widget.hpp>
#include <neogfx/gui/widget/i_button.hpp>
#include <neogfx/gui/widget/i_toolbar_button.hpp>
#include <neogfx/gui/widget/i_menu.hpp>
#include <neogfx/gui/widget/i_menu_item.hpp>
#include <neogfx/gui/layout/i_layout.hpp>

#include <libpng/png.h>

#ifdef _WIN32
#include <windows.h>
#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
#elif defined(__linux__)
// (the Linux backend's namespace is neogfx::native::linux, and "linux" is a predefined macro in GNU C++)
#ifdef linux
#undef linux
#endif
#include <neogfx/app/i_basic_services.hpp>
#include "native/linux_basic_services.hpp"
#endif

namespace neogfx
{
    namespace
    {
        // ---- JSON out ----
        std::string json_quote(std::string_view aText)
        {
            std::string result = "\"";
            for (unsigned char c : aText)
            {
                switch (c)
                {
                case '"': result += "\\\""; break;
                case '\\': result += "\\\\"; break;
                case '\n': result += "\\n"; break;
                case '\r': result += "\\r"; break;
                case '\t': result += "\\t"; break;
                default:
                    if (c < 0x20)
                    {
                        char escaped[8];
                        std::snprintf(escaped, sizeof(escaped), "\\u%04x", c);
                        result += escaped;
                    }
                    else
                        result += static_cast<char>(c);
                }
            }
            return result + "\"";
        }
        std::string json_number(double aValue)
        {
            if (!std::isfinite(aValue))
                return aValue > 0.0 ? "1e308" : aValue < 0.0 ? "-1e308" : "0";
            std::ostringstream os;
            os << aValue;
            return os.str();
        }
        std::string json_bool(bool aValue)
        {
            return aValue ? "true" : "false";
        }
        std::string json_rect(rect const& aRect)
        {
            return "{\"x\":" + json_number(aRect.x) + ",\"y\":" + json_number(aRect.y) + ",\"cx\":" + json_number(aRect.cx) + ",\"cy\":" + json_number(aRect.cy) + "}";
        }
        std::string json_size(size const& aSize)
        {
            return "{\"cx\":" + json_number(aSize.cx) + ",\"cy\":" + json_number(aSize.cy) + "}";
        }

        std::string base64(std::vector<std::uint8_t> const& aData)
        {
            static char const sDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::string result;
            result.reserve((aData.size() + 2u) / 3u * 4u);
            for (std::size_t i = 0; i < aData.size(); i += 3u)
            {
                std::uint32_t const n = (static_cast<std::uint32_t>(aData[i]) << 16) |
                    (i + 1u < aData.size() ? static_cast<std::uint32_t>(aData[i + 1u]) << 8 : 0u) |
                    (i + 2u < aData.size() ? static_cast<std::uint32_t>(aData[i + 2u]) : 0u);
                result += sDigits[(n >> 18) & 63u];
                result += sDigits[(n >> 12) & 63u];
                result += i + 1u < aData.size() ? sDigits[(n >> 6) & 63u] : '=';
                result += i + 2u < aData.size() ? sDigits[n & 63u] : '=';
            }
            return result;
        }

        std::string lower(std::string aText)
        {
            std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return aText;
        }
        // (an action's text without its mnemonic markers ('&'), and lower case: to match by)
        std::string action_key(std::string const& aText)
        {
            std::string result;
            for (char c : aText)
                if (c != '&')
                    result += c;
            return lower(result);
        }

        // ---- JSON in ----
        using json_value = neolib::json::json_value;

        json_value const* find_param(json_value const& aParams, char const* aName)
        {
            if (aParams.type() != neolib::json_type::Object)
                return nullptr;
            auto const& object = aParams.as<neolib::json::json_object>();
            if (!object.has(aName))
                return nullptr;
            return &object.at(aName);
        }
        std::optional<std::string> string_param(json_value const& aParams, char const* aName)
        {
            auto const value = find_param(aParams, aName);
            if (value == nullptr || value->type() != neolib::json_type::String)
                return {};
            return std::string{ value->as<neolib::json::json_string>().to_std_string_view() };
        }
        std::optional<double> number_param(json_value const& aParams, char const* aName)
        {
            auto const value = find_param(aParams, aName);
            if (value == nullptr)
                return {};
            switch (value->type())
            {
            case neolib::json_type::Double:
            case neolib::json_type::Int64:
            case neolib::json_type::Uint64:
            case neolib::json_type::Int:
            case neolib::json_type::Uint:
                return value->as<double>();
            default:
                return {};
            }
        }
        bool bool_param(json_value const& aParams, char const* aName, bool aDefault = false)
        {
            auto const value = find_param(aParams, aName);
            if (value == nullptr || value->type() != neolib::json_type::Bool)
                return aDefault;
            return value->as<bool>();
        }

        // ---- names ----
        std::string type_name(i_widget const& aWidget)
        {
            // (the class's name, without its namespaces or template arguments)
            std::string name = typeid(aWidget).name();
            for (char const* prefix : { "class ", "struct " })
                if (name.rfind(prefix, 0) == 0)
                    name.erase(0, std::string{ prefix }.size());
            if (auto const angle = name.find('<'); angle != std::string::npos)
                name.erase(angle);
            if (auto const scope = name.rfind("::"); scope != std::string::npos)
                name.erase(0, scope + 2u);
            return name;
        }
        char const* constraint_name(size_constraint aConstraint)
        {
            switch (aConstraint)
            {
            case size_constraint::Fixed: return "Fixed";
            case size_constraint::Minimum: return "Minimum";
            case size_constraint::Maximum: return "Maximum";
            case size_constraint::Expanding: return "Expanding";
            case size_constraint::MinimumExpanding: return "MinimumExpanding";
            case size_constraint::DefaultMinimumExpanding: return "DefaultMinimumExpanding";
            case size_constraint::ExpandingUniform: return "ExpandingUniform";
            case size_constraint::Manual: return "Manual";
            default: return "?";
            }
        }
        // (a widget's own text, if a text widget, else its first text widget's (e.g. a button's label's))
        std::optional<std::string> widget_text(i_widget const& aWidget)
        {
            if (auto const textWidget = dynamic_cast<i_text_widget const*>(&aWidget))
                return textWidget->text().to_std_string();
            for (auto const& child : aWidget.children())
                if (auto const text = widget_text(*child))
                    return text;
            return {};
        }

        // ---- keys ----
        struct key_press
        {
            scan_code_e scanCode = ScanCode_UNKNOWN;
            key_modifier modifiers = key_modifier::None;
        };
        key_press parse_keys(std::string const& aKeys)
        {
            key_press result;
            std::vector<std::string> bits;
            std::string bit;
            for (char c : aKeys)
                if (c == '+' && !bit.empty())
                {
                    bits.push_back(bit);
                    bit.clear();
                }
                else
                    bit += c;
            bits.push_back(bit);
            auto const modifier_of = [](std::string const& aName) -> std::optional<std::pair<key_modifier, scan_code_e>>
            {
                auto const name = lower(aName);
                if (name == "ctrl" || name == "control")
                    return std::pair{ key_modifier::LCTRL, ScanCode_LCTRL };
                if (name == "shift")
                    return std::pair{ key_modifier::LSHIFT, ScanCode_LSHIFT };
                if (name == "alt")
                    return std::pair{ key_modifier::LALT, ScanCode_LALT };
                return {};
            };
            for (std::size_t i = 0; i + 1u < bits.size(); ++i)
            {
                auto const modifier = modifier_of(bits[i]);
                if (!modifier)
                    throw std::invalid_argument("unknown modifier: " + bits[i]);
                result.modifiers = static_cast<key_modifier>(result.modifiers | modifier->first);
            }
            // (a modifier key on its own, e.g. to hold Shift: its key, and its modifier while held)
            if (auto const modifier = modifier_of(bits.back()))
            {
                result.scanCode = modifier->second;
                result.modifiers = static_cast<key_modifier>(result.modifiers | modifier->first);
                return result;
            }
            auto const key = lower(bits.back());
            static std::vector<std::pair<char const*, scan_code_e>> const sNamed
            {
                { "escape", ScanCode_ESCAPE }, { "esc", ScanCode_ESCAPE }, { "return", ScanCode_RETURN }, { "enter", ScanCode_RETURN },
                { "tab", ScanCode_TAB }, { "space", ScanCode_SPACE }, { "backspace", ScanCode_BACKSPACE }, { "delete", ScanCode_DELETE },
                { "del", ScanCode_DELETE }, { "insert", ScanCode_INSERT }, { "ins", ScanCode_INSERT }, { "home", ScanCode_HOME },
                { "end", ScanCode_END }, { "pageup", ScanCode_PAGEUP }, { "pgup", ScanCode_PAGEUP }, { "pagedown", ScanCode_PAGEDOWN },
                { "pgdn", ScanCode_PAGEDOWN }, { "left", ScanCode_LEFT }, { "right", ScanCode_RIGHT }, { "up", ScanCode_UP },
                { "down", ScanCode_DOWN }, { "minus", ScanCode_MINUS }, { "-", ScanCode_MINUS }, { "equals", ScanCode_EQUALS },
                { "=", ScanCode_EQUALS }
            };
            for (auto const& named : sNamed)
                if (key == named.first)
                {
                    result.scanCode = named.second;
                    return result;
                }
            if (key.size() == 1u && key[0] >= 'a' && key[0] <= 'z')
                result.scanCode = static_cast<scan_code_e>(ScanCode_A + (key[0] - 'a'));
            else if (key.size() == 1u && key[0] >= '1' && key[0] <= '9')
                result.scanCode = static_cast<scan_code_e>(ScanCode_1 + (key[0] - '1'));
            else if (key == "0")
                result.scanCode = ScanCode_0;
            else if (key.size() >= 2u && key[0] == 'f' && std::all_of(key.begin() + 1, key.end(), [](unsigned char c) { return std::isdigit(c); }))
            {
                auto const n = std::stoi(key.substr(1));
                if (n < 1 || n > 12)
                    throw std::invalid_argument("unknown key: " + bits.back());
                result.scanCode = static_cast<scan_code_e>(ScanCode_F1 + (n - 1));
            }
            else
                throw std::invalid_argument("unknown key: " + bits.back());
            return result;
        }

        mouse_button parse_button(std::optional<std::string> const& aButton)
        {
            if (!aButton || *aButton == "left")
                return mouse_button::Left;
            if (*aButton == "right")
                return mouse_button::Right;
            if (*aButton == "middle")
                return mouse_button::Middle;
            throw std::invalid_argument("unknown button: " + *aButton);
        }
        key_modifier parse_modifiers(std::optional<std::string> const& aModifiers)
        {
            if (!aModifiers || aModifiers->empty())
                return key_modifier::None;
            return parse_keys(*aModifiers + "+a").modifiers;
        }

        // (RGB (three bytes a pixel, rows top down) as PNG)
        std::vector<std::uint8_t> encode_png(std::vector<std::uint8_t> const& aRgb, int aWidth, int aHeight)
        {
            std::vector<std::uint8_t> png;
            png_structp writer = ::png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
            png_infop pngInfo = ::png_create_info_struct(writer);
            if (setjmp(png_jmpbuf(writer)))
            {
                ::png_destroy_write_struct(&writer, &pngInfo);
                throw std::runtime_error("PNG encoding failed");
            }
            ::png_set_write_fn(writer, &png, [](png_structp aWriter, png_bytep aData, png_size_t aLength)
            {
                auto& out = *static_cast<std::vector<std::uint8_t>*>(::png_get_io_ptr(aWriter));
                out.insert(out.end(), aData, aData + aLength);
            }, nullptr);
            ::png_set_IHDR(writer, pngInfo, static_cast<png_uint_32>(aWidth), static_cast<png_uint_32>(aHeight), 8, PNG_COLOR_TYPE_RGB,
                PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
            ::png_write_info(writer, pngInfo);
            for (int y = 0; y < aHeight; ++y)
                ::png_write_row(writer, const_cast<png_bytep>(&aRgb[static_cast<std::size_t>(y) * aWidth * 3u]));
            ::png_write_end(writer, nullptr);
            ::png_destroy_write_struct(&writer, &pngInfo);
            return png;
        }

#ifdef _WIN32
        // (an area of a window's client area as PNG: from what the window shows (its GPU rendering included))
        std::vector<std::uint8_t> capture_png(void* aWindowHandle, rect const& aArea)
        {
            HWND const hwnd = static_cast<HWND>(aWindowHandle);
            RECT client;
            ::GetClientRect(hwnd, &client);
            int const width = client.right - client.left;
            int const height = client.bottom - client.top;
            if (width <= 0 || height <= 0)
                throw std::runtime_error("window has no client area");
            HDC const windowDc = ::GetDC(hwnd);
            HDC const memoryDc = ::CreateCompatibleDC(windowDc);
            BITMAPINFO info = {};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height; // (top-down)
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HBITMAP const bitmap = ::CreateDIBSection(windowDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            HGDIOBJ const old = ::SelectObject(memoryDc, bitmap);
            if (!::PrintWindow(hwnd, memoryDc, PW_CLIENTONLY | PW_RENDERFULLCONTENT))
                ::BitBlt(memoryDc, 0, 0, width, height, windowDc, 0, 0, SRCCOPY);
            ::GdiFlush();
            int const x0 = std::clamp(static_cast<int>(std::floor(aArea.x)), 0, width);
            int const y0 = std::clamp(static_cast<int>(std::floor(aArea.y)), 0, height);
            int const x1 = std::clamp(static_cast<int>(std::ceil(aArea.x + aArea.cx)), 0, width);
            int const y1 = std::clamp(static_cast<int>(std::ceil(aArea.y + aArea.cy)), 0, height);
            std::vector<std::uint8_t> rgb;
            int const cx = x1 - x0;
            int const cy = y1 - y0;
            if (cx > 0 && cy > 0)
            {
                rgb.resize(static_cast<std::size_t>(cx) * cy * 3u);
                auto const* const source = static_cast<std::uint8_t const*>(bits);
                for (int y = 0; y < cy; ++y)
                    for (int x = 0; x < cx; ++x)
                    {
                        auto const* const pixel = source + (static_cast<std::size_t>(y0 + y) * width + (x0 + x)) * 4u; // (BGRA)
                        auto* const target = &rgb[(static_cast<std::size_t>(y) * cx + x) * 3u];
                        target[0] = pixel[2];
                        target[1] = pixel[1];
                        target[2] = pixel[0];
                    }
            }
            ::SelectObject(memoryDc, old);
            ::DeleteObject(bitmap);
            ::DeleteDC(memoryDc);
            ::ReleaseDC(hwnd, windowDc);
            if (rgb.empty())
                throw std::runtime_error("area to capture is outside the window");
            return encode_png(rgb, cx, cy);
        }
#elif defined(__linux__)
        // (an area of the screen as PNG, if the display server lets clients see it (X11; not Wayland))
        std::vector<std::uint8_t> capture_png(rect const& aScreenArea)
        {
            auto& displayServer = static_cast<native::linux::basic_services&>(service<i_basic_services>()).display_server();
            rect const area{ point{ std::floor(aScreenArea.x), std::floor(aScreenArea.y) },
                size{ std::ceil(aScreenArea.cx), std::ceil(aScreenArea.cy) } };
            std::vector<std::uint8_t> rgb;
            if (!displayServer.read_pixels(area, rgb))
                throw std::runtime_error("capture isn't supported by this display server (a Wayland client can't read the screen)");
            return encode_png(rgb, static_cast<int>(area.cx), static_cast<int>(area.cy));
        }
#endif
    }

    class automation::impl
    {
    private:
        using server_type = neolib::tcp_packet_stream_server<neolib::string_packet>;
        using stream_type = server_type::packet_stream_type;
        struct request_error : std::runtime_error { using std::runtime_error::runtime_error; };
    public:
        impl(std::uint16_t aPort) :
            iPort{ aPort },
            iServer{ neolib::service<neolib::i_async_task>(), "127.0.0.1", aPort }
        {
            iSink += iServer.PacketStreamAdded([this](stream_type& aStream)
            {
                iSink += aStream.PacketArrived([this, &aStream](neolib::string_packet const& aPacket)
                {
                    handle(aStream, aPacket.contents());
                });
            });
        }
        ~impl()
        {
            // (nothing left held by injected input)
            iHeldButtons = mouse_button::None;
            iHeldModifiers = key_modifier::None;
            iHeldKeys.clear();
            settle();
        }
    public:
        std::uint16_t port() const
        {
            return iPort;
        }
    private:
        void reply(stream_type& aStream, std::string const& aId, std::string const& aResult)
        {
            aStream.send_packet(neolib::string_packet{ "{\"id\":" + aId + ",\"result\":" + aResult + "}\r\n" });
        }
        void reply_error(stream_type& aStream, std::string const& aId, std::string const& aError)
        {
            aStream.send_packet(neolib::string_packet{ "{\"id\":" + aId + ",\"error\":" + json_quote(aError) + "}\r\n" });
        }
        void handle(stream_type& aStream, std::string const& aLine)
        {
            if (aLine.find_first_not_of(" \t\r\n") == std::string::npos)
                return;
            std::string id = "null";
            try
            {
                std::istringstream input{ aLine };
                neolib::json request;
                if (!request.read(input))
                    throw request_error{ "request isn't valid JSON" };
                auto const& root = request.root();
                if (auto const idNumber = number_param(root, "id"))
                    id = json_number(*idNumber);
                auto const method = string_param(root, "method");
                if (!method)
                    throw request_error{ "no method" };
                auto const params = find_param(root, "params");
                neolib::json noParams;
                if (params == nullptr)
                {
                    std::istringstream empty{ "{}" };
                    noParams.read(empty);
                }
                json_value const& p = params != nullptr ? *params : noParams.root();
                // (no result: the reply is sent later (wait, drag))
                auto const result = call(aStream, id, *method, p);
                if (result)
                {
                    settle();
                    reply(aStream, id, *result);
                }
            }
            catch (std::exception const& e)
            {
                settle();
                reply_error(aStream, id, e.what());
            }
        }
        std::optional<std::string> call(stream_type& aStream, std::string const& aId, std::string const& aMethod, json_value const& aParams)
        {
            if (aMethod == "windows")
                return windows();
            if (aMethod == "tree")
                return tree(aParams);
            if (aMethod == "find")
                return find(aParams);
            if (aMethod == "actions")
                return actions();
            if (aMethod == "trigger")
                return trigger(aParams);
            if (aMethod == "click")
                return click(aParams);
            if (aMethod == "drag")
                return drag(aStream, aId, aParams);
            if (aMethod == "press")
                return press(aParams);
            if (aMethod == "release")
                return release(aParams);
            if (aMethod == "move")
                return move(aParams);
            if (aMethod == "scroll")
                return scroll(aParams);
            if (aMethod == "key")
                return key(aParams);
            if (aMethod == "key_down")
                return key_down(aParams);
            if (aMethod == "key_up")
                return key_up(aParams);
            if (aMethod == "type")
                return type(aParams);
            if (aMethod == "focus")
                return focus(aParams);
            if (aMethod == "text")
                return text(aParams);
            if (aMethod == "capture")
                return capture(aParams);
            if (aMethod == "wait")
                return wait(aStream, aId, aParams);
            throw request_error{ "unknown method: " + aMethod };
        }
    private:
        // ---- windows and widgets ----
        static std::size_t window_count()
        {
            return service<i_surface_manager>().surface_count();
        }
        static i_window& window_at(std::size_t aIndex)
        {
            auto& surfaces = service<i_surface_manager>();
            if (aIndex >= surfaces.surface_count())
                throw request_error{ "no window " + std::to_string(aIndex) };
            auto& surface = surfaces.surface(aIndex);
            if (!surface.is_window())
                throw request_error{ "surface " + std::to_string(aIndex) + " isn't a window" };
            return surface.as_surface_window().as_window();
        }
        static std::optional<std::size_t> window_index(i_window const& aWindow)
        {
            for (std::size_t i = 0; i < window_count(); ++i)
            {
                auto& surface = service<i_surface_manager>().surface(i);
                if (surface.is_window() && &surface.as_surface_window().as_window() == &aWindow)
                    return i;
            }
            return {};
        }
        // (the top-level (real) window holding a widget, and the widget's rect in that window's client area)
        static i_surface_window& real_surface(i_widget const& aWidget)
        {
            auto* const surface = const_cast<i_window&>(aWidget.root()).find_real_surface();
            if (surface == nullptr)
                throw request_error{ "widget has no window" };
            return *surface;
        }
        static point to_real(i_widget const& aWidget, point aPoint)
        {
            // (from the widget's window's coordinates up through the windows nested in others)
            i_window const* window = &aWidget.root();
            while (true)
            {
                if (window->is_surface() && !window->surface().is_nested_window())
                    return aPoint;
                if (window->is_surface() && window->surface().has_parent_surface())
                {
                    aPoint += window->surface().surface_position();
                    auto const& parent = window->surface().parent_surface();
                    if (!parent.is_window())
                        return aPoint;
                    window = &parent.as_surface_window().as_window();
                }
                else if (window->as_widget().has_parent())
                {
                    // (a window nested as a widget in another's: where it is there)
                    auto const& parent = window->as_widget().parent();
                    aPoint = parent.to_window_coordinates(aPoint + window->as_widget().position());
                    window = &parent.root();
                }
                else
                    return aPoint;
            }
        }
        static rect real_rect(i_widget const& aWidget)
        {
            scoped_units su{ aWidget, units::Pixels };
            auto const nonClient = aWidget.non_client_rect();
            // (a window's own origin is where it is in what it is nested in, which to_real adds)
            return rect{ to_real(aWidget, aWidget.is_root() ? point{} : nonClient.top_left()), nonClient.extents() };
        }
        static std::string path_of(i_widget const& aWidget)
        {
            std::vector<std::size_t> indices;
            i_widget const* w = &aWidget;
            while (w->has_parent())
            {
                auto const& siblings = w->parent().children();
                std::size_t index = 0;
                for (auto const& sibling : siblings)
                {
                    if (&*sibling == w)
                        break;
                    ++index;
                }
                indices.push_back(index);
                w = &w->parent();
            }
            auto const window = dynamic_cast<i_window const*>(w);
            auto const windowIndex = window != nullptr ? window_index(*window) : std::nullopt;
            std::string result = windowIndex ? std::to_string(*windowIndex) : std::string{ "?" };
            result += ":";
            for (auto i = indices.rbegin(); i != indices.rend(); ++i)
                result += (i == indices.rbegin() ? "" : "/") + std::to_string(*i);
            return result;
        }
        // (a widget's handle: lasts while the widget does (unlike its path, which changes as widgets are added or removed))
        static std::string handle_of(i_widget const& aWidget)
        {
            std::ostringstream os;
            os << "#" << std::hex << reinterpret_cast<std::uintptr_t>(&aWidget);
            return os.str();
        }
        // (a number in a widget's path or handle; a malformed one is the request's error)
        static std::uintptr_t path_number(std::string const& aText, std::string const& aPath, int aBase = 10)
        {
            std::uintptr_t value = 0;
            auto const end = aText.data() + aText.size();
            auto const [next, error] = std::from_chars(aText.data(), end, value, aBase);
            if (aText.empty() || error != std::errc{} || next != end)
                throw request_error{ "bad path (expected <window>:<i>/<j>/... or #<handle>): " + aPath };
            return value;
        }
        static i_widget& widget_at(std::string const& aPath)
        {
            if (!aPath.empty() && aPath[0] == '#')
            {
                // (checked to be a widget that still exists before it is used)
                auto const address = path_number(aPath.substr(1u), aPath, 16);
                i_widget* found = nullptr;
                visit_windows({}, [&](i_widget& aWidget)
                {
                    if (reinterpret_cast<std::uintptr_t>(&aWidget) == address)
                        found = &aWidget;
                });
                if (found == nullptr)
                    throw request_error{ "no widget " + aPath + " (it no longer exists)" };
                return *found;
            }
            auto const colon = aPath.find(':');
            if (colon == std::string::npos)
                throw request_error{ "bad path (expected <window>:<i>/<j>/...): " + aPath };
            i_widget* w = &window_at(path_number(aPath.substr(0, colon), aPath)).as_widget();
            std::string rest = aPath.substr(colon + 1u);
            while (!rest.empty())
            {
                auto const slash = rest.find('/');
                auto const index = path_number(rest.substr(0, slash), aPath);
                if (index >= w->children().size())
                    throw request_error{ "no widget at " + aPath };
                w = &*w->children()[index];
                rest = slash == std::string::npos ? std::string{} : rest.substr(slash + 1u);
            }
            return *w;
        }
        static std::string describe(i_widget const& aWidget, bool aDetail)
        {
            std::string result = "{\"handle\":" + json_quote(handle_of(aWidget)) + ",\"path\":" + json_quote(path_of(aWidget)) +
                ",\"type\":" + json_quote(type_name(aWidget));
            if (!aWidget.id().empty())
                result += ",\"id\":" + json_quote(aWidget.id().to_std_string());
            if (auto const text = widget_text(aWidget))
                if (!text->empty())
                    result += ",\"text\":" + json_quote(*text);
            if (auto const toolbarButton = dynamic_cast<i_toolbar_button const*>(&aWidget))
                result += ",\"action\":" + json_quote(toolbarButton->action().text().to_std_string());
            result += ",\"rect\":" + json_rect(real_rect(aWidget));
            result += ",\"visible\":" + json_bool(aWidget.effectively_visible());
            result += ",\"enabled\":" + json_bool(aWidget.effectively_enabled());
            if (aWidget.has_focus())
                result += ",\"focus\":true";
            if (auto const button = dynamic_cast<i_button const*>(&aWidget))
                if (button->checkable() != button_checkable::NotCheckable)
                    result += ",\"checked\":" + json_bool(button->is_checked());
            if (aDetail)
            {
                scoped_units su{ aWidget, units::Pixels };
                auto const policy = aWidget.size_policy();
                auto const extents = aWidget.extents();
                result += ",\"sizePolicy\":[" + json_quote(constraint_name(policy.horizontal_constraint())) + "," +
                    json_quote(constraint_name(policy.vertical_constraint())) + "]";
                result += ",\"minimum\":" + json_size(aWidget.minimum_size(extents));
                result += ",\"maximum\":" + json_size(aWidget.maximum_size(extents));
                if (aWidget.has_layout())
                    result += ",\"layout\":" + json_quote(type_name_of_layout(aWidget.layout()));
            }
            return result + "}";
        }
        static std::string type_name_of_layout(i_layout const& aLayout)
        {
            std::string name = typeid(aLayout).name();
            for (char const* prefix : { "class ", "struct " })
                if (name.rfind(prefix, 0) == 0)
                    name.erase(0, std::string{ prefix }.size());
            if (auto const angle = name.find('<'); angle != std::string::npos)
                name.erase(angle);
            if (auto const scope = name.rfind("::"); scope != std::string::npos)
                name.erase(0, scope + 2u);
            return name;
        }
        template <typename Visitor>
        static void visit(i_widget& aWidget, Visitor const& aVisitor)
        {
            aVisitor(aWidget);
            for (auto& child : aWidget.children())
                visit(*child, aVisitor);
        }
        template <typename Visitor>
        static void visit_windows(std::optional<std::size_t> aWindow, Visitor const& aVisitor)
        {
            for (std::size_t i = 0; i < window_count(); ++i)
                if ((!aWindow || *aWindow == i) && service<i_surface_manager>().surface(i).is_window())
                    visit(window_at(i).as_widget(), aVisitor);
        }
        static std::optional<std::size_t> window_param(json_value const& aParams)
        {
            if (auto const window = number_param(aParams, "window"))
                return static_cast<std::size_t>(*window);
            return {};
        }
    private:
        std::string windows()
        {
            std::string result = "[";
            for (std::size_t i = 0; i < window_count(); ++i)
            {
                auto& surface = service<i_surface_manager>().surface(i);
                if (!surface.is_window())
                    continue;
                auto& window = surface.as_surface_window().as_window();
                if (result.size() > 1u)
                    result += ",";
                result += "{\"window\":" + std::to_string(i) + ",\"title\":" + json_quote(window.title_text().to_std_string()) +
                    ",\"nested\":" + json_bool(surface.is_nested_window()) +
                    ",\"active\":" + json_bool(service<i_window_manager>().window_activated() && &service<i_window_manager>().active_window() == &window) +
                    ",\"rect\":" + json_rect(real_rect(window.as_widget())) + "}";
            }
            return result + "]";
        }
        std::string tree(json_value const& aParams)
        {
            bool const all = bool_param(aParams, "all");
            auto const depth = number_param(aParams, "depth");
            std::string result = "[";
            auto add = [&](i_widget& aRoot)
            {
                std::function<void(i_widget&, std::size_t)> walk = [&](i_widget& aWidget, std::size_t aDepth)
                {
                    if (!all && !aWidget.effectively_visible())
                        return;
                    if (result.size() > 1u)
                        result += ",";
                    result += describe(aWidget, true);
                    if (!depth || aDepth < static_cast<std::size_t>(*depth))
                        for (auto& child : aWidget.children())
                            walk(*child, aDepth + 1u);
                };
                walk(aRoot, 0u);
            };
            if (auto const path = string_param(aParams, "path"))
                add(widget_at(*path));
            else
            {
                auto const window = window_param(aParams);
                for (std::size_t i = 0; i < window_count(); ++i)
                    if ((!window || *window == i) && service<i_surface_manager>().surface(i).is_window())
                        add(window_at(i).as_widget());
            }
            return result + "]";
        }
        std::string find(json_value const& aParams)
        {
            auto const text = string_param(aParams, "text");
            auto const type = string_param(aParams, "type");
            auto const id = string_param(aParams, "id");
            bool const all = bool_param(aParams, "all");
            std::string result = "[";
            std::size_t found = 0;
            visit_windows(window_param(aParams), [&](i_widget& aWidget)
            {
                if (found >= 200u || (!all && !aWidget.effectively_visible()))
                    return;
                auto const contains = [](std::string const& aHaystack, std::string const& aNeedle)
                {
                    return lower(aHaystack).find(lower(aNeedle)) != std::string::npos;
                };
                if (text)
                {
                    // (a widget's own text only (not its children's, e.g. a button's label's), so a match is the widget that shows it;
                    // or a toolbar button's action's)
                    std::string own;
                    if (auto const textWidget = dynamic_cast<i_text_widget const*>(&aWidget))
                        own = textWidget->text().to_std_string();
                    else if (auto const toolbarButton = dynamic_cast<i_toolbar_button const*>(&aWidget))
                        own = toolbarButton->action().text().to_std_string();
                    if (own.empty() || !contains(own, *text))
                        return;
                }
                if (type && !contains(type_name(aWidget), *type))
                    return;
                if (id && !contains(aWidget.id().to_std_string(), *id))
                    return;
                if (result.size() > 1u)
                    result += ",";
                result += describe(aWidget, false);
                ++found;
            });
            return result + "]";
        }
        // ---- actions ----
        template <typename Visitor>
        static void visit_actions(Visitor const& aVisitor)
        {
            std::function<void(i_menu&)> walk_menu = [&](i_menu& aMenu)
            {
                for (std::uint32_t i = 0; i < aMenu.count(); ++i)
                {
                    auto& item = aMenu.item_at(i);
                    if (item.type() == menu_item_type::Action)
                    {
                        if (!item.action().is_separator())
                            aVisitor(item.action(), "menu");
                    }
                    else
                        walk_menu(item.sub_menu());
                }
            };
            visit_windows({}, [&](i_widget& aWidget)
            {
                if (auto const menu = dynamic_cast<i_menu*>(&aWidget))
                    if (!menu->has_parent())
                        walk_menu(*menu);
                if (auto const toolbarButton = dynamic_cast<i_toolbar_button*>(&aWidget))
                    if (aWidget.effectively_visible() && !toolbarButton->action().is_separator())
                        aVisitor(toolbarButton->action(), "toolbar");
            });
        }
        std::string actions()
        {
            std::vector<i_action const*> seen;
            std::string result = "[";
            visit_actions([&](i_action& aAction, char const* aWhere)
            {
                if (std::find(seen.begin(), seen.end(), &aAction) != seen.end())
                    return;
                seen.push_back(&aAction);
                if (result.size() > 1u)
                    result += ",";
                result += "{\"text\":" + json_quote(aAction.text().to_std_string()) + ",\"where\":" + json_quote(aWhere) +
                    ",\"enabled\":" + json_bool(aAction.is_enabled());
                if (aAction.is_checkable())
                    result += ",\"checked\":" + json_bool(aAction.is_checked());
                if (aAction.shortcut())
                    result += ",\"shortcut\":" + json_quote(aAction.shortcut()->as_text().to_std_string());
                result += "}";
            });
            return result + "]";
        }
        std::string trigger(json_value const& aParams)
        {
            auto const name = string_param(aParams, "action");
            if (!name)
                throw request_error{ "no action" };
            auto const key = action_key(*name);
            i_action* found = nullptr;
            i_action* disabled = nullptr;
            visit_actions([&](i_action& aAction, char const*)
            {
                if (found != nullptr || action_key(aAction.text().to_std_string()) != key)
                    return;
                if (aAction.is_enabled())
                    found = &aAction;
                else
                    disabled = &aAction;
            });
            if (found == nullptr)
                throw request_error{ disabled != nullptr ? "action is disabled: " + *name : "no action: " + *name };
            // (as a toolbar button does: triggered, then a checkable action toggled)
            bool const wasChecked = found->is_checked();
            found->triggered()();
            if (found->is_checkable())
                found->set_checked(!wasChecked);
            return "{\"text\":" + json_quote(found->text().to_std_string()) + (found->is_checkable() ? ",\"checked\":" + json_bool(found->is_checked()) : std::string{}) + "}";
        }
        // ---- input ----
        struct target
        {
            i_surface_window* surface;
            point position;
        };
        // (where to send mouse input: a widget's centre (by path or handle) or a point (in the window given, else the first))
        static target target_of(json_value const& aParams)
        {
            if (auto const path = string_param(aParams, "path"))
            {
                auto& widget = widget_at(*path);
                auto const where = real_rect(widget);
                return target{ &real_surface(widget), where.center() };
            }
            auto const x = number_param(aParams, "x");
            auto const y = number_param(aParams, "y");
            if (!x || !y)
                throw request_error{ "need path, or x and y" };
            auto& window = window_at(window_param(aParams).value_or(0u));
            auto* const surface = window.find_real_surface();
            if (surface == nullptr)
                throw request_error{ "window has no surface" };
            return target{ surface, to_real(window.as_widget(), point{ *x, *y }) };
        }
        // (the devices' state as code that asks the mouse or keyboard sees it while input is injected (e.g. whether a button is down
        // while dragging): the simulated pointer at the target (in screen coordinates), with the buttons and keys held)
        void simulate(std::optional<target> const& aWhere, key_modifier aExtraModifiers = key_modifier::None)
        {
            if (auto* const mouse = dynamic_cast<neogfx::mouse*>(&service<i_mouse>()))
            {
                if (aWhere)
                {
                    auto const origin = aWhere->surface->has_native_window() ? aWhere->surface->native_window().surface_position() : point{};
                    mouse->set_simulated_state(aWhere->position + origin, iHeldButtons);
                }
                else if (iHeldButtons == mouse_button::None)
                    mouse->set_simulated_state({}, {});
            }
            if (auto* const keyboard = dynamic_cast<neogfx::keyboard*>(&service<i_keyboard>()))
                keyboard->set_simulated_state(static_cast<key_modifier>(iHeldModifiers | aExtraModifiers), iHeldKeys);
        }
        // (once a request's input is done: the devices' own state again, but for what is still held (press, key_down))
        void settle()
        {
            if (auto* const mouse = dynamic_cast<neogfx::mouse*>(&service<i_mouse>()))
                if (iHeldButtons == mouse_button::None)
                    mouse->set_simulated_state({}, {});
            if (auto* const keyboard = dynamic_cast<neogfx::keyboard*>(&service<i_keyboard>()))
                keyboard->set_simulated_state(iHeldModifiers, iHeldKeys);
        }
        void send(target const& aWhere, mouse_event const& aEvent, key_modifier aModifiers)
        {
            if (!aWhere.surface->has_native_window())
                throw request_error{ "window has no native window" };
            simulate(aWhere, aModifiers);
            aWhere.surface->native_window().handle_event(aEvent);
        }
        key_modifier modifiers_with_held(key_modifier aModifiers) const
        {
            return static_cast<key_modifier>(aModifiers | iHeldModifiers);
        }
        void press_at(target const& aWhere, mouse_button aButton, key_modifier aModifiers)
        {
            auto const modifiers = modifiers_with_held(aModifiers);
            send(aWhere, mouse_event{ mouse_event_type::Moved, aWhere.position, iHeldButtons, modifiers }, aModifiers);
            iHeldButtons = iHeldButtons | aButton;
            iHeld = aWhere;
            send(aWhere, mouse_event{ mouse_event_type::ButtonClicked, aWhere.position, aButton, modifiers }, aModifiers);
        }
        void release_at(target const& aWhere, mouse_button aButton, key_modifier aModifiers, bool aClick)
        {
            auto const modifiers = modifiers_with_held(aModifiers);
            if (aClick)
                send(aWhere, mouse_event{ mouse_event_type::ButtonClick, aWhere.position, aButton, modifiers }, aModifiers);
            iHeldButtons = static_cast<mouse_button>(static_cast<std::uint32_t>(iHeldButtons) & ~static_cast<std::uint32_t>(aButton));
            send(aWhere, mouse_event{ mouse_event_type::ButtonReleased, aWhere.position, aButton, modifiers }, aModifiers);
            if (iHeldButtons == mouse_button::None)
                iHeld = std::nullopt;
            simulate(aWhere);
        }
        std::string click(json_value const& aParams)
        {
            auto const where = target_of(aParams);
            auto const button = parse_button(string_param(aParams, "button"));
            auto const modifiers = parse_modifiers(string_param(aParams, "modifiers"));
            press_at(where, button, modifiers);
            release_at(where, button, modifiers, true);
            if (bool_param(aParams, "double"))
            {
                auto const held = modifiers_with_held(modifiers);
                iHeldButtons = iHeldButtons | button;
                send(where, mouse_event{ mouse_event_type::ButtonDoubleClicked, where.position, button, held }, modifiers);
                send(where, mouse_event{ mouse_event_type::ButtonDoubleClick, where.position, button, held }, modifiers);
                release_at(where, button, modifiers, false);
            }
            return "{\"x\":" + json_number(where.position.x) + ",\"y\":" + json_number(where.position.y) + "}";
        }
        // (a button held down (until release), e.g. to drag in steps of your own, with moves and waits between)
        std::string press(json_value const& aParams)
        {
            auto const where = target_of(aParams);
            press_at(where, parse_button(string_param(aParams, "button")), parse_modifiers(string_param(aParams, "modifiers")));
            return "{\"x\":" + json_number(where.position.x) + ",\"y\":" + json_number(where.position.y) + "}";
        }
        std::string release(json_value const& aParams)
        {
            if (!iHeld)
                throw request_error{ "no button is held (see press)" };
            // (where it is now, unless a point or widget is given)
            auto const where = find_param(aParams, "path") != nullptr || find_param(aParams, "x") != nullptr ? target_of(aParams) : *iHeld;
            if (where.surface != iHeld->surface)
                throw request_error{ "release is in a different window from press" };
            release_at(where, parse_button(string_param(aParams, "button")), parse_modifiers(string_param(aParams, "modifiers")), false);
            return "{\"x\":" + json_number(where.position.x) + ",\"y\":" + json_number(where.position.y) + "}";
        }
        // (pressed at from, moved to to in steps (paced, interval ms apart, so that what is dragged sees time pass, as by hand),
        // released: replied to when done)
        std::optional<std::string> drag(stream_type& aStream, std::string const& aId, json_value const& aParams)
        {
            auto const from = find_param(aParams, "from");
            auto const to = find_param(aParams, "to");
            if (from == nullptr || to == nullptr)
                throw request_error{ "need from and to" };
            auto const start = target_of(*from);
            auto const end = target_of(*to);
            if (start.surface != end.surface)
                throw request_error{ "from and to are in different windows" };
            auto const button = parse_button(string_param(aParams, "button"));
            auto const modifiers = parse_modifiers(string_param(aParams, "modifiers"));
            auto const steps = std::clamp(static_cast<int>(number_param(aParams, "steps").value_or(10.0)), 1, 1000);
            auto const interval = std::clamp(number_param(aParams, "interval").value_or(16.0), 0.0, 1000.0);
            std::vector<std::function<void()>> actions;
            actions.push_back([this, start, button, modifiers]() { press_at(start, button, modifiers); });
            for (int i = 1; i <= steps; ++i)
            {
                auto const t = static_cast<double>(i) / steps;
                target const step{ start.surface, point{ start.position.x + (end.position.x - start.position.x) * t,
                    start.position.y + (end.position.y - start.position.y) * t } };
                actions.push_back([this, step, modifiers]()
                {
                    iHeld = step;
                    send(step, mouse_event{ mouse_event_type::Moved, step.position, iHeldButtons, modifiers_with_held(modifiers) }, modifiers);
                });
            }
            actions.push_back([this, end, button, modifiers]() { release_at(end, button, modifiers, false); });
            std::string const result = "{\"from\":{\"x\":" + json_number(start.position.x) + ",\"y\":" + json_number(start.position.y) + "},\"to\":{\"x\":" +
                json_number(end.position.x) + ",\"y\":" + json_number(end.position.y) + "}}";
            run_paced(aStream, aId, std::move(actions), interval, result);
            return {};
        }
        std::string move(json_value const& aParams)
        {
            auto const where = target_of(aParams);
            auto const modifiers = parse_modifiers(string_param(aParams, "modifiers"));
            if (iHeld)
            {
                if (where.surface != iHeld->surface)
                    throw request_error{ "a button is held in another window" };
                iHeld = where;
            }
            send(where, mouse_event{ mouse_event_type::Moved, where.position, iHeldButtons, modifiers_with_held(modifiers) }, modifiers);
            return "{\"x\":" + json_number(where.position.x) + ",\"y\":" + json_number(where.position.y) + "}";
        }
        std::string scroll(json_value const& aParams)
        {
            auto const where = target_of(aParams);
            // (delta in notches (as a wheel's: 120 a notch), positive up (or right))
            auto const notches = number_param(aParams, "delta").value_or(1.0);
            bool const horizontal = bool_param(aParams, "horizontal");
            auto const amount = notches * 120.0;
            auto const modifiers = parse_modifiers(string_param(aParams, "modifiers"));
            send(where, mouse_event{ mouse_event_type::Moved, where.position, iHeldButtons, modifiers_with_held(modifiers) }, modifiers);
            send(where, mouse_event{ mouse_event_type::WheelScrolled, where.position, horizontal ? mouse_wheel::Horizontal : mouse_wheel::Vertical,
                modifiers_with_held(modifiers), horizontal ? delta{ amount, 0.0 } : delta{ 0.0, amount } }, modifiers);
            simulate(where);
            return "{\"x\":" + json_number(where.position.x) + ",\"y\":" + json_number(where.position.y) + "}";
        }
        static i_surface_window& keyboard_surface()
        {
            if (service<i_window_manager>().window_activated())
                if (auto* const surface = service<i_window_manager>().active_window().find_real_surface())
                    return *surface;
            auto* const surface = window_at(0u).find_real_surface();
            if (surface == nullptr)
                throw request_error{ "no window to send keys to" };
            return *surface;
        }
        void send_key(keyboard_event_type aType, key_press const& aPress)
        {
            auto& s = keyboard_surface();
            if (!s.has_native_window())
                throw request_error{ "window has no native window" };
            simulate(iHeld, aPress.modifiers);
            auto const keyCode = service<i_keyboard>().scan_code_to_key_code(aPress.scanCode);
            s.native_window().handle_event(keyboard_event{ aType, aPress.scanCode, keyCode, modifiers_with_held(aPress.modifiers) });
        }
        std::string key(json_value const& aParams)
        {
            auto const keys = string_param(aParams, "keys");
            if (!keys)
                throw request_error{ "no keys" };
            auto const press = parse_keys(*keys);
            send_key(keyboard_event_type::KeyPressed, press);
            send_key(keyboard_event_type::KeyReleased, press);
            simulate(iHeld);
            return "{\"keys\":" + json_quote(*keys) + "}";
        }
        // (a key held down (until key_up), e.g. Shift while dragging)
        std::string key_down(json_value const& aParams)
        {
            auto const keys = string_param(aParams, "keys");
            if (!keys)
                throw request_error{ "no keys" };
            auto const press = parse_keys(*keys);
            if (std::find(iHeldKeys.begin(), iHeldKeys.end(), press.scanCode) == iHeldKeys.end())
                iHeldKeys.push_back(press.scanCode);
            iHeldModifiers = static_cast<key_modifier>(iHeldModifiers | press.modifiers);
            send_key(keyboard_event_type::KeyPressed, press);
            return "{\"held\":" + json_quote(*keys) + "}";
        }
        std::string key_up(json_value const& aParams)
        {
            auto const keys = string_param(aParams, "keys");
            if (!keys)
                throw request_error{ "no keys" };
            auto const press = parse_keys(*keys);
            iHeldKeys.erase(std::remove(iHeldKeys.begin(), iHeldKeys.end(), press.scanCode), iHeldKeys.end());
            iHeldModifiers = static_cast<key_modifier>(static_cast<std::uint32_t>(iHeldModifiers) & ~static_cast<std::uint32_t>(press.modifiers));
            send_key(keyboard_event_type::KeyReleased, press);
            simulate(iHeld);
            return "{\"released\":" + json_quote(*keys) + "}";
        }
        std::string type(json_value const& aParams)
        {
            auto const text = string_param(aParams, "text");
            if (!text)
                throw request_error{ "no text" };
            auto& s = keyboard_surface();
            if (!s.has_native_window())
                throw request_error{ "window has no native window" };
            s.native_window().handle_event(keyboard_event{ keyboard_event_type::TextInput, string{ *text }, KeyCode_UNKNOWN, iHeldModifiers });
            return "{\"length\":" + std::to_string(text->size()) + "}";
        }
        std::string focus(json_value const& aParams)
        {
            auto const path = string_param(aParams, "path");
            if (!path)
                throw request_error{ "no path" };
            auto& widget = widget_at(*path);
            return "{\"focus\":" + json_bool(widget.set_focus(focus_reason::Other)) + "}";
        }
        std::string text(json_value const& aParams)
        {
            auto const path = string_param(aParams, "path");
            if (!path)
                throw request_error{ "no path" };
            auto* const textWidget = dynamic_cast<i_text_widget*>(&widget_at(*path));
            if (textWidget == nullptr)
                throw request_error{ "not a text widget: " + *path };
            if (auto const newText = string_param(aParams, "text"))
                textWidget->set_text(string{ *newText });
            return "{\"text\":" + json_quote(textWidget->text().to_std_string()) + "}";
        }
        // ---- capture ----
        std::string capture(json_value const& aParams)
        {
            i_surface_window* surface = nullptr;
            rect area;
            if (auto const path = string_param(aParams, "path"))
            {
                auto& widget = widget_at(*path);
                surface = &real_surface(widget);
                area = real_rect(widget);
            }
            else
            {
                auto& window = window_at(window_param(aParams).value_or(0u));
                surface = window.find_real_surface();
                if (surface == nullptr)
                    throw request_error{ "window has no surface" };
                auto const x = number_param(aParams, "x");
                auto const y = number_param(aParams, "y");
                auto const cx = number_param(aParams, "cx");
                auto const cy = number_param(aParams, "cy");
                if (x && y && cx && cy)
                    area = rect{ to_real(window.as_widget(), point{ *x, *y }), size{ *cx, *cy } };
                else
                    area = real_rect(surface->as_window().as_widget());
            }
            if (!surface->has_native_window())
                throw request_error{ "window has no native window" };
            // (what is shown now: laid out and rendered first)
            service<i_surface_manager>().layout_surfaces();
            service<i_surface_manager>().render_surfaces();
#ifdef _WIN32
            auto const png = capture_png(surface->native_window().native_handle(), area);
#elif defined(__linux__)
            auto const png = capture_png(rect{ area.top_left() + surface->native_window().surface_position(), area.extents() });
#else
            std::vector<std::uint8_t> png;
            throw request_error{ "capture isn't supported on this platform yet" };
#endif
            return "{\"rect\":" + json_rect(area) + ",\"png\":" + json_quote(base64(png)) + "}";
        }
        // ---- waiting and pacing ----
        // (actions run interval ms apart, from the app's event loop; the reply sent when they are done (or one fails))
        void run_paced(stream_type& aStream, std::string const& aId, std::vector<std::function<void()>> aActions, double aIntervalMs, std::string const& aResult)
        {
            prune_timers();
            auto const done = std::make_shared<bool>(false);
            auto const actions = std::make_shared<std::vector<std::function<void()>>>(std::move(aActions));
            auto const next = std::make_shared<std::size_t>(0u);
            neolib::destroyed_flag streamDestroyed{ aStream };
            iTimers.push_back(pending{ std::make_unique<neolib::callback_timer>(neolib::service<neolib::i_async_task>(),
                [this, &aStream, aId, aResult, done, actions, next, streamDestroyed](neolib::callback_timer& aTimer)
                {
                    try
                    {
                        if (*next < actions->size())
                            (*actions)[(*next)++]();
                        if (*next < actions->size())
                        {
                            aTimer.again();
                            return;
                        }
                        *done = true;
                        settle();
                        if (!streamDestroyed)
                            reply(aStream, aId, aResult);
                    }
                    catch (std::exception const& e)
                    {
                        *done = true;
                        settle();
                        if (!streamDestroyed)
                            reply_error(aStream, aId, e.what());
                    }
                }, std::chrono::duration<double>{ aIntervalMs / 1000.0 }), done });
        }
        std::optional<std::string> wait(stream_type& aStream, std::string const& aId, json_value const& aParams)
        {
            auto const ms = std::clamp(number_param(aParams, "ms").value_or(100.0), 0.0, 10000.0);
            std::vector<std::function<void()>> nothing;
            nothing.push_back([]() {});
            run_paced(aStream, aId, std::move(nothing), ms, "{}");
            return {};
        }
        // (timers whose work is done dropped (not from their own callbacks))
        void prune_timers()
        {
            iTimers.erase(std::remove_if(iTimers.begin(), iTimers.end(), [](pending const& aPending) { return *aPending.done; }), iTimers.end());
        }
    private:
        struct pending
        {
            std::unique_ptr<neolib::callback_timer> timer;
            std::shared_ptr<bool> done;
        };
    private:
        std::uint16_t iPort;
        server_type iServer;
        std::vector<pending> iTimers;
        // (input held across requests (press/release, key_down/key_up, a drag in progress))
        mouse_button iHeldButtons = mouse_button::None;
        std::optional<target> iHeld;
        key_modifier iHeldModifiers = key_modifier::None;
        std::vector<scan_code_e> iHeldKeys;
        neolib::sink iSink;
    };

    automation::automation(std::uint16_t aPort) :
        iImpl{ std::make_unique<impl>(aPort) }
    {
    }

    automation::~automation() = default;

    std::uint16_t automation::port() const
    {
        return iImpl->port();
    }
}
