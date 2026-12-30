// text_edit.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2015, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <locale>
#include <sstream>
#include <thread>
#include <tuple>
#include <boost/algorithm/string/find.hpp>

#include <neolib/core/scoped.hpp>
#include <neolib/task/thread.hpp>
#include <neolib/app/i_power.hpp>

#include <neogfx/app/i_basic_services.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gfx/utility.hpp>
#include <neogfx/gfx/text/text_category_map.hpp>
#include <neogfx/gfx/text/glyph_text.ipp>
#include <neogfx/gfx/text/i_emoticon_translator.hpp>
#include <neogfx/app/i_app.hpp>
#include <neogfx/app/action.hpp>
#include <neogfx/core/easing.hpp>
#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/gfx/image.hpp>
#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/app/i_help.hpp>
#include <neolib/io/http.hpp>
#include "rich_text_parser.hpp"

namespace neogfx
{
    template class basic_glyph_text_content<text_edit::glyph_container_type>;

    namespace
    {
        constexpr char32_t ObjectReplacementCharacter = 0xFFFC;

        // an inline object's glyph (see text_edit::inline_objects::lay_out)
        bool is_inline_object(glyph_char const& aGlyph)
        {
            return is_whitespace(aGlyph) && aGlyph.value == ObjectReplacementCharacter;
        }

        uuid const& inline_object_ttid()
        {
            static uuid const sTtid{ 0x5c1e7a3b, 0x0d64, 0x4f2a, 0x9e18, { 0x73, 0x4b, 0xa2, 0x0f, 0xc6, 0x91 } };
            return sTtid;
        }

        // the marker (bullet, number or task box) that starts a list item; it hangs into the paragraph's left padding
        uuid const& list_marker_ttid()
        {
            static uuid const sTtid{ 0x2f6b9d14, 0x7a03, 0x4c58, 0xb1e2, { 0x0c, 0x95, 0x3e, 0x7d, 0x48, 0xa6 } };
            return sTtid;
        }

        // a link imported from rich text: its tag's data is the URI
        uuid const& link_tag_ttid()
        {
            static uuid const sTtid{ 0x8d2a4b7e, 0x3c1f, 0x4e95, 0xa0d6, { 0x51, 0x2b, 0x9e, 0x07, 0xc4, 0x3a } };
            return sTtid;
        }

        // the bars down the left of a Markdown block quote's paragraph, one for each quote that it's in; the tag is the paragraph's
        // newline's (or, if it's the last and has none, its text's)
        struct quote_bar
        {
            coordinate x; // from the left of the column
            dimension width;
            neogfx::color color;
            bool begins; // with this paragraph (otherwise it continues from the one above)

            auto operator<=>(quote_bar const&) const = default;
        };
        using quote_bars = std::vector<quote_bar>;

        uuid const& quote_ttid()
        {
            static uuid const sTtid{ 0x41c7e9d2, 0x95b6, 0x4a0e, 0x8f3d, { 0x6a, 0xd8, 0x17, 0xb4, 0x2c, 0x5e } };
            return sTtid;
        }

        // a CSS colour (none: it isn't one that is known)
        std::optional<color> parse_color(std::string const& aColor)
        {
            if (aColor.starts_with("#"))
            {
                auto const digits = aColor.size() - 1u;
                if ((digits != 3u && digits != 4u && digits != 6u && digits != 8u) || aColor.find_first_not_of("0123456789abcdefABCDEF", 1u) != std::string::npos)
                    return {};
                return color{ aColor };
            }
            auto const open = aColor.find('(');
            if (open == std::string::npos)
            {
                // (color::from_name has X11's names: CSS has some others, and some of the same names for other colours)
                static std::map<std::string_view, std::uint32_t> const sNames = {
                    { "aqua", 0xFF00FFFFu }, { "fuchsia", 0xFFFF00FFu }, { "gray", 0xFF808080u }, { "green", 0xFF008000u }, { "grey", 0xFF808080u }, { "indigo", 0xFF4B0082u },
                    { "lime", 0xFF00FF00u }, { "maroon", 0xFF800000u }, { "olive", 0xFF808000u }, { "purple", 0xFF800080u }, { "rebeccapurple", 0xFF663399u }, { "teal", 0xFF008080u } };
                std::string name = aColor;
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (auto const existing = sNames.find(name); existing != sNames.end())
                    return color::from_argb(existing->second);
                if (auto const named = color::from_name(aColor))
                    return *named;
                return {};
            }
            // rgb(), rgba(), hsl() and hsla(), with commas or without
            std::string function = aColor.substr(0u, open);
            std::transform(function.begin(), function.end(), function.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            bool const hsl = function.starts_with("hsl");
            if (!hsl && !function.starts_with("rgb"))
                return {};
            std::vector<double> values;
            for (auto i = open + 1u; i < aColor.size();)
            {
                if (std::strchr("0123456789.+-", aColor[i]) == nullptr)
                {
                    ++i;
                    continue;
                }
                auto const first = i;
                while (i < aColor.size() && std::strchr("0123456789.+-", aColor[i]) != nullptr)
                    ++i;
                double value = 0.0;
                std::istringstream text{ aColor.substr(first, i - first) };
                text.imbue(std::locale::classic());
                if (!(text >> value))
                    return {};
                bool const percent = i < aColor.size() && aColor[i] == '%';
                auto const component = values.size();
                if (component == 3u)
                    value = percent ? value / 100.0 : value;
                else if (hsl)
                    value = component == 0u ? value : value / 100.0;
                else
                    value = percent ? value / 100.0 : value / 255.0;
                values.push_back(hsl && component == 0u ? value : std::clamp(value, 0.0, 1.0));
            }
            if (values.size() < 3u)
                return {};
            auto const alpha = values.size() > 3u ? values[3] : 1.0;
            if (!hsl)
                return color{ values[0], values[1], values[2], alpha };
            auto const hue = std::fmod(std::fmod(values[0], 360.0) + 360.0, 360.0);
            auto const channel = [&](double aOffset)
            {
                auto const k = std::fmod(aOffset + hue / 30.0, 12.0);
                return values[2] - values[1] * std::min(values[2], 1.0 - values[2]) * std::max(-1.0, std::min({ k - 3.0, 9.0 - k, 1.0 }));
            };
            return color{ channel(0.0), channel(8.0), channel(4.0), alpha };
        }

        // a link that is opened externally (http, mailto, ...) rather than followed in place (an embedded resource, a file,
        // a path or a fragment of this document)
        bool is_external_link(std::string_view aUri)
        {
            if (aUri.empty() || aUri.starts_with("#") || aUri.starts_with(":/"))
                return false;
            auto const colon = aUri.find(':');
            bool const hasScheme = colon != std::string_view::npos && colon > 1 && std::all_of(aUri.begin(), aUri.begin() + colon,
                [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.'; });
            bool const file = colon == 4 && std::equal(aUri.begin(), aUri.begin() + 4, "file",
                [](char lhs, char rhs) { return std::tolower(static_cast<unsigned char>(lhs)) == rhs; });
            return hasScheme && !file;
        }

        bool is_web_uri(std::string_view aUri)
        {
            auto starts_with = [&](std::string_view aScheme)
            {
                return aUri.size() >= aScheme.size() && std::equal(aScheme.begin(), aScheme.end(), aUri.begin(),
                    [](char lhs, char rhs) { return lhs == std::tolower(static_cast<unsigned char>(rhs)); });
            };
            return starts_with("http://") || starts_with("https://");
        }

        // a redirect's Location relative to the URL that was requested
        std::string resolve_url(std::string const& aBase, std::string const& aLocation)
        {
            if (is_web_uri(aLocation))
                return aLocation;
            auto const scheme = aBase.find("://");
            if (scheme == std::string::npos)
                return aLocation;
            if (aLocation.starts_with("//"))
                return aBase.substr(0, scheme + 1) + aLocation;
            auto const path = aBase.find('/', scheme + 3);
            if (path == std::string::npos)
                return aBase + (aLocation.starts_with("/") ? "" : "/") + aLocation;
            if (aLocation.starts_with("/"))
                return aBase.substr(0, path) + aLocation;
            return aBase.substr(0, aBase.rfind('/') + 1) + aLocation;
        }

        // the first installed font with an OpenType MATH table
        std::optional<string> const& math_font_family()
        {
            static std::optional<string> const sFamily = []() -> std::optional<string>
            {
                auto const& fontManager = service<i_font_manager>();
                for (auto const candidate : { "Cambria Math", "STIX Two Math", "Latin Modern Math", "XITS Math", "Libertinus Math",
                    "TeX Gyre Termes Math", "TeX Gyre Pagella Math", "Asana Math", "Fira Math", "Garamond-Math", "New Computer Modern Math",
                    "Noto Sans Math", "DejaVu Math TeX Gyre" })
                    for (std::uint32_t familyIndex = 0; familyIndex < fontManager.font_family_count(); ++familyIndex)
                        if (fontManager.font_family(familyIndex).to_std_string_view() == candidate)
                            return string{ candidate };
                return {};
            }();
            return sFamily;
        }

        std::optional<std::vector<std::uint8_t>> decode_data_uri(std::string_view aUri)
        {
            // data:[<media type>][;base64],<data>
            auto const comma = aUri.find(',');
            if (comma == std::string_view::npos)
                return {};
            auto const header = aUri.substr(0, comma);
            auto const payload = aUri.substr(comma + 1);
            std::vector<std::uint8_t> result;
            if (header.find(";base64") == std::string_view::npos)
            {
                for (std::size_t i = 0; i < payload.size(); ++i)
                    if (payload[i] == '%' && i + 2 < payload.size() &&
                        std::isxdigit(static_cast<unsigned char>(payload[i + 1])) && std::isxdigit(static_cast<unsigned char>(payload[i + 2])))
                    {
                        result.push_back(static_cast<std::uint8_t>(std::stoi(std::string{ payload.substr(i + 1, 2) }, nullptr, 16)));
                        i += 2;
                    }
                    else
                        result.push_back(static_cast<std::uint8_t>(payload[i]));
                return result;
            }
            std::uint32_t buffer = 0;
            int bits = 0;
            for (char const c : payload)
            {
                int value = -1;
                if (c >= 'A' && c <= 'Z') value = c - 'A';
                else if (c >= 'a' && c <= 'z') value = c - 'a' + 26;
                else if (c >= '0' && c <= '9') value = c - '0' + 52;
                else if (c == '+' || c == '-') value = 62;
                else if (c == '/' || c == '_') value = 63;
                else if (c == '=')
                    break;
                else
                    continue; // whitespace
                buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
                bits += 6;
                if (bits >= 8)
                {
                    bits -= 8;
                    result.push_back(static_cast<std::uint8_t>((buffer >> bits) & 0xFF));
                }
            }
            return result;
        }

        std::string file_path(std::string_view aUri)
        {
            // file:///C:/x.png -> C:/x.png, file:///home/x.png -> /home/x.png, with %xx decoded
            std::string_view path = aUri;
            if (path.size() >= 5 && (path.substr(0, 5) == "file:" || path.substr(0, 5) == "FILE:"))
            {
                path.remove_prefix(5);
                if (path.starts_with("///"))
                    path.remove_prefix(2); // otherwise //server/share (UNC) is kept as is
                if (path.size() > 2 && path[0] == '/' && std::isalpha(static_cast<unsigned char>(path[1])) && path[2] == ':')
                    path.remove_prefix(1);
            }
            std::string result;
            for (std::size_t i = 0; i < path.size(); ++i)
                if (path[i] == '%' && i + 2 < path.size() && std::isxdigit(static_cast<unsigned char>(path[i + 1])) && std::isxdigit(static_cast<unsigned char>(path[i + 2])))
                {
                    result += static_cast<char>(std::stoi(std::string{ path.substr(i + 1, 2) }, nullptr, 16));
                    i += 2;
                }
                else
                    result += path[i];
            return result;
        }
    }

    // Math and images imported from rich text: each is one U+FFFC character with a tag whose data is the object. The
    // character's glyph is given the object's size when paragraphs are shaped, and the object is painted over it.
    struct text_edit::inline_objects
    {
        using object = rich_text::inline_object;

        struct object_metrics
        {
            dimension width = 0.0;
            dimension ascent = 0.0;
            dimension descent = 0.0;
        };

        struct math_entry
        {
            std::vector<std::pair<float, neogfx::font>> fonts; // by scale; the first is the math font at the text size
            math_formula formula;
            std::optional<glyph_text> glyphs; // built on first paint
            bool subpixel = false;
        };

        struct image_entry
        {
            enum class state_e
            {
                Loading,
                Loaded,
                Failed
            } state = state_e::Loading;
            std::optional<texture> image;
            std::future<std::vector<std::uint8_t>> pending;
            std::string redirect; // where a web server redirected the request
            std::uint32_t redirects = 0;
            std::unique_ptr<neolib::http> web; // last, so it goes (with its event handlers) before the members they use
        };

        text_edit& owner;
        std::map<std::pair<object, font_id>, math_entry> maths;
        std::map<std::string, image_entry> images;
        std::map<std::tuple<object, font_id, dimension /* room */>, object_metrics> metrics;
        std::unique_ptr<widget_timer> loadTimer;
        // FollowLinks: the document a followed link refers to, being loaded; and where the current one came from (if a link)
        std::future<std::vector<std::uint8_t>> pendingDocument;
        std::string pendingDocumentUri;
        std::string documentUri;
        // the external link under the mouse, whose full URL the status bar shows
        struct link_help : i_help_source
        {
            string text;
            i_widget const* widget = nullptr;

            bool help_active() const override { return true; }
            neogfx::help_type help_type() const override { return neogfx::help_type::Action; }
            i_string const& help_text() const override { return text; }
            i_widget const* help_widget() const override { return widget; }
        };
        std::optional<std::string> hoveredLink;
        link_help linkHelp;
        bool linkHelpActive = false;
        // a formula being edited: expanded to its source text ($...$ or $$...$$) in [start, end)
        struct edit_state
        {
            position_type start;
            position_type end;
            object original;
            style originalStyle;
            std::size_t undoDepth; // the number of undo steps before the edit's
        };
        std::optional<edit_state> editing;
        std::vector<preview> previews;
        dimension clampWidth = 0.0;
        dimension widestImage = 0.0; // the widest any image asked to be (with its paragraph's indents), before clamping
        scalar scale = 1.0; // of images (for printing)
        // what the document's stylesheet has for the page
        std::optional<color> pageColor;
        std::optional<string> previousTabStopHint;
        bool keepPage = false; // though the text is cleared

        explicit inline_objects(text_edit& aOwner) :
            owner{ aOwner }
        {
        }
        ~inline_objects()
        {
            hover_link(std::nullopt); // the help service must not keep a pointer to linkHelp
        }

        void reset_page()
        {
            if (keepPage)
                return;
            pageColor = std::nullopt;
            if (previousTabStopHint)
                owner.set_tab_stop_hint(*std::exchange(previousTabStopHint, std::nullopt));
        }

        void set_page(rich_text::document const& aDocument)
        {
            if (!aDocument.tabSize) // (otherwise it's likely to be the same as it was, which needs nothing laid out again)
                reset_page();
            pageColor = aDocument.backgroundColor ? parse_color(*aDocument.backgroundColor) : std::nullopt;
            if (aDocument.tabSize)
            {
                if (!previousTabStopHint)
                    previousTabStopHint = owner.iTabStopHint;
                owner.set_tab_stop_hint(string{ std::string(*aDocument.tabSize, ' ') });
            }
        }

        static object const* object_at(text_edit const& aOwner, position_type aTextIndex)
        {
            if (aTextIndex < 0 || aTextIndex >= static_cast<position_type>(aOwner.iText.size()))
                return nullptr;
            auto const& ch = aOwner.iText[aTextIndex];
            if (ch.character != ObjectReplacementCharacter || ch.tag == neolib::invalid_cookie<tag_cookie>)
                return nullptr;
            auto const existing = aOwner.iTagMap.find(ch.tag);
            if (existing == aOwner.iTagMap.end())
                return nullptr;
            auto const& tag = **existing;
            if (tag.ttid() != inline_object_ttid() || !tag.has_data())
                return nullptr;
            return static_cast<object const*>(tag.data());
        }

        static object to_object(preview const& aPreview)
        {
            object result;
            result.kind = aPreview.kind == preview::kind_e::Image ? object::kind_e::Image : aPreview.kind == preview::kind_e::Nothing ? object::kind_e::Nothing : object::kind_e::Math;
            result.source = aPreview.source.to_std_string();
            result.display = aPreview.kind == preview::kind_e::DisplayMath;
            result.maximumHeight = aPreview.maximumHeight;
            return result;
        }

        std::vector<preview>::const_iterator first_preview_after(position_type aTextIndex) const // that ends after it
        {
            return std::partition_point(previews.begin(), previews.end(), [&](preview const& p) { return p.last <= aTextIndex; });
        }

        bool has_previews(position_type aFirst, position_type aLast) const
        {
            auto const next = first_preview_after(aFirst);
            return next != previews.end() && next->first < aLast;
        }

        // an object's own character's, or a preview's that starts there
        static std::optional<object> object_shown_at(text_edit const& aOwner, position_type aTextIndex)
        {
            if (aOwner.iInlineObjects)
                if (auto const next = aOwner.iInlineObjects->first_preview_after(aTextIndex); next != aOwner.iInlineObjects->previews.end() && next->first <= aTextIndex)
                    return to_object(*next);
            if (auto const* const existing = object_at(aOwner, aTextIndex))
                return *existing;
            return {};
        }

        static quote_bars const* quote_bars_of(text_edit const& aOwner, glyph_paragraph const& aParagraph)
        {
            if (aOwner.iTags.empty())
                return nullptr;
            auto const first = aParagraph.text_begin_index(), last = aParagraph.text_end_index();
            for (auto i = last; i > first; --i)
            {
                auto const& ch = aOwner.iText[i - 1];
                if (ch.tag != neolib::invalid_cookie<tag_cookie>)
                    if (auto const existing = aOwner.iTagMap.find(ch.tag); existing != aOwner.iTagMap.end() && (**existing).ttid() == quote_ttid())
                        return static_cast<quote_bars const*>((**existing).data());
                if (ch.character == U'\n')
                    break;
            }
            return nullptr;
        }

        // aPosition: the line's, at the left of its column
        static void draw_quote_bars(text_edit const& aOwner, i_graphics_context& aGc, point const& aPosition, glyph_column const& aColumn, glyph_lines::const_iterator aLine)
        {
            auto const bars = quote_bars_of(aOwner, aLine->paragraph());
            if (bars == nullptr)
                return;
            auto next = std::next(aLine);
            while (next != aColumn.lines.end() && aOwner.hidden(next->paragraph()))
                ++next;
            bool const sameParagraph = next != aColumn.lines.end() && next->paragraphIndex == aLine->paragraphIndex;
            auto const nextBars = next == aColumn.lines.end() ? nullptr : sameParagraph ? bars : quote_bars_of(aOwner, next->paragraph());
            for (std::size_t i = 0; i < bars->size(); ++i)
            {
                auto const& bar = (*bars)[i];
                // (down to the next line if the quote continues there, so that there are no gaps between its paragraphs)
                bool const continues = nextBars != nullptr && i < nextBars->size() && (*nextBars)[i].x == bar.x && (sameParagraph || !(*nextBars)[i].begins);
                auto const top = std::floor(aPosition.y);
                auto const bottom = std::floor(aPosition.y + (continues ? next->ypos() - aLine->ypos() : aLine->extents.cy));
                aGc.fill_rect(rect{ point{ std::floor(aPosition.x + bar.x), top }, size{ bar.width, bottom - top } }, bar.color);
            }
        }

        math_entry& math_for(object const& aObject, neogfx::font const& aFont)
        {
            auto key = std::make_pair(aObject, aFont.id());
            auto existing = maths.find(key);
            if (existing != maths.end())
                return existing->second;
            math_entry entry;
            neogfx::font mathFont = aFont;
            if (math_font_family())
            {
                try
                {
                    mathFont = neogfx::font{ *math_font_family(), font_style::Normal, aFont.size() };
                }
                catch (...)
                {
                }
            }
            entry.fonts.emplace_back(1.0f, mathFont);
            entry.formula = service<i_font_manager>().typeset_math(mathFont, aObject.source, aObject.display);
            return maths.emplace(std::move(key), std::move(entry)).first->second;
        }

        static glyph_text const& math_glyphs(math_entry& aEntry, i_graphics_context const& aGc)
        {
            bool const subpixel = aGc.is_subpixel_rendering_on();
            if (aEntry.glyphs && aEntry.subpixel == subpixel)
                return *aEntry.glyphs;
            auto const baseFont = aEntry.fonts[0].second; // a copy: font_for() grows aEntry.fonts
            aEntry.glyphs.emplace(baseFont);
            aEntry.subpixel = subpixel;
            auto font_for = [&](float aScale) -> neogfx::font const&
            {
                for (auto const& f : aEntry.fonts)
                    if (std::abs(f.first - aScale) < 0.001f)
                        return f.second;
                aEntry.fonts.emplace_back(aScale, neogfx::font{ baseFont, font_style::Normal, baseFont.size() * aScale });
                return aEntry.fonts.back().second;
            };
            for (auto const& item : aEntry.formula.glyphs)
            {
                auto const& f = font_for(item.scale);
                glyph_char g{ item.glyph, { 0u, 1u }, character_type{ text_category::LTR, text_direction::LTR }, glyph_char::flags_e{}, f.id(), quadf_2d{}, quadf_2d{} };
                if (subpixel && !f.is_bitmap_font())
                    set_subpixel(g, true);
                // as the glyph text factory does: the cell's top is the baseline less the font's ascent
                auto const& fontGlyph = f.glyph(g);
                auto const glyphExtents = fontGlyph.texture().extents().as<float>();
                auto const& glyphMetrics = fontGlyph.metrics();
                auto const cellHeight = static_cast<float>(f.height());
                vec2f const origin{ item.x, item.y - (cellHeight + static_cast<float>(f.descender())) };
                g.cell = quadf_2d{
                    origin,
                    origin + vec2f{ glyphExtents.cx, 0.0f },
                    origin + vec2f{ glyphExtents.cx, cellHeight },
                    origin + vec2f{ 0.0f, cellHeight } };
                g.shape = quadf_2d{
                    vec2f{ 0.0f, 0.0f },
                    vec2f{ glyphExtents.cx, 0.0f },
                    vec2f{ glyphExtents.cx, glyphExtents.cy },
                    vec2f{ 0.0f, glyphExtents.cy } };
                g.shape += vec2{ glyphMetrics.bearing.x, glyphMetrics.bearing.y - glyphMetrics.extents.y + -f.descender() }.as<float>();
                if (aGc.logical_coordinate_system() == logical_coordinate_system::AutomaticGui)
                    for (auto& v : g.shape)
                        v.y = -v.y + cellHeight;
                aEntry.glyphs->content().push_back(g);
            }
            return *aEntry.glyphs;
        }

        image_entry& image_for(std::string const& aUri)
        {
            auto existing = images.find(aUri);
            if (existing != images.end())
                return existing->second;
            auto& entry = images[aUri];
            if (aUri.starts_with(":/"))
                finish(entry, aUri, {});
            else if (aUri.size() > 5 && (aUri.substr(0, 5) == "data:" || aUri.substr(0, 5) == "DATA:"))
            {
                auto const data = decode_data_uri(aUri);
                if (data && !data->empty())
                    finish(entry, "neogfx-text-edit-image:" + std::to_string(std::hash<std::string>{}(aUri)), *data);
                else
                    entry.state = image_entry::state_e::Failed;
            }
            else if ((owner.iCaps & text_edit_caps::AllowExternalResources) != text_edit_caps::AllowExternalResources)
                entry.state = image_entry::state_e::Failed; // shown as its alt text
            else if (is_web_uri(aUri))
                fetch(entry, aUri);
            else
            {
                entry.pending = read_file(file_path(aUri));
                start_polling();
            }
            return entry;
        }

        // files are read on another thread so the GUI thread never blocks on I/O
        static std::future<std::vector<std::uint8_t>> read_file(std::string const& aPath)
        {
            auto task = std::make_shared<std::packaged_task<std::vector<std::uint8_t>()>>([aPath]()
            {
                std::vector<std::uint8_t> data;
                std::ifstream file{ std::filesystem::path{ std::u8string{ aPath.begin(), aPath.end() } }, std::ios::binary };
                if (file)
                    data.assign(std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{});
                return data;
            });
            auto result = task->get_future();
            std::thread{ [task]() { (*task)(); } }.detach();
            return result;
        }

        // FollowLinks: a link to an embedded resource (":/...") or a file (relative ones against the current document, if
        // that came from a link) replaces the content; anything else (http, mailto, ...) is opened externally. The content
        // is replaced from poll(), not here: this runs in the link's own tag's event handler, and replacing the content
        // destroys the tag.
        void follow(std::string const& aUri)
        {
            if (aUri.empty() || aUri.starts_with("#"))
                return; // within this document: nothing to load
            auto const colon = aUri.find(':');
            bool const hasScheme = colon != std::string::npos && colon > 1 && std::all_of(aUri.begin(), aUri.begin() + colon,
                [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.'; });
            bool const resource = aUri.starts_with(":/");
            if (is_external_link(aUri))
            {
                if (!service<i_basic_services>().open_uri(aUri))
                    service<i_basic_services>().system_beep();
                return;
            }
            std::string uri = aUri;
            bool const absolute = resource || hasScheme || uri.starts_with("/") || uri.starts_with("\\") ||
                (uri.size() > 2 && std::isalpha(static_cast<unsigned char>(uri[0])) && uri[1] == ':');
            if (!absolute && !documentUri.empty())
                uri = documentUri.substr(0, documentUri.find_last_of("/\\") + 1) + uri;
            if (auto const fragment = uri.find('#'); fragment != std::string::npos)
                uri.erase(fragment);
            if (uri.starts_with(":/"))
            {
                // embedded: already in memory
                std::promise<std::vector<std::uint8_t>> loaded;
                std::vector<std::uint8_t> data;
                try
                {
                    auto const embedded = service<i_resource_manager>().load_resource(uri);
                    if (embedded && embedded->available() && !embedded->is_empty())
                        data.assign(static_cast<std::uint8_t const*>(embedded->cdata()), static_cast<std::uint8_t const*>(embedded->cdata()) + embedded->size());
                }
                catch (...)
                {
                }
                loaded.set_value(std::move(data));
                pendingDocument = loaded.get_future();
            }
            else if ((owner.iCaps & text_edit_caps::AllowExternalResources) == text_edit_caps::AllowExternalResources)
                pendingDocument = read_file(file_path(uri));
            else
            {
                service<i_basic_services>().system_beep();
                return;
            }
            pendingDocumentUri = uri;
            start_polling();
        }

        // the external link under the mouse: its full URL is shown in the status bar, as help
        void hover_link(std::optional<std::string> const& aUri)
        {
            if (aUri == hoveredLink)
                return;
            if (linkHelpActive)
            {
                linkHelpActive = false;
                service<i_app>().help().deactivate(linkHelp);
            }
            hoveredLink = aUri;
            if (hoveredLink)
            {
                linkHelp.text = string{ *hoveredLink };
                linkHelp.widget = &owner;
                service<i_app>().help().activate(linkHelp);
                linkHelpActive = true;
            }
        }

        // a followed link's document replaces the content: HTML and Markdown (by extension) as rich text if allowed
        void show_document(std::string const& aUri, std::vector<std::uint8_t> const& aData)
        {
            auto extension = std::filesystem::path{ std::u8string{ aUri.begin(), aUri.end() } }.extension().string();
            for (auto& ch : extension)
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            string const content{ std::string{ aData.begin(), aData.end() } };
            bool const richText = (owner.iCaps & text_edit_caps::AllowRichText) == text_edit_caps::AllowRichText;
            if (richText && (extension == ".html" || extension == ".htm" || extension == ".xhtml"))
                owner.set_rich_text(content, rich_text_format::Html);
            else if (richText && (extension == ".md" || extension == ".markdown"))
                owner.set_rich_text(content, rich_text_format::Markdown);
            else
                owner.set_plain_text(content);
            documentUri = aUri;
        }

        // web images are fetched by neolib::http on the app thread's I/O service: resolving, connecting, the TLS handshake
        // and the transfer are all asynchronous, so the GUI thread never waits on the network
        void fetch(image_entry& aEntry, std::string const& aUrl)
        {
            auto const result = std::make_shared<std::promise<std::vector<std::uint8_t>>>();
            auto const settled = std::make_shared<bool>(false);
            auto settle = [result, settled](std::vector<std::uint8_t> aData)
            {
                if (!*settled) // a failed transfer can report more than once
                {
                    *settled = true;
                    result->set_value(std::move(aData));
                }
            };
            aEntry.pending = result->get_future();
            aEntry.redirect.clear();
            aEntry.web = std::make_unique<neolib::http>(static_cast<neolib::async_task&>(service<i_async_task>()));
            auto& web = *aEntry.web;
            web.Completed([&web, settle]()
            {
                settle({ web.body().begin(), web.body().end() });
            });
            web.Failure([&web, &aEntry, aUrl, settle]()
            {
                if (web.status_code() / 100 == 3)
                    if (auto const location = web.response_headers().find("Location"); location != web.response_headers().end())
                        aEntry.redirect = resolve_url(aUrl, location->second);
                settle({});
            });
            web.request(aUrl, neolib::http::Get, { { "User-Agent", "neoGFX" }, { "Accept", "image/*" } });
            start_polling();
        }

        void start_polling()
        {
            if (!loadTimer)
                loadTimer = std::make_unique<widget_timer>(owner, [this](widget_timer& aTimer) { poll(aTimer); }, std::chrono::milliseconds{ 50 });
            else
                loadTimer->again_if(); // may be called from poll() (a redirect), which then also restarts the timer
        }

        void finish(image_entry& aEntry, std::string const& aResource, std::vector<std::uint8_t> const& aData)
        {
            try
            {
                if (!aData.empty())
                    service<i_resource_manager>().add_resource(aResource, aData.data(), aData.size());
                image const loaded{ string{ aResource } };
                if (loaded.error() || loaded.extents().cx <= 0.0 || loaded.extents().cy <= 0.0)
                    aEntry.state = image_entry::state_e::Failed;
                else
                {
                    aEntry.image.emplace(loaded);
                    aEntry.state = image_entry::state_e::Loaded;
                }
            }
            catch (...)
            {
                aEntry.state = image_entry::state_e::Failed;
            }
        }

        void poll(widget_timer& aTimer)
        {
            bool stillLoading = false;
            bool changed = false;
            for (auto& [uri, entry] : images)
            {
                if (entry.state != image_entry::state_e::Loading || !entry.pending.valid())
                    continue;
                if (entry.pending.wait_for(std::chrono::seconds{ 0 }) != std::future_status::ready)
                {
                    stillLoading = true;
                    continue;
                }
                std::vector<std::uint8_t> data;
                try
                {
                    data = entry.pending.get();
                }
                catch (...)
                {
                }
                if (data.empty() && !entry.redirect.empty() && entry.redirects < 5)
                {
                    // follow it; the previous request is finished with, so it can go now (not from within its own event)
                    ++entry.redirects;
                    fetch(entry, std::string{ entry.redirect });
                    stillLoading = true;
                    continue;
                }
                entry.web.reset();
                if (data.empty())
                    entry.state = image_entry::state_e::Failed;
                else
                    finish(entry, "neogfx-text-edit-image:" + uri, data);
                changed = true;
            }
            if (changed)
            {
                metrics.clear();
                owner.refresh_paragraph(owner.iText.begin(), 0);
                owner.update();
            }
            if (pendingDocument.valid())
            {
                if (pendingDocument.wait_for(std::chrono::seconds{ 0 }) != std::future_status::ready)
                    stillLoading = true;
                else
                {
                    std::vector<std::uint8_t> data;
                    try
                    {
                        data = pendingDocument.get();
                    }
                    catch (...)
                    {
                    }
                    if (data.empty())
                        service<i_basic_services>().system_beep();
                    else
                        show_document(pendingDocumentUri, data);
                }
            }
            if (stillLoading)
                aTimer.again_if(); // already restarted if a redirect was followed above
        }

        // how wide an image can be without making a document that wraps scroll sideways. Room is always kept for the vertical scrollbar: how high
        // an image is depends on how wide it is, and so does whether the scrollbar is needed
        dimension column_room() const
        {
            auto const width = owner.column_rect(0).width();
            return owner.has_page_rect() || owner.vertical_scrollbar().visible() ? width : std::max(0.0, width - owner.vertical_scrollbar().width());
        }

        // likewise, less the indents of the paragraph (such as a list's or a quote's) that the character is in
        dimension room_for(position_type aTextIndex) const
        {
            auto const room = column_room();
            auto const existing = owner.iStyleMap.find(owner.iText[aTextIndex].style);
            if (existing == owner.iStyleMap.end())
                return room;
            auto const& paragraph = (**existing).paragraph();
            auto const left = (paragraph.margin() ? paragraph.margin()->left : 0.0) + (paragraph.padding() ? paragraph.padding()->left : 0.0);
            auto const right = (paragraph.margin() ? paragraph.margin()->right : 0.0) + (paragraph.padding() ? paragraph.padding()->right : 0.0);
            return std::max(0.0, room - std::max(0.0, left) - std::max(0.0, right));
        }

        object_metrics const& measure(i_graphics_context const& aGc, object const& aObject, neogfx::font const& aFont, position_type aTextIndex)
        {
            auto key = std::make_tuple(aObject, aFont.id(), aObject.kind == object::kind_e::Image ? room_for(aTextIndex) : 0.0);
            if (auto const existing = metrics.find(key); existing != metrics.end())
                return existing->second;
            object_metrics result;
            if (aObject.kind == object::kind_e::Math)
            {
                auto const& entry = math_for(aObject, aFont);
                result = { entry.formula.metrics.width, entry.formula.metrics.ascent, entry.formula.metrics.descent };
            }
            else if (aObject.kind == object::kind_e::Rule)
                result = { 0.0, aFont.ascender(), -aFont.descender() }; // a line of text's height; drawn across the paragraph
            else if (aObject.kind == object::kind_e::Nothing)
                result = { 0.0, aFont.ascender(), -aFont.descender() };
            else
            {
                auto const& entry = image_for(aObject.source);
                switch (entry.state)
                {
                case image_entry::state_e::Loaded:
                    {
                        auto extents = entry.image->extents();
                        if (aObject.width && aObject.height)
                            extents = size{ *aObject.width, *aObject.height };
                        else if (aObject.width)
                            extents = size{ *aObject.width, extents.cy * *aObject.width / extents.cx };
                        else if (aObject.height)
                            extents = size{ extents.cx * *aObject.height / extents.cy, *aObject.height };
                        extents = extents * scale;
                        auto const maxWidth = std::floor(room_for(aTextIndex)); // (so that rounding can't make it wider)
                        clampWidth = column_room();
                        widestImage = std::max(widestImage, extents.cx + clampWidth - maxWidth);
                        if (maxWidth > 0.0 && extents.cx > maxWidth)
                            extents = size{ maxWidth, extents.cy * maxWidth / extents.cx };
                        if (aObject.maximumHeight && *aObject.maximumHeight > 0.0 && extents.cy > *aObject.maximumHeight)
                            extents = size{ extents.cx * *aObject.maximumHeight / extents.cy, *aObject.maximumHeight };
                        result = { extents.cx, extents.cy, 0.0 };
                    }
                    break;
                case image_entry::state_e::Loading:
                    result = { aFont.height(), aFont.ascender(), 0.0 };
                    break;
                case image_entry::state_e::Failed:
                    {
                        auto const extents = aGc.text_extent(string{ aObject.alt.empty() ? "[image]" : aObject.alt }, aFont);
                        result = { extents.cx, aFont.ascender(), -aFont.descender() };
                    }
                    break;
                }
            }
            // whole pixels vertically: a fractional height (math, scaled images) would put every line after it, and the
            // caret, off the pixel grid, and a partial repaint (e.g. of the flashing caret) would leave a row behind
            result.ascent = std::ceil(result.ascent);
            result.descent = std::ceil(result.descent);
            return metrics.emplace(std::move(key), result).first->second;
        }

        // images are no wider than the column: re-measure when a resize changes that for a loaded image
        bool column_width_changed(dimension aWidth) const
        {
            if (aWidth == clampWidth || widestImage <= 0.0)
                return false;
            auto const narrower = std::min(aWidth, clampWidth);
            return narrower <= 0.0 || widestImage > narrower;
        }

        object_metrics const* cached_metrics(object const& aObject, neogfx::font const& aFont, position_type aTextIndex) const
        {
            auto const existing = metrics.find(std::make_tuple(aObject, aFont.id(), aObject.kind == object::kind_e::Image ? room_for(aTextIndex) : 0.0));
            return existing != metrics.end() ? &existing->second : nullptr;
        }

        // what a preview is of has one glyph, as a ligature does
        static void merge_previewed(text_edit& aOwner, position_type aParagraphStart, glyph_text& aGlyphs)
        {
            auto& content = aGlyphs.content();
            auto const& previews = aOwner.iInlineObjects->previews;
            if (content.empty() || !aOwner.iInlineObjects->has_previews(aParagraphStart, aParagraphStart + static_cast<position_type>(std::max(content.begin()->clusters.second, std::prev(content.end())->clusters.second))))
                return;
            float shift = 0.0f;
            float mergedEnd = 0.0f; // of the glyph kept, where it was
            auto to = content.begin();
            auto merged = previews.end();
            std::vector<std::size_t> removed;
            for (auto from = content.begin(); from != content.end(); ++from)
            {
                auto const textIndex = aParagraphStart + static_cast<position_type>(from->clusters.first);
                auto const existing = aOwner.iInlineObjects->first_preview_after(textIndex);
                bool const previewed = existing != previews.end() && existing->first <= textIndex;
                if (previewed && existing == merged)
                {
                    removed.push_back(static_cast<std::size_t>(from - content.begin()));
                    continue;
                }
                if (merged != previews.end()) // (what's next goes where the glyphs removed were)
                    shift -= from->cell[0].x - mergedEnd;
                merged = previewed ? existing : previews.end();
                mergedEnd = from->cell[1].x;
                if (to != from)
                    *to = *from;
                for (auto& v : to->cell)
                    v.x += shift;
                if (previewed)
                    to->clusters = { static_cast<glyph_char::cluster_index>(existing->first - aParagraphStart), static_cast<glyph_char::cluster_index>(existing->last - aParagraphStart) };
                ++to;
            }
            content.erase(to, content.end());
            for (auto& lineBreak : content.line_breaks())
                lineBreak -= std::lower_bound(removed.begin(), removed.end(), lineBreak) - removed.begin();
        }

        // give each object's glyph in a newly shaped paragraph the object's size
        static void lay_out(text_edit& aOwner, i_graphics_context const& aGc, document_text::const_iterator aParagraph, glyph_text& aGlyphs,
            std::function<neogfx::font(std::u32string::size_type)> const& aFontSelector)
        {
            if (!aOwner.iInlineObjects)
                return;
            auto const paragraphStart = std::distance(aOwner.iText.cbegin(), aParagraph);
            merge_previewed(aOwner, paragraphStart, aGlyphs);
            float shift = 0.0f;
            for (auto& g : aGlyphs.content())
            {
                if (shift != 0.0f)
                {
                    if (is_whitespace(g) && g.value == U'\t' && aGc.has_tab_stops() && aGc.tab_stops().default_stop().pos > 0.0)
                    {
                        // a tab after an object still ends on a tab stop; what follows it moves by the change in its end
                        auto const tabStop = static_cast<float>(aGc.tab_stops().default_stop().pos);
                        auto const x = g.cell[0].x + shift;
                        auto const width = tabStop - std::fmod(x, tabStop);
                        auto const oldEnd = g.cell[1].x;
                        auto const height = g.cell[3].y - g.cell[0].y;
                        auto const top = g.cell[0].y;
                        g.cell = quadf_2d{ vec2f{ x, top }, vec2f{ x + width, top }, vec2f{ x + width, top + height }, vec2f{ x, top + height } };
                        shift = (x + width) - oldEnd;
                        continue;
                    }
                    for (auto& v : g.cell)
                        v.x += shift;
                }
                auto const object = object_shown_at(aOwner, paragraphStart + g.clusters.first);
                if (!object)
                    continue;
                auto const objectFont = aFontSelector(g.clusters.first);
                auto const& m = aOwner.iInlineObjects->measure(aGc, *object, objectFont, paragraphStart + g.clusters.first);
                auto const width = static_cast<float>(m.width);
                // with the font's descender, align_baselines() puts this cell's baseline at the object's ascent
                auto const height = static_cast<float>(m.ascent - objectFont.descender());
                auto const oldWidth = g.cell[1].x - g.cell[0].x;
                set_category(g, text_category::Whitespace); // the glyph itself is not drawn
                g.value = ObjectReplacementCharacter;
                g.font = objectFont.id();
                g.shape = {};
                auto const origin = g.cell[0];
                g.cell = quadf_2d{ origin, origin + vec2f{ width, 0.0f }, origin + vec2f{ width, height }, origin + vec2f{ 0.0f, height } };
                shift += width - oldWidth;
            }
        }

        // aLineLeft and aLineRight: where the paragraph's lines may go (inside its margins and padding), which a rule spans
        void draw(i_graphics_context& aGc, object const& aObject, neogfx::font const& aFont, point const& aBaseline, color_or_gradient const& aInk,
            coordinate aLineLeft, coordinate aLineRight, position_type aTextIndex)
        {
            if (aObject.kind == object::kind_e::Nothing)
                return;
            auto const& m = measure(aGc, aObject, aFont, aTextIndex);
            if (aObject.kind == object::kind_e::Rule)
            {
                auto const thickness = std::max(1.0, std::round(owner.dpi_scale(1.0)));
                auto const y = std::floor(aBaseline.y - (m.ascent - m.descent) / 2.0) + thickness / 2.0;
                aGc.draw_line(point{ aLineLeft, y }, point{ aLineRight, y }, pen{ aInk, thickness });
                return;
            }
            if (aObject.kind == object::kind_e::Math)
            {
                auto& entry = math_for(aObject, aFont);
                auto const& glyphs = math_glyphs(entry, aGc);
                if (!glyphs.content().empty())
                    aGc.draw_glyph_text(aBaseline, glyphs, text_format{ aInk });
                for (auto const& r : entry.formula.rules)
                    aGc.fill_rect(rect{ point{ aBaseline.x + r.x, aBaseline.y + r.y }, size{ r.width, std::max<dimension>(1.0, r.height) } }, to_brush(aInk));
                return;
            }
            rect const bounds{ point{ aBaseline.x, aBaseline.y - m.ascent }, size{ m.width, m.ascent + m.descent } };
            auto const& entry = image_for(aObject.source);
            switch (entry.state)
            {
            case image_entry::state_e::Loaded:
                aGc.draw_texture(bounds, *entry.image);
                break;
            case image_entry::state_e::Loading:
                aGc.draw_rect(bounds.deflated(size{ 1.0, 1.0 }), pen{ aInk, 1.0 });
                break;
            case image_entry::state_e::Failed:
                aGc.draw_text(point{ aBaseline.x, aBaseline.y - (aFont.height() + aFont.descender()) },
                    string{ aObject.alt.empty() ? "[image]" : aObject.alt }, aFont, text_format{ aInk });
                break;
            }
        }

        // the math object whose glyph is under a point (in widget coordinates), if any
        static std::optional<position_type> math_at(text_edit const& aOwner, point const& aPosition);

        void begin_edit(position_type aPosition);
        void end_edit(bool aCancel);

        // keep the edited range in step with changes to the text
        void text_inserted(position_type aPosition, position_type aLength)
        {
            std::erase_if(previews, [&](preview const& p) { return aPosition > p.first && aPosition < p.last; });
            for (auto p = std::partition_point(previews.begin(), previews.end(), [&](preview const& p) { return p.first < aPosition; }); p != previews.end(); ++p)
            {
                p->first += aLength;
                p->last += aLength;
            }
            if (!editing)
                return;
            if (aPosition <= editing->start)
            {
                editing->start += aLength;
                editing->end += aLength;
            }
            else if (aPosition < editing->end)
                editing->end += aLength;
        }
        void text_deleted(position_type aStart, position_type aEnd)
        {
            std::erase_if(previews, [&](preview const& p) { return aStart < p.last && aEnd > p.first; });
            for (auto p = std::partition_point(previews.begin(), previews.end(), [&](preview const& p) { return p.first < aEnd; }); p != previews.end(); ++p)
            {
                p->first -= aEnd - aStart;
                p->last -= aEnd - aStart;
            }
            if (!editing)
                return;
            auto const adjusted = [&](position_type aPosition) { return aPosition >= aEnd ? aPosition - (aEnd - aStart) : aPosition > aStart ? aStart : aPosition; };
            editing->start = adjusted(editing->start);
            editing->end = adjusted(editing->end);
            if (editing->start == editing->end)
                editing.reset();
        }

        // the object's source, for copying as text
        static std::u32string source_text(object const& aObject)
        {
            std::string result;
            if (aObject.kind == object::kind_e::Math)
                result = aObject.display ? "$$" + aObject.source + "$$" : "$" + aObject.source + "$";
            else if (aObject.kind == object::kind_e::Rule)
                result = "---";
            else
                result = "![" + aObject.alt + "](" + aObject.source + ")";
            return neolib::utf8_to_utf32(result);
        }
    };

    text_edit::password_bits::password_bits(text_edit& aParent) :
        parent{ aParent },
        previousPadding{ aParent.padding() },
        showPassword{ aParent, image{ ":/neogfx/resources/icons/eye-outline.svg" } }
    {
        showPassword.set_size_policy(size_constraint::Minimum);
        showPassword.set_image_extents(size{ 16_dip, 16_dip });
        showPassword.image_widget().set_image_color(service<i_app>().current_style().palette().color(color_role::Text));
        showPassword.show(!aParent.iText.empty());

        parent.set_padding(previousPadding.with_right(previousPadding.right + showPassword.minimum_size().cx));

        showPassword.pressed([&]() { aParent.refresh_paragraph(aParent.iText.begin(), 0); });
        showPassword.released([&]() { aParent.refresh_paragraph(aParent.iText.begin(), 0); });
    }

    text_edit::password_bits::~password_bits()
    {
        parent.set_padding(previousPadding);
    }

    class text_edit::dragger : public widget_timer
    {
    public:
        dragger(text_edit& aOwner, point const& aPosition) :
            widget_timer{ aOwner, [&](widget_timer& aTimer)
            {
                aTimer.again();
                if (aOwner.capturing())
                    aOwner.set_cursor_position(position, false);
            }, std::chrono::milliseconds{ 250 } },
            position{ aPosition },
            iSts1{ aOwner.vertical_scrollbar().Position },
            iSts2{ aOwner.horizontal_scrollbar().Position }
            {
            }
            ~dragger()
            {
            }
    public:
        point position; // the last mouse event's: the mouse may have moved on, the button having been released, before those events are handled
    private:
        scoped_property_transition_suppression iSts1;
        scoped_property_transition_suppression iSts2;
    };

    text_edit::character_style::character_style() :
        iSmartUnderline{ false },
        iIgnoreEmoji{ true }
    {
    }

    text_edit::character_style::character_style(character_style const& aOther) :
        iFont{ aOther.iFont },
        iGlyphColor{ aOther.iGlyphColor },
        iTextColor{ aOther.iTextColor },
        iPaperColor{ aOther.iPaperColor },
        iSmartUnderline{ aOther.iSmartUnderline },
        iIgnoreEmoji{ aOther.iIgnoreEmoji },
        iTextEffect{ aOther.iTextEffect },
        iTextAnimation{ aOther.iTextAnimation }
    {
    }
        
    text_edit::character_style::character_style(
        optional_font const& aFont,
        const color_or_gradient& aTextColor,
        const color_or_gradient& aPaperColor,
        const optional_text_effect& aTextEffect,
        const optional_text_animation& aTextAnimation) :
        iFont{ aFont },
        iTextColor{ aTextColor },
        iPaperColor{ aPaperColor },
        iSmartUnderline{ false },
        iIgnoreEmoji{ true },
        iTextEffect{ aTextEffect },
        iTextAnimation{ aTextAnimation }
    {
    }

    optional_font const& text_edit::character_style::font() const
    {
        return iFont;
    }

    const color_or_gradient& text_edit::character_style::glyph_color() const
    {
        return iGlyphColor;
    }

    const color_or_gradient& text_edit::character_style::text_color() const
    {
        return iTextColor;
    }

    const color_or_gradient& text_edit::character_style::paper_color() const
    {
        return iPaperColor;
    }

    bool text_edit::character_style::smart_underline() const
    {
        return iSmartUnderline;
    }

    bool text_edit::character_style::ignore_emoji() const
    {
        return iIgnoreEmoji;
    }

    const optional_text_effect& text_edit::character_style::text_effect() const
    {
        return iTextEffect;
    }

    const optional_text_animation& text_edit::character_style::text_animation() const
    {
        return iTextAnimation;
    }

    text_format text_edit::character_style::as_text_format() const
    {
        return text_format{ 
            glyph_color() != neolib::none ? glyph_color() : text_color(), 
            paper_color() != neolib::none ? optional_text_color{ paper_color() } : optional_text_color{}, 
            text_effect(),
            text_animation() }.with_smart_underline(smart_underline()).with_emoji_ignored(ignore_emoji());
    }

    text_edit::character_style& text_edit::character_style::set_font(optional_font const& aFont)
    {
        iFont = aFont;
        return *this;
    }

    text_edit::character_style& text_edit::character_style::set_font_if_none(neogfx::font const& aFont)
    {
        if (iFont == std::nullopt)
            iFont = aFont;
        return *this;
    }

    text_edit::character_style& text_edit::character_style::set_glyph_color(const color_or_gradient& aColor)
    {
        iGlyphColor = aColor;
        return *this;
    }

    text_edit::character_style& text_edit::character_style::set_text_color(const color_or_gradient& aColor)
    {
        iTextColor = aColor;
        return *this;
    }

    text_edit::character_style& text_edit::character_style::set_paper_color(const color_or_gradient& aColor)
    {
        iPaperColor = aColor;
        return *this;
    }

    text_edit::character_style& text_edit::character_style::set_text_effect(const optional_text_effect& aEffect)
    {
        iTextEffect = aEffect;
        return *this;
    }

    text_edit::character_style& text_edit::character_style::set_text_animation(const optional_text_animation& aAnimation)
    {
        iTextAnimation = aAnimation;
        return *this;
    }

    text_edit::character_style& text_edit::character_style::set_from_text_format(const text_format& aTextFormat)
    {
        iGlyphColor = aTextFormat.ink();
        iTextColor = neolib::none; // todo
        iPaperColor = aTextFormat.paper() ? *aTextFormat.paper() : neolib::none;
        iSmartUnderline = aTextFormat.smart_underline();
        iIgnoreEmoji = aTextFormat.ignore_emoji();
        iTextEffect = aTextFormat.effect();
        iTextAnimation = aTextFormat.animation();
        return *this;
    }

    text_edit::character_style& text_edit::character_style::merge(const character_style& aRhs)
    {
        if (aRhs.font() != std::nullopt)
            iFont = aRhs.font();
        if (aRhs.glyph_color() != neolib::none)
            iGlyphColor = aRhs.glyph_color();
        if (aRhs.text_color() != neolib::none)
            iTextColor = aRhs.text_color();
        if (aRhs.paper_color() != neolib::none)
            iPaperColor = aRhs.paper_color();
        iSmartUnderline = aRhs.smart_underline();
        iIgnoreEmoji = aRhs.ignore_emoji();
        if (aRhs.text_effect() != std::nullopt)
            iTextEffect = aRhs.text_effect();
        if (aRhs.text_animation() != std::nullopt)
            iTextAnimation = aRhs.text_animation();
        return *this;
    }

    bool text_edit::character_style::operator==(const character_style& aRhs) const
    {
        return std::forward_as_tuple(iFont, iGlyphColor, iTextColor, iPaperColor, iSmartUnderline, iIgnoreEmoji, iTextEffect, iTextAnimation) == 
            std::forward_as_tuple(aRhs.iFont, aRhs.iGlyphColor, aRhs.iTextColor, aRhs.iPaperColor, aRhs.iSmartUnderline, aRhs.iIgnoreEmoji, aRhs.iTextEffect, aRhs.iTextAnimation);
    }

    bool text_edit::character_style::operator!=(const character_style& aRhs) const
    {
        return !(*this == aRhs);
    }

    bool text_edit::character_style::operator<(const character_style& aRhs) const
    {
        return std::forward_as_tuple(iFont, iGlyphColor, iTextColor, iPaperColor, iSmartUnderline, iIgnoreEmoji, iTextEffect, iTextAnimation) < 
            std::forward_as_tuple(aRhs.iFont, aRhs.iGlyphColor, aRhs.iTextColor, aRhs.iPaperColor, aRhs.iSmartUnderline, aRhs.iIgnoreEmoji, aRhs.iTextEffect, aRhs.iTextAnimation);
    }

    text_edit::paragraph_style::paragraph_style()
    {
    }

    text_edit::paragraph_style::paragraph_style(paragraph_style const& aOther) :
        iAlignment{ aOther.iAlignment },
        iPadding{ aOther.iPadding },
        iLineSpacing{ aOther.iLineSpacing },
        iMargin{ aOther.iMargin },
        iCenterSmallText{ aOther.iCenterSmallText },
        iKeepWithNext{ aOther.iKeepWithNext },
        iRow{ aOther.iRow }
    {
    }

    text_edit::paragraph_style::paragraph_style(optional_alignment const& aAlignment, optional_padding const& aPadding, optional<double> const& aLineSpacing) :
        iAlignment{ aAlignment },
        iPadding{ aPadding },
        iLineSpacing{ aLineSpacing }
    {
    }

    optional_alignment const& text_edit::paragraph_style::alignment() const
    {
        return iAlignment;
    }

    text_edit::paragraph_style& text_edit::paragraph_style::set_alignment(optional_alignment const& aAlignment)
    {
        iAlignment = aAlignment;
        return *this;
    }

    optional_padding const& text_edit::paragraph_style::padding() const
    {
        return iPadding;
    }

    text_edit::paragraph_style& text_edit::paragraph_style::set_padding(optional_padding const& aPadding)
    {
        iPadding = aPadding;
        return *this;
    }

    optional_margin const& text_edit::paragraph_style::margin() const
    {
        return iMargin;
    }

    text_edit::paragraph_style& text_edit::paragraph_style::set_margin(optional_margin const& aMargin)
    {
        iMargin = aMargin;
        return *this;
    }

    optional<double> const& text_edit::paragraph_style::line_spacing() const
    {
        return iLineSpacing;
    }

    text_edit::paragraph_style& text_edit::paragraph_style::set_line_spacing(optional<double> const& aLineSpacing)
    {
        iLineSpacing = aLineSpacing;
        return *this;
    }

    optional<bool> const& text_edit::paragraph_style::center_small_text() const
    {
        return iCenterSmallText;
    }

    text_edit::paragraph_style& text_edit::paragraph_style::set_center_small_text(optional<bool> const& aCenterSmallText)
    {
        iCenterSmallText = aCenterSmallText;
        return *this;
    }

    optional<bool> const& text_edit::paragraph_style::keep_with_next() const
    {
        return iKeepWithNext;
    }

    text_edit::paragraph_style& text_edit::paragraph_style::set_keep_with_next(optional<bool> const& aKeepWithNext)
    {
        iKeepWithNext = aKeepWithNext;
        return *this;
    }

    std::optional<text_edit::paragraph_style::table_row> const& text_edit::paragraph_style::row() const
    {
        return iRow;
    }

    text_edit::paragraph_style& text_edit::paragraph_style::set_row(std::optional<table_row> const& aRow)
    {
        iRow = aRow;
        return *this;
    }

    text_edit::paragraph_style& text_edit::paragraph_style::merge(const paragraph_style& aRhs)
    {
        if (aRhs.alignment() != std::nullopt)
            iAlignment = aRhs.alignment();
        if (aRhs.padding() != std::nullopt)
            iPadding = aRhs.padding();
        if (aRhs.line_spacing() != std::nullopt)
            iLineSpacing = aRhs.line_spacing();
        if (aRhs.margin() != std::nullopt)
            iMargin = aRhs.margin();
        if (aRhs.center_small_text() != std::nullopt)
            iCenterSmallText = aRhs.center_small_text();
        if (aRhs.keep_with_next() != std::nullopt)
            iKeepWithNext = aRhs.keep_with_next();
        if (aRhs.row() != std::nullopt)
            iRow = aRhs.row();
        return *this;
    }

    bool text_edit::paragraph_style::operator==(const paragraph_style& aRhs) const
    {
        return std::forward_as_tuple(iAlignment, iPadding, iLineSpacing, iMargin, iCenterSmallText, iKeepWithNext, iRow) == std::forward_as_tuple(aRhs.iAlignment, aRhs.iPadding, aRhs.iLineSpacing, aRhs.iMargin, aRhs.iCenterSmallText, aRhs.iKeepWithNext, aRhs.iRow);
    }

    bool text_edit::paragraph_style::operator!=(const paragraph_style& aRhs) const
    {
        return !(*this == aRhs);
    }

    bool text_edit::paragraph_style::operator<(const paragraph_style& aRhs) const
    {
        return std::forward_as_tuple(iAlignment, iPadding, iLineSpacing, iMargin, iCenterSmallText, iKeepWithNext, iRow) < std::forward_as_tuple(aRhs.iAlignment, aRhs.iPadding, aRhs.iLineSpacing, aRhs.iMargin, aRhs.iCenterSmallText, aRhs.iKeepWithNext, aRhs.iRow);
    }

    text_edit::style::style() : 
        iParent{ nullptr },
        iUseCount{ 0 }
    {
    }

    text_edit::style::style(character_style const& aCharacter) :
        iParent{ nullptr },
        iUseCount{ 0 },
        iCharacter{ aCharacter }
    {
    }
        
    text_edit::style::style(character_style const& aCharacter, paragraph_style const& aParagraph) :
        iParent{ nullptr },
        iUseCount{ 0 },
        iCharacter{ aCharacter },
        iParagraph{ aParagraph }
    {
    }

    text_edit::style::style(paragraph_style const& aParagraph) :
        iParent{ nullptr },
        iUseCount{ 0 },
        iParagraph{ aParagraph }
    {
    }

    text_edit::style::style(text_edit& aParent, const style& aOther) :
        iParent{ &aParent },
        iUseCount{ 0 },
        iCharacter{ aOther.iCharacter },
        iParagraph{ aOther.iParagraph }
    {
    }

    bool text_edit::style::has_cookie() const
    {
        return iCookie != neolib::invalid_cookie<style_cookie>;
    }

    text_edit::style_cookie text_edit::style::cookie() const
    {
        return iCookie;
    }

    void text_edit::style::set_cookie(style_cookie aCookie)
    {
        iCookie = aCookie;
    }

    void text_edit::style::add_ref() const
    {
        ++iUseCount;
    }

    void text_edit::style::release() const
    {
        if (iParent && &iParent->iDefaultStyle != this && --iUseCount == 0u)
        {
            iParent->iStyles.erase(iParent->iStyleMap[cookie()]);
            iParent->iStyleMap.remove(cookie());
        }
    }

    text_edit::style& text_edit::style::merge(const style& aOverridingStyle)
    {
        iCharacter.merge(aOverridingStyle.iCharacter);
        iParagraph.merge(aOverridingStyle.iParagraph);
        return *this;
    }

    bool text_edit::style::operator==(const style& aRhs) const
    {
        return std::forward_as_tuple(iCharacter, iParagraph) == std::forward_as_tuple(aRhs.iCharacter, aRhs.iParagraph);
    }

    bool text_edit::style::operator!=(const style& aRhs) const
    {
        return !(*this == aRhs);
    }

    bool text_edit::style::operator<(const style& aRhs) const
    {
        return std::forward_as_tuple(iCharacter, iParagraph) < std::forward_as_tuple(aRhs.iCharacter, aRhs.iParagraph);
    }

    text_edit::character_style const& text_edit::style::character() const
    {
        return iCharacter;
    }

    text_edit::character_style& text_edit::style::character()
    {
        return iCharacter;
    }

    text_edit::paragraph_style const& text_edit::style::paragraph() const
    {
        return iParagraph;
    }

    text_edit::paragraph_style& text_edit::style::paragraph()
    {
        return iParagraph;
    }

    text_edit::style text_edit::style::with_font(optional_font const& aFont) const
    {
        style newStyle = *this;
        newStyle.character().set_font(aFont);
        return newStyle;
    }

    text_edit::style text_edit::style::with_glyph_color(const color_or_gradient& aColor) const
    {
        style newStyle = *this;
        newStyle.character().set_glyph_color(aColor);
        return newStyle;
    }

    text_edit::style text_edit::style::with_text_color(const color_or_gradient& aColor) const
    {
        style newStyle = *this;
        newStyle.character().set_text_color(aColor);
        return newStyle;
    }

    text_edit::style text_edit::style::with_paper_color(const color_or_gradient& aColor) const
    {
        style newStyle = *this;
        newStyle.character().set_paper_color(aColor);
        return newStyle;
    }

    text_edit::style text_edit::style::with_text_effect(const optional_text_effect& aEffect) const
    {
        style newStyle = *this;
        newStyle.character().set_text_effect(aEffect);
        return newStyle;
    }

    text_edit::style text_edit::style::with_text_animation(const optional_text_animation& aAnimation) const
    {
        style newStyle = *this;
        newStyle.character().set_text_animation(aAnimation);
        return newStyle;
    }

    class text_edit::multiple_text_changes
    {
    public:
        multiple_text_changes(text_edit& aOwner) : 
            iOwner(aOwner)
        {
            if (iOwner.iSuppressTextChangedNotification++ == 0u)
                iOwner.iNewUndoStep = true;
        }
        ~multiple_text_changes()
        {
            if (--iOwner.iSuppressTextChangedNotification == 0u)
            {
                bool notify = (iOwner.iWantedToNotifyTextChanged > 0u);
                iOwner.iWantedToNotifyTextChanged = 0u;
                if (notify)
                    iOwner.TextChanged();
            }
        }
    private:
        text_edit & iOwner;
    };

    struct text_edit::position_info
    {
        glyph_paragraphs::const_iterator paragraph;
        std::optional<glyph_columns::const_iterator> column;
        std::optional<glyph_lines::const_iterator> line;
        std::optional<document_glyphs::const_iterator> glyph;
        std::optional<document_glyphs::const_iterator> lineStart;
        std::optional<document_glyphs::const_iterator> lineEnd;
        point pos;

        glyph_columns::size_type column_index() const
        {
            return column.has_value() ? column.value()->index() : 0;
        }
    };

    void text_edit::inline_objects::begin_edit(position_type aPosition)
    {
        if (editing)
        {
            // finish another edit first; it may move this formula
            auto const previous = *editing;
            auto const sizeBefore = static_cast<position_type>(owner.iText.size());
            end_edit(false);
            if (aPosition >= previous.end)
                aPosition -= sizeBefore - static_cast<position_type>(owner.iText.size());
        }
        auto const* object = object_at(owner, aPosition);
        if (!object || object->kind != object::kind_e::Math)
            return;
        auto const original = *object;
        auto const originalStyle = owner.style_at(aPosition);
        std::string const delimiter = original.display ? "$$" : "$";
        auto editStyle = originalStyle;
        editStyle.character().set_paper_color(owner.default_text_color().with_alpha(0.12));
        if (!owner.iUndo.empty())
            owner.iUndo.back().typing = false;
        auto const undoDepth = owner.iUndo.size();
        {
            multiple_text_changes mtc{ owner };
            owner.delete_text(aPosition, aPosition + 1);
            auto const length = static_cast<position_type>(owner.insert_text(aPosition, string{ delimiter + original.source + delimiter }, format{ editStyle }));
            editing = edit_state{ aPosition, aPosition + length, original, originalStyle, undoDepth };
        }
        // the caret goes before the closing delimiter
        owner.cursor().set_position(editing->end - static_cast<position_type>(delimiter.size()));
    }

    void text_edit::inline_objects::end_edit(bool aCancel)
    {
        if (!editing)
            return;
        auto const state = *editing;
        editing.reset(); // before changing the text: the changes below must not be tracked as edits
        auto const size = static_cast<position_type>(owner.iText.size());
        auto const start = std::clamp<position_type>(state.start, 0, size);
        auto const end = std::clamp<position_type>(state.end, start, size);
        auto result = state.original;
        if (!aCancel)
        {
            std::u32string text;
            for (auto i = start; i != end; ++i)
                text += owner.iText[i].character;
            auto const source = neolib::utf32_to_utf8(text);
            auto const trim = [](std::string_view aText)
            {
                auto const first = aText.find_first_not_of(" \t\r\n");
                if (first == std::string_view::npos)
                    return std::string_view{};
                return aText.substr(first, aText.find_last_not_of(" \t\r\n") - first + 1);
            };
            auto const trimmed = trim(source);
            if (trimmed.size() >= 4 && trimmed.starts_with("$$") && trimmed.ends_with("$$"))
            {
                result.display = true;
                result.source = trim(trimmed.substr(2, trimmed.size() - 4));
            }
            else if (trimmed.size() >= 2 && trimmed.front() == '$' && trimmed.back() == '$')
            {
                result.display = false;
                result.source = trim(trimmed.substr(1, trimmed.size() - 2));
            }
            else
            {
                // the delimiters were removed: the formula is now ordinary text
                owner.apply_style(start, end, state.originalStyle);
                return;
            }
        }
        auto const position = owner.cursor().position();
        auto const anchor = owner.cursor().anchor();
        bool const remove = result.source.empty();
        {
            multiple_text_changes mtc{ owner };
            owner.delete_text(start, end);
            if (!remove)
            {
                format objectFormat;
                objectFormat.style = state.originalStyle;
                objectFormat.tag = owner.create_tag(inline_object_ttid(), result).first;
                owner.insert_text(start, string{ "\xEF\xBF\xBC" }, objectFormat);
            }
        }
        // the whole edit is undone in one step, or needn't be if it made no difference
        if (auto& steps = owner.iUndo; state.undoDepth < steps.size())
        {
            if (!remove && result.source == state.original.source && result.display == state.original.display)
                owner.forget_changes(steps, state.undoDepth);
            else
            {
                auto& edit = steps[state.undoDepth];
                edit.typing = false;
                for (auto i = state.undoDepth + 1u; i < steps.size(); ++i)
                    std::move(steps[i].changes.begin(), steps[i].changes.end(), std::back_inserter(edit.changes));
                steps.resize(state.undoDepth + 1u);
            }
        }
        // keep the caret where it was relative to the text around the formula
        auto const removed = (end - start) - (remove ? 0 : 1);
        auto const adjusted = [&](position_type aPosition)
        {
            return aPosition >= end ? aPosition - removed : aPosition > start ? start + (remove ? 0 : 1) : aPosition;
        };
        owner.cursor().set_anchor(adjusted(anchor));
        owner.cursor().set_position(adjusted(position), false);
    }

    std::optional<text_edit::position_type> text_edit::inline_objects::math_at(text_edit const& aOwner, point const& aPosition)
    {
        if (!aOwner.iInlineObjects || aOwner.glyphs().empty())
            return {};
        // the hit test gives the nearest caret position: the formula is the character after or before it
        auto const position = aOwner.document_hit_test(aPosition);
        for (auto const candidate : { position, position - 1 })
        {
            auto const* object = object_at(aOwner, candidate);
            if (!object || object->kind != object::kind_e::Math)
                continue;
            auto const glyph = aOwner.to_glyph(std::next(aOwner.iText.begin(), candidate));
            if (glyph == aOwner.glyphs().end())
                continue;
            auto const glyphIndex = std::distance(aOwner.glyphs().begin(), glyph);
            auto const info = aOwner.glyph_position(glyphIndex, true);
            auto const columnRect = aOwner.column_rect(info.column_index());
            auto const left = info.pos.x - aOwner.horizontal_scrollbar().position() + columnRect.x;
            if (aPosition.x < left || aPosition.x >= left + glyph->cell_extents().x)
                continue;
            if (info.line)
            {
                auto const top = (*info.line)->ypos() - aOwner.vertical_scrollbar().position() + columnRect.y;
                if (aPosition.y < top || aPosition.y >= top + (*info.line)->extents.cy)
                    continue;
            }
            return candidate;
        }
        return {};
    }

    dimension text_edit::glyph_paragraph::height(document_glyphs::iterator aStart, document_glyphs::iterator aEnd) const
    {
        if (heightMap.empty())
        {
            dimension previousHeight = 0.0;
            auto iterGlyph = std::next(owner->glyphs().begin(), span.glyphsFirst);
            for (auto i = span.glyphsFirst; i != span.glyphsLast; ++i)
            {
                auto const& glyph = *(iterGlyph++);
                dimension cy = owner->glyphs().extents(glyph).cy;
                if (i == span.glyphsFirst || cy != previousHeight)
                {
                    heightMap.emplace_back(i, cy);
                    previousHeight = cy;
                }
            }
            heightMap.emplace_back(span.glyphsLast, 0.0);
        }
        dimension result = 0.0;
        auto start = std::lower_bound(heightMap.begin(), heightMap.end(), height_map_entry{ aStart - owner->glyphs().begin() },
            [](auto const& lhs, auto const& rhs) { return lhs.glyphIndex < rhs.glyphIndex; });
        if (start != heightMap.begin() && aStart < owner->glyphs().begin() + start->glyphIndex)
            --start;
        auto stop = std::lower_bound(heightMap.begin(), heightMap.end(), height_map_entry{ aEnd - owner->glyphs().begin() },
            [](auto const& lhs, auto const& rhs) { return lhs.glyphIndex < rhs.glyphIndex; });
        if (start == stop && stop != heightMap.end())
            ++stop;
        for (auto i = start; i != stop; ++i)
            result = std::max(result, (*i).height);
        return result;
    }

    text_edit::text_edit(text_edit_caps aCaps, frame_style aFrameStyle) :
        framed_scrollable_widget( (aCaps & text_edit_caps::MultiLine) == text_edit_caps::MultiLine ? scrollbar_style::Normal : scrollbar_style::None, aFrameStyle, 2.0 ),
        iCaps{ aCaps },
        iLineEnding{ text_edit_line_ending::AutomaticLf },
        iPersistDefaultStyle{ false },
        iCursor{ *this },
        iUpdatingContents{ false },
        iUpdatingDocument{ false },
        iHandlingKeyPress{ false },
        iColumns{ 1 },
        iCursorAnimationStartTime{ neolib::this_process::elapsed_ms() },
        iTabStopHint{ "0000" },
        iAnimator{ *this, [this](widget_timer&)
        {
            iAnimator.again();
            animate();
        }, std::chrono::milliseconds{ 16 } },
        iSuppressTextChangedNotification{ 0u },
        iWantedToNotifyTextChanged{ 0u },
        iBookmarkIcon{ image{ ":/neogfx/resources/icons/bookmark_small.svg", 1.0, texture_sampling::Normal } },
        iOutOfMemory{ false }
    {
        init();
    }

    text_edit::text_edit(i_widget& aParent, text_edit_caps aCaps, frame_style aFrameStyle) :
        framed_scrollable_widget( aParent, (aCaps & text_edit_caps::MultiLine) == text_edit_caps::MultiLine ? scrollbar_style::Normal : scrollbar_style::None, aFrameStyle, 2.0 ),
        iCaps{ aCaps },
        iLineEnding{ text_edit_line_ending::AutomaticLf },
        iPersistDefaultStyle{ false },
        iCursor{ *this },
        iUpdatingContents{ false },
        iUpdatingDocument{ false },
        iHandlingKeyPress{ false },
        iColumns{ 1 },
        iCursorAnimationStartTime{ neolib::this_process::elapsed_ms() },
        iTabStopHint{ "0000" },
        iAnimator{ *this, [this](widget_timer&)
        {
            iAnimator.again();
            animate();
        }, std::chrono::milliseconds{ 16 } },
        iSuppressTextChangedNotification{ 0u },
        iWantedToNotifyTextChanged{ 0u },
        iBookmarkIcon{ image{ ":/neogfx/resources/icons/bookmark_small.svg", 1.0, texture_sampling::Normal } },
        iOutOfMemory{ false }
    {
        init();
    }

    text_edit::text_edit(i_layout& aLayout, text_edit_caps aCaps, frame_style aFrameStyle) :
        framed_scrollable_widget( aLayout, (aCaps & text_edit_caps::MultiLine) == text_edit_caps::MultiLine ? scrollbar_style::Normal : scrollbar_style::None, aFrameStyle, 2.0 ),
        iCaps{ aCaps },
        iLineEnding{ text_edit_line_ending::AutomaticLf },
        iPersistDefaultStyle{ false },
        iCursor{ *this },
        iUpdatingContents{ false },
        iUpdatingDocument{ false },
        iHandlingKeyPress{ false },
        iColumns{ 1 },
        iCursorAnimationStartTime{ neolib::this_process::elapsed_ms() },
        iTabStopHint{ "0000" },
        iAnimator{ *this, [this](widget_timer&)
        {
            iAnimator.again();
            animate();
        }, std::chrono::milliseconds{ 16 } },
        iSuppressTextChangedNotification{ 0u },
        iWantedToNotifyTextChanged{ 0u },
        iBookmarkIcon{ image{ ":/neogfx/resources/icons/bookmark_small.svg", 1.0, texture_sampling::Normal } },
        iOutOfMemory{ false }
    {
        init();
    }

    text_edit::~text_edit()
    {
        if (service<i_clipboard>().sink_active() && &service<i_clipboard>().active_sink() == this)
            service<i_clipboard>().deactivate(*this);
    }

    void text_edit::moved()
    {
        framed_scrollable_widget::moved();
    }

    void text_edit::resized()
    {
        framed_scrollable_widget::resized();
        if (iInlineObjects && iInlineObjects->column_width_changed(iInlineObjects->column_room()))
        {
            iInlineObjects->metrics.clear();
            refresh_paragraph(iText.begin(), 0);
        }
    }

    void text_edit::layout_items(bool aDefer)
    {
        framed_scrollable_widget::layout_items(aDefer);
        if (!aDefer && iPasswordBits)
        {
            auto r = client_rect();
            r.x = r.right() - padding().right;
            auto& spb = iPasswordBits.value().showPassword;
            spb.resize(spb.minimum_size());
            spb.move(point{ r.x, std::ceil(r.cy - spb.extents().cy) / 2.0 });
        }
    }

    size text_edit::minimum_size(optional_size const& aAvailableSpace) const
    {
        if (has_minimum_size())
            return framed_scrollable_widget::minimum_size(aAvailableSpace);
        scoped_units su{ *this, units::Pixels };
        auto const childLayoutSize = has_layout() ? layout().minimum_size(aAvailableSpace) : size{};
        auto const frameBits = framed_scrollable_widget::minimum_size(aAvailableSpace) - childLayoutSize;
        auto result = frameBits;
        if (!size_hint())
            result += size{ font().height() }.max(childLayoutSize);
        else
        {
            if (iHintedSize == std::nullopt || iHintedSize->first != font())
            {
                iHintedSize.emplace(font(), size{});
                graphics_context gc{ *this, graphics_context::type::Unattached };
                iHintedSize->second = gc.text_extent(size_hint().primary_hint(), font()).max(gc.text_extent(size_hint().secondary_hint(), font()));
                if (iHintedSize->second.cy == 0.0)
                    iHintedSize->second.cy = font().height();
            }
            result += iHintedSize->second.max(childLayoutSize);
        }
        if ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::GrowLines)
            result.cy = std::max(result.cy, frameBits.cy + std::min(iTextExtents.value().cy, grow_lines() * font().height()));
        return to_units(*this, su.saved_units(), result);
    }

    size text_edit::maximum_size(optional_size const& aAvailableSpace) const
    {
        if ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::MultiLine || has_maximum_size())
            return framed_scrollable_widget::maximum_size(aAvailableSpace);
        return size{ framed_scrollable_widget::maximum_size(aAvailableSpace).cx, minimum_size(aAvailableSpace).cy };
    }

    neogfx::padding text_edit::padding() const
    {
        scoped_units su{ *this, units::Pixels };
        auto result = framed_scrollable_widget::padding();
        if (iRichText)
            result += iMarkupPadding.value_or(neogfx::padding{ dpi_scale(8.0) }); // CSS default: body { margin: 8px }
        return to_units(*this, su.saved_units(), result + padding_adjust());
    }

    void text_edit::paint_non_client(i_graphics_context& aGc) const
    {
        neolib::scoped_flag paperAsBackground{ iPaperAsBackground };
        framed_scrollable_widget::paint_non_client(aGc);
    }

    void text_edit::paint(i_graphics_context& aGc) const
    {
#ifdef NEOGFX_DEBUG
        if (service<i_debug>().layout_item() == this)
            service<debug::logger>() << neolib::logger::severity::Debug << "text_edit::paint(...)" << std::endl;
#endif // NEOGFX_DEBUG

        framed_scrollable_widget::paint(aGc);
        // the padding is included: glyphs can draw beyond their cells (italic overhangs, text effects)
        rect const clipRect = default_clip_rect().intersection(client_rect(true));

        if (iOutOfMemory)
        {
            draw_alpha_background(aGc, clipRect);
            return;
        }

        scoped_scissor scissor{ aGc, clipRect };
        auto const& paper = default_style().character().paper_color();
        // a frame that fills has already filled with a paper colour (see palette_color): filling the client rect would cover a rounded frame's corners
        if (paper != neolib::none && !(frame_filled() && std::holds_alternative<color>(paper)))
            aGc.fill_rect(client_rect(), to_brush(paper));
        if (iInlineObjects && iInlineObjects->pageColor)
            aGc.fill_rect(client_rect(), *iInlineObjects->pageColor);

        auto const top = vertical_scrollbar().position();

        iHasAnimations = false;

        coordinate x = 0.0;
        for (auto columnIndex = 0u; columnIndex < iGlyphColumns.size(); ++columnIndex)
        {
            auto const& columnRectSansPadding = column_rect(columnIndex);

            auto const& glyphColumn = iGlyphColumns[columnIndex];

            // a column clips its neighbours' glyphs but not the widget's padding: the first column extends into the left padding,
            // every column to the right of the page (a paragraph's last segment spans the remaining columns) and into the
            // padding there, and into the top and bottom padding
            auto columnExtent = column_rect(columnIndex, true);
            if (columnIndex == 0)
                columnExtent.x = clipRect.x;
            columnExtent.cx = std::max(0.0, clipRect.right() - columnExtent.x);
            columnExtent.y = clipRect.y;
            columnExtent.cy = clipRect.cy;
            auto columnClipRect = clipRect.intersection(columnExtent);
            columnClipRect.inflate(size{ std::max(calc_padding_adjust(column_style(columnIndex)), padding_adjust()) });
            scoped_scissor scissor2{ aGc, columnClipRect };

            auto const& lines = glyphColumn.lines;
            auto line = std::lower_bound(lines.begin(), lines.end(), top,
                [](const glyph_line& left, coordinate const& right) { return left.ypos() < right; });
            if (line != lines.begin() && (line == lines.end() || top < line->ypos()))
                --line;
            if (line == lines.end())
                continue;
            for (auto paintLine = line; paintLine != lines.end(); paintLine++)
            {
                if (hidden(paintLine->paragraph()))
                    continue;
                point linePos = columnRectSansPadding.top_left() + point{ -horizontal_scrollbar().position(), paintLine->ypos() - top};
                if (columnIndex == 0 && linePos.y <= clipRect.bottom())
                    inline_objects::draw_quote_bars(*this, aGc, linePos, glyphColumn, paintLine);
                if (linePos.y + paintLine->extents.cy < clipRect.top() || linePos.y + paintLine->extents.cy < update_rect().top())
                    continue;
                if (linePos.y > clipRect.bottom() || linePos.y > update_rect().bottom())
                    break;
                linePos.x += paintLine->xpos();
                draw_glyphs(aGc, linePos, glyphColumn, paintLine);
            }
            x += glyphColumn.width;
        }

        for (auto columnIndex = 0u; columnIndex < iColumns.size(); ++columnIndex)
            if (iColumns[columnIndex].info.separator)
            {
                auto const separatorX = std::floor(column_rect(columnIndex, true).right() - horizontal_scrollbar().position()) + 0.5;
                aGc.draw_line(point{ separatorX, client_rect(false).top() }, point{ separatorX, client_rect(false).bottom() },
                    pen{ iColumns[columnIndex].info.separator.value(), false });
            }

        draw_bookmarks(aGc);

        if (has_focus() && !read_only())
            draw_cursor(aGc);
    }

    color text_edit::palette_color(color_role aColorRole) const
    {
        if (aColorRole == color_role::Background && iPaperAsBackground && 
            std::holds_alternative<color>(default_style().character().paper_color()))
            return std::get<color>(default_style().character().paper_color());
        if (has_palette_color(aColorRole))
            return framed_scrollable_widget::palette_color(aColorRole);
        if (aColorRole == color_role::Background)
            return palette_color(color_role::Base);
        return framed_scrollable_widget::palette_color(aColorRole);
    }

    const font& text_edit::font() const
    {
        return default_style().character().font() != std::nullopt ? *default_style().character().font() : framed_scrollable_widget::font();
    }

    void text_edit::set_font(optional_font const& aFont)
    {
        framed_scrollable_widget::set_font(aFont);
        if (!default_style().character().font())
        {
            glyphs().set_major_font(font());
            refresh_paragraph(iText.begin(), 0);
        }
    }

    bool text_edit::capture_locks_cursor() const
    {
        return false;
    }

    void text_edit::focus_gained(focus_reason aFocusReason)
    {
        framed_scrollable_widget::focus_gained(aFocusReason);

        if (neolib::service<i_keyboard>().layout().ime_open())
            neolib::service<i_keyboard>().layout().activate_ime(*this, cursor_rect().bottom_left());

        neolib::service<neolib::i_power>().register_activity();

        service<i_clipboard>().activate(*this);

        iCursorAnimationStartTime = neolib::this_process::elapsed_ms();

        if ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::SingleLine && aFocusReason == focus_reason::Tab)
        {
            cursor().set_anchor(0);
            cursor().set_position(iText.size(), false);
        }

        if ((iCaps & text_edit_caps::TranslateEmoticons) == text_edit_caps::TranslateEmoticons)
            service<i_emoticon_translator>().activate(*this);

        update(true);
    }

    void text_edit::focus_lost(focus_reason aFocusReason)
    {
        destroyed_flag destroyed{ *this };

        if (iInlineObjects)
            iInlineObjects->end_edit(false);

        framed_scrollable_widget::focus_lost(aFocusReason);

        if (destroyed)
            return;

        if (neolib::service<i_keyboard>().layout().ime_open())
            neolib::service<i_keyboard>().layout().deactivate_ime(*this);

        if (service<i_clipboard>().sink_active() && &service<i_clipboard>().active_sink() == this)
            service<i_clipboard>().deactivate(*this);

        if ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::SingleLine)
            cursor().set_position(iText.size());

        if ((iCaps & text_edit_caps::TranslateEmoticons) == text_edit_caps::TranslateEmoticons &&
            service<i_emoticon_translator>().active(*this))
            service<i_emoticon_translator>().deactivate();

        update(true);
    }

    void text_edit::mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        framed_scrollable_widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        if (aButton == mouse_button::Left && client_rect().contains(aPosition))
        {
            auto const docPos = document_hit_test_ex(aPosition);
            if ((iCaps & text_edit_caps::ParseURIs) == text_edit_caps::ParseURIs && read_only() && docPos.second)
            {
                auto wordSpan = word_at(docPos.first, true);
                thread_local std::u32string utf32word;
                utf32word.clear();
                std::copy(std::next(iText.begin(), wordSpan.first), std::next(iText.begin(), wordSpan.second), std::back_inserter(utf32word));
                if (utf32word.find(U"://") != std::u32string::npos)
                    iSelectedUri = wordSpan;
            }
            set_cursor_position(aPosition, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None, capturing());
        }
        else if (aButton == mouse_button::Right && focus_policy() == neogfx::focus_policy::NoFocus && capture_ok(hit_test(aPosition)) && can_capture())
        {
            set_capture(capture_reason::MouseEvent, aPosition);
            if (cursor().position() == cursor().anchor())
                set_cursor_position(aPosition, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None, capturing());
        }
    }

    void text_edit::mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        framed_scrollable_widget::mouse_button_double_clicked(aButton, aPosition, aKeyModifier);
        if (!read_only() && aButton == mouse_button::Left && client_rect().contains(aPosition))
            if (auto const formula = inline_objects::math_at(*this, aPosition))
            {
                // edit the formula's source in place
                iInlineObjects->begin_edit(*formula);
                return;
            }
        if (!password() && aButton == mouse_button::Left && client_rect().contains(aPosition))
        {
            auto word = word_at(document_hit_test(aPosition));
            cursor().set_anchor(word.first);
            cursor().set_position(word.second, false);
        }
    }
    
    void text_edit::mouse_button_released(mouse_button aButton, const point& aPosition)
    {
        bool wasCapturing = capturing();
        framed_scrollable_widget::mouse_button_released(aButton, aPosition);
        iDragger = nullptr;
        if (aButton == mouse_button::Left && client_rect().contains(aPosition))
        {
            auto const docPos = document_hit_test_ex(aPosition);
            if ((iCaps & text_edit_caps::ParseURIs) == text_edit_caps::ParseURIs && read_only() && docPos.second &&
                cursor().position() == cursor().anchor() && iSelectedUri)
            {
                auto wordSpan = word_at(docPos.first, true);
                if (iSelectedUri == wordSpan)
                {
                    thread_local std::u32string utf32word;
                    utf32word.clear();
                    std::copy(std::next(iText.begin(), wordSpan.first), std::next(iText.begin(), wordSpan.second), std::back_inserter(utf32word));
                    if (utf32word.find(U"://") != std::u32string::npos)
                    {
                        if (!service<i_basic_services>().open_uri(neolib::utf32_to_utf8(utf32word)))
                            service<i_basic_services>().system_beep();
                    }
                }
            }
        }
        else if (aButton == mouse_button::Right)
        {
            iMenu = std::make_unique<neogfx::context_menu>(*this, aPosition + non_client_rect().top_left() + root().window_position());
            ContextMenu(iMenu->menu());
            if (!read_only())
                if (auto const formula = inline_objects::math_at(*this, aPosition))
                {
                    iMenu->menu().add_action(make_ref<action>("Edit Math"_t)).triggered(
                        [this, position = *formula, formulaObject = *inline_objects::object_at(*this, *formula)]()
                    {
                        if (!iInlineObjects)
                            return;
                        // the text may have changed since the menu opened (e.g. another edit finished): find the formula again
                        auto target = position;
                        auto const* atTarget = inline_objects::object_at(*this, target);
                        if (!atTarget || *atTarget != formulaObject)
                        {
                            std::optional<position_type> nearest;
                            for (position_type i = 0; i < static_cast<position_type>(iText.size()); ++i)
                                if (auto const* candidate = inline_objects::object_at(*this, i); candidate && *candidate == formulaObject)
                                    if (!nearest || std::abs(i - position) < std::abs(*nearest - position))
                                        nearest = i;
                            if (!nearest)
                                return;
                            target = *nearest;
                        }
                        iInlineObjects->begin_edit(target);
                    });
                    iMenu->menu().add_separator();
                }
            if (!read_only())
            {
                iMenu->menu().add_action(service<i_app>().action_undo());
                iMenu->menu().add_action(service<i_app>().action_redo());
                iMenu->menu().add_separator();
                iMenu->menu().add_action(service<i_app>().action_cut());
            }
            iMenu->menu().add_action(service<i_app>().action_copy());
            if (!read_only())
            {
                iMenu->menu().add_action(service<i_app>().action_paste());
            }
            auto pastePlainText = make_ref<action>("Plain Text"_t);
            auto pasteRichText = make_ref<action>("Rich Text (HTML)"_t);
            auto pasteMarkdown = make_ref<action>("Rich Text (Markdown)"_t);
            pastePlainText->Triggered([this]() { paste_plain_text(); });
            pasteRichText->Triggered([this]() { paste_rich_text(); });
            pasteMarkdown->Triggered([this]() { paste_rich_text(rich_text_format::Markdown); });
            bool const richText = (iCaps & text_edit_caps::AllowRichText) == text_edit_caps::AllowRichText;
            if (!richText)
            {
                pasteRichText->disable();
                pasteMarkdown->disable();
            }
            sink tempSink;
            tempSink += service<i_app>().action_paste().enabled([&pastePlainText, &pasteRichText, &pasteMarkdown, richText]()
                { pastePlainText->enable(); if (richText) { pasteRichText->enable(); pasteMarkdown->enable(); } });
            tempSink += service<i_app>().action_paste().disabled([&pastePlainText, &pasteRichText, &pasteMarkdown]() { pastePlainText->disable(); pasteRichText->disable(); pasteMarkdown->disable(); });
            if (!read_only())
            {
                auto& pasteAs = iMenu->menu().add_sub_menu("Paste As"_t);
                pasteAs.add_action(pastePlainText);
                pasteAs.add_action(pasteRichText);
                pasteAs.add_action(pasteMarkdown);
                iMenu->menu().add_action(service<i_app>().action_delete());
            }
            iMenu->menu().add_separator();
            iMenu->menu().add_action(service<i_app>().action_select_all());
            if (!read_only())
            {
                iMenu->menu().add_separator();
                if (!neolib::service<i_keyboard>().layout().ime_open())
                {
                    iMenu->menu().add_action(make_ref<action>("Open IME"_t)).triggered([&]()
                    {
                        neolib::service<i_keyboard>().layout().open_ime();
                        neolib::service<i_keyboard>().layout().activate_ime(*this, cursor_rect().bottom_left());
                    });
                }
                else
                {
                    iMenu->menu().add_action(make_ref<action>("Close IME"_t)).triggered([&]()
                    {
                        neolib::service<i_keyboard>().layout().close_ime();
                    });
                }
            }
            bool selectAll = false;
            tempSink += service<i_app>().action_select_all().triggered([&]() { selectAll = true; });
            scoped_clipboard_sink scs{ *this };
            iMenu->exec();
            iMenu.reset();
            if (!selectAll && focus_policy() == neogfx::focus_policy::NoFocus && wasCapturing)
                cursor().set_anchor(cursor().position());
        }
        iSelectedUri = std::nullopt;
    }

    void text_edit::mouse_moved(const point& aPosition, key_modifier aKeyModifier)
    {
        framed_scrollable_widget::mouse_moved(aPosition, aKeyModifier);
        neolib::service<neolib::i_power>().register_activity();
        if (iDragger != nullptr && !capturing())
            iDragger = nullptr;
        if (iDragger != nullptr)
        {
            iDragger->position = aPosition;
            set_cursor_position(aPosition, false);
        }
        // the full URL of an external link under the mouse, in the status bar
        std::optional<std::string> link;
        if (iDragger == nullptr && client_rect(false).contains(aPosition))
        {
            auto const docPos = document_hit_test_ex(aPosition);
            if (docPos.second && docPos.first < static_cast<position_type>(iText.size()) && iText[docPos.first].tag != neolib::invalid_cookie<tag_cookie>)
                if (auto const existing = iTagMap.find(iText[docPos.first].tag); existing != iTagMap.end() && (**existing).ttid() == link_tag_ttid())
                    if (auto const& uri = *static_cast<std::string const*>((**existing).data()); is_external_link(uri))
                        link = uri;
        }
        if (link && !iInlineObjects)
            iInlineObjects = std::make_unique<inline_objects>(*this);
        if (iInlineObjects)
            iInlineObjects->hover_link(link);
    }

    void text_edit::mouse_entered(const point& aPosition)
    {
        framed_scrollable_widget::mouse_entered(aPosition);
    }

    void text_edit::mouse_left()
    {
        if (iInlineObjects)
            iInlineObjects->hover_link(std::nullopt);
        framed_scrollable_widget::mouse_left();
    }

    neogfx::mouse_cursor text_edit::mouse_cursor() const
    {
        auto const mousePosition = mouse_position();
        auto const clientRect = client_rect(false);
        if (clientRect.contains(mousePosition) || iDragger != nullptr)
        {
            auto const docPos = document_hit_test_ex(mousePosition);
            if (!docPos.second)
                return mouse_system_cursor::IBeam;
            if (iText[docPos.first].tag != neolib::invalid_cookie<tag_cookie> &&
                cursor().position() == cursor().anchor())
            {
                auto const& tag = *iTagMap[iText[docPos.first].tag];
                if (tag.query_mouse_cursor().has_slots())
                {
                    neogfx::mouse_cursor cursor = mouse_system_cursor::IBeam;
                    tag.ev_query_mouse_cursor().trigger(cursor);
                    return cursor;
                }
                else if (tag.mouse_event().has_slots())
                    return mouse_system_cursor::Hand;
            }
            if ((iCaps & text_edit_caps::ParseURIs) == text_edit_caps::ParseURIs && read_only() &&
                cursor().position() == cursor().anchor())
            {
                auto wordSpan = word_at(docPos.first, true);
                thread_local std::u32string utf32word;
                utf32word.clear();
                std::copy(std::next(iText.begin(), wordSpan.first), std::next(iText.begin(), wordSpan.second), std::back_inserter(utf32word));
                if (utf32word.find(U"://") != std::u32string::npos)
                    return mouse_system_cursor::Hand;
            }
            return mouse_system_cursor::IBeam;
        }
        else
            return framed_scrollable_widget::mouse_cursor();
    }

    bool text_edit::key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier)
    {
        neolib::service<neolib::i_power>().register_activity();

        if (iInlineObjects && iInlineObjects->editing &&
            (aScanCode == ScanCode_RETURN || aScanCode == ScanCode_KEYPAD_ENTER || aScanCode == ScanCode_ESCAPE))
        {
            // Enter typesets the formula being edited; Escape abandons the changes
            iInlineObjects->end_edit(aScanCode == ScanCode_ESCAPE);
            return true;
        }

        neolib::scoped_flag sf{ iHandlingKeyPress };

        bool handled = true;
        switch (aScanCode)
        {
        case ScanCode_TAB:
            if (!read_only())
            {
                multiple_text_changes mtc{ *this };
                delete_any_selection();
                insert_text(string{ "\t" }, { next_style() });
                cursor().set_position(cursor().position() + 1);
            }
            break;
        case ScanCode_RETURN:
        case ScanCode_KEYPAD_ENTER:
            if (!read_only())
            {
                if ((aKeyModifier & key_modifier::CTRL) == key_modifier::None)
                {
                    bool canAccept = false;
                    CanAcceptText(text(), canAccept);
                    if (canAccept)
                    {
                        AcceptText(text());
                        break;
                    }
                    else if ((iCaps & text_edit_caps::OnlyAccept) == text_edit_caps::OnlyAccept)
                        break;
                }
                if ((iCaps & text_edit_caps::MultiLine) == text_edit_caps::MultiLine)
                {
                    multiple_text_changes mtc{ *this };
                    delete_any_selection();
                    if ((aKeyModifier & key_modifier::SHIFT) == key_modifier::None)
                        insert_text(string{ "\n" }, { next_style() });
                    else
                        insert_text(string{ "\r" }, { next_style() });
                    cursor().set_position(cursor().position() + 1);
                    iCursorHint.x = std::nullopt;
                }
                else
                    handled = framed_scrollable_widget::key_pressed(aScanCode, aKeyCode, aKeyModifier);
            }
            else
                handled = framed_scrollable_widget::key_pressed(aScanCode, aKeyCode, aKeyModifier);
            break;
        case ScanCode_BACKSPACE:
            if (!read_only())
            {
                if (cursor().position() == cursor().anchor())
                {
                    if (cursor().position() > 0)
                    {
                        auto const from = cursor().position() - 1;
                        auto const to = cursor().position();
                        if (iInlineObjects && iInlineObjects->editing)
                        {
                            // delete first: moving the caret onto the formula's start would typeset it before the delete
                            delete_text(from, to);
                            cursor().set_position(from);
                        }
                        else
                        {
                            cursor().set_position(cursor().position() - 1);
                            delete_text(from, to);
                        }
                        make_cursor_visible(true);
                    }
                }
                else
                    delete_any_selection();
            }
            break;
        case ScanCode_DELETE:
            if (!read_only())
            {
                if (cursor().position() == cursor().anchor())
                {
                    if (cursor().position() < iText.size())
                    {
                        auto const from = cursor().position();
                        auto const to = cursor().position() + 1;
                        delete_text(from, to);
                        make_cursor_visible(true);
                    }
                }
                else
                    delete_any_selection();
            }
            break;
        case ScanCode_UP:
            if ((iCaps & text_edit_caps::MultiLine) == text_edit_caps::MultiLine)
            {
                if ((aKeyModifier & key_modifier::CTRL) != key_modifier::None)
                    framed_scrollable_widget::key_pressed(aScanCode, aKeyCode, aKeyModifier);
                else
                    move_cursor(cursor::Up, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
            }
            else
                handled = false;
            break;
        case ScanCode_DOWN:
            if ((iCaps & text_edit_caps::MultiLine) == text_edit_caps::MultiLine)
            {
                if ((aKeyModifier & key_modifier::CTRL) != key_modifier::None)
                    framed_scrollable_widget::key_pressed(aScanCode, aKeyCode, aKeyModifier);
                else
                    move_cursor(cursor::Down, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
            }
            else
                handled = false;
            break;
        case ScanCode_LEFT:
            move_cursor((aKeyModifier & key_modifier::CTRL) != key_modifier::None ? cursor::PreviousWord : cursor::Left, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
            break;
        case ScanCode_RIGHT:
            move_cursor((aKeyModifier & key_modifier::CTRL) != key_modifier::None ? cursor::NextWord : cursor::Right, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
            break;
        case ScanCode_HOME:
            move_cursor((aKeyModifier & key_modifier::CTRL) != key_modifier::None ? cursor::StartOfDocument : cursor::StartOfLine, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
            break;
        case ScanCode_END:
            move_cursor((aKeyModifier & key_modifier::CTRL) != key_modifier::None ? cursor::EndOfDocument : cursor::EndOfLine, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
            break;
        case ScanCode_PAGEUP:
        case ScanCode_PAGEDOWN:
            if ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::MultiLine)
            {
                if (aScanCode == ScanCode_PAGEUP && vertical_scrollbar().position() == vertical_scrollbar().minimum())
                    move_cursor(cursor::StartOfDocument, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
                else if (aScanCode == ScanCode_PAGEDOWN && vertical_scrollbar().position() == vertical_scrollbar().maximum() - vertical_scrollbar().page())
                    move_cursor(cursor::EndOfDocument, (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
                else
                {
                    auto pos = point{ glyph_position(cursor_glyph_position()).pos - point{ horizontal_scrollbar().Position.effective_value(), vertical_scrollbar().Position.effective_value()}};
                    framed_scrollable_widget::key_pressed(aScanCode, aKeyCode, aKeyModifier);
                    set_cursor_position(pos + client_rect(false).top_left(), (aKeyModifier & key_modifier::SHIFT) == key_modifier::None);
                }
            }
            else
                handled = false;
            break;
        case ScanCode_ESCAPE:
            if (cursor().anchor() != cursor().position())
                cursor().set_anchor(cursor().position());
            else if (!read_only() && (iCaps & (text_edit_caps::SingleLine | text_edit_caps::OnlyAccept)) != text_edit_caps::None)
            {
                // (deleted rather than cleared so that it can be undone: Escape might have been pressed by mistake)
                auto const length = static_cast<position_type>(iText.size());
                cursor().set_position(0);
                delete_text(0, length);
            }
            break;
        default:
            handled = framed_scrollable_widget::key_pressed(aScanCode, aKeyCode, aKeyModifier);
            break;
        }
        return handled;
    }

    bool text_edit::key_released(scan_code_e, key_code_e, key_modifier)
    {
        return false;
    }

    bool text_edit::text_input(i_string const& aText)
    {
        if (aText[0] == '\r' || aText[0] == '\n') // handled in key_pressed()
        {
            if ((focus_policy() & neogfx::focus_policy::ConsumeReturnKey) == neogfx::focus_policy::ConsumeReturnKey)
                return true;
            else
                return framed_scrollable_widget::text_input(aText);
        }
        else if (aText[0] == '\t') // handled in key_pressed()
        {
            if ((focus_policy() & neogfx::focus_policy::ConsumeTabKey) == neogfx::focus_policy::ConsumeTabKey)
                return true;
            else
                return framed_scrollable_widget::text_input(aText);
        }
        else if (static_cast<unsigned char>(aText[0]) < 0x20 || aText[0] == '\x7F') // a control character (e.g. of a Ctrl+Alt+letter shortcut) isn't text
            return true;
        if (!read_only())
        {
            multiple_text_changes mtc{ *this };
            if (cursor().position() == cursor().anchor() &&
                overwrite_cursor_available() &&
                (service<i_keyboard>().locks() & keyboard_locks::InsertLock) != keyboard_locks::InsertLock)
            {
                if (cursor().position() < iText.size())
                {
                    auto const from = cursor().position();
                    auto const to = cursor().position() + 1;
                    delete_text(from, to);
                    make_cursor_visible(true);
                }
            }
            else
                delete_any_selection();
            insert_text(aText, { next_style() }, true);
        }
        return true;
    }

    scrolling_disposition text_edit::scrolling_disposition() const
    {
        return neogfx::scrolling_disposition::DontScrollChildWidget;
    }

    scrolling_disposition text_edit::scrolling_disposition(const i_widget& aWidget) const
    {
        if (iPasswordBits && &iPasswordBits.value().showPassword == &aWidget)
            return neogfx::scrolling_disposition::DontScrollChildWidget;
        return framed_scrollable_widget::scrolling_disposition(aWidget);
    }

    rect text_edit::scroll_area() const
    {
        auto const& internalPadding = padding();
        auto const& columnPadding = column(0).padding; ///< todo: other columns?
        auto const& totalPadding = internalPadding + columnPadding;
        return rect{ point{}, iTextExtents.value_or(size{}) + totalPadding.size() };
    }

    rect text_edit::scroll_page() const
    {
        return framed_scrollable_widget::scroll_page();
    }

    bool text_edit::use_scrollbar_container_updater() const
    {
        return false;
    }

    bool text_edit::update_scrollbar_visibility(usv_stage_e aStage)
    {
        std::optional<scoped_property_transition_suppression> sts1;
        std::optional<scoped_property_transition_suppression> sts2;

        if (iTextExtents != std::nullopt) // must be a resize event
        {
            sts1.emplace(vertical_scrollbar().Position);
            sts2.emplace(horizontal_scrollbar().Position);
        }

        switch (aStage)
        {
        case UsvStageInit:
            if (resizing())
                vertical_scrollbar().push_zone();
            vertical_scrollbar().set_step(font().height());
            horizontal_scrollbar().set_step(font().height());
            if (!framed_scrollable_widget::update_scrollbar_visibility(aStage))
                refresh_lines();
            break;
        case UsvStageDone:
            framed_scrollable_widget::update_scrollbar_visibility(aStage);
            if (has_focus() && !read_only())
                make_cursor_visible();
            else if (resizing())
            {
                auto zone = vertical_scrollbar().pop_zone();
                switch(zone)
                {
                case scrollbar_zone::Top:
                    if (!read_only())
                        make_cursor_visible();
                    break;
                case scrollbar_zone::Middle:
                    make_visible(glyph_position(glyph_hit_test(column_rect(0).top_left()).first, true));
                    break;
                case scrollbar_zone::Bottom:
                    vertical_scrollbar().set_position(vertical_scrollbar().maximum());
                    horizontal_scrollbar().set_position(0.0);
                    break;
                }
            }
            break;
        default:
            return framed_scrollable_widget::update_scrollbar_visibility(aStage);
        }

        return true;
    }

    void text_edit::scroll_page_updated()
    {
        refresh_lines();
    }

    color text_edit::frame_color() const
    {
        neolib::scoped_flag backgroundNotPaper{ iPaperAsBackground, false };
        if (has_frame_color())
            return framed_scrollable_widget::frame_color();
        else if (has_focus())
            return service<i_app>().current_style().palette().color(color_role::Focus);
        else if (service<i_app>().current_style().palette().color(color_role::Theme).similar_intensity(background_color(), 0.03125))
            return framed_scrollable_widget::frame_color();
        else
            return service<i_app>().current_style().palette().color(color_role::Theme).mid(background_color());
    }

    bool text_edit::can_undo() const
    {
        return !read_only() && !iUndo.empty();
    }

    bool text_edit::can_redo() const
    {
        return !read_only() && !iRedo.empty();
    }

    bool text_edit::can_cut() const
    {
        return !read_only() && !iText.empty() && cursor().position() != cursor().anchor();
    }

    bool text_edit::can_copy() const
    {
        return !iText.empty() && cursor().position() != cursor().anchor();
    }

    bool text_edit::can_paste() const
    {
        return !read_only();
    }

    bool text_edit::can_delete_selected() const
    {
        return !read_only() && !iText.empty();
    }

    bool text_edit::can_select_all() const
    {
        return !iText.empty();
    }

    void text_edit::undo(i_clipboard&)
    {
        if (can_undo())
            replay_changes(iUndo, iRedo);
    }

    void text_edit::redo(i_clipboard&)
    {
        if (can_redo())
            replay_changes(iRedo, iUndo);
    }

    void text_edit::make_print_copy(text_edit& aCopy, scalar aScale) const
    {
        // on paper the text is dark: text that was light, to be seen on a dark background, is darkened, and dark papers are left out
        auto const is_light = [](color const& aColor) { return aColor.red() * 0.299 + aColor.green() * 0.587 + aColor.blue() * 0.114 >= 128.0; };
        bool const darkBackground = is_light(default_text_color());
        auto const darkened = [&](text_color const& aColor) -> text_color
        {
            if (!std::holds_alternative<color>(aColor))
                return aColor;
            auto const& c = std::get<color>(aColor);
            auto const hsl = c.to_hsl();
            return color{ c.with_lightness(std::min(hsl.lightness(), hsl.saturation() < 0.1 ? 1.0 - hsl.lightness() : 0.35)) }.with_alpha(c.alpha());
        };
        auto const to_paper = [&](style aStyle)
        {
            auto& character = aStyle.character();
            if (character.font() != std::nullopt)
                character.set_font(character.font()->with_size(character.font()->size() * aScale));
            if (darkBackground)
            {
                if (character.text_color() != neolib::none)
                    character.set_text_color(darkened(character.text_color()));
                if (character.glyph_color() != neolib::none)
                    character.set_glyph_color(darkened(character.glyph_color()));
                if (auto const paper = character.paper_color(); std::holds_alternative<color>(paper) && !is_light(std::get<color>(paper)))
                    character.set_paper_color();
            }
            auto& paragraph = aStyle.paragraph();
            if (paragraph.padding() != std::nullopt)
                paragraph.set_padding(neogfx::padding{ paragraph.padding().value() * aScale });
            if (paragraph.margin() != std::nullopt)
                paragraph.set_margin(neogfx::margin{ paragraph.margin().value() * aScale });
            if (paragraph.line_spacing() != std::nullopt)
                paragraph.set_line_spacing(paragraph.line_spacing().value() * aScale);
            return aStyle;
        };
        aCopy.set_undo_limit(0u);
        aCopy.clear();
        auto defaultStyle = to_paper(default_style());
        defaultStyle.character().set_font(font().with_size(font().size() * aScale));
        if (defaultStyle.character().text_color() == neolib::none)
            defaultStyle.character().set_text_color(text_color{ color::Black });
        defaultStyle.character().set_paper_color();
        aCopy.set_default_style(defaultStyle);
        aCopy.set_alignment(alignment());
        aCopy.set_tab_stop_hint(iTabStopHint);
        aCopy.set_columns(columns());
        for (std::size_t c = 0; c < columns(); ++c)
        {
            auto info = column(c);
            info.padding = neogfx::padding{ info.padding * aScale };
            if (info.minWidth)
                info.minWidth = *info.minWidth * aScale;
            if (info.maxWidth)
                info.maxWidth = *info.maxWidth * aScale;
            if (info.style)
                info.style = to_paper(*info.style);
            aCopy.set_column(c, info);
        }
        if (iInlineObjects)
        {
            aCopy.iInlineObjects = std::make_unique<inline_objects>(aCopy);
            aCopy.iInlineObjects->scale = aScale;
            for (auto const& [uri, image] : iInlineObjects->images)
                if (image.state == inline_objects::image_entry::state_e::Loaded)
                {
                    auto& copied = aCopy.iInlineObjects->images[uri];
                    copied.state = image.state;
                    copied.image = image.image;
                }
        }
        // runs of the same style and tag, by their ends in the UTF-8 text
        struct run
        {
            std::ptrdiff_t end;
            style_cookie style;
            tag_cookie tag;
        };
        std::vector<run> runs;
        std::string text;
        std::u32string part;
        auto const finish_run = [&](style_cookie aStyle, tag_cookie aTag)
        {
            text += neolib::utf32_to_utf8(part);
            part.clear();
            runs.push_back(run{ static_cast<std::ptrdiff_t>(text.size()), aStyle, aTag });
        };
        for (auto ch = iText.begin(); ch != iText.end(); ++ch)
        {
            part += ch->character;
            if (auto const next = std::next(ch); next == iText.end() || next->style != ch->style || next->tag != ch->tag)
                finish_run(ch->style, ch->tag);
        }
        std::map<style_cookie, style> styles;
        std::map<tag_cookie, tag_ptr> tags;
        for (auto const& r : runs)
        {
            if (auto const existing = iStyleMap.find(r.style); !styles.contains(r.style))
                styles.emplace(r.style, existing != iStyleMap.end() ? to_paper(**existing) : defaultStyle);
            if (auto const existing = iTagMap.find(r.tag); existing != iTagMap.end() && !tags.contains(r.tag))
            {
                auto const& tag = **existing;
                if (tag.ttid() == inline_object_ttid() && tag.has_data())
                    tags[r.tag] = aCopy.create_tag(inline_object_ttid(), *static_cast<inline_objects::object const*>(tag.data())).first;
                else if (tag.ttid() == list_marker_ttid())
                    tags[r.tag] = aCopy.create_tag(list_marker_ttid(), 0).first;
                else if (tag.ttid() == quote_ttid())
                {
                    auto bars = *static_cast<quote_bars const*>(tag.data());
                    for (auto& bar : bars)
                        bar = { bar.x * aScale, bar.width * aScale, darkBackground ? std::get<color>(darkened(bar.color)) : bar.color, bar.begins };
                    tags[r.tag] = aCopy.create_tag(quote_ttid(), bars).first;
                }
            }
        }
        format f;
        f.style = style_callback{ [&, next = runs.begin()](std::ptrdiff_t aFrom) mutable -> std::tuple<style const&, std::ptrdiff_t>
            {
                while (next != runs.end() && next->end <= aFrom)
                    ++next;
                return { styles.at(next->style), next->end };
            } };
        f.tag = tag_ptr_callback{ [&, next = runs.begin()](std::ptrdiff_t aFrom) mutable -> std::tuple<tag_ptr, std::ptrdiff_t>
            {
                while (next != runs.end() && next->end <= aFrom)
                    ++next;
                auto const tag = tags.find(next->tag);
                return { tag != tags.end() ? tag->second : tag_ptr{}, next->end };
            } };
        if (!text.empty())
            aCopy.do_insert_text(0, string{ text }, f, false, false);
    }

    std::vector<text_edit::print_page> text_edit::print_pages(dimension aHeight) const
    {
        // what isn't split: a line or, if there are columns, a row of them
        struct unit
        {
            coordinate top;
            coordinate bottom;
            bool keepWithNext;
        };
        std::vector<unit> units;
        std::size_t paragraphFirst = 0;
        std::optional<std::size_t> previousParagraph;
        bool keepPrevious = false;
        auto const finish_paragraph = [&]()
        {
            // no line of a paragraph is left on its own on a page
            if (units.size() - paragraphFirst >= 2u)
            {
                units[paragraphFirst].keepWithNext = true;
                units[units.size() - 2u].keepWithNext = true;
            }
        };
        std::vector<glyph_line const*> lines;
        for (auto const& column : iGlyphColumns)
            for (auto const& line : column.lines)
                if (!hidden(line.paragraph()))
                    lines.push_back(&line);
        std::stable_sort(lines.begin(), lines.end(), [](glyph_line const* lhs, glyph_line const* rhs) { return lhs->paragraphIndex < rhs->paragraphIndex; });
        for (auto const line : lines)
        {
            auto const top = line->ypos(), bottom = top + line->extents.cy;
            if (previousParagraph != line->paragraphIndex)
            {
                if (previousParagraph)
                    finish_paragraph();
                previousParagraph = line->paragraphIndex;
                paragraphFirst = units.size();
                units.push_back({ top, bottom, false });
                auto const& paragraph = line->paragraph();
                bool const empty = std::all_of(paragraph.glyph_begin(), paragraph.glyph_end(), [](glyph_char const& g) { return is_whitespace(g); });
                bool const keep = glyph_style(paragraph.glyph_begin(), iColumns[0]).paragraph().keep_with_next().as_std_optional().value_or(false);
                keepPrevious = keep || (keepPrevious && empty); // (a blank line after a heading doesn't come between it and what follows)
                units.back().keepWithNext = keepPrevious;
            }
            else if (iGlyphColumns.size() > 1u)
            {
                units.back().top = std::min(units.back().top, top);
                units.back().bottom = std::max(units.back().bottom, bottom);
            }
            else
            {
                units.back().keepWithNext = false;
                units.push_back({ top, bottom, keepPrevious });
            }
        }
        if (previousParagraph)
            finish_paragraph();
        std::vector<print_page> pages;
        for (std::size_t first = 0; first < units.size();)
        {
            auto const top = units[first].top;
            auto last = first; // (past the last that fits)
            while (last < units.size() && units[last].bottom - top <= aHeight)
                ++last;
            if (last == first)
            {
                // taller than a page: split wherever the pages end
                for (auto y = top; y < units[first].bottom; y += aHeight)
                    pages.push_back({ y, std::min(y + aHeight, units[first].bottom) });
                ++first;
                continue;
            }
            auto next = last;
            if (last < units.size())
            {
                while (next > first && units[next - 1u].keepWithNext)
                    --next;
                if (next == first) // (more is to be kept together than fits)
                    next = last;
            }
            pages.push_back({ top, units[next - 1u].bottom });
            first = next;
        }
        if (pages.empty())
            pages.push_back({ 0.0, 0.0 });
        return pages;
    }

    void text_edit::draw_print_page(i_graphics_context& aGc, point const& aPosition, print_page const& aPage) const
    {
        scoped_scissor scissor{ aGc, rect{ aPosition - point{ column_rect(0).x, 0.0 }, size{ page_rect().right() + font().height(), std::ceil(aPage.bottom - aPage.top) + 1.0 } } };
        for (std::size_t c = 0; c < iGlyphColumns.size(); ++c)
        {
            auto const& column = iGlyphColumns[c];
            for (auto line = column.lines.begin(); line != column.lines.end(); ++line)
                if (!hidden(line->paragraph()) && line->ypos() < aPage.bottom && line->ypos() + line->extents.cy > aPage.top)
                {
                    point const linePos = aPosition + point{ column_rect(c).x - page_rect().x, std::round(line->ypos() - aPage.top) };
                    if (c == 0)
                        inline_objects::draw_quote_bars(*this, aGc, point{ linePos.x, aPosition.y + line->ypos() - aPage.top }, column, line); // (it rounds the bars' ends itself, so that they meet)
                    draw_glyphs(aGc, linePos + point{ line->xpos(), 0.0 }, column, line);
                }
        }
    }

    std::size_t text_edit::undo_limit() const
    {
        return iUndoLimit;
    }

    void text_edit::set_undo_limit(std::size_t aSteps)
    {
        iUndoLimit = aSteps;
        if (iUndo.size() > iUndoLimit)
        {
            auto const excess = std::next(iUndo.begin(), iUndo.size() - iUndoLimit);
            for (auto step = iUndo.begin(); step != excess; ++step)
                for (auto const& change : step->changes)
                    release_styles(change.removed);
            iUndo.erase(iUndo.begin(), excess);
        }
        if (iUndoLimit == 0u)
            forget_changes(iRedo);
    }

    void text_edit::release_styles(std::vector<document_char> const& aText)
    {
        for (auto const& ch : aText)
        {
            auto const existingStyle = iStyleMap.find(ch.style);
            if (existingStyle != iStyleMap.end())
                (**existingStyle).release();
        }
    }

    void text_edit::forget_changes(std::vector<undo_step>& aSteps, std::size_t aFrom)
    {
        for (auto step = std::next(aSteps.begin(), aFrom); step != aSteps.end(); ++step)
            for (auto const& change : step->changes)
                release_styles(change.removed);
        aSteps.resize(aFrom);
    }

    void text_edit::record_change(text_change&& aChange)
    {
        forget_changes(iRedo);
        if (iUndoLimit == 0u || read_only())
        {
            release_styles(aChange.removed);
            forget_changes(iUndo);
            return;
        }
        // changes made together are undone together
        bool const together = (iSuppressTextChangedNotification != 0u && !iNewUndoStep && !iUndo.empty());
        iNewUndoStep = false;
        if (together)
        {
            iUndo.back().changes.push_back(std::move(aChange));
            return;
        }
        // typing is undone a word at a time, and a run of single deletions all at once
        bool const typed = (aChange.removed.size() + aChange.inserted == 1u);
        if (typed && !iUndo.empty() && iUndo.back().typing)
        {
            auto& last = iUndo.back().changes.back();
            if (aChange.inserted == 1 && last.removed.empty() && last.position + last.inserted == aChange.position)
            {
                auto const is_space = [&](position_type p) { return iText[p].character == U' ' || iText[p].character == U'\t' || iText[p].character == U'\n' || iText[p].character == U'\r'; };
                if (!is_space(aChange.position - 1) || is_space(aChange.position))
                {
                    ++last.inserted;
                    return;
                }
            }
            else if (aChange.inserted == 0 && last.inserted == 0 && 
                (aChange.position == last.position || aChange.position + 1 == last.position)) // Delete, Backspace
            {
                last.removed.insert(aChange.position == last.position ? last.removed.end() : last.removed.begin(), aChange.removed.front());
                last.position = aChange.position;
                return;
            }
        }
        iUndo.push_back(undo_step{ {}, typed });
        iUndo.back().changes.push_back(std::move(aChange));
        if (iUndo.size() > iUndoLimit && !(iInlineObjects && iInlineObjects->editing))
            set_undo_limit(iUndoLimit);
    }

    void text_edit::replay_changes(std::vector<undo_step>& aFrom, std::vector<undo_step>& aTo)
    {
        multiple_text_changes mtc{ *this };
        auto step = std::move(aFrom.back());
        aFrom.pop_back();
        if (!aFrom.empty())
            aFrom.back().typing = false;
        undo_step inverse;
        position_type cursorPosition = 0;
        for (auto change = step.changes.rbegin(); change != step.changes.rend(); ++change)
        {
            // the start of a formula's edit is being undone: it isn't being edited any more
            if (iInlineObjects && iInlineObjects->editing && change->position <= iInlineObjects->editing->start)
                iInlineObjects->editing.reset();
            if (static_cast<position_type>(cursor().position()) > change->position || static_cast<position_type>(cursor().anchor()) > change->position)
                cursor().set_position(change->position); // (not left beyond the end of the text)
            auto taken = take_text(change->position, change->position + change->inserted);
            put_text(change->position, change->removed);
            cursorPosition = change->position + static_cast<position_type>(change->removed.size());
            inverse.changes.push_back(text_change{ change->position, std::move(taken), static_cast<position_type>(change->removed.size()) });
        }
        aTo.push_back(std::move(inverse));
        update();
        cursor().set_position(cursorPosition);
        notify_text_changed();
    }

    void text_edit::cut(i_clipboard& aClipboard)
    {
        if (cursor().position() != cursor().anchor())
        {
            copy(aClipboard);
            delete_selected();
        }
    }

    void text_edit::copy(i_clipboard& aClipboard)
    {
        if (cursor().position() != cursor().anchor())
        {
            std::u32string selectedText;
            auto selectionStart = std::min(cursor().position(), cursor().anchor());
            auto selectionEnd = std::max(cursor().position(), cursor().anchor());
            for (auto i = selectionStart; i != selectionEnd; ++i)
            {
                // inline objects copy as their source (e.g. $x^2$)
                if (auto const* object = inline_objects::object_at(*this, i))
                    selectedText += inline_objects::source_text(*object);
                else
                    selectedText += iText[i].character;
            }
            for (auto sti = selectedText.begin(); sti != selectedText.end();)
            {
                auto const ch = *sti++;
                if (ch == U'\r' && (sti == selectedText.end() || *sti != U'\n'))
                    *std::prev(sti) = U'\n';
            }
            aClipboard.set_text(string{ neolib::utf32_to_utf8(selectedText) });
        }
    }

    void text_edit::paste(i_clipboard& aClipboard)
    {
        {
            multiple_text_changes mtc{ *this };
            if (cursor().position() != cursor().anchor())
                delete_selected();
            auto len = insert_text(aClipboard.text(), { next_style() });
            cursor().set_position(cursor().position() + len);
        }
    }

    void text_edit::delete_selected()
    {
        multiple_text_changes mtc{ *this };
        if (cursor().position() != cursor().anchor())
            delete_any_selection();
        else if(cursor().position() < iText.size())
            delete_text(cursor().position(), cursor().position() + 1);
    }

    void text_edit::select_all()
    {
        cursor().set_anchor(0);
        cursor().set_position(iText.size(), false);
    }

    std::size_t text_edit::document_length() const
    {
        return iText.size();
    }

    void text_edit::move_cursor(cursor::move_operation_e aMoveOperation, bool aMoveAnchor)
    {
        if (glyphs().empty())
            return;
        switch (aMoveOperation)
        {
        case cursor::Up:
        case cursor::Down:
            if (iCursorHint.x == std::nullopt)
                iCursorHint.x = glyph_position(cursor_glyph_position(), true).pos.x;
            break;
        default:
            iCursorHint.x = std::nullopt;
            break;
        }
        switch (aMoveOperation)
        {
        case cursor::StartOfDocument:
            cursor().set_position(0, aMoveAnchor);
            break;
        case cursor::StartOfParagraph:
            break;
        case cursor::StartOfLine:
            {
                auto p = cursor().position();
                while (p > 0)
                {
                    if (iText[p - 1] == U'\n')
                        break;
                    --p;
                }
                cursor().set_position(p, aMoveAnchor);
            }
            break;
        case cursor::StartOfWord:
            break;
        case cursor::EndOfDocument:
            cursor().set_position(iText.size(), aMoveAnchor);
            break;
        case cursor::EndOfParagraph:
            break;
        case cursor::EndOfLine:
            {
                auto p = cursor().position();
                while (p < iText.size())
                {
                    if (iText[p] == U'\n')
                        break;
                    ++p;
                }
                cursor().set_position(p, aMoveAnchor);
            }
            break;
        case cursor::EndOfWord:
            break;
        case cursor::PreviousParagraph:
            break;
        case cursor::PreviousLine:
            break;
        case cursor::PreviousWord:
            if (!iText.empty())
            {
                auto const& emojiAtlas = service<i_font_manager>().emoji_atlas();
                auto p = cursor().position();
                if (p == iText.size())
                    --p;
                while (p > 0 && get_text_category(emojiAtlas, iText[p]) == text_category::Whitespace)
                    --p;
                if (p > 0)
                {
                    auto c = get_text_category(emojiAtlas, iText[p == cursor().position() ? p - 1 : p]);
                    while (p > 0 && get_text_category(emojiAtlas, iText[p - 1]) == c)
                        --p;
                    if (p > 0 && c == text_category::Whitespace)
                    {
                        c = get_text_category(emojiAtlas, iText[p - 1]);
                        while (p > 0 && get_text_category(emojiAtlas, iText[p - 1]) == c)
                            --p;
                    }
                }
                cursor().set_position(p, aMoveAnchor);
            }
            break;
        case cursor::PreviousCharacter:
            if (cursor().position() > 0)
                cursor().set_position(cursor().position() - 1, aMoveAnchor);
            break;
        case cursor::NextParagraph:
            break;
        case cursor::NextLine:
            break;
        case cursor::NextWord:
            if (!iText.empty())
            {
                auto const& emojiAtlas = service<i_font_manager>().emoji_atlas();
                auto p = cursor().position();
                while (p < iText.size() && get_text_category(emojiAtlas, iText[p]) == text_category::Whitespace)
                    ++p;
                if (p < iText.size() && p == cursor().position())
                {
                    auto c = get_text_category(emojiAtlas, iText[p]);
                    while (p < iText.size() && get_text_category(emojiAtlas, iText[p]) == c)
                        ++p;
                    while (p < iText.size() && get_text_category(emojiAtlas, iText[p]) == text_category::Whitespace)
                        ++p;
                }
                cursor().set_position(p, aMoveAnchor);
            }
            break;
        case cursor::NextCharacter:
            if (cursor().position() < iText.size())
                cursor().set_position(cursor().position() + 1, aMoveAnchor);
            break;
        case cursor::Up:
            {
                auto currentPosition = glyph_position(cursor_glyph_position());
                auto previousLine = previous_line(currentPosition.line);
                if (previousLine)
                {
                    auto const columnRectSansPadding = column_rect(currentPosition.column_index());
                    auto const cursorPos = point{ *iCursorHint.x, previousLine.value()->ypos()} + columnRectSansPadding.top_left();
                    auto const documentPos = document_hit_test(cursorPos, false);
                    cursor().set_position(documentPos, aMoveAnchor);
                }
            }
            break;
        case cursor::Down:
            {
                auto currentPosition = glyph_position(cursor_glyph_position());
                auto nextLine = next_line(currentPosition.line);
                if (nextLine)
                {
                    auto const columnRectSansPadding = column_rect(currentPosition.column_index());
                    auto const cursorPos = point{ *iCursorHint.x, nextLine.value()->ypos() } + columnRectSansPadding.top_left();
                    auto const documentPos = document_hit_test(cursorPos, false);
                    cursor().set_position(documentPos, aMoveAnchor);
                }
                else if (hidden(iGlyphParagraphs.back()))
                    break;
                else if (currentPosition.lineEnd.value() == glyphs().end() || is_line_breaking_whitespace(*currentPosition.lineEnd.value()))
                    cursor().set_position(iText.size(), aMoveAnchor);
            }
            break;
        case cursor::Left:
            if (cursor().position() > 0)
            {
                auto p = cursor().position() - 1;
                for (auto r = iHiddenText.rbegin(); r != iHiddenText.rend(); ++r) // (over hidden text to what's before it)
                    if (is_hidden(p) && r->first <= static_cast<position_type>(p) && r->first > 0)
                        p = r->first - 1;
                cursor().set_position(p, aMoveAnchor);
            }
            break;
        case cursor::Right:
            if (cursor().position() < iText.size())
            {
                auto p = cursor().position() + 1;
                for (auto const& r : iHiddenText) // (over hidden text to what's after it, if anything is)
                    if (is_hidden(p) && r.first <= static_cast<position_type>(p) && r.second >= static_cast<position_type>(p) && !is_hidden(r.second))
                        p = r.second;
                cursor().set_position(p, aMoveAnchor);
            }
            break;
        default:
            break;
        }
    }

    bool text_edit::overwrite_cursor_available() const
    {
        return (iCaps & text_edit_caps::OverwriteMode) == text_edit_caps::OverwriteMode;
    }

    i_string const& text_edit::plain_text() const
    {
        return text();
    }

    bool text_edit::set_plain_text(i_string const& aPlainText)
    {
        return set_text(aPlainText) != 0 || aPlainText.empty();
    }

    i_string const& text_edit::rich_text(rich_text_format aFormat) const
    {
        // todo
        return text();
    }

    bool text_edit::set_rich_text(i_string const& aRichText, rich_text_format aFormat)
    {
        return do_insert_rich_text(0, aRichText, aFormat, true, true) != 0 || aRichText.empty();
    }

    void text_edit::paste_plain_text()
    {
        paste(service<i_clipboard>());
    }

    void text_edit::paste_rich_text(rich_text_format aFormat)
    {
        auto& clipboard = service<i_clipboard>();
        if (!clipboard.has_text())
            return;
        multiple_text_changes mtc{ *this };
        if (cursor().position() != cursor().anchor())
            delete_selected();
        auto const len = do_insert_rich_text(cursor().position(), clipboard.text(), aFormat, false, false);
        cursor().set_position(cursor().position() + len);
    }

    void text_edit::begin_update()
    {
        iUpdatingDocument = true;
    }

    void text_edit::end_update()
    {
        iUpdatingDocument = false;
        refresh_paragraph(iText.begin(), 0);
        update();
    }

    text_edit_line_ending text_edit::line_ending() const
    {
        return iLineEnding;
    }

    void text_edit::set_line_ending(text_edit_line_ending aLineEnding)
    {
        iLineEnding = aLineEnding;
    }

    bool text_edit::read_only() const
    {
        return ReadOnly;
    }

    void text_edit::set_read_only(bool aReadOnly)
    {
        ReadOnly = aReadOnly;
        update();
    }

    bool text_edit::word_wrap() const
    {
        return WordWrap;
    }
    
    void text_edit::set_word_wrap(bool aWordWrap)
    {
        if (WordWrap != aWordWrap)
        {
            WordWrap = aWordWrap;
            refresh_columns();
        }
    }

    std::uint32_t text_edit::grow_lines() const
    {
        return GrowLines;
    }

    void text_edit::set_grow_lines(std::uint32_t aGrowLines)
    {
        if (GrowLines != aGrowLines)
        {
            GrowLines = aGrowLines;
            update_layout();
        }
    }

    bool text_edit::password() const
    {
        return Password;
    }

    i_string const& text_edit::password_mask() const
    {
        return PasswordMask;
    }

    void text_edit::set_password(bool aPassword, i_string const& aMask)
    {
        if (Password != aPassword || PasswordMask != aMask)
        {
            Password = aPassword;
            PasswordMask = string{ aMask };
            refresh_paragraph(iText.begin(), 0);
        }
    }

    const text_edit::style& text_edit::default_style() const
    {
        return iDefaultStyle;
    }

    void text_edit::set_default_style(const style& aDefaultStyle, bool aPersist)
    {
        neogfx::font oldFont = font();
        auto oldEffect = (default_style().character().text_effect() == std::nullopt);
        iDefaultStyle = aDefaultStyle;
        if (oldFont != font() || oldEffect != (default_style().character().text_effect() == std::nullopt))
        {
            glyphs().set_major_font(font());
            refresh_paragraph(iText.begin(), 0);
        }
        iPersistDefaultStyle = aPersist;
        DefaultStyleChanged();
        update();
    }

    color text_edit::default_text_color() const
    {
        if (std::holds_alternative<color>(default_style().character().text_color()))
            return static_variant_cast<const color&>(default_style().character().text_color());
        else if (std::holds_alternative<gradient>(default_style().character().text_color()))
            return static_variant_cast<const gradient&>(default_style().character().text_color()).at(0.0);
        else
            return service<i_app>().current_style().palette().default_text_color_for_widget(*this);
    }

    alignment text_edit::alignment() const
    {
        return default_style().paragraph().alignment().as_std_optional().value_or(
            neogfx::alignment::Left | 
            ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::SingleLine ? 
                neogfx::alignment::VCenter : neogfx::alignment::Top));
    }

    void text_edit::set_alignment(neogfx::alignment aAlignment)
    {
        if (alignment() != aAlignment)
        {
            iDefaultStyle.paragraph().set_alignment(aAlignment);
            DefaultStyleChanged();
            update();
        }
    }

    text_edit::style text_edit::current_style() const
    {
        // a style applied with no selection is pending for the text typed next; it is the current style until the cursor moves
        if (iNextStyle != std::nullopt && cursor().position() == cursor().anchor())
            return *iNextStyle;
        auto position = static_cast<position_type>(cursor().anchor());
        if (position != 0 && cursor().position() == cursor().anchor())
            --position;
        return style_at(position);
    }

    text_edit::style text_edit::style_at(position_type aPosition) const
    {
        if (iText.empty())
        {
            style defaultStyle{ default_style() };
            defaultStyle.character().set_font_if_none(font());
            return defaultStyle;
        }
        auto const t = std::next(iText.begin(), std::min(aPosition, static_cast<position_type>(iText.size() - 1u)));
        auto const g = to_glyph(t);
        // (the character's own: a glyph can be of several)
        auto style = character_style_at(static_cast<document_text::size_type>(t - iText.begin()), iColumns.at(glyph_position(g - glyphs().begin(), true).column_index()));
        style.character().set_font_if_none(g != glyphs().end() && from_glyph(g).first == static_cast<document_text::size_type>(t - iText.begin()) ? glyphs().glyph_font(*g) : font());
        return style;
    }

    void text_edit::apply_style(style const& aStyle)
    {
        if (cursor().position() == cursor().anchor())
        {
            // style the text that is typed next; changing the default style here would restyle
            // every character that still refers to it
            iNextStyle = aStyle;
        }
        else
            apply_style(std::min(cursor().anchor(), cursor().position()), std::max(cursor().anchor(), cursor().position()), aStyle);
    }

    void text_edit::apply_style(position_type aStart, position_type aEnd, style const& aStyle)
    {
        if (aStart >= aEnd)
            return;
        // a style that sets a font (or that replaces one that does) changes the shapes of the glyphs: the text is inserted again (so its 
        // paragraphs are refreshed); otherwise (e.g. colours, as syntax highlighting sets) the characters' styles are changed in place, as 
        // the glyphs' colours and effects are looked up when they are drawn: the text does not change (and is not notified as changed)
        auto sets_font = [&](style_cookie aCookie)
        {
            auto const existingStyle = iStyleMap.find(aCookie);
            return existingStyle != iStyleMap.end() && (**existingStyle).character().font() != std::nullopt;
        };
        bool reinsert = aStyle.character().font() != std::nullopt;
        for (auto i = aStart; !reinsert && i < aEnd; ++i)
            reinsert = sets_font(iText[i].style);
        if (reinsert)
        {
            std::u32string part;
            part.assign(iText.begin() + aStart, iText.begin() + aEnd);
            auto const hiddenText = iHiddenText;
            auto const existingPreviews = previews();
            delete_text(aStart, aEnd);
            insert_text(aStart, string{ neolib::utf32_to_utf8(part) }, { aStyle });
            set_hidden_text(hiddenText);
            set_previews(existingPreviews);
            return;
        }
        // (the style's cookie, as inserting text with it would give it (the default style: none, unless it is persisted))
        style const* newStyle = nullptr;
        if (&aStyle != &iDefaultStyle || iPersistDefaultStyle)
        {
            style key = aStyle;
            auto existingStyle = iStyles.find(style_ptr{ style_ptr{}, &key });
            if (existingStyle == iStyles.end())
                existingStyle = iStyles.insert(std::make_shared<style>(*this, aStyle)).first;
            if (!(**existingStyle).has_cookie())
                (**existingStyle).set_cookie(iStyleMap.insert(*existingStyle));
            newStyle = &**existingStyle;
        }
        auto const newCookie = newStyle != nullptr ? newStyle->cookie() : neolib::invalid_cookie<style_cookie>;
        bool changed = false;
        for (auto i = aStart; i < aEnd; ++i)
        {
            auto& ch = iText[i];
            if (ch.style == newCookie)
                continue;
            // (the new style is referenced before the old one is released: releasing a style's last reference removes it)
            if (newStyle != nullptr)
                newStyle->add_ref();
            auto const existingStyle = iStyleMap.find(ch.style);
            if (existingStyle != iStyleMap.end())
                (**existingStyle).release();
            ch.style = newCookie;
            changed = true;
        }
        if (changed)
        {
            if (!iGlyphParagraphs.empty())
                for (auto p = character_to_paragraph(aStart).paragraphIndex; p < iGlyphParagraphs.size() && iGlyphParagraphs[p].text_begin_index() < aEnd; ++p)
                    iGlyphParagraphs[p].laidOut = {};
            update();
        }
    }

    text_edit::style text_edit::next_style() const
    {
        if (iNextStyle != std::nullopt)
        {
            auto nextStyle = *iNextStyle;
            iNextStyle = std::nullopt;
            return nextStyle;
        }
        return current_style();
    }

    neogfx::cursor& text_edit::cursor() const
    {
        return iCursor;
    }

    void text_edit::set_cursor_position(const point& aPosition, bool aMoveAnchor, bool aEnableDragger)
    {
        auto const docPos = document_hit_test(aPosition);
        cursor().set_position(docPos, aMoveAnchor);
        neolib::service<neolib::i_power>().register_activity();
        if (aEnableDragger)
        {
            if (!capturing())
                set_capture();
            iDragger = std::make_unique<dragger>(*this, aPosition);
        }
    }

    void text_edit::cancel_object_selection()
    {
        iSelectedUri = std::nullopt;
    }

    rect text_edit::column_rect(std::size_t aColumnIndex, bool aExtendIntoPadding) const
    {
        auto result = page_rect();
        for (std::size_t ci = 0; ci < aColumnIndex; ++ci)
            result.x += iColumns.at(ci).width;
        if (iColumns.size() > 1)
        {
            if (aColumnIndex + 1 < iColumns.size())
                result.cx = iColumns.at(aColumnIndex).width;
            else
                result.cx = std::max(0.0, page_rect().right() - result.x); // last column takes the remaining width
        }
        if (!aExtendIntoPadding)
            result.deflate(iColumns.at(aColumnIndex).info.padding);
        return result;
    }

    std::size_t text_edit::column_hit_test(const point& aPosition, bool aAdjustForScrollPosition) const
    {
        // by x only: column rects are page (not document) rects, so they don't contain a scrolled document position's y; 
        // the padding either side of a column belongs to it
        auto const x = (aAdjustForScrollPosition ? aPosition.x + horizontal_scrollbar().position() : aPosition.x);
        for (std::size_t ci = 0; ci + 1 < columns(); ++ci)
            if (x < column_rect(ci, true).right())
                return ci;
        return columns() - 1;
    }

    // Absolute glyph range of a paragraph's segment for a column; the column delimiter glyphs belong to no segment.
    // A paragraph with fewer segments than there are columns has no segment in the remaining columns (empty range);
    // its last segment spans them instead.
    std::pair<text_edit::document_glyphs::difference_type, text_edit::document_glyphs::difference_type> text_edit::column_glyph_span(glyph_paragraph const& aParagraph, std::size_t aColumnIndex) const
    {
        auto const breakCount = aParagraph.columnBreaks.size();
        if (aColumnIndex > breakCount)
            return { aParagraph.glyph_end_index(), aParagraph.glyph_end_index() };
        auto const break_glyph = [&](std::size_t aBreak) -> document_glyphs::difference_type
        {
            return aParagraph.glyph_begin_index() + aParagraph.columnBreaks[aBreak];
        };
        auto const first = aColumnIndex == 0 ? aParagraph.glyph_begin_index() : std::min(break_glyph(aColumnIndex - 1) + 1, aParagraph.glyph_end_index());
        auto const last = aColumnIndex < breakCount ? break_glyph(aColumnIndex) : aParagraph.glyph_end_index();
        return { first, std::max(first, last) };
    }

    text_edit::position_info text_edit::glyph_position(position_type aGlyphPosition, bool aForCursor) const
    {
        auto paragraph = std::lower_bound(iGlyphParagraphs.begin(), iGlyphParagraphs.end(), document_span{ 0, 0, aGlyphPosition, aGlyphPosition },
            [](auto const& p, auto const& s) { return p.glyph_begin_index() < s.glyphsFirst; });
        if (paragraph != iGlyphParagraphs.begin())
        {
            if (paragraph == iGlyphParagraphs.end() || aGlyphPosition < paragraph->glyph_begin_index())
                paragraph = std::prev(paragraph);
        }
        if (paragraph == iGlyphParagraphs.end())
            return { paragraph };
        std::optional<glyph_lines::const_iterator> match;
        std::optional<glyph_lines::const_iterator> fallback;
        for(auto column = iGlyphColumns.begin(); column != iGlyphColumns.end(); ++column)
        {
            if (column->lines.empty())
                continue;
            auto lineTry = std::lower_bound(column->lines.begin(), column->lines.end(), document_span{ 0, 0, aGlyphPosition, aGlyphPosition },
                [](auto const& l, auto const& s) { return l.glyph_begin_index() < s.glyphsFirst; });
            if (lineTry != column->lines.begin())
            {
                if (lineTry == column->lines.end() || aGlyphPosition < lineTry->glyph_begin_index())
                    lineTry = std::prev(lineTry);
            }
            if (lineTry == column->lines.end())
                continue;
            if (lineTry->glyph_begin_index() > aGlyphPosition)
            {
                // this column's lines all start after the glyph; only use if no column has a line containing it
                if (fallback == std::nullopt || lineTry->glyph_begin_index() < fallback.value()->glyph_begin_index())
                    fallback = lineTry;
                continue;
            }
            if (match == std::nullopt || match.value()->glyph_begin_index() < lineTry->glyph_begin_index())
                match = lineTry;
        }
        if (match == std::nullopt)
            match = fallback;
        if (match == std::nullopt)
            return position_info{ iGlyphParagraphs.end(), {}, {}, glyphs().end(), glyphs().end(), glyphs().end(), point{} };
        auto const line = match.value();
        auto const columnIndex = line->columnIndex;
        auto const column = std::next(iGlyphColumns.begin(), columnIndex);
        auto const& columnRectSansPadding = column_rect(columnIndex);
        auto const& lines = column->lines;
        if (line != lines.end())
        {
            position_type lineStart = line->glyph_begin_index();
            position_type lineEnd = line->glyph_end_index();
            auto textDirection = glyph_text_direction(line->glyph_begin(), line->glyph_end());
            bool placeCursorToRight = (aGlyphPosition == lineEnd);
            if (aForCursor)
            {
                if (aGlyphPosition == static_cast<position_type>(glyphs().size()) || aGlyphPosition == paragraph->glyph_end_index())
                {
                    auto iterChar = iText.begin() + from_glyph(glyphs().begin() + aGlyphPosition).first;
                    if (iterChar != iText.begin())
                    {
                        auto iterGlyph = to_glyph(iterChar - 1);
                        auto const& g = *iterGlyph;
                        if (direction(g) == text_direction::RTL)
                        {
                            aGlyphPosition = iterGlyph - glyphs().begin();
                            placeCursorToRight = (direction(g) == text_direction::RTL ? false : true);
                        }
                    }
                }
                else if (direction(glyphs()[aGlyphPosition]) == text_direction::RTL)
                    placeCursorToRight = true;
                else if (aGlyphPosition == lineEnd)
                    placeCursorToRight = (textDirection != text_direction::RTL);
            }
            if (aGlyphPosition >= lineStart && aGlyphPosition <= lineEnd)
            {
                delta alignmentAdjust; // alignment and indent: where refresh_lines() put the line, as painting and hit testing use
                alignmentAdjust.dx = line->xpos();
                if (lineStart != lineEnd)
                {
                    auto iterGlyph = glyphs().begin() + aGlyphPosition;
                    auto const& glyphForPos = aGlyphPosition < lineEnd ? *iterGlyph : 
                        (textDirection == text_direction::LTR ? 
                            *(iterGlyph - 1) : 
                            *(glyphs().begin() + lineStart));
                    point linePos{ glyphForPos.cell[0].x - line->glyph_begin()->cell[0].x, line->ypos()};
                    if (placeCursorToRight)
                        linePos.x += glyphForPos.cell_extents().x;
                    return position_info{ paragraph, column, line, iterGlyph, line->glyph_begin(), line->glyph_end(), linePos + alignmentAdjust};
                }
                else
                    return position_info{ paragraph, column, line, line->glyph_begin(), line->glyph_begin(), line->glyph_end(), point{ 0.0, line->ypos()} + alignmentAdjust};
            }
        }
        point pos;
        if (!lines.empty())
        {
            pos.x = 0.0;
            auto textDirection = glyph_text_direction(lines.back().glyph_begin(), lines.back().glyph_end());
            auto const& paragraphStyle = glyph_style(lines.back().glyph_begin(), iColumns.at(columnIndex));
            auto const paragraphAlignment = paragraphStyle.paragraph().alignment().as_std_optional().value_or(alignment());
            if (((paragraphAlignment & neogfx::alignment::Horizontal) == neogfx::alignment::Left && textDirection == text_direction::RTL) ||
                ((paragraphAlignment & neogfx::alignment::Horizontal) == neogfx::alignment::Right && textDirection == text_direction::LTR))
                pos.x = columnRectSansPadding.cx;
            else if ((paragraphAlignment & neogfx::alignment::Horizontal) == neogfx::alignment::Center)
                pos.x = columnRectSansPadding.cx / 2.0;
            pos.y = lines.back().ypos() + lines.back().extents.cy;
        }
        return position_info{ iGlyphParagraphs.end(), {}, {}, glyphs().end(), glyphs().end(), glyphs().end(), pos };
    }

    text_edit::position_type text_edit::cursor_glyph_position() const
    {
        return to_glyph(iText.begin() + cursor().position()) - glyphs().begin();
    }

    text_edit::position_type text_edit::cursor_glyph_anchor() const
    {
        return to_glyph(iText.begin() + cursor().anchor()) - glyphs().begin();
    }

    void text_edit::set_cursor_glyph_position(position_type aGlyphPosition, bool aMoveAnchor)
    {
        cursor().set_position(from_glyph(glyphs().begin() + aGlyphPosition).first, aMoveAnchor);
    }

    std::pair<text_edit::document_glyphs::difference_type, bool> text_edit::glyph_hit_test(const point& aPosition, bool aAdjustForScrollPosition, position_type* aClusterOffset) const
    {
        if (aClusterOffset != nullptr)
            *aClusterOffset = 0;
        if (iGlyphParagraphs.empty())
            return std::make_pair(0, false);
        auto columnIndex = column_hit_test(aPosition, aAdjustForScrollPosition);
        point const documentPosition = (aAdjustForScrollPosition ? aPosition + point{ horizontal_scrollbar().position(), vertical_scrollbar().position() } : aPosition);
        point adjustedPosition = (documentPosition - column_rect(columnIndex).top_left()).max(point{});
        auto paragraph = std::lower_bound(iGlyphParagraphs.begin(), iGlyphParagraphs.end(), adjustedPosition.y,
            [](glyph_paragraph const& p, coordinate y)
            {
                return p.ypos < y;
            });
        if (paragraph == iGlyphParagraphs.end())
            paragraph = std::prev(paragraph);
        if (paragraph != iGlyphParagraphs.begin() && adjustedPosition.y < paragraph->ypos)
            paragraph = std::prev(paragraph);
        if (paragraph == iGlyphParagraphs.begin() && adjustedPosition.y < paragraph->ypos)
            return std::make_pair(0, false);
        // (hidden paragraphs are at the position of the next that isn't)
        while (hidden(*paragraph) && std::next(paragraph) != iGlyphParagraphs.end())
            ++paragraph;
        while (hidden(*paragraph) && paragraph != iGlyphParagraphs.begin())
            --paragraph;
        if (columnIndex > paragraph->columnBreaks.size())
        {
            // the paragraph's last segment spans the remaining columns
            columnIndex = paragraph->columnBreaks.size();
            adjustedPosition = (documentPosition - column_rect(columnIndex).top_left()).max(point{});
        }
        auto const& column = iGlyphColumns.at(columnIndex);
        // only this paragraph's lines: a column's segment can be shorter than the paragraph (another column wrapped)
        auto const paragraphIndex = static_cast<std::size_t>(std::distance(iGlyphParagraphs.begin(), paragraph));
        auto const linesBegin = std::lower_bound(column.lines.begin(), column.lines.end(), paragraphIndex,
            [](const glyph_line& left, std::size_t p) { return left.paragraphIndex < p; });
        auto const linesEnd = std::upper_bound(linesBegin, column.lines.end(), paragraphIndex,
            [](std::size_t p, const glyph_line& right) { return p < right.paragraphIndex; });
        auto line = std::lower_bound(linesBegin, linesEnd, adjustedPosition.y,
            [](const glyph_line& left, coordinate y) { return left.ypos() < y; });
        if (line == linesEnd && linesBegin != linesEnd && 
            (adjustedPosition.y < std::prev(linesEnd)->ypos() + std::prev(linesEnd)->extents.cy || std::next(paragraph) != iGlyphParagraphs.end()))
            --line;
        if (line != linesEnd)
        {
            if (line != linesBegin && adjustedPosition.y < line->ypos())
                --line;
            adjustedPosition.x -= line->xpos();
            auto const lineStart = line->glyph_begin_index();
            auto const lineEnd = line->glyph_end_index();
            auto const lineStartX = line->glyph_begin()->cell[0].x;
            auto const lineEndX = (lineEnd != lineStart ? std::prev(line->glyph_end())->cell[1].x : lineStartX);
            if (adjustedPosition.x >= lineEndX)
            {
                if (lineEnd > lineStart && is_line_breaking_whitespace(glyphs()[lineEnd - 1]))
                    return std::make_pair(lineEnd - 1, true);
                return std::make_pair(lineEnd, true);
            }
            for (auto gi = lineStart; gi != lineEnd; ++gi)
            {
                auto const& glyph = glyphs()[gi];
                auto const glyphAdvance = glyph.cell_extents().x;
                if (adjustedPosition.x >= glyph.cell[0].x - lineStartX && adjustedPosition.x < glyph.cell[0].x - lineStartX + glyphAdvance)
                {
                    auto const clusterSize = glyph.clusters.second - glyph.clusters.first;
                    if (aClusterOffset != nullptr && clusterSize > 1 && glyphAdvance != 0.0)
                    {
                        // Ligature (or other multi-character glyph): pick the nearest character boundary
                        // within the glyph assuming the characters are evenly spaced across it.
                        auto const fraction = (adjustedPosition.x - (glyph.cell[0].x - lineStartX)) / glyphAdvance;
                        auto const offset = static_cast<position_type>(std::round(
                            (direction(glyph) == text_direction::LTR ? fraction : 1.0 - fraction) * clusterSize));
                        if (offset > 0 && offset < static_cast<position_type>(clusterSize))
                        {
                            *aClusterOffset = offset;
                            return std::make_pair(gi, true);
                        }
                    }
                    bool const inLeftHalf = adjustedPosition.x < glyph.cell[0].x - lineStartX + glyphAdvance / 2.0 || glyphAdvance == 0.0;
                    if (direction(glyph) == text_direction::LTR)
                        return std::make_pair(inLeftHalf ? gi : gi + 1, true);
                    else
                        return std::make_pair(inLeftHalf && gi != lineStart ? gi - 1 : (inLeftHalf ? lineEnd : gi), true);
                }
            }
            if (lineEnd > lineStart && line != std::prev(linesEnd) && !is_whitespace(glyphs()[lineEnd]))
                return std::make_pair(lineEnd - 1, true);
            if (lineEnd > lineStart && direction(glyphs()[lineEnd - 1]) == text_direction::RTL)
                return std::make_pair(lineEnd - 1, true);
            return std::make_pair(lineEnd, true);
        }
        else
        {
            return std::make_pair(glyphs().size(), false);
        }
    }

    text_edit::position_type text_edit::document_hit_test(const point& aPosition, bool aAdjustForScrollPosition) const
    {
        return document_hit_test_ex(aPosition, aAdjustForScrollPosition).first;
    }

    std::pair<text_edit::position_type, bool> text_edit::document_hit_test_ex(const point& aPosition, bool aAdjustForScrollPosition) const
    {
        position_type clusterOffset = 0;
        auto const glyphPosition = glyph_hit_test(aPosition, aAdjustForScrollPosition, &clusterOffset);
        if (glyphPosition.first < static_cast<document_glyphs::difference_type>(glyphs().size()))
        {
            auto const glyphParagraph = glyph_to_paragraph(glyphPosition.first);
            if (glyphParagraph != iGlyphParagraphs.end())
                return std::make_pair(glyphParagraph->text_begin_index() + glyphs()[glyphPosition.first].clusters.first + clusterOffset, glyphPosition.second);
        }
        return std::make_pair(iText.size(), false);
    }

    bool text_edit::same_word(position_type aTextPositionLeft, position_type aTextPositionRight) const
    {
        if (aTextPositionRight == static_cast<position_type>(iText.size()))
            return false;
        if (iText[aTextPositionLeft] == U'\n' || iText[aTextPositionRight] == U'\n' ||
            iText[aTextPositionLeft] == U'\r' || iText[aTextPositionRight] == U'\r')
            return false;
        auto const& emojiAtlas = service<i_font_manager>().emoji_atlas();
        return get_text_category(emojiAtlas, iText[aTextPositionLeft]) == get_text_category(emojiAtlas, iText[aTextPositionRight]);
    }

    std::pair<text_edit::position_type, text_edit::position_type> text_edit::word_at(position_type aTextPosition, bool aWordBreakIsWhitespace) const
    {
        auto is_space =
            [&](char32_t ch)
            {
                switch (ch)
                {
                case U'\r':
                case U'\n':
                case U'\t':
                case U'\f':
                case U'\v':
                case U' ':
                    return true;
                default:
                    if ((iCaps & text_edit_caps::NonPrintableWhitespace) == text_edit_caps::NonPrintableWhitespace)
                        return ch < U' ' || ch == U'\x7F';
                    return false;
                }
            };
        auto start = aTextPosition;
        auto end = aTextPosition;
        if (aWordBreakIsWhitespace && (start == static_cast<position_type>(iText.size()) || is_space(iText[start])))
            return std::make_pair(start, end);
        while (start > 0 && (aWordBreakIsWhitespace ? !is_space(iText[start - 1]) : same_word(start - 1, aTextPosition)))
            --start;
        while (end < static_cast<position_type>(iText.size()) && (aWordBreakIsWhitespace ? !is_space(iText[end]) : same_word(aTextPosition, end)))
            ++end;
        return std::make_pair(start, end);
    }

    void text_edit::clear()
    {
        if (iInlineObjects)
        {
            iInlineObjects->editing.reset();
            iInlineObjects->previews.clear();
            iInlineObjects->hover_link(std::nullopt);
            iInlineObjects->reset_page();
        }
        cursor().set_position(0);
        bool const hadText = !iText.empty();
        iText.clear();
        iUndo.clear(); // (their styles and tags are about to go)
        iRedo.clear();
        glyphs().clear();
        iGlyphParagraphs.clear();
        iUtf8TextCache = std::nullopt;
        iStyles.clear();
        iStyleMap.clear();
        iTags.clear();
        iTagMap.clear();
        iBookmarks.clear();
        iHiddenText.clear();
        iRichText = false;
        iMarkupPadding = std::nullopt;
        refresh_columns();
        if (hadText && !iUpdatingContents)
            notify_text_changed();
    }

    std::size_t text_edit::paragraph_count() const
    {
        return std::count(text().begin(), text().end(), '\n') + 1;
    }

    void text_edit::delete_paragraph(std::size_t aParagraphIndex)
    {
        if (paragraph_count() > 1)
        {
            auto start = iText.cbegin();
            for (std::size_t i = 0; i < aParagraphIndex; ++i)
            {
                start = std::find(start, iText.cend(), U'\n');
                if (start == iText.cend())
                    return;
                ++start;
            }
            auto end = std::find(start, iText.cend(), U'\n');
            if (end != iText.cend())
                ++end;
            delete_text(std::distance(iText.cbegin(), start), std::distance(iText.cbegin(), end));
        }
        else
            clear();
    }

    i_string const& text_edit::text() const
    {
        if (iUtf8TextCache == std::nullopt)
        {
            thread_local std::u32string u32text;
            u32text.assign(iText.begin(), iText.end());
            iUtf8TextCache = neolib::utf32_to_utf8(u32text);
        }
        return *iUtf8TextCache;
    }

    std::size_t text_edit::set_text(i_string const& aText)
    {
        return set_text(aText, {});
    }

    std::size_t text_edit::set_text(i_string const& aText, format const& aFormat)
    {
        return do_insert_text(0, aText, aFormat, true, true);
    }

    std::size_t text_edit::append_text(i_string const& aText, bool aMoveCursor)
    {
        return do_insert_text(iText.size(), aText, {}, aMoveCursor, false);
    }

    std::size_t text_edit::append_text(i_string const& aText, format const& aFormat, bool aMoveCursor)
    {
        return do_insert_text(iText.size(), aText, aFormat, aMoveCursor, false);
    }

    std::size_t text_edit::insert_text(i_string const& aText, bool aMoveCursor)
    {
        return do_insert_text(cursor().position(), aText, {}, aMoveCursor, false);
    }

    std::size_t text_edit::insert_text(i_string const& aText, format const& aFormat, bool aMoveCursor)
    {
        return do_insert_text(cursor().position(), aText, aFormat, aMoveCursor, false);
    }

    std::size_t text_edit::insert_text(position_type aPosition, i_string const& aText, bool aMoveCursor)
    {
        return do_insert_text(aPosition, aText, {}, aMoveCursor, false);
    }

    std::size_t text_edit::insert_text(position_type aPosition, i_string const& aText, format const& aFormat, bool aMoveCursor)
    {
        return do_insert_text(aPosition, aText, aFormat, aMoveCursor, false);
    }

    void text_edit::delete_text(position_type aStart, position_type aEnd)
    {
        if (aStart == aEnd)
            return;

        for (auto const& ch : std::ranges::subrange(iText.begin() + aStart, iText.begin() + aEnd))
        {
            auto existingTag = iTagMap.find(ch.tag);
            if (existingTag != iTagMap.end())
                (**existingTag).release();
        }

        record_change(text_change{ aStart, take_text(aStart, aEnd), 0 });

        update();

        notify_text_changed();
    }

    std::vector<text_edit::document_char> text_edit::take_text(position_type aStart, position_type aEnd)
    {
        if (aStart == aEnd)
            return {};

        auto eraseBegin = iText.begin() + aStart;
        auto eraseEnd = iText.begin() + aEnd;
        auto eraseAmount = eraseEnd - eraseBegin;
        std::vector<document_char> result(eraseBegin, eraseEnd);

        iUtf8TextCache = std::nullopt;

        for (auto& bookmark : iBookmarks)
        {
            if (bookmark >= aEnd)
                bookmark -= eraseAmount;
            else if (bookmark > aStart)
                bookmark = aStart;
        }
        for (auto& range : iHiddenText)
            for (auto position : { &range.first, &range.second })
                *position = (*position >= aEnd ? *position - eraseAmount : std::min(*position, aStart));
        std::erase_if(iHiddenText, [](auto const& range) { return range.first >= range.second; });
        if (iInlineObjects)
            iInlineObjects->text_deleted(aStart, aEnd);
        iBookmarks.erase(std::unique(iBookmarks.begin(), iBookmarks.end()), iBookmarks.end());
        refresh_paragraph(iText.erase(eraseBegin, eraseEnd), -eraseAmount);
        return result;
    }

    void text_edit::put_text(position_type aPosition, std::vector<document_char> const& aText)
    {
        if (aText.empty())
            return;
        iUtf8TextCache = std::nullopt;
        iText.insert(iText.begin() + aPosition, aText.begin(), aText.end());
        text_inserted(aPosition, static_cast<position_type>(aText.size()));
        refresh_paragraph(iText.begin() + aPosition, static_cast<std::ptrdiff_t>(aText.size()));
    }

    void text_edit::text_inserted(position_type aPosition, position_type aLength)
    {
        for (auto& bookmark : iBookmarks)
            if (bookmark > aPosition)
                bookmark += aLength;
        for (auto& range : iHiddenText)
            for (auto position : { &range.first, &range.second })
                if (*position > aPosition)
                    *position += aLength;
        if (iInlineObjects)
            iInlineObjects->text_inserted(aPosition, aLength);
    }

    std::vector<text_edit::position_type> const& text_edit::bookmarks() const
    {
        return iBookmarks;
    }

    void text_edit::add_bookmark(position_type aPosition)
    {
        aPosition = std::clamp<position_type>(aPosition, 0, static_cast<position_type>(iText.size()));
        auto const existing = std::lower_bound(iBookmarks.begin(), iBookmarks.end(), aPosition);
        if (existing == iBookmarks.end() || *existing != aPosition)
        {
            iBookmarks.insert(existing, aPosition);
            update();
        }
    }

    void text_edit::remove_bookmark(position_type aPosition)
    {
        auto const existing = std::lower_bound(iBookmarks.begin(), iBookmarks.end(), aPosition);
        if (existing != iBookmarks.end() && *existing == aPosition)
        {
            iBookmarks.erase(existing);
            update();
        }
    }

    void text_edit::clear_bookmarks()
    {
        if (!iBookmarks.empty())
        {
            iBookmarks.clear();
            update();
        }
    }

    std::vector<std::pair<text_edit::position_type, text_edit::position_type>> const& text_edit::hidden_text() const
    {
        return iHiddenText;
    }

    void text_edit::set_hidden_text(std::vector<std::pair<position_type, position_type>> const& aRanges)
    {
        if (iHiddenText != aRanges)
        {
            iHiddenText = aRanges;
            refresh_columns(true);
        }
    }

    std::vector<text_edit::preview> text_edit::previews() const
    {
        return iInlineObjects ? iInlineObjects->previews : std::vector<preview>{};
    }

    void text_edit::set_previews(std::vector<preview> const& aPreviews)
    {
        if (!iInlineObjects)
        {
            if (aPreviews.empty())
                return;
            iInlineObjects = std::make_unique<inline_objects>(*this);
        }
        auto& existing = iInlineObjects->previews;
        if (existing == aPreviews)
            return;
        // the paragraphs whose previews differ are shaped again
        std::vector<std::size_t> changed;
        auto const change = [&](preview const& aPreview)
        {
            if (!iGlyphParagraphs.empty() && aPreview.first < static_cast<position_type>(iText.size()))
                changed.push_back(character_to_paragraph(aPreview.first).paragraphIndex);
        };
        auto e = existing.begin();
        auto a = aPreviews.begin();
        while (e != existing.end() || a != aPreviews.end())
            if (a == aPreviews.end() || (e != existing.end() && e->first < a->first))
                change(*e++);
            else if (e == existing.end() || a->first < e->first)
                change(*a++);
            else
            {
                if (*e != *a)
                    change(*a);
                ++e;
                ++a;
            }
        existing = aPreviews;
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        if (changed.empty() || iUpdatingDocument)
            return;
        if (changed.size() > 16) // (each moves the glyphs of all of the text after it)
            shape_paragraphs(iText.begin(), 0, true);
        else
            for (auto const p : changed)
                shape_paragraphs(iText.begin() + iGlyphParagraphs[p].text_begin_index(), 0, false);
        refresh_columns(true);
        update();
    }

    bool text_edit::is_hidden(position_type aPosition) const
    {
        return !iHiddenText.empty() && !iGlyphParagraphs.empty() && hidden(iGlyphParagraphs[character_to_paragraph(aPosition).paragraphIndex]);
    }

    bool text_edit::hidden(glyph_paragraph const& aParagraph) const
    {
        auto const range = std::upper_bound(iHiddenText.begin(), iHiddenText.end(), aParagraph.text_begin_index(),
            [](position_type p, auto const& r) { return p < r.first; });
        return range != iHiddenText.begin() && aParagraph.text_begin_index() < std::prev(range)->second;
    }

    bool text_edit::same_paragraph(position_type aFirstGlyphPos, position_type aSecondGlyphPos) const
    {
        return glyph_to_paragraph(aFirstGlyphPos) == glyph_to_paragraph(aSecondGlyphPos);
    }

    text_edit::paragraph_span text_edit::character_to_paragraph(position_type aCharacterPos) const
    {
        auto paragraph = std::lower_bound(iGlyphParagraphs.begin(), iGlyphParagraphs.end(), aCharacterPos,
            [](glyph_paragraph const& p, position_type cp)
            {
                return p.text_begin_index() < cp;
            });
        if (paragraph != iGlyphParagraphs.begin() && (paragraph == iGlyphParagraphs.end() || aCharacterPos < paragraph->text_begin_index()))
            paragraph = std::prev(paragraph);
        return { static_cast<std::size_t>(std::distance(iGlyphParagraphs.begin(), paragraph)), paragraph->span };
    }

    text_edit::paragraph_line_span text_edit::character_to_line(position_type aCharacterPos) const
    {
        for (auto const& column : iGlyphColumns)
        {
            auto line = std::lower_bound(column.lines.begin(), column.lines.end(), aCharacterPos,
                [](glyph_line const& l, position_type cp)
                {
                    return l.text_begin_index() < cp;
                });
            if (line != column.lines.begin() && (line == column.lines.end() || aCharacterPos < line->text_begin_index()))
                line = std::prev(line);
            if (line == column.lines.end())
                continue;
            if (aCharacterPos < line->text_begin_index())
                continue;
            if (aCharacterPos < line->text_end_index())
                return line->paragraph_span();
            if (&column == &*std::prev(iGlyphColumns.end()) && std::next(line) == column.lines.end())
                return line->paragraph_span();
        }
        return paragraph_line_span{};
    }

    text_edit::glyph_paragraphs::const_iterator text_edit::glyph_to_paragraph(position_type aGlyphPos) const
    {
        auto paragraph = std::lower_bound(iGlyphParagraphs.begin(), iGlyphParagraphs.end(), aGlyphPos,
            [](glyph_paragraph const& p, position_type gp) { return p.glyph_begin_index() < gp; });
        if (paragraph != iGlyphParagraphs.begin() && 
            (paragraph == iGlyphParagraphs.end() || aGlyphPos < paragraph->glyph_begin_index()))
            paragraph = std::prev(paragraph);
        return paragraph;
    }

    std::size_t text_edit::columns() const
    {
        return iColumns.size();
    }

    void text_edit::set_columns(std::size_t aColumnCount)
    {
        iColumns.resize(aColumnCount);
        if (iGlyphColumns.size() > iColumns.size())
            iGlyphColumns.resize(iColumns.size(), { this });
        refresh_paragraph(iText.begin(), 0);
    }

    void text_edit::remove_columns()
    {
        iColumns.resize(1);
        iColumns[0] = {};
        if (iGlyphColumns.size() > iColumns.size())
            iGlyphColumns.resize(iColumns.size(), { this });
        refresh_paragraph(iText.begin(), 0);
    }

    const text_edit::column_info& text_edit::column(std::size_t aColumnIndex) const
    {
        if (aColumnIndex >= iColumns.size())
            throw bad_column_index();
        return iColumns[aColumnIndex].info;
    }

    void text_edit::set_column(std::size_t aColumnIndex, const column_info& aColumn)
    {
        if (aColumnIndex >= iColumns.size())
            throw bad_column_index();
        if (iColumns[aColumnIndex].info != aColumn)
        {
            iColumns[aColumnIndex].info = aColumn;
            refresh_paragraph(iText.begin(), 0);
        }
    }

    const text_edit::style& text_edit::column_style(std::size_t aColumnIndex) const
    {
        return column_style(column(aColumnIndex));
    }

    const text_edit::style& text_edit::column_style(const column_info& aColumn) const
    {
        if (aColumn.style)
            return *aColumn.style;
        return default_style();
    }

    bool text_edit::has_page_rect() const
    {
        return iPageRect != std::nullopt;
    }

    rect text_edit::page_rect() const
    {
        if (has_page_rect())
            return iPageRect.value();
        return client_rect(false);
    }

    void text_edit::set_page_rect(optional_rect const& aPageRect)
    {
        iPageRect = aPageRect;
        refresh_columns();
    }

    const neogfx::size_hint& text_edit::size_hint() const
    {       
        return iSizeHint;
    }

    void text_edit::set_size_hint(const neogfx::size_hint& aHint)
    {
        if (iSizeHint != aHint)
        {
            iSizeHint = aHint;
            iHintedSize = std::nullopt;
            update_layout();
            update();
        }
    }

    neogfx::tab_stops const& text_edit::tab_stops() const
    {
        if (iTabStops != std::nullopt)
            return iTabStops.value();
        if (iCalculatedTabStops == std::nullopt || iCalculatedTabStops->first != font())
            iCalculatedTabStops = std::make_pair(font(), tab_stop{ graphics_context{ *this, graphics_context::type::Unattached }.text_extent(iTabStopHint, font()).cx });
        return iCalculatedTabStops->second;
    }

    void text_edit::set_tab_stop_hint(i_string const& aTabStopHint)
    {
        if (iTabStopHint != aTabStopHint)
        {
            iTabStopHint = aTabStopHint;
            iCalculatedTabStops.reset();
            refresh_columns();
        }
    }

    void text_edit::set_tab_stops(std::optional<neogfx::tab_stops> const& aTabStops)
    {
        if (iTabStops != aTabStops)
        {
            iTabStops = aTabStops;
            iCalculatedTabStops.reset();
            refresh_columns();
        }
    }

    void text_edit::init()
    {
        set_frame_radius(vec4{ 4.0, 4.0, 4.0, 4.0 });

        iSink += neolib::service<neolib::i_power>().green_mode_entered([this]()
        {
            if (has_focus())
                update_cursor();
        });

        iDefaultFont = service<i_app>().current_style().font_info();
        iSink += service<i_app>().current_style_changed([this](style_aspect aAspect)
        {
            if (iDefaultFont != service<i_app>().current_style().font_info())
            {
                iDefaultFont = service<i_app>().current_style().font_info();
                refresh_paragraph(iText.begin(), 0);
            }
        });

        iSink += service<i_rendering_engine>().subpixel_rendering_changed([this]()
        {
            refresh_paragraph(iText.begin(), 0);
        });

        auto focusPolicy = neogfx::focus_policy::ClickTabFocus;
        if ((iCaps & text_edit_caps::MultiLine) == text_edit_caps::MultiLine)
            focusPolicy |= neogfx::focus_policy::ConsumeReturnKey;
        set_focus_policy(focusPolicy);

        iSink += Mouse([this](const neogfx::mouse_event& aEvent)
            {
                auto const docPos = document_hit_test_ex(aEvent.position() - origin());
                if (docPos.second)
                {
                    auto const& ch = iText[docPos.first];
                    if (ch.tag != neolib::invalid_cookie<tag_cookie>)
                    {
                        auto tagPtr = iTagMap[ch.tag];
                        auto const& tag = *tagPtr;
                        if (!tag.mouse_event().has_slots())
                            return;
                        if (aEvent.type() == mouse_event_type::ButtonReleased)
                        {
                            bool const wasCapturingTag = (tagPtr == iTagCapturing);
                            iTagCapturing = nullptr;
                            if (!wasCapturingTag || cursor().position() != cursor().anchor())
                                return;
                            Mouse.accept();
                            if (capturing())
                                release_capture();
                            iDragger = nullptr;
                        }
                        auto const result = tag.mouse_event().trigger(aEvent);
                        if (result == trigger_result::Accepted)
                            Mouse.accept();
                        else if (aEvent.type() == mouse_event_type::ButtonClicked)
                            iTagCapturing = tagPtr;
                    }
                }
            });
        
        iSink += cursor().PositionChanged([this]()
        {
            // moving the caret out of a formula being edited typesets it again
            if (iInlineObjects && iInlineObjects->editing &&
                (static_cast<position_type>(cursor().position()) <= iInlineObjects->editing->start ||
                    static_cast<position_type>(cursor().position()) >= iInlineObjects->editing->end))
                iInlineObjects->end_edit(false);
            if (service<i_keyboard>().layout().ime_active(*this))
                service<i_keyboard>().layout().update_ime_position(cursor_rect().bottom_left());
            if (service<i_emoticon_translator>().active(*this))
                service<i_emoticon_translator>().update_cursor_position(cursor_rect().bottom_left());
            iNextStyle = std::nullopt;
            iCursorAnimationStartTime = neolib::this_process::elapsed_ms();
            make_cursor_visible();
            update();
        });
        iSink += cursor().AnchorChanged([this]()
        {
            update();
        });
        iSink += cursor().AppearanceChanged([this]()
        {
            update();
        });

        iSink += Password.Changed([&](bool const& aPassword)
        {
            if (aPassword && (iCaps & text_edit_caps::ShowPassword) == text_edit_caps::ShowPassword)
                iPasswordBits.emplace(*this);
            else
                iPasswordBits = std::nullopt;
            layout_items(false);
        });

        if ((iCaps & text_edit_caps::Password) == text_edit_caps::Password)
            set_password(true);
    }

    text_edit::document_glyphs const& text_edit::glyphs() const
    {
        if (iGlyphs == std::nullopt)
            iGlyphs = *make_ref<basic_glyph_text_content<text_edit::glyph_container_type>>(font());
        return *iGlyphs;
    }

    text_edit::document_glyphs& text_edit::glyphs()
    {
        return const_cast<document_glyphs&>(to_const(*this).glyphs());
    }

    std::size_t text_edit::do_insert_text(position_type aPosition, i_string const& aText, format const& aFormat, bool aMoveCursor, bool aClearFirst)
    {
        bool accept = true;
        TextFilter(aText, accept);
        if (!accept)
            return 0;

        neolib::scoped_flag sf{ iUpdatingContents };

        iUtf8TextCache = std::nullopt;

        document_text previousText; // (setting the text to what it is already isn't a change)
        if (aClearFirst)
        {
            previousText = iText;
            clear();
        }
        bool lineEndingChanged = false;

        auto insertionPoint = iText.begin() + aPosition;
        std::size_t insertionSize = 0;

        thread_local std::vector<std::ptrdiff_t> indexMap;
        indexMap.clear();
        indexMap.resize(aText.size(), -1);
        std::size_t readPos = 0;

        auto insert = [&](document_text::const_iterator aWhere, const style& aStyle, std::u32string::const_iterator begin, std::u32string::const_iterator end)
        {
            auto existingStyle = iStyles.end();
            if (&aStyle != &iDefaultStyle || iPersistDefaultStyle)
            {
                style key = aStyle;
                existingStyle = iStyles.find(style_ptr{ style_ptr{}, &key });
                if (existingStyle == iStyles.end())
                    existingStyle = iStyles.insert(std::make_shared<style>(*this, aStyle)).first;
            }
            auto& style = (existingStyle != iStyles.end() ? **existingStyle : iDefaultStyle);
            if (existingStyle != iStyles.end())
            {
                if (!style.has_cookie())
                    style.set_cookie(iStyleMap.insert(*existingStyle));
                for (auto i = std::distance(begin, end); i > 0; --i)
                    style.add_ref();
            }

            auto const pos = std::distance(iText.cbegin(), aWhere);
            auto next = std::next(iText.begin(), pos);
            char32_t previousChar = (aWhere != iText.begin() ? std::prev(aWhere)->character : 0);
            for (auto const ch : std::ranges::subrange(begin, end))
            {
                bool discard = false;
                if (!iHandlingKeyPress)
                {
                    switch (ch)
                    {
                    case '\n':
                        if (previousChar == '\r')
                        {
                            std::prev(next)->character = '\n';
                            lineEndingChanged = true;
                            if (is_automatic(iLineEnding))
                                iLineEnding = text_edit_line_ending::AutomaticCrLf;
                            discard = true;
                        }
                        else
                        {
                            if (is_automatic(iLineEnding))
                                iLineEnding = text_edit_line_ending::AutomaticLf;
                        }
                        break;
                    case '\r':
                        if (previousChar == '\n')
                        {
                            if (is_automatic(iLineEnding))
                                iLineEnding = text_edit_line_ending::AutomaticLfCr;
                            discard = true;
                        }
                        break;
                    default:
                        /* do nothing */
                        break;
                    }
                }
                if (!discard)
                {
                    if (readPos < indexMap.size())
                        indexMap[readPos] = insertionSize;
                    next = std::next(iText.insert(next, document_char{ ch, style.cookie() }));
                    ++insertionSize;
                }
                readPos += (ch < 0x80 ? 1 : ch < 0x800 ? 2 : ch < 0x10000 ? 3 : 4); // indexMap is keyed on UTF-8 byte offsets into aText
                // (a character that ended a line ending (its second) is not the first of another: "\r\n\r\n" is two lines' endings)
                previousChar = discard ? 0 : ch;
            }
            return std::next(iText.begin(), pos);
        };

        if (std::holds_alternative<std::monostate>(aFormat.style) || std::holds_alternative<style>(aFormat.style))
        {
            thread_local std::u32string text;
            text = neolib::utf8_to_utf32(aText);
            if ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::SingleLine)
            {
                auto eol = text.find_first_of(U"\r\n");
                if (eol != std::u32string::npos)
                    text.erase(eol);
            }
            auto const& formatStyle = std::holds_alternative<std::monostate>(aFormat.style) ? default_style() : std::get<style>(aFormat.style);
            insert(insertionPoint, formatStyle, text.begin(), text.end());
        }
        else if (std::holds_alternative<style_callback>(aFormat.style))
        {
            std::ptrdiff_t next = 0;
            bool gotSingleLine = false;
            while (next != static_cast<std::ptrdiff_t>(aText.size()) && !gotSingleLine)
            {
                auto const& [s, nextEnd] = std::get<style_callback>(aFormat.style)(next);
                thread_local std::u32string text;
                text = neolib::utf8_to_utf32(std::string_view{ &aText[next], std::next(&aText[next], nextEnd - next) });
                if ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::SingleLine)
                {
                    auto eol = text.find_first_of(U"\r\n");
                    if (eol != std::u32string::npos)
                    {
                        text.erase(eol);
                        gotSingleLine = true;
                    }
                }
                insertionPoint = std::next(insert(insertionPoint, s, text.begin(), text.end()), text.size());
                next = nextEnd;
            }
        }
        else if (std::holds_alternative<ansi>(aFormat.style))
        {
            throw not_implemented();
        }

        insertionPoint = iText.begin() + aPosition;

        if (std::holds_alternative<tag_ptr>(aFormat.tag))
        {
            auto const& tag = *std::get<tag_ptr>(aFormat.tag);
            for (auto& ch : std::ranges::subrange(insertionPoint, insertionPoint + insertionSize))
                ch.tag = tag.cookie();
        }
        else if (std::holds_alternative<tag_ptr_callback>(aFormat.tag))
        {
            std::ptrdiff_t next = 0;
            while (next != static_cast<std::ptrdiff_t>(aText.size()))
            {
                auto const& [t, nextEnd] = std::get<tag_ptr_callback>(aFormat.tag)(next);
                if (t)
                {
                    auto const& tag = *t;
                    for (auto index = next; index != nextEnd; ++index)
                        if (indexMap[index] != -1)
                        {
                            auto& ch = *std::next(insertionPoint, indexMap[index]);
                            ch.tag = tag.cookie();
                        }
                }
                next = nextEnd;
            }
        }

        text_inserted(aPosition, static_cast<position_type>(insertionSize));

        if (!aClearFirst)
            refresh_paragraph(insertionPoint, insertionSize);
        else
            refresh_paragraph(iText.begin(), 0);

        if (!aClearFirst && insertionSize != 0u)
            record_change(text_change{ aPosition, {}, static_cast<position_type>(insertionSize) });

        update();
        
        if (aMoveCursor)
        {
            cursor().set_position(insertionPoint - iText.begin() + insertionSize);
            iCursorHint.x = glyph_position(cursor_glyph_position(), true).pos.x;
        }
        
        if (aClearFirst ? previousText != iText : (insertionSize != 0u || lineEndingChanged))
            notify_text_changed();
        
        return insertionSize;
    }

    std::size_t text_edit::do_insert_rich_text(position_type aPosition, i_string const& aRichText, rich_text_format aFormat, bool aMoveCursor, bool aClearFirst)
    {
        auto const document = (aFormat == rich_text_format::Markdown) ?
            rich_text::parse_markdown(aRichText.to_std_string_view(), default_text_color().light()) :
            rich_text::parse_html(aRichText.to_std_string_view(), default_text_color().light());

        // (while the text is replaced: what its stylesheet has for the page is set before, as the text is laid out with it)
        std::optional<neolib::scoped_flag> keepPage;
        if (aClearFirst)
        {
            if (!iInlineObjects && (document.tabSize || document.backgroundColor))
                iInlineObjects = std::make_unique<inline_objects>(*this);
            if (iInlineObjects)
            {
                iInlineObjects->set_page(document);
                keepPage.emplace(iInlineObjects->keepPage);
            }
        }

        auto const& baseFont = font();
        auto find_font_family = [](std::string_view aFamily) -> std::optional<string>
        {
            auto const& fontManager = service<i_font_manager>();
            for (std::uint32_t familyIndex = 0; familyIndex < fontManager.font_family_count(); ++familyIndex)
            {
                auto const family = fontManager.font_family(familyIndex).to_std_string_view();
                if (std::ranges::equal(family, aFamily, [](char lhs, char rhs) { return std::tolower(static_cast<unsigned char>(lhs)) == std::tolower(static_cast<unsigned char>(rhs)); }))
                    return string{ family };
            }
            return {};
        };
        std::optional<std::optional<string>> monospaceFamily;
        auto monospace_family = [&]() -> std::optional<string> const&
        {
            if (!monospaceFamily)
            {
                monospaceFamily.emplace();
                for (auto const candidate : { "Consolas", "Cascadia Mono", "Cascadia Code", "Courier New", "DejaVu Sans Mono", "Liberation Mono", "Menlo", "Monaco", "Courier" })
                    if ((*monospaceFamily = find_font_family(candidate)))
                        break;
            }
            return *monospaceFamily;
        };
        auto const pageTextColor = document.textColor ? parse_color(*document.textColor) : std::nullopt;
        auto const textColor = pageTextColor ? *pageTextColor : default_text_color();
        auto const linkColor = textColor.light() ? color::from_argb(0xFF58A6FFu) : color::from_argb(0xFF0645ADu);
        // Markdown's block quotes have muted text; their bars, and list markers, are in the secondary accent colour, if there is one
        auto const quoteColor = textColor.with_alpha(0.65);
        auto const& palette = service<i_app>().current_style().palette();
        auto const accentColor = palette.has_color(color_role::SecondaryAccent) ? palette.color(color_role::SecondaryAccent) : linkColor;
        auto const codeShade = textColor.with_alpha(0.12);
        auto const indentStep = dpi_scale(40.0); // per HTML list or block quote level, as browsers and Qt
        auto const quoteBarWidth = dpi_scale(4.0);
        std::map<std::string, dimension> textWidths;
        auto const text_width = [&](std::string const& aText)
        {
            auto existing = textWidths.find(aText);
            if (existing == textWidths.end())
                existing = textWidths.emplace(aText, graphics_context{ *this, graphics_context::type::Unattached }.text_extent(string{ aText }, baseFont).cx).first;
            return existing->second;
        };
        auto const quote_bar_width = [&](rich_text::markdown_indent const& aIndent) { return aIndent.barWidth ? dpi_scale(*aIndent.barWidth) : quoteBarWidth; };
        auto const markdown_indent_width = [&](rich_text::markdown_indent const& aIndent) -> dimension
        {
            auto const margin = dpi_scale(aIndent.marginLeft);
            if (aIndent.kind == rich_text::markdown_indent::kind_e::BlockQuote)
                return margin + quote_bar_width(aIndent) + (aIndent.paddingLeft ? dpi_scale(*aIndent.paddingLeft) : std::max(0.0, text_width(std::string{ rich_text::EmSpace }) - quoteBarWidth));
            if (aIndent.paddingLeft)
                return margin + dpi_scale(*aIndent.paddingLeft);
            auto const scale = aIndent.markerPointSize ? *aIndent.markerPointSize / baseFont.size() : aIndent.markerScale;
            auto const width = text_width(aIndent.marker) * scale;
            auto const tabStop = tab_stops().default_stop().pos;
            return margin + (tabStop > 0.0 ? std::ceil(width / tabStop) * tabStop : width);
        };
        auto const is_quote = [](rich_text::markdown_indent const& aIndent) { return aIndent.kind == rich_text::markdown_indent::kind_e::BlockQuote; };
        auto const em = baseFont.em_size().cy; // default block margins are in ems of the widget's font

        auto to_style = [&](rich_text::span_format const& aSpan)
        {
            style result;
            auto& character = result.character();
            font_style fontStyle = font_style::Invalid;
            if (aSpan.bold)
                fontStyle |= font_style::Bold;
            if (aSpan.italic)
                fontStyle |= font_style::Italic;
            if (fontStyle == font_style::Invalid)
                fontStyle = font_style::Normal;
            if (aSpan.underline || (aSpan.link && !aSpan.plainLink))
                fontStyle |= font_style::Underline;
            if (aSpan.strike)
                fontStyle |= font_style::Strike;
            if (aSpan.superscript)
                fontStyle |= font_style::Superscript;
            else if (aSpan.subscript)
                fontStyle |= font_style::Subscript;
            auto const size = aSpan.pointSize ? *aSpan.pointSize : baseFont.size() * aSpan.fontScale;
            auto const family = aSpan.monospace ? monospace_family() : aSpan.fontFamily ? find_font_family(*aSpan.fontFamily) : std::nullopt;
            if (family || fontStyle != font_style::Normal || size != baseFont.size())
            {
                try
                {
                    // by family name, so that a style in another of the family's files (e.g. tahomabd.ttf) is found: font{ baseFont, ... }
                    // only looks in the base font's own file and would emulate it (Tahoma Bold became an emulated bold italic)
                    character.set_font(neogfx::font{ family ? *family : string{ baseFont.family_name() }, fontStyle, size });
                }
                catch (...)
                {
                    character.set_font(neogfx::font{ baseFont, fontStyle, size });
                }
            }
            if (auto const explicitColor = aSpan.textColor ? parse_color(*aSpan.textColor) : std::nullopt)
                character.set_text_color(*explicitColor);
            else if (aSpan.link)
                character.set_text_color(linkColor);
            else if (aSpan.listMarker && !aSpan.markdownIndents.empty())
                character.set_text_color(accentColor);
            else if (std::any_of(aSpan.markdownIndents.begin(), aSpan.markdownIndents.end(), is_quote))
                character.set_text_color(quoteColor);
            if (auto const background = aSpan.backgroundColor ? parse_color(*aSpan.backgroundColor) : std::nullopt)
                character.set_paper_color(*background);
            else if (aSpan.codeShade)
                character.set_paper_color(codeShade);
            if (aSpan.alignment != rich_text::block_alignment::Default)
            {
                auto horizontal = neogfx::alignment::Left;
                if (aSpan.alignment == rich_text::block_alignment::Center)
                    horizontal = neogfx::alignment::Center;
                else if (aSpan.alignment == rich_text::block_alignment::Right)
                    horizontal = neogfx::alignment::Right;
                else if (aSpan.alignment == rich_text::block_alignment::Justify)
                    horizontal = neogfx::alignment::Justify;
                result.paragraph().set_alignment((alignment() & neogfx::alignment::Vertical) | horizontal);
            }
            // lists indent with padding (as browsers' ul/ol padding-left), HTML block quotes with margins (blockquote margin: 0 40px);
            // Markdown's have a margin on the left for their bars, as its lists have for their markers
            auto const listLevels = aSpan.indent - aSpan.rightIndent;
            auto const quoteLevels = aSpan.rightIndent;
            auto const vertical = [&](rich_text::css_length const& aLength) { return std::round(dpi_scale(aLength.px) + aLength.em * em); };
            dimension markdownIndent = 0.0;
            for (auto const& i : aSpan.markdownIndents)
                markdownIndent += markdown_indent_width(i);
            neogfx::margin const margin{
                markdownIndent + quoteLevels * indentStep + dpi_scale(aSpan.marginLeft), vertical(aSpan.marginTop),
                quoteLevels * indentStep + dpi_scale(aSpan.marginRight), vertical(aSpan.marginBottom) };
            neogfx::padding const padding{
                listLevels * indentStep + dpi_scale(aSpan.paddingLeft), vertical(aSpan.paddingTop),
                dpi_scale(aSpan.paddingRight), vertical(aSpan.paddingBottom) };
            // always set, even when zero: the markup's box model (CSS defaults or its own) replaces the default style's
            // paragraph margin and padding, which would otherwise add to it
            result.paragraph().set_margin(margin);
            result.paragraph().set_padding(padding);
            if (aSpan.heading)
                result.paragraph().set_keep_with_next(true);
            if (aSpan.lineHeight)
            {
                // the space that it adds to the font's own line height (it doesn't take any away)
                auto const scale = size / baseFont.size();
                auto const lineHeight = aSpan.lineHeight->em != 0.0 ? aSpan.lineHeight->em * em * scale : dpi_scale(aSpan.lineHeight->px);
                result.paragraph().set_line_spacing(std::max(0.0, std::round(lineHeight - baseFont.height() * scale)));
            }
            if (aSpan.table != 0)
            {
                paragraph_style::table_row row{ aSpan.table };
                if (auto const existing = document.tables.find(aSpan.table); existing != document.tables.end())
                    for (auto const columnAlignment : existing->second)
                        row.columns.push_back(
                            columnAlignment == rich_text::block_alignment::Center ? neogfx::alignment::Center :
                            columnAlignment == rich_text::block_alignment::Right ? neogfx::alignment::Right : neogfx::alignment::Left);
                result.paragraph().set_row(row);
            }
            return result;
        };

        // one style per distinct span format (unformatted runs too, for their paragraph spacing: see to_style)
        std::vector<rich_text::span_format const*> spans;
        std::vector<style> styles;
        std::vector<style const*> runStyles;
        runStyles.reserve(document.runs.size());
        styles.reserve(document.runs.size());
        for (auto const& run : document.runs)
        {
            auto existing = std::find_if(spans.begin(), spans.end(), [&](auto const* aSpan) { return *aSpan == run.format; });
            if (existing == spans.end())
            {
                spans.push_back(&run.format);
                styles.push_back(to_style(run.format));
                existing = std::prev(spans.end());
            }
            runStyles.push_back(&styles[std::distance(spans.begin(), existing)]);
        }

        auto run_at = [&](std::ptrdiff_t aOffset)
        {
            return static_cast<std::size_t>(std::distance(document.runs.begin(), std::upper_bound(document.runs.begin(), document.runs.end(), static_cast<std::size_t>(aOffset),
                [](std::size_t aValue, rich_text::run const& aRun) { return aValue < aRun.end; })));
        };

        // links are tags created on first use (after any clear), each opening its URI when clicked
        std::vector<tag_ptr> runTags(document.runs.size());
        auto link_tag = [&](std::string const& aUri)
        {
            auto const [tagPtr, created] = create_tag(link_tag_ttid(), aUri);
            if (created)
            {
                auto& linkTag = *tagPtr;
                linkTag.mouse_event()([this, &linkTag](const neogfx::mouse_event& aEvent)
                {
                    if (aEvent.type() != mouse_event_type::ButtonReleased || !aEvent.is_left_button())
                        return;
                    // a click (Ctrl+click when editable), not the end of a selection
                    if (!read_only() && (aEvent.key_modifiers() & key_modifier::CTRL) == key_modifier::None)
                        return;
                    if (cursor().position() != cursor().anchor())
                        return;
                    linkTag.mouse_event().accept();
                    std::string const uri{ *static_cast<std::string const*>(linkTag.data()) };
                    if (UriClicked.trigger(string{ uri }) == trigger_result::Accepted)
                        return;
                    if ((iCaps & text_edit_caps::FollowLinks) == text_edit_caps::FollowLinks)
                    {
                        if (!iInlineObjects)
                            iInlineObjects = std::make_unique<inline_objects>(*this);
                        iInlineObjects->follow(uri);
                    }
                });
                linkTag.query_mouse_cursor()([this](neogfx::mouse_cursor& aCursor)
                {
                    aCursor = ((iCaps & text_edit_caps::FollowLinks) == text_edit_caps::FollowLinks || UriClicked.has_slots()) &&
                        (read_only() || (service<i_keyboard>().modifiers() & key_modifier::CTRL) != key_modifier::None) ?
                        mouse_system_cursor::Hand : mouse_system_cursor::IBeam;
                });
            }
            return tagPtr;
        };

        format richFormat;
        richFormat.style = style_callback{ [&](std::ptrdiff_t aOffset) -> std::tuple<style const&, std::ptrdiff_t>
        {
            auto const runIndex = run_at(aOffset);
            return { *runStyles[runIndex], static_cast<std::ptrdiff_t>(document.runs[runIndex].end) };
        } };
        if (!iInlineObjects && std::any_of(document.runs.begin(), document.runs.end(), [](auto const& aRun) { return aRun.format.object.has_value(); }))
            iInlineObjects = std::make_unique<inline_objects>(*this);
        richFormat.tag = tag_ptr_callback{ [&](std::ptrdiff_t aOffset) -> std::tuple<tag_ptr, std::ptrdiff_t>
        {
            auto const runIndex = run_at(aOffset);
            auto const& run = document.runs[runIndex];
            auto const newline = run.format.markdownIndents.empty() ? run.end : document.text.find('\n', static_cast<std::size_t>(aOffset));
            bool const lastParagraph = newline == std::string::npos;
            if (!run.format.markdownIndents.empty() && (newline == static_cast<std::size_t>(aOffset) || (lastParagraph && !run.format.object && !run.format.listMarker && !run.format.link)))
            {
                quote_bars bars;
                coordinate x = 0.0;
                for (auto const& i : run.format.markdownIndents)
                {
                    if (auto const width = quote_bar_width(i); is_quote(i) && width > 0.0)
                    {
                        auto const barColor = i.barColor ? parse_color(*i.barColor) : std::nullopt;
                        bars.push_back({ x + dpi_scale(i.marginLeft), width, barColor ? *barColor : accentColor, i.begins });
                    }
                    x += markdown_indent_width(i);
                }
                return { !bars.empty() ? create_tag(quote_ttid(), bars).first : tag_ptr{}, static_cast<std::ptrdiff_t>(lastParagraph ? run.end : newline + 1) };
            }
            auto const runEnd = static_cast<std::ptrdiff_t>(std::min(run.end, newline));
            if (run.format.object)
            {
                // math and images: the run's text is U+FFFC; the tag carries the object
                if (!runTags[runIndex])
                    runTags[runIndex] = create_tag(inline_object_ttid(), *run.format.object).first;
                return { runTags[runIndex], runEnd };
            }
            if (run.format.listMarker)
            {
                if (!runTags[runIndex])
                    runTags[runIndex] = create_tag(list_marker_ttid(), std::string{}).first;
                return { runTags[runIndex], runEnd };
            }
            if (!run.format.link)
                return { tag_ptr{}, runEnd };
            if (!runTags[runIndex])
                runTags[runIndex] = link_tag(*run.format.link);
            return { runTags[runIndex], runEnd };
        } };

        auto const result = do_insert_text(aPosition, string{ document.text }, richFormat, aMoveCursor, aClearFirst);

        // rich text is inset by its <body style> margin and padding (clear() forgets them, so a document replaces them; pasted
        // HTML only supplies them if there are none yet), else by CSS defaults (see padding())
        auto const previousPadding = padding();
        iRichText = true;
        if (document.body && !iMarkupPadding)
        {
            auto const length = [&](rich_text::css_length const& aLength) { return std::round(dpi_scale(aLength.px) + aLength.em * em); };
            iMarkupPadding = neogfx::padding{ length(document.body->left), length(document.body->top), length(document.body->right), length(document.body->bottom) };
        }
        if (padding() != previousPadding)
            refresh_columns();
        return result;
    }

    void text_edit::delete_any_selection()
    {
        if (cursor().position() != cursor().anchor())
        {
            auto const from = std::min(cursor().position(), cursor().anchor());
            auto const to = std::max(cursor().position(), cursor().anchor());
            cursor().set_position(std::min(cursor().position(), cursor().anchor()));
            delete_text(from, to);
        }
    }

    void text_edit::notify_text_changed()
    {
        if (!iSuppressTextChangedNotification)
            TextChanged();
        else
            ++iWantedToNotifyTextChanged;
    }

    text_edit::document_glyphs::const_iterator text_edit::to_glyph(document_text::const_iterator aWhere) const
    {
        auto const textIndex = aWhere - iText.begin();
        auto const paragraphLineSpan = character_to_line(textIndex);
        auto const documentSpan = paragraphLineSpan.lineSpan + paragraphLineSpan.paragraphSpan;
        auto const lineStart = std::next(glyphs().begin(), documentSpan.glyphsFirst);
        auto const lineEnd = std::next(glyphs().begin(), documentSpan.glyphsLast);
        auto const paragraphTextIndex = textIndex - paragraphLineSpan.paragraphSpan.textFirst;
        for (auto g = lineStart; g != lineEnd; ++g)
            if (g->clusters.first <= paragraphTextIndex && g->clusters.second > paragraphTextIndex)
                return g;
        return lineEnd;
    }

    std::pair<text_edit::document_text::size_type, text_edit::document_text::size_type> text_edit::from_glyph(document_glyphs::const_iterator aWhere) const
    {
        if (aWhere == glyphs().end())
            return std::make_pair(iText.size(), iText.size());
        auto paragraph = glyph_to_paragraph(aWhere - glyphs().begin());
        if (paragraph == iGlyphParagraphs.end() && paragraph != iGlyphParagraphs.begin() && aWhere <= (paragraph - 1)->glyph_end())
            --paragraph;
        if (paragraph != iGlyphParagraphs.end())
        {
            if (paragraph->glyph_begin() > aWhere)
                --paragraph;
            auto const textStart = paragraph->span.textFirst;
            auto const& clusters = aWhere->clusters;
            return std::make_pair(textStart + clusters.first, textStart + clusters.second);
        }
        return std::make_pair(iText.size(), iText.size());
    }

    std::optional<text_edit::glyph_lines::const_iterator> text_edit::next_line(std::optional<glyph_lines::const_iterator> const& aFrom) const
    {
        if (!aFrom)
            return {};
        auto const end = aFrom.value()->column().lines.cend();
        for (auto line = std::next(aFrom.value()); line != end; ++line)
            if (!hidden(line->paragraph()))
                return line;
        return {};
    }

    std::optional<text_edit::glyph_lines::const_iterator> text_edit::previous_line(std::optional<glyph_lines::const_iterator> const& aFrom) const
    {
        if (!aFrom)
            return {};
        auto const begin = aFrom.value()->column().lines.cbegin();
        for (auto line = aFrom.value(); line != begin;)
            if (!hidden((--line)->paragraph()))
                return line;
        return {};
    }

    void text_edit::refresh_paragraph(document_text::const_iterator aWhere, ptrdiff_t aDelta)
    {
        if (iUpdatingDocument)
            return;

        shape_paragraphs(aWhere, aDelta, aDelta == 0);

        refresh_columns(true); // (the other paragraphs' lines haven't changed)
    }

    void text_edit::shape_paragraphs(document_text::const_iterator aWhere, ptrdiff_t aDelta, bool aAll)
    {
        document_text::const_iterator first;
        document_text::const_iterator last;
        document_glyphs::const_iterator glyphsInsertPos;
        glyph_paragraphs::const_iterator glyphParagraphsInsertPos;

        std::ptrdiff_t charsInserted = 0;
        std::ptrdiff_t glyphsInserted = 0;

        if (aAll || iGlyphParagraphs.empty())
        {
            (void)aWhere;
            glyphs().clear();
            iGlyphParagraphs.clear();
            glyphs().reserve(iText.size() + iText.size() / 8); // (all at once, with some to spare for typing)
            first = iText.begin();
            last = iText.end();
            glyphsInsertPos = glyphs().end();
            glyphParagraphsInsertPos = iGlyphParagraphs.end();
        }
        else if (aDelta >= 0)
        {   
            auto const fromParagraph = character_to_paragraph(std::distance(iText.cbegin(), aWhere));
            first = std::next(iText.begin(), fromParagraph.paragraphSpan.textFirst);
            last = std::next(iText.begin(), fromParagraph.paragraphSpan.textLast + aDelta);
            glyphsInsertPos = glyphs().erase(
                std::next(glyphs().begin(), fromParagraph.paragraphSpan.glyphsFirst), 
                std::next(glyphs().begin(), fromParagraph.paragraphSpan.glyphsLast));
            glyphParagraphsInsertPos = iGlyphParagraphs.erase(std::next(iGlyphParagraphs.begin(), fromParagraph.paragraphIndex));
            charsInserted -= (fromParagraph.paragraphSpan.textLast - fromParagraph.paragraphSpan.textFirst);
            glyphsInserted -= (fromParagraph.paragraphSpan.glyphsLast - fromParagraph.paragraphSpan.glyphsFirst);
        }
        else // aDelta < 0
        {
            auto const fromParagraph = character_to_paragraph(std::distance(iText.cbegin(), aWhere));
            auto const toParagraph = character_to_paragraph(std::distance(iText.cbegin(), aWhere) + -aDelta);
            first = std::next(iText.begin(), fromParagraph.paragraphSpan.textFirst);
            last = std::next(iText.begin(), toParagraph.paragraphSpan.textLast + aDelta);
            glyphsInsertPos = glyphs().erase(
                std::next(glyphs().begin(), fromParagraph.paragraphSpan.glyphsFirst),
                std::next(glyphs().begin(), toParagraph.paragraphSpan.glyphsLast));
            glyphParagraphsInsertPos = iGlyphParagraphs.erase(
                std::next(iGlyphParagraphs.begin(), fromParagraph.paragraphIndex),
                std::next(iGlyphParagraphs.begin(), toParagraph.paragraphIndex + 1));
            charsInserted -= (toParagraph.paragraphSpan.textLast - fromParagraph.paragraphSpan.textFirst);
            glyphsInserted -= (toParagraph.paragraphSpan.glyphsLast - fromParagraph.paragraphSpan.glyphsFirst);
        }

        auto const firstParagraph = std::distance(iGlyphParagraphs.cbegin(), glyphParagraphsInsertPos);

        graphics_context gc{ *this, graphics_context::type::Unattached };

        if (password() && (!iPasswordBits || !iPasswordBits.value().showPassword.is_pressed()))
            gc.set_password(true, PasswordMask.value().empty() ? "\xE2\x97\x8F"_s : PasswordMask);

        auto nextParagraph = first;
        thread_local std::vector<std::u32string::difference_type> cachedColumnDelimiters;
        auto& columnDelimiters = cachedColumnDelimiters;
 
        auto fs = [this, &nextParagraph, &columnDelimiters](std::u32string::size_type aSourceIndex)
        {
            auto characterStyle = iStyleMap.find(std::next(nextParagraph, aSourceIndex)->style);
            std::size_t indexColumn = std::lower_bound(columnDelimiters.begin(), columnDelimiters.end(), 
                static_cast<std::u32string::difference_type>(aSourceIndex)) - columnDelimiters.begin();
            if (indexColumn > columns() - 1)
                indexColumn = columns() - 1;
            auto const& columnStyle = column_style(indexColumn);
            auto const& style =
                characterStyle != iStyleMap.end() ? **characterStyle :
                columnStyle.character().font() != std::nullopt ? columnStyle : iDefaultStyle;
            return style.character().font() != std::nullopt ? style.character().font().value() : font();
        };
        
        columnDelimiters.clear();
        std::size_t columnCount = 0;

        for (auto iterChar = first; iterChar != last; ++iterChar)
        {
            auto ch = iterChar->character;

            auto& column = iColumns[std::min(columnDelimiters.size(), iColumns.size() - 1)];

            if (ch == column.info.delimiter && columnDelimiters.size() + 1 < iColumns.size())
                columnDelimiters.push_back(std::distance(nextParagraph, iterChar));
            
            bool newParagraph = (ch == U'\n');
            
            if (newParagraph || iterChar == std::prev(last))
            {
                thread_local std::u32string paragraphBuffer;
                paragraphBuffer.assign(nextParagraph, std::next(iterChar));
                scoped_tab_stops sts{ gc, tab_stops() };
                auto gt = service<i_font_manager>().glyph_text_factory().to_glyph_text(gc, std::u32string_view{ paragraphBuffer.begin(), paragraphBuffer.end() }, fs, false);
                if (paragraphBuffer.find(ObjectReplacementCharacter) != std::u32string::npos ||
                    (iInlineObjects && iInlineObjects->has_previews(std::distance(iText.cbegin(), nextParagraph), std::distance(iText.cbegin(), std::next(iterChar)))))
                    inline_objects::lay_out(*this, gc, nextParagraph, gt, fs);
                if (gt.cbegin() != gt.cend())
                {
                    auto const paragraphGlyphs = glyphs().insert(glyphsInsertPos, gt.cbegin(), gt.cend());
                    glyphsInsertPos = std::next(paragraphGlyphs, gt.size());
                    for (auto& newGlyph : gt)
                        glyphs().glyph_font(newGlyph);
                    document_span const span{
                        std::distance(iText.cbegin(), nextParagraph),
                        std::distance(iText.cbegin(), std::next(iterChar)),
                        std::distance(glyphs().begin(), paragraphGlyphs),
                        std::distance(glyphs().begin(), std::next(paragraphGlyphs, gt.size())) };
                    auto const paragraph = iGlyphParagraphs.emplace(glyphParagraphsInsertPos, this, span);
                    paragraph->columnBreaks.assign(columnDelimiters.begin(), columnDelimiters.end());
                    // column breaks: text offsets of the delimiters -> glyph offsets (both relative to the paragraph)
                    std::size_t nextBreak = 0;
                    for (auto gi = paragraph->glyph_begin_index(); gi != paragraph->glyph_end_index() && nextBreak < paragraph->columnBreaks.size(); ++gi)
                        if (static_cast<document_glyphs::difference_type>(glyphs()[gi].clusters.first) == paragraph->columnBreaks[nextBreak])
                            paragraph->columnBreaks[nextBreak++] = gi - paragraph->glyph_begin_index();
                    for (; nextBreak < paragraph->columnBreaks.size(); ++nextBreak)
                        paragraph->columnBreaks[nextBreak] = paragraph->glyph_end_index() - paragraph->glyph_begin_index();
                    paragraph->lineBreaks.assign(gt.content().line_breaks().begin(), gt.content().line_breaks().end());
                    glyphParagraphsInsertPos = std::next(paragraph);
                    charsInserted += (paragraph->span.textLast - paragraph->span.textFirst);
                    glyphsInserted += (paragraph->span.glyphsLast - paragraph->span.glyphsFirst);
                }
                nextParagraph = std::next(iterChar);
                columnCount = std::max(columnCount, columnDelimiters.size() + 1);
                columnDelimiters.clear();
            }
        }

        for (auto paragraphToAdjust = std::next(iGlyphParagraphs.begin(), std::distance(iGlyphParagraphs.cbegin(), glyphParagraphsInsertPos)); 
            paragraphToAdjust != iGlyphParagraphs.end(); ++paragraphToAdjust)
        {
            auto& p = *paragraphToAdjust;
            p.span.textFirst += charsInserted;
            p.span.textLast += charsInserted;
            p.span.glyphsFirst += glyphsInserted;
            p.span.glyphsLast += glyphsInserted;
            p.heightMap.clear();
            p.ypos = 0.0;
        }

        align_tables(firstParagraph, std::distance(iGlyphParagraphs.cbegin(), glyphParagraphsInsertPos));

        iGlyphColumns.resize(std::max(columnCount, iGlyphColumns.size()), { this });
        for (auto& column : iGlyphColumns)
            column.lines.clear();

        if (iPasswordBits)
            iPasswordBits.value().showPassword.show(!iText.empty());
    }

    // lines up the columns of the tables that the given paragraphs (which have just been shaped) are in, or are next to: a tab
    // ends where the next column's cell starts
    void text_edit::align_tables(std::ptrdiff_t aFirstParagraph, std::ptrdiff_t aLastParagraph)
    {
        if (iColumns.size() > 1) // (the tabs may be column delimiters)
            return;
        auto const count = static_cast<std::ptrdiff_t>(iGlyphParagraphs.size());
        auto const row_of = [&](std::ptrdiff_t aParagraph) -> paragraph_style::table_row const*
        {
            auto const& paragraph = iGlyphParagraphs[aParagraph];
            if (paragraph.span.textFirst == paragraph.span.textLast)
                return nullptr;
            auto const existing = iStyleMap.find(iText[paragraph.span.textFirst].style);
            if (existing == iStyleMap.end())
                return nullptr;
            auto const& row = (**existing).paragraph().row();
            return row ? &*row : nullptr;
        };
        auto const is_tab = [](glyph_char const& aGlyph) { return is_whitespace(aGlyph) && aGlyph.value == U'\t'; };
        // calls aCell(column, first glyph, last glyph) for each of a row's cells; last is the tab after the cell, if there is one
        auto const for_each_cell = [&](glyph_paragraph const& aParagraph, auto const& aCell)
        {
            auto const begin = std::next(glyphs().begin(), aParagraph.span.glyphsFirst);
            auto end = std::next(glyphs().begin(), aParagraph.span.glyphsLast);
            if (end != begin && is_line_breaking_whitespace(*std::prev(end)))
                --end;
            std::size_t column = 0;
            for (auto first = begin;; ++first)
            {
                auto const last = std::find_if(first, end, is_tab);
                aCell(column++, first, last);
                if (last == end)
                    return column;
                first = last;
            }
        };
        auto const cell_width = [](auto aFirst, auto aLast) -> dimension
        {
            return aFirst != aLast ? static_cast<dimension>(std::prev(aLast)->cell[1].x) - aFirst->cell[0].x : 0.0;
        };

        aFirstParagraph = std::max<std::ptrdiff_t>(aFirstParagraph - 1, 0);
        aLastParagraph = std::min(aLastParagraph + 1, count);
        for (auto next = aFirstParagraph; next < aLastParagraph;)
        {
            auto const* const row = row_of(next);
            if (!row)
            {
                ++next;
                continue;
            }
            auto const same_table = [&](std::ptrdiff_t aParagraph)
            {
                auto const* const other = row_of(aParagraph);
                return other && other->table == row->table;
            };
            auto firstRow = next;
            while (firstRow > 0 && same_table(firstRow - 1))
                --firstRow;
            auto lastRow = next + 1;
            while (lastRow < count && same_table(lastRow))
                ++lastRow;
            next = lastRow;

            std::vector<dimension> widths;
            for (auto r = firstRow; r != lastRow; ++r)
            {
                std::vector<dimension> cells;
                for_each_cell(iGlyphParagraphs[r], [&](std::size_t, auto aFirst, auto aLast) { cells.push_back(std::ceil(cell_width(aFirst, aLast))); });
                if (cells.size() < 2) // (not one of the columns)
                    continue;
                widths.resize(std::max(widths.size(), cells.size()));
                for (std::size_t c = 0; c < cells.size(); ++c)
                    widths[c] = std::max(widths[c], cells[c]);
            }
            if (widths.empty())
                continue;
            auto const& defaultFont = iDefaultStyle.character().font() != std::nullopt ? iDefaultStyle.character().font().value() : font();
            auto const gap = std::ceil(defaultFont.height());
            std::vector<dimension> starts;
            dimension tableWidth = 0.0;
            for (auto const width : widths)
            {
                starts.push_back(tableWidth);
                tableWidth += width + gap;
            }
            tableWidth -= gap;

            for (auto r = firstRow; r != lastRow; ++r)
            {
                auto& paragraph = iGlyphParagraphs[r];
                // where each cell goes, relative to the first
                std::vector<dimension> positions;
                for_each_cell(paragraph, [&](std::size_t aColumn, auto aFirst, auto aLast)
                {
                    auto const spare = widths[std::min(aColumn, widths.size() - 1)] - cell_width(aFirst, aLast);
                    auto const columnAlignment = aColumn < row->columns.size() ? row->columns[aColumn] : neogfx::alignment::Left;
                    positions.push_back((aColumn < starts.size() ? starts[aColumn] : 0.0) + std::max(0.0, std::floor(
                        columnAlignment == neogfx::alignment::Right ? spare : columnAlignment == neogfx::alignment::Center ? spare / 2.0 : 0.0)));
                });
                bool const single = positions.size() < 2;
                auto const rowIndent = single ? 0.0 : positions[0];
                auto const rowWidth = single ? 0.0 : tableWidth;
                bool changed = (paragraph.rowIndent != rowIndent || paragraph.rowWidth != rowWidth);
                paragraph.rowIndent = rowIndent;
                paragraph.rowWidth = rowWidth;
                if (!single)
                {
                    auto const begin = std::next(glyphs().begin(), paragraph.span.glyphsFirst);
                    auto const end = std::next(glyphs().begin(), paragraph.span.glyphsLast);
                    auto const origin = begin->cell[0].x;
                    float shift = 0.0f;
                    std::size_t column = 0;
                    for (auto g = begin; g != end; ++g)
                    {
                        auto const previousShift = shift;
                        if (is_tab(*g))
                            shift = origin + static_cast<float>(positions[++column] - rowIndent) - g->cell[1].x;
                        if (previousShift == 0.0f && shift == 0.0f)
                            continue;
                        g->cell[0].x += previousShift;
                        g->cell[3].x += previousShift;
                        g->cell[1].x += shift;
                        g->cell[2].x += shift;
                        changed = true;
                    }
                }
                if (changed)
                    paragraph.laidOut = {};
            }
        }
    }

    void text_edit::refresh_columns(bool aReuseLines)
    {
        if (!aReuseLines)
            for (auto& paragraph : iGlyphParagraphs)
                paragraph.laidOut = {};
        iTextExtents = std::nullopt;
        update_scrollbar_visibility();
        if ((iCaps & text_edit_caps::LINES_MASK) == text_edit_caps::GrowLines)
            update_layout();
        update();
    }

    void text_edit::refresh_lines()
    {
#ifdef NEOGFX_DEBUG
        if (service<i_debug>().layout_item() == this)
            service<debug::logger>() << neolib::logger::severity::Debug << "text_edit::refresh_lines()" << std::endl;
#endif // NEOGFX_DEBUG

        try
        {
            iOutOfMemory = false;

            /* simple (naive) implementation just to get things moving... */
            for (auto& column : iGlyphColumns)
                column.lines.clear();
            
            // column widths: each column except the last is as wide as its widest segment (that is followed by a
            // column break, i.e. doesn't span the remaining columns); the last column takes the remaining width
            if (iColumns.size() > 1)
            {
                for (auto& c : iColumns)
                    c.width = 0.0;
                for (auto const& paragraph : iGlyphParagraphs)
                {
                    for (std::size_t ci = 0; ci < paragraph.columnBreaks.size() && ci + 1 < iColumns.size(); ++ci)
                    {
                        auto const segment = column_glyph_span(paragraph, ci);
                        dimension segmentWidth = 0.0;
                        std::optional<coordinate> lineStartX;
                        for (auto gi = segment.first; gi != segment.second; ++gi)
                        {
                            auto const& g = glyphs()[gi];
                            if (is_line_breaking_whitespace(g))
                            {
                                lineStartX = std::nullopt;
                                continue;
                            }
                            if (!lineStartX)
                                lineStartX = g.cell[0].x;
                            segmentWidth = std::max<dimension>(segmentWidth, g.cell[1].x - lineStartX.value());
                        }
                        auto& c = iColumns[ci];
                        c.width = std::max(c.width, std::ceil(segmentWidth) + c.info.padding.size().cx);
                    }
                }
                for (std::size_t ci = 0; ci + 1 < iColumns.size(); ++ci)
                {
                    auto& c = iColumns[ci];
                    if (c.info.minWidth)
                        c.width = std::max(c.width, c.info.minWidth.value());
                    if (c.info.maxWidth)
                        c.width = std::min(c.width, c.info.maxWidth.value());
                }
            }

            auto availableRect = page_rect();
            availableRect.deflate(iColumns[0].info.padding);
            dimension availableWidth = availableRect.width(); // the whole page; each column narrows this (see below)
            dimension availableHeight = column_rect(0).height();
            bool showVerticalScrollbar = false;
            bool showHorizontalScrollbar = false;

            iTextExtents = size{};
            
            // (found once: they don't change during layout and aren't cheap to find for every paragraph)
            std::vector<rect> columnRects;
            for (std::size_t ci = 0; ci < iGlyphColumns.size(); ++ci)
                columnRects.push_back(column_rect(ci));

            std::uint32_t pass = 1;
            dimension yposParagraph = 0.0;
            dimension previousMarginBottom = 0.0;

            for (auto iterParagraph = iGlyphParagraphs.begin(); iterParagraph != iGlyphParagraphs.end();)
            {
                auto& paragraph = *iterParagraph;

                paragraph.ypos = yposParagraph;
                dimension yColumn = 0.0;
                dimension marginBottom = 0.0;

                for (auto& column : iGlyphColumns)
                {
                    dimension yLine = 0.0;

                    auto const columnIndex = std::distance(&iGlyphColumns[0], &column);
                    auto& lines = column.lines;

                    // this paragraph's segment for this column; its last segment spans any remaining columns
                    auto const segmentIndex = static_cast<std::size_t>(columnIndex);
                    if (segmentIndex > paragraph.columnBreaks.size())
                        continue;
                    bool const spansRemainingColumns = (segmentIndex == paragraph.columnBreaks.size());
                    auto const segment = column_glyph_span(paragraph, segmentIndex);
                    auto const columnOffsetX = columnRects[segmentIndex].x - columnRects[0].x;
                    dimension const columnAvailableWidth = spansRemainingColumns ?
                        std::max(0.0, availableWidth - columnOffsetX) : columnRects[segmentIndex].width();

                    // a paragraph that hasn't changed since it was last this wide has the same lines (the last paragraph is laid out
                    // differently, and columns' widths depend on other paragraphs)
                    auto const firstLine = lines.size();
                    auto const previousExtent = std::exchange(iTextExtents->cx, 0.0);
                    // hidden paragraphs keep their lines (so that positions can still be found) but have no height
                    auto const hide = [&]()
                    {
                        if (!hidden(paragraph))
                            return;
                        for (auto line = std::next(lines.begin(), firstLine); line != lines.end(); ++line)
                        {
                            line->offset.y = 0.0;
                            line->extents.cy = 0.0;
                        }
                        iTextExtents->cx = previousExtent;
                        marginBottom = previousMarginBottom;
                        yColumn = 0.0;
                    };
                    bool const reusable = (iGlyphColumns.size() == 1 && std::next(iterParagraph) != iGlyphParagraphs.end());
                    if (reusable)
                    {
                        auto const laidOut = std::find_if(paragraph.laidOut.begin(), paragraph.laidOut.end(), 
                            [&](auto const& l) { return l.width == columnAvailableWidth; });
                        if (laidOut != paragraph.laidOut.end())
                        {
                            auto const leading = std::max(previousMarginBottom, laidOut->marginTop);
                            auto const paragraphIndex = static_cast<std::size_t>(std::distance(iGlyphParagraphs.begin(), iterParagraph));
                            for (auto const& line : laidOut->lines)
                            {
                                lines.push_back(line);
                                lines.back().paragraphIndex = paragraphIndex;
                                lines.back().offset.y += (leading - laidOut->leading);
                            }
                            iTextExtents->cx = std::max(previousExtent, laidOut->extent);
                            marginBottom = laidOut->marginBottom;
                            yColumn = laidOut->height + (leading - laidOut->leading);
                            hide();
                            continue;
                        }
                    }

                    thread_local std::vector<std::pair<document_glyphs::difference_type, document_glyphs::difference_type>> paragraphLines;
                    paragraphLines.clear();

                    // todo: line segments to correct column

                    glyph_text::size_type lastBreak = 0;
                    for (auto lineBreak : paragraph.lineBreaks)
                    {
                        paragraphLines.emplace_back(lastBreak + paragraph.span.glyphsFirst, lineBreak + paragraph.span.glyphsFirst);
                        lastBreak = lineBreak + 1;
                    }
                    paragraphLines.emplace_back(lastBreak + paragraph.span.glyphsFirst, paragraph.span.glyphsLast);
                    if (paragraphLines.back().first != paragraphLines.back().second &&
                        is_line_breaking_whitespace(glyphs().back()) && std::next(iterParagraph) == iGlyphParagraphs.end())
                        paragraphLines.emplace_back(paragraph.span.glyphsLast, paragraph.span.glyphsLast);

                    if (!paragraph.columnBreaks.empty())
                    {
                        // clip the paragraph's lines to this column's segment
                        std::size_t kept = 0;
                        for (auto paragraphLine : paragraphLines)
                        {
                            if (paragraphLine.first == paragraphLine.second) // empty line
                            {
                                if (paragraphLine.first < segment.first || paragraphLine.first > segment.second)
                                    continue;
                            }
                            else
                            {
                                paragraphLine.first = std::max(paragraphLine.first, segment.first);
                                paragraphLine.second = std::min(paragraphLine.second, segment.second);
                                if (paragraphLine.first >= paragraphLine.second)
                                    continue;
                            }
                            paragraphLines[kept++] = paragraphLine;
                        }
                        paragraphLines.resize(kept);
                        if (paragraphLines.empty())
                            paragraphLines.emplace_back(segment.first, segment.first);
                    }

                    auto const& paragraphStyle = glyph_style(paragraph.glyph_begin(), iColumns[columnIndex]);

                    // a line is also tall enough for the descent of any inline objects (math, images)
                    auto const line_height = [&](auto aFirst, auto aLast, auto const& aAlignment) -> float
                    {
                        float result = aAlignment.yExtent;
                        if (!iInlineObjects)
                            return result;
                        for (auto g = aFirst; g != aLast; ++g)
                            if (is_inline_object(*g))
                                if (auto const object = inline_objects::object_shown_at(*this, paragraph.span.textFirst + g->clusters.first))
                                    if (auto const* m = iInlineObjects->cached_metrics(*object, glyphs().glyph_font(*g), paragraph.span.textFirst + g->clusters.first))
                                        result = std::max(result, aAlignment.baseline + static_cast<float>(m->descent));
                        return result;
                    };

                    // left and right margins and padding indent the paragraph (lists, block quotes); a list item's marker hangs into the left
                    auto const paragraphPadding = paragraphStyle.paragraph().padding() ? paragraphStyle.paragraph().padding().value() : neogfx::padding{};
                    auto const paragraphMargin = paragraphStyle.paragraph().margin() ? paragraphStyle.paragraph().margin().value() : neogfx::margin{};
                    dimension const indentLeft = std::max(0.0, paragraphMargin.left + paragraphPadding.left);
                    dimension const indentRight = std::max(0.0, paragraphMargin.right + paragraphPadding.right);
                    dimension const lineAvailableWidth = std::max(0.0, columnAvailableWidth - indentLeft - indentRight);
                    dimension hangingIndent = 0.0;
                    if (segmentIndex == 0 && indentLeft > 0.0)
                    {
                        auto is_list_marker = [&](glyph_char const& aGlyph)
                        {
                            auto const textIndex = static_cast<std::size_t>(paragraph.span.textFirst + aGlyph.clusters.first);
                            if (textIndex >= iText.size() || iText[textIndex].tag == neolib::invalid_cookie<tag_cookie>)
                                return false;
                            auto const existing = iTagMap.find(iText[textIndex].tag);
                            return existing != iTagMap.end() && (**existing).ttid() == list_marker_ttid();
                        };
                        for (auto g = std::next(glyphs().begin(), paragraph.span.glyphsFirst); g != std::next(glyphs().begin(), paragraph.span.glyphsLast) && is_list_marker(*g); ++g)
                            hangingIndent += g->cell_extents().x;
                        hangingIndent = std::min(hangingIndent, indentLeft);
                    }
                    auto const hang = [&](auto aLineStart) -> dimension
                    {
                        return (aLineStart - glyphs().begin() == paragraph.span.glyphsFirst) ? hangingIndent - paragraph.rowIndent : 0.0;
                    };
                    auto const line_x = [&](auto aLineStart, auto aLineEnd, dimension aLineWidth) -> dimension
                    {
                        dimension const width = lineAvailableWidth + hang(aLineStart);
                        if (paragraph.rowWidth > 0.0) // a table's rows are aligned as one
                            aLineWidth = std::clamp(paragraph.rowWidth - paragraph.rowIndent, aLineWidth, std::max(aLineWidth, width));
                        dimension result = indentLeft - hang(aLineStart);
                        auto const textDirection = glyph_text_direction(aLineStart, aLineEnd);
                        auto const paragraphAlignment = paragraphStyle.paragraph().alignment().as_std_optional().value_or(alignment());
                        if (((paragraphAlignment & neogfx::alignment::Horizontal) == neogfx::alignment::Left && textDirection == text_direction::RTL) ||
                            ((paragraphAlignment & neogfx::alignment::Horizontal) == neogfx::alignment::Right && textDirection == text_direction::LTR))
                            result += (width - aLineWidth);
                        else if ((paragraphAlignment & neogfx::alignment::Horizontal) == neogfx::alignment::Center)
                            result += std::ceil(std::max(width - aLineWidth, 0.0) / 2.0);
                        return result;
                    };
                    auto const line_extent_x = [&](auto aLineStart, dimension aLineWidth) -> dimension
                    {
                        return columnOffsetX + indentLeft - hang(aLineStart) + aLineWidth + indentRight;
                    };

                    // small text: a line shorter than the default font takes the default font's height and is centered in it
                    dimension const minimumLineHeight = paragraphStyle.paragraph().center_small_text().as_std_optional().value_or(false) ? font().height() : 0.0;
                    auto const line_inset = [&](size const& aLineExtents) -> dimension
                    {
                        return std::max(0.0, std::floor((minimumLineHeight - aLineExtents.cy) / 2.0));
                    };

                    // where paragraphs meet, the larger of their margins separates them (CSS margin collapsing)
                    yLine += std::max(previousMarginBottom, paragraphMargin.top);
                    marginBottom = std::max(marginBottom, paragraphMargin.bottom);

                    if (paragraphStyle.paragraph().padding())
                        yLine += paragraphStyle.paragraph().padding().value().top;

                    bool first = true;

                    for (auto const& paragraphLine : paragraphLines)
                    {
                        auto const paragraphLineStart = std::next(glyphs().begin(), paragraphLine.first);
                        auto const paragraphLineEnd = std::next(glyphs().begin(), paragraphLine.second);

                        if (!first)
                        {
                            if (paragraphStyle.paragraph().line_spacing())
                                yLine += paragraphStyle.paragraph().line_spacing().value();
                        }
                        else
                            first = false;

                        if (paragraphLineStart == paragraphLineEnd || is_line_breaking_whitespace(*paragraphLineStart))
                        {
                            auto lineStart = paragraphLineStart;
                            auto lineEnd = (paragraphLineStart == paragraphLineEnd || !is_line_breaking_whitespace(*paragraphLineStart)) ? 
                                paragraphLineEnd : paragraphLineStart;

                            auto const alignBaselinesResult = glyphs().align_baselines(lineStart, lineEnd, true);

                            glyph_char::cluster_range clusters{
                                static_cast<glyph_char::cluster_index>(from_glyph(lineStart).first),
                                static_cast<glyph_char::cluster_index>(from_glyph(lineEnd).second) };
                            if (alignBaselinesResult.clusters)
                            {
                                clusters.first = std::min(clusters.first, alignBaselinesResult.clusters.value().first + static_cast<glyph_char::cluster_index>(paragraph.span.textFirst));
                                clusters.second = std::max(clusters.second, alignBaselinesResult.clusters.value().second + static_cast<glyph_char::cluster_index>(paragraph.span.textFirst));
                            }
                            auto textLineStart = static_cast<position_type>(clusters.first) - paragraph.span.textFirst;
                            auto textLineEnd = static_cast<position_type>(clusters.second) - paragraph.span.textFirst;
                            if (lineStart != lineEnd && std::prev(lineEnd)->clusters.first < lineStart->clusters.first) // RTL
                                textLineStart = std::prev(lineEnd)->clusters.first;

                            document_span const span{
                                textLineStart,
                                textLineEnd,
                                lineStart - glyphs().begin() - paragraph.span.glyphsFirst,
                                lineEnd - glyphs().begin() - paragraph.span.glyphsFirst };

                            size const lineExtents{
                                    lineEnd != lineStart ? (lineEnd - 1)->cell[1].x - (lineStart)->cell[0].x : 0.0f,
                                    line_height(lineStart, lineEnd, alignBaselinesResult) };

                            dimension const xLine = line_x(lineStart, lineEnd, lineExtents.cx);

                            lines.emplace_back(
                                this,
                                std::distance(iGlyphParagraphs.begin(), iterParagraph),
                                column.index(),
                                span,
                                point{ xLine, yLine + line_inset(lineExtents) },
                                lineExtents,
                                alignBaselinesResult.majorFont,
                                alignBaselinesResult.baseline);

                            yLine += std::max(lines.back().extents.cy, minimumLineHeight);
                            iTextExtents->cx = std::max(iTextExtents->cx, line_extent_x(lineStart, lines.back().extents.cx));
                        }
                        else if (WordWrap && availableWidth > 0.0 && // (no width yet: don't make a line of every character)
                            static_cast<coordinate>((paragraphLineEnd - 1)->cell[0].x) + static_cast<coordinate>((paragraphLineEnd - 1)->cell_extents().x) - 
                            static_cast<coordinate>(paragraphLineStart->cell[0].x) > lineAvailableWidth + hang(paragraphLineStart))
                        {
                            auto add_line = [&](auto first, auto last)
                            {
                                if (last != first && is_line_breaking_whitespace(*(last - 1)))
                                    --last;

                                auto const alignBaselinesResult = glyphs().align_baselines(first, last, true);

                                glyph_char::cluster_range clusters{
                                    static_cast<glyph_char::cluster_index>(from_glyph(first).first),
                                    static_cast<glyph_char::cluster_index>(from_glyph(last).second) };
                                if (alignBaselinesResult.clusters)
                                {
                                    clusters.first = std::min(clusters.first, alignBaselinesResult.clusters.value().first + static_cast<glyph_char::cluster_index>(paragraph.span.textFirst));
                                    clusters.second = std::max(clusters.second, alignBaselinesResult.clusters.value().second + static_cast<glyph_char::cluster_index>(paragraph.span.textFirst));
                                }
                                auto textLineStart = static_cast<position_type>(clusters.first) - paragraph.span.textFirst;
                                auto textLineEnd = static_cast<position_type>(clusters.second) - paragraph.span.textFirst;
                                if (first != last && std::prev(last)->clusters.first < first->clusters.first) // RTL
                                    textLineStart = std::prev(last)->clusters.first;

                                document_span const span{
                                    textLineStart,
                                    textLineEnd,
                                    first - glyphs().begin() - paragraph.span.glyphsFirst,
                                    last - glyphs().begin() - paragraph.span.glyphsFirst };

                                size const lineExtents{
                                    last != first ? (last - 1)->cell[1].x - (first)->cell[0].x : 0.0f,
                                    line_height(first, last, alignBaselinesResult) };

                                dimension const xLine = line_x(first, last, lineExtents.cx);

                                lines.emplace_back(
                                    this,
                                    std::distance(iGlyphParagraphs.begin(), iterParagraph),
                                    column.index(),
                                    span,
                                    point{ xLine, yLine + line_inset(lineExtents) },
                                    lineExtents,
                                    alignBaselinesResult.majorFont,
                                    alignBaselinesResult.baseline);

                                yLine += std::max(lines.back().extents.cy, minimumLineHeight);
                                iTextExtents->cx = std::max(iTextExtents->cx, line_extent_x(first, lines.back().extents.cx));
                            };

                            if (glyph_text_direction(paragraphLineStart, paragraphLineEnd) == text_direction::LTR)
                            {
                                auto next = paragraphLineStart;
                                auto lineStart = next;
                                auto lineEnd = paragraphLineEnd;
                                coordinate offset = (lineEnd != lineStart ? lineStart->cell[0].x + hang(lineStart) : 0.0);
                                while (next != paragraphLineEnd)
                                {
                                    glyph_char const key{ {}, {}, {}, {}, {}, quadf_2d{ vec2{ offset + lineAvailableWidth, 0.0 }.as<float>(), vec2{offset + lineAvailableWidth, 0.0}.as<float>()}, {}};
                                    auto split = std::lower_bound(next, paragraphLineEnd, key, [](auto const& lhs, auto const& rhs) { return lhs.cell[0].x < rhs.cell[0].x; });
                                    if (split != next)
                                    {
                                        if (split != paragraphLineEnd)
                                            --split;
                                        else
                                        {
                                            auto const& previousChar = *(split - 1);
                                            auto const xPrevious = static_cast<coordinate>(previousChar.cell[0].x);
                                            auto const cxPrevious = static_cast<coordinate>(previousChar.cell_extents().x);
                                            if (xPrevious + cxPrevious >= offset + lineAvailableWidth)
                                                --split;
                                        }
                                    }
                                    if (split == next)
                                        ++split;
                                    if (split != paragraphLineEnd)
                                    {
                                        auto wordBreak = word_break(lineStart, split, paragraphLineEnd);
                                        if (wordBreak.first != wordBreak.second && is_inline_object(*wordBreak.first))
                                            wordBreak.second = wordBreak.first; // an object starts the next line rather than being the break's space
                                        if (wordBreak.first != lineStart)
                                        {
                                            lineEnd = wordBreak.first;
                                            next = wordBreak.second;
                                        }
                                        else
                                            next = lineEnd = split;
                                    }
                                    else
                                        next = paragraphLineEnd;
                                    add_line(lineStart, lineEnd);
                                    lineStart = next;
                                    if (lineStart != paragraphLineEnd)
                                        offset = lineStart->cell[0].x;
                                    lineEnd = paragraphLineEnd;
                                }
                            }
                            else // RTL
                            {
                                auto next = std::reverse_iterator{ paragraphLineEnd };
                                auto lineStart = next;
                                auto lineEnd = std::reverse_iterator{ paragraphLineStart };
                                coordinate const rightmost = (lineEnd != lineStart ? lineStart->cell[1].x : 0.0);
                                coordinate offset = rightmost;
                                while (next != std::reverse_iterator{ paragraphLineStart })
                                {
                                    glyph_char const key{ {}, {}, {}, {}, {}, quadf_2d{ vec2{ offset - lineAvailableWidth, 0.0 }.as<float>() }, {}};
                                    auto split = std::lower_bound(next, std::reverse_iterator{ paragraphLineStart }, key, [=](auto const& lhs, auto const& rhs) { return offset - lhs.cell[0].x < offset - rhs.cell[0].x; });
                                    if (split != next && (split != std::reverse_iterator{ paragraphLineStart } || static_cast<coordinate>((split - 1)->cell[0].x) + static_cast<coordinate>((split - 1)->cell_extents().x) >= rightmost - offset + lineAvailableWidth))
                                        --split;
                                    if (split == next)
                                        ++split;
                                    if (split != std::reverse_iterator{ paragraphLineStart })
                                    {
                                        auto wordBreak = word_break(lineStart, split, std::reverse_iterator{ paragraphLineStart });
                                        if (wordBreak.first != wordBreak.second && is_inline_object(*wordBreak.first))
                                            wordBreak.second = wordBreak.first; // an object starts the next line rather than being the break's space
                                        if (wordBreak.first != lineStart)
                                        {
                                            lineEnd = wordBreak.first;
                                            next = wordBreak.second;
                                        }
                                        else
                                            next = lineEnd = split;
                                    }
                                    else
                                        next = std::reverse_iterator{ paragraphLineStart };
                                    add_line(lineEnd.base(), lineStart.base());
                                    lineStart = next;
                                    if (lineStart != std::reverse_iterator{ paragraphLineStart })
                                        offset = lineStart->cell[1].x;
                                    lineEnd = std::reverse_iterator{ paragraphLineStart };
                                }
                            }
                        }
                        else
                        {
                            auto lineStart = paragraphLineStart;
                            auto lineEnd = paragraphLineEnd;
                            if (lineEnd != lineStart && is_line_breaking_whitespace(*(lineEnd - 1)))
                                --lineEnd;

                            auto const alignBaselinesResult = glyphs().align_baselines(lineStart, lineEnd, true);

                            glyph_char::cluster_range clusters{
                                static_cast<glyph_char::cluster_index>(from_glyph(lineStart).first),
                                static_cast<glyph_char::cluster_index>(from_glyph(lineEnd).second) };
                            if (alignBaselinesResult.clusters)
                            {
                                clusters.first = std::min(clusters.first, alignBaselinesResult.clusters.value().first + static_cast<glyph_char::cluster_index>(paragraph.span.textFirst));
                                clusters.second = std::max(clusters.second, alignBaselinesResult.clusters.value().second + static_cast<glyph_char::cluster_index>(paragraph.span.textFirst));
                            }
                            auto textLineStart = static_cast<position_type>(clusters.first) - paragraph.span.textFirst;
                            auto textLineEnd = static_cast<position_type>(clusters.second) - paragraph.span.textFirst;
                            if (lineEnd != lineStart && std::prev(lineEnd)->clusters.first < lineStart->clusters.first) // RTL
                                textLineStart = std::prev(lineEnd)->clusters.first;
                            
                            document_span const span{
                                textLineStart,
                                textLineEnd,
                                lineStart - glyphs().begin() - paragraph.span.glyphsFirst,
                                lineEnd - glyphs().begin() - paragraph.span.glyphsFirst };

                            size const lineExtents{
                                    lineEnd != lineStart ? (lineEnd - 1)->cell[1].x - (lineStart)->cell[0].x : 0.0f,
                                    line_height(lineStart, lineEnd, alignBaselinesResult) };

                            dimension const xLine = line_x(lineStart, lineEnd, lineExtents.cx);

                            lines.emplace_back(
                                this,
                                std::distance(iGlyphParagraphs.begin(), iterParagraph),
                                column.index(),
                                span,
                                point{ xLine, yLine + line_inset(lineExtents) },
                                lineExtents,
                                alignBaselinesResult.majorFont,
                                alignBaselinesResult.baseline);
                            
                            yLine += std::max(lines.back().extents.cy, minimumLineHeight);
                            iTextExtents->cx = std::max(iTextExtents->cx, line_extent_x(lineStart, lines.back().extents.cx));
                        }
                    }

                    if (paragraphStyle.paragraph().padding())
                        yLine += paragraphStyle.paragraph().padding().value().bottom;
                    if (std::next(iterParagraph) == iGlyphParagraphs.end())
                        yLine += paragraphMargin.bottom; // nothing after it to collapse with

                    if (reusable)
                    {
                        std::swap(paragraph.laidOut[0], paragraph.laidOut[1]);
                        paragraph.laidOut[0] = { columnAvailableWidth, paragraphMargin.top, paragraphMargin.bottom, 
                            std::max(previousMarginBottom, paragraphMargin.top), yLine, iTextExtents->cx, { std::next(lines.begin(), firstLine), lines.end() } };
                    }
                    iTextExtents->cx = std::max(iTextExtents->cx, previousExtent);

                    yColumn = std::max(yColumn, yLine);
                    hide();
                }

                previousMarginBottom = marginBottom;
                yposParagraph += yColumn;
                iTextExtents->cy = std::max(iTextExtents->cy, yposParagraph);

                auto next_pass = [&]()
                    {
                        if (pass <= 3)
                        {
                            for (auto& c : iGlyphColumns)
                                c.lines.clear();
                            yposParagraph = 0.0;
                            previousMarginBottom = 0.0;
                            iTextExtents = size{};
                            iterParagraph = iGlyphParagraphs.begin();
                            ++pass;
                        }
                    };
                switch (pass)
                {
                case 1:
                case 3:
                    if (!has_page_rect() && !vertical_scrollbar().visible() && !showVerticalScrollbar && iTextExtents->cy > availableHeight)
                    {
                        showVerticalScrollbar = true;
                        availableWidth -= vertical_scrollbar().width();
                        next_pass();
                    }
                    else if (++iterParagraph == iGlyphParagraphs.end() && pass == 1)
                        next_pass();
                    break;
                case 2:
                    if (!horizontal_scrollbar().visible() && !showHorizontalScrollbar && iTextExtents->cx > availableWidth)
                    {
                        showHorizontalScrollbar = true;
                        availableHeight -= horizontal_scrollbar().width();
                        next_pass();
                    }
                    else if (++iterParagraph == iGlyphParagraphs.end())
                        next_pass();
                    break;
                case 4:
                    ++iterParagraph;
                    break;
                }
            }

            if (iTextExtents->cy < client_rect(false).cy)
            {
                auto const space = client_rect(false).cy - iTextExtents->cy;
                auto const defaultAlignment = default_style().paragraph().alignment().as_std_optional().value_or(alignment());
                auto const adjust =
                    ((defaultAlignment & neogfx::alignment::Vertical) == neogfx::alignment::Bottom) ? space :
                    ((defaultAlignment & neogfx::alignment::Vertical) == neogfx::alignment::VCenter) ? std::floor(space / 2.0) : 0.0;
                if (adjust != 0.0)
                    for (auto& paragraph : iGlyphParagraphs)
                        paragraph.ypos += adjust;
            }
        }
        catch (std::bad_alloc)
        {
            for (auto& paragraph : iGlyphParagraphs)
            {
                paragraph.ypos = 0.0;
                for (auto& column : iGlyphColumns)
                    column.lines.clear();
            }
            iOutOfMemory = true;
        }
    }

    void text_edit::animate()
    {
        if (neolib::service<neolib::i_power>().green_mode_active() && !iHasAnimations)
            return;
        if (iHasAnimations)
            update();
        if (has_focus())
            update_cursor();
    }

    void text_edit::update_cursor()
    {
        update(cursor_rect());
    }

    void text_edit::make_cursor_visible(bool aForcePreviewScroll)
    {
        scoped_units su{ *this, units::Pixels };
        auto const cgp = cursor_glyph_position();
        auto const gp = glyph_position(cgp, true);
        make_visible(gp, aForcePreviewScroll ? 
            point{ std::ceil(std::min(client_rect(false).width() / 3.0, 200.0)), 0.0 } : 
            point{});
    }

    void text_edit::make_visible(position_info const& aGlyphPosition, point const& aPreview)
    {
        scoped_units su{ *this, units::Pixels };
        auto extents = (aGlyphPosition.paragraph != iGlyphParagraphs.end() && 
            aGlyphPosition.column != iGlyphColumns.end() && 
            aGlyphPosition.line != aGlyphPosition.column.value()->lines.end() ?
                size{ aGlyphPosition.glyph != aGlyphPosition.lineEnd.value() ? aGlyphPosition.glyph.value()->cell_extents().x : 0.0, aGlyphPosition.line.value()->extents.cy } :
                size{ 0.0, font().height() });
        auto position = aGlyphPosition.pos;
        position.x += column_rect(aGlyphPosition.column_index()).x - column_rect(0).x;
        auto const& internalPadding = padding();
        auto const& colulmnPadding = column(0).padding; ///< todo: other columns?
        auto const& totalPadding = internalPadding + colulmnPadding;
        extents.cy = std::min(extents.cy, vertical_scrollbar().page());
        if (position.y < vertical_scrollbar().position())
            vertical_scrollbar().set_position(position.y);
        else if (position.y + extents.cy + totalPadding.size().cy > vertical_scrollbar().position() + vertical_scrollbar().page())
            vertical_scrollbar().set_position(position.y + extents.cy - vertical_scrollbar().page() + totalPadding.size().cy );
        if (position.x < horizontal_scrollbar().position() + aPreview.x)
            horizontal_scrollbar().set_position(position.x - aPreview.x);
        else if (position.x + extents.cx + totalPadding.size().cx > horizontal_scrollbar().position() + horizontal_scrollbar().page() - aPreview.x)
            horizontal_scrollbar().set_position(position.x + extents.cx + aPreview.x - horizontal_scrollbar().page() + totalPadding.size().cx);
    }

    text_edit::style text_edit::glyph_style(document_glyphs::const_iterator aGlyph, const document_column& aColumn) const
    {
        return character_style_at(iText.empty() ? 0u : from_glyph(aGlyph).first, aColumn);
    }

    text_edit::style text_edit::character_style_at(document_text::size_type aCharacter, const document_column& aColumn) const
    {
        style result = iDefaultStyle;
        result.merge(column_style(aColumn.info));
        result.character().set_paper_color();
        if (iText.empty())
            return result;
        auto characterIndex = aCharacter;
        if (characterIndex == iText.size())
            --characterIndex;
        auto const existingCharacterStyleCookie = iText[characterIndex].style;
        auto const existingCharacterStyle = iStyleMap.find(existingCharacterStyleCookie);
        if (existingCharacterStyle != iStyleMap.end())
            result.merge(**existingCharacterStyle);
        return result;
    }

    void text_edit::draw_glyphs(i_graphics_context& aGc, const point& aPosition, const glyph_column& aColumn, glyph_lines::const_iterator aLine) const
    {
        auto lineStart = aLine->glyph_begin();
        auto lineEnd = aLine->glyph_end();

        if (lineStart == lineEnd)
            return;

        if (is_line_breaking_whitespace(*(lineEnd - 1)))
            --lineEnd;

        auto documentGlyph = lineStart;

        glyph_text lineGlyphs{ font(), lineStart, lineEnd };
        lineGlyphs.content().align_baselines();

        auto const columnRect = column_rect(aColumn.index());
        auto const clientRect = client_rect();
        optional_text_format textAppearance;
        point const lineOrigin = lineStart->cell[0];
        point const textPos = aPosition - lineOrigin;
        auto segmentStart = lineGlyphs.cbegin();

        bool hasAnimations = false;

        for (auto segmentGlyph = segmentStart; segmentGlyph != lineGlyphs.cend(); ++segmentGlyph, ++documentGlyph)
        {
            bool selected = false;
            if (cursor().position() != cursor().anchor())
            {
                auto const gp = from_glyph(documentGlyph);
                selected = (static_cast<cursor::position_type>(gp.second) > std::min(cursor().position(), cursor().anchor()) && 
                    static_cast<cursor::position_type>(gp.first) < std::max(cursor().position(), cursor().anchor()));
            }
            auto const& style = glyph_style(documentGlyph, iColumns[aColumn.index()]);
            auto const& glyphColor = with_bounding_box(style.character().glyph_color() == neolib::none ?
                style.character().text_color() != neolib::none ?
                    with_bounding_box(style.character().text_color(), columnRect) :
                    default_text_color() : 
                style.character().glyph_color(), clientRect, true);
            auto const& nextTextAppearance = !selected ?
                text_format{
                    glyphColor,
                    style.character().paper_color() != neolib::none ? optional_text_color{ neogfx::text_color{ style.character().paper_color() } } : optional_text_color{},
                    style.character().text_effect(),
                    style.character().text_animation() }.with_smart_underline(style.character().smart_underline()).with_emoji_ignored(style.character().ignore_emoji()) :
                text_format{
                    has_focus() ? service<i_app>().current_style().palette().color(color_role::SelectedText) : glyphColor,
                    has_focus() ? service<i_app>().current_style().palette().color(color_role::Selection) : service<i_app>().current_style().palette().color(color_role::Selection).with_alpha(64) };
            if (textAppearance && textAppearance.value() != nextTextAppearance)
            {
                hasAnimations = hasAnimations || textAppearance.value().animation().has_value();
                aGc.draw_glyph_text(textPos, lineGlyphs, segmentStart, segmentGlyph, textAppearance.value());
                segmentStart = segmentGlyph;
            }
            textAppearance = nextTextAppearance;
        }
        if (segmentStart != lineGlyphs.cend())
        {
            hasAnimations = hasAnimations || textAppearance.value().animation().has_value();
            aGc.draw_glyph_text(textPos, lineGlyphs, segmentStart, lineGlyphs.cend(), textAppearance.value());
        }

        if (iInlineObjects)
        {
            // inline objects (math, images) are painted over their glyphs' cells, on the line's baseline
            auto objectGlyph = lineStart;
            for (auto g = lineGlyphs.cbegin(); g != lineGlyphs.cend(); ++g, ++objectGlyph)
            {
                if (!is_inline_object(*g))
                    continue;
                auto const textPosition = from_glyph(objectGlyph);
                auto const object = inline_objects::object_shown_at(*this, textPosition.first);
                if (!object)
                    continue;
                bool const selected = cursor().position() != cursor().anchor() && has_focus() &&
                    static_cast<cursor::position_type>(textPosition.second) > std::min(cursor().position(), cursor().anchor()) &&
                    static_cast<cursor::position_type>(textPosition.first) < std::max(cursor().position(), cursor().anchor());
                auto const& style = glyph_style(objectGlyph, iColumns[aColumn.index()]);
                color_or_gradient const ink = selected ?
                    color_or_gradient{ service<i_app>().current_style().palette().color(color_role::SelectedText) } :
                    style.character().text_color() != neolib::none ? style.character().text_color() : color_or_gradient{ default_text_color() };
                // the paragraph's line area: aPosition is the line's position, which includes its indent and alignment
                auto const& paragraph = style.paragraph();
                auto const indentLeft = (paragraph.margin() ? paragraph.margin()->left : 0.0) + (paragraph.padding() ? paragraph.padding()->left : 0.0);
                auto const indentRight = (paragraph.margin() ? paragraph.margin()->right : 0.0) + (paragraph.padding() ? paragraph.padding()->right : 0.0);
                auto const columnLeft = aPosition.x - aLine->xpos();
                iInlineObjects->draw(aGc, *object, glyphs().glyph_font(*objectGlyph),
                    point{ textPos.x + g->cell[0].x, aPosition.y + aLine->baseline }, ink,
                    columnLeft + indentLeft, columnLeft + column_rect(aColumn.index()).width() - indentRight, textPosition.first);
            }
        }

        if (hasAnimations)
            iHasAnimations = true;
    }

    void text_edit::draw_cursor(i_graphics_context& aGc) const
    {
        auto elapsedTime_ms = (neolib::this_process::elapsed_ms() - iCursorAnimationStartTime);
        auto const flashInterval_ms = cursor().flash_interval().count();
        auto const normalizedFrameTime = (elapsedTime_ms % flashInterval_ms) / ((flashInterval_ms - 1) * 1.0);
        auto const cursorAlpha = neolib::service<neolib::i_power>().green_mode_active() ? 1.0 : partitioned_ease(easing::InvertedInOutQuint, normalizedFrameTime);
        auto cursorColor = cursor().color();
        if (cursorColor == neolib::none)
            cursorColor = service<i_app>().current_style().palette().default_text_color_for_widget(*this);
        auto const cursorRect = cursor_rect();
        if (cursor().style() == cursor_style::Xor)
        {
            aGc.push_logical_operation(logical_operation::Xor);
            aGc.fill_rect(cursorRect, (cursorAlpha >= 0.5 ? color::White : color::Black));
            aGc.pop_logical_operation();
        }
        else if (std::holds_alternative<color>(cursorColor))
        {
            aGc.fill_rect(cursorRect, static_variant_cast<const color&>(cursorColor).with_combined_alpha(cursorAlpha));
        }
        else if (std::holds_alternative<gradient>(cursorColor))
        {
            aGc.fill_rect(cursorRect, static_variant_cast<const gradient&>(cursorColor).with_combined_alpha(cursorAlpha));
        }
    }

    std::optional<rect> text_edit::line_rect(position_type aTextPosition) const
    {
        // (the line that the character is on: the last that begins at or before it (of any column), as draw_bookmarks finds lines)
        glyph_line const* match = nullptr;
        std::size_t matchColumn = 0u;
        for (std::size_t c = 0u; c < iGlyphColumns.size(); ++c)
        {
            auto const& column = iGlyphColumns[c];
            auto line = std::upper_bound(column.lines.begin(), column.lines.end(), aTextPosition,
                [](position_type cp, glyph_line const& l) { return cp < l.text_begin_index(); });
            if (line == column.lines.begin())
                continue;
            --line;
            if (match == nullptr || match->text_begin_index() < line->text_begin_index())
            {
                match = &*line;
                matchColumn = c;
            }
        }
        if (match == nullptr)
            return {};
        auto const columnRect = column_rect(matchColumn);
        return rect{
            point{ columnRect.left() - horizontal_scrollbar().position(), columnRect.top() - vertical_scrollbar().position() + match->ypos() },
            size{ columnRect.cx, match->extents.cy } };
    }

    void text_edit::draw_bookmarks(i_graphics_context& aGc) const
    {
        if (iBookmarks.empty() || iGlyphColumns.empty())
            return;

        auto const textColor = default_text_color();
        auto const clientRect = client_rect(false);
        auto const documentTop = column_rect(0).top() - vertical_scrollbar().position();

        auto const iconExtent = iBookmarkIcon.extents();

        for (auto const bookmark : iBookmarks)
        {
            // a bookmark is drawn below the line containing the character preceding it
            coordinate y = 0.0;
            bool afterLastLine = false;
            if (bookmark > 0)
            {
                glyph_line const* match = nullptr;
                glyph_line const* following = nullptr;
                for (auto const& column : iGlyphColumns)
                {
                    auto line = std::upper_bound(column.lines.begin(), column.lines.end(), bookmark - 1,
                        [](position_type cp, glyph_line const& l) { return cp < l.text_begin_index(); });
                    if (line == column.lines.begin())
                        continue;
                    auto const next = line;
                    --line;
                    if (match == nullptr || match->text_begin_index() < line->text_begin_index())
                    {
                        match = &*line;
                        following = (next != column.lines.end() ? &*next : nullptr);
                    }
                }
                if (match == nullptr)
                    continue;
                y = match->ypos() + match->extents.cy;
                // centre between this line and the next (paragraph spacing may separate them)
                if (following != nullptr && following->ypos() > y)
                    y = (y + following->ypos()) / 2.0;
                afterLastLine = (following == nullptr);
            }
            else if (!iGlyphColumns[0].lines.empty())
                y = iGlyphColumns[0].lines.front().ypos(); // honour vertical alignment
            y = std::round(documentTop + y);
            // after the last line (only when the end of the document is in view; if it is scrolled off the bottom leave it where it is):
            // bottom alignment: dotted line on the visible bottom edge (the paint clip rect, which extends into the padding);
            // otherwise: drop half an icon so the icon clears the line, or if there is not that much room centre in the gap above the visible bottom edge
            if (afterLastLine)
            {
                rect visibleRect = default_clip_rect().intersection(clientRect);
                visibleRect.inflate(size{ padding_adjust() });
                auto const visibleBottom = visibleRect.bottom() - 1.0;
                if (y <= visibleBottom)
                {
                    auto const defaultAlignment = default_style().paragraph().alignment().as_std_optional().value_or(alignment());
                    if ((defaultAlignment & neogfx::alignment::Vertical) == neogfx::alignment::Bottom)
                        y = visibleBottom;
                    else
                        y = std::min(y + std::ceil(iconExtent.cy / 2.0), std::round((y + visibleBottom) / 2.0));
                }
            }
            if (y + iconExtent.cy < clientRect.top() || y - iconExtent.cy > clientRect.bottom())
                continue;

            aGc.draw_line(point{ clientRect.left() + iconExtent.cx + 1.0_dip, y }, point{ clientRect.right(), y }, pen{ textColor, line_style::Dot });
            aGc.draw_texture(rect{ point{ clientRect.left(), std::round(y - iconExtent.cy / 2.0) }, iconExtent }, iBookmarkIcon, textColor, shader_effect::ColorizeAlpha);
        }
    }

    rect text_edit::cursor_rect() const
    {
        auto cursorGlyphIndex = cursor_glyph_position();
        auto cursorPos = glyph_position(cursorGlyphIndex, true);
        dimension yHeight = 0.0;
        std::optional<scalar> xWidth;
        scalar xOffset = 0.0;
        scalar yOffset = 0.0;
        if (cursorPos.glyph && cursorPos.glyph.value() != glyphs().end())
        {
            auto iterGlyph = (cursorPos.glyph > cursorPos.lineStart.value() ? cursorPos.glyph.value() - 1 : cursorPos.glyph.value());
            auto const& glyph = *iterGlyph;
            yHeight = cursorPos.line.value()->extents.cy;
            yOffset = glyph.cell[0].as<scalar>().y;
            xWidth = cursorPos.glyph.value()->cell_extents().as<scalar>().x;
            // Cursor within a ligature (or other multi-character glyph): the cursor is placed at the
            // character boundary assuming the characters are evenly spaced across the glyph.
            auto const& cursorGlyph = *cursorPos.glyph.value();
            auto const cursorGlyphChars = from_glyph(cursorPos.glyph.value());
            auto const clusterSize = cursorGlyphChars.second - cursorGlyphChars.first;
            if (clusterSize > 1 && cursor().position() > cursorGlyphChars.first && cursor().position() < cursorGlyphChars.second)
            {
                auto const characterWidth = xWidth.value() / static_cast<scalar>(clusterSize);
                auto const characterOffset = static_cast<scalar>(cursor().position() - cursorGlyphChars.first);
                xOffset = (direction(cursorGlyph) != text_direction::RTL ? characterWidth * characterOffset : -characterWidth * characterOffset);
                xWidth = characterWidth;
            }
        }
        else if (cursorPos.lineStart && cursorPos.lineStart.value() != cursorPos.lineEnd.value())
            yHeight = cursorPos.line.value()->extents.cy;
        else
        {
            auto const& currentStyle = current_style();
            yHeight = currentStyle.character().font().value().height();
            if (currentStyle.paragraph().padding() || currentStyle.paragraph().margin())
            {
                auto padding_of = [](paragraph_style const& aStyle) { return aStyle.padding() ? aStyle.padding().value() : neogfx::padding{}; };
                auto margin_of = [](paragraph_style const& aStyle) { return aStyle.margin() ? aStyle.margin().value() : neogfx::margin{}; };
                auto const& current = currentStyle.paragraph();
                if (iText.empty())
                    yOffset = margin_of(current).top + padding_of(current).top;
                else
                {
                    auto previousPos = glyph_position(to_glyph(std::prev(iText.begin() + cursor().position())) - glyphs().begin(), true);
                    auto const previousStyle = (previousPos.glyph && previousPos.column) ?
                        glyph_style(previousPos.glyph.value(), iColumns.at(previousPos.column_index())) : currentStyle;
                    auto const& previous = previousStyle.paragraph();
                    yOffset = std::max(margin_of(previous).bottom, margin_of(current).top) + padding_of(previous).bottom + padding_of(current).top;
                }
            }
        }
        auto const columnRectSansPadding = column_rect(cursorPos.column_index());
        rect cursorRect{ 
            point{ cursorPos.pos - 
                point{ horizontal_scrollbar().position(), vertical_scrollbar().position() } } + columnRectSansPadding.top_left() + point{ xOffset, yOffset },
            size{ static_cast<scalar>(cursor().width(*this, xWidth)), yHeight } };
        auto const rightmost = column_rect(columns() - 1).right();
        if (cursorRect.right() > rightmost)
            cursorRect.x += (rightmost - cursorRect.right());
        return cursorRect;
    }

    double text_edit::calc_padding_adjust(style const& aStyle) const
    {
        if (!aStyle.character().text_effect())
            return 0.0;
        else
        {
            scalar scale = 1.0;
            switch (aStyle.character().text_effect()->type())
            {
            case text_effect_type::None:
            default:
                scale = 1.0;
                break;
            case text_effect_type::Outline:
                scale = 1.0;
                break;
            case text_effect_type::Glow:
            case text_effect_type::Shadow:
                scale = 0.5;
                break;
            }
            return std::floor(aStyle.character().text_effect()->width() * scale);
        }
    }

    double text_edit::padding_adjust() const
    {
        auto paddingAdjust = calc_padding_adjust(default_style());
        for (auto const& s : iStyles)
            paddingAdjust = std::max(paddingAdjust, calc_padding_adjust(*s));
        return paddingAdjust;
    }
}
