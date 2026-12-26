// windows_mouse.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2020 Leigh Johnston
  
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

#include <neogfx/hid/i_surface.hpp>
#include <neogfx/hid/i_native_surface.hpp>
#include <neogfx/hid/i_surface_window.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/hid/i_window_manager.hpp>
#include <neogfx/gui/window/i_native_window.hpp>
#include "windows_mouse.hpp"

namespace neogfx
{
    namespace native::windows
    {
        namespace
        {
            HWND native_handle(i_surface& aSurface)
            {
                return static_cast<HWND>(aSurface.as_surface_window().native_window().native_handle());
            }

            void register_raw_mouse(bool aRegister)
            {
                RAWINPUTDEVICE rawMouse = { 0x01, 0x02, static_cast<DWORD>(aRegister ? 0 : RIDEV_REMOVE), NULL }; /* Mouse: UsagePage = 1, Usage = 2 */
                ::RegisterRawInputDevices(&rawMouse, 1, sizeof(RAWINPUTDEVICE));
            }
        }

        mouse::mouse() :
            iCaptureTarget{ nullptr },
            iCaptureType{ mouse_capture_type::None }
        {
        }

        point mouse::position() const
        {
            if (simulated_position())
                return *simulated_position();
            POINT pt = {};
            ::GetCursorPos(&pt);
            return basic_point<LONG>{ pt.x, pt.y };
        }

        mouse_button mouse::button_state() const
        {
            if (simulated_buttons())
                return *simulated_buttons();
            mouse_button result = mouse_button::None;
            if (GetKeyState(convert_button(mouse_button::Left)) >> 1)
                result = result | mouse_button::Left;
            if (GetKeyState(convert_button(mouse_button::Right)) >> 1)
                result = result | mouse_button::Right;
            if (GetKeyState(convert_button(mouse_button::Middle)) >> 1)
                result = result | mouse_button::Middle;
            if (GetKeyState(convert_button(mouse_button::X1)) >> 1)
                result = result | mouse_button::X1;
            if (GetKeyState(convert_button(mouse_button::X2)) >> 1)
                result = result | mouse_button::X2;
            return result;
        }

        bool mouse::capturing() const
        {
            return iCaptureTarget != nullptr;
        }

        i_surface& mouse::capture_target() const
        {
            if (iCaptureTarget == nullptr)
                throw not_capturing();
            return *iCaptureTarget;
        }

        mouse_capture_type mouse::capture_type() const
        {
            return iCaptureType;
        }

        void mouse::capture(i_surface& aTarget, bool aLockCursor)
        {
            if (iCaptureTarget != nullptr)
                take_capture();
            ::SetCapture(static_cast<HWND>(aTarget.as_surface_window().native_window().native_handle()));
            iCaptureTarget = &aTarget;
            iCaptureType = mouse_capture_type::Normal;
            if (aLockCursor)
                service<i_window_manager>().lock_mouse_cursor(aTarget.as_surface_window().as_window());
        }

        void mouse::capture_raw(i_surface& aTarget, bool aLockCursor)
        {
            if (iCaptureTarget != nullptr)
                take_capture();
            register_raw_mouse(true);
            iCaptureTarget = &aTarget;
            iCaptureType = mouse_capture_type::Raw;
            if (aLockCursor)
                service<i_window_manager>().lock_mouse_cursor(aTarget.as_surface_window().as_window());
        }

        void mouse::release_capture()
        {
            if (iCaptureTarget == nullptr)
                throw not_capturing();
            if (capture_type() == mouse_capture_type::Normal)
                ::ReleaseCapture();
            else if (capture_type() == mouse_capture_type::Raw && !pointer_locked()) // (the pointer lock still needs raw input)
                register_raw_mouse(false);
            iCaptureTarget = nullptr;
            iCaptureType = mouse_capture_type::None;
            if (service<i_window_manager>().cursor_locked())
                service<i_window_manager>().unlock_mouse_cursor();
        }

        // the capture taken from where it is, which loses it as on WM_CAPTURECHANGED (its widget told, and its window): e.g. a list
        // that captured the mouse as a double click opened another window, whose toolbar a click then captures (the capture's owner
        // checked to be a surface still: it may have gone)
        void mouse::take_capture()
        {
            auto& surfaces = service<i_surface_manager>();
            for (std::size_t s = 0u; s < surfaces.surface_count(); ++s)
                if (&surfaces.surface(s) == iCaptureTarget)
                {
                    auto& previous = iCaptureTarget->as_surface_window();
                    bool const nonClient = previous.native_window().is_non_client_capturing();
                    if (previous.has_capturing_widget())
                    {
                        if (nonClient)
                            previous.non_client_release_capture(previous.capturing_widget());
                        else
                            previous.release_capture(previous.capturing_widget());
                    }
                    else if (nonClient)
                        previous.native_window().non_client_release_capture();
                    else
                        previous.native_window().release_capture();
                    break;
                }
            if (iCaptureTarget != nullptr)
                release_capture();
        }

        void mouse::lock_pointer(i_surface& aTarget)
        {
            if (iPointerLockTarget == &aTarget)
                return;
            unlock_pointer();
            register_raw_mouse(true);
            iPointerLockTarget = &aTarget;
            iLastAbsolutePosition = std::nullopt;
            update_pointer_lock();
            hide_cursor();
        }

        void mouse::unlock_pointer()
        {
            if (iPointerLockTarget == nullptr)
                return;
            iPointerLockTarget = nullptr;
            ::ClipCursor(NULL);
            show_cursor();
            if (capture_type() != mouse_capture_type::Raw) // (a raw capture still needs it)
                register_raw_mouse(false);
        }

        void mouse::update_pointer_lock()
        {
            if (iPointerLockTarget == nullptr)
                return;
            // hold the (hidden) cursor still at the centre of the target's client area: over the target, so that clicks go to it
            auto const hwnd = native_handle(*iPointerLockTarget);
            RECT clientRect = {};
            ::GetClientRect(hwnd, &clientRect);
            POINT centre = { (clientRect.left + clientRect.right) / 2, (clientRect.top + clientRect.bottom) / 2 };
            ::ClientToScreen(hwnd, &centre);
            RECT const clip = { centre.x, centre.y, centre.x + 1, centre.y + 1 };
            ::ClipCursor(&clip);
        }

        void mouse::show_native_cursor(bool aShow)
        {
            ::ShowCursor(aShow ? TRUE : FALSE);
        }

        void mouse::pointer_moved(RAWMOUSE const& aInput)
        {
            if (iPointerLockTarget == nullptr)
                return;
            delta motion;
            if ((aInput.usFlags & MOUSE_MOVE_ABSOLUTE) == MOUSE_MOVE_ABSOLUTE)
            {
                // (tablets, remote desktop and virtual machines report positions, normalized to 0..65535: use the change)
                bool const virtualDesktop = (aInput.usFlags & MOUSE_VIRTUAL_DESKTOP) == MOUSE_VIRTUAL_DESKTOP;
                auto const width = static_cast<scalar>(::GetSystemMetrics(virtualDesktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN));
                auto const height = static_cast<scalar>(::GetSystemMetrics(virtualDesktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN));
                point const position{ aInput.lLastX * width / 65535.0, aInput.lLastY * height / 65535.0 };
                if (iLastAbsolutePosition)
                    motion = delta{ position.x - iLastAbsolutePosition->x, position.y - iLastAbsolutePosition->y };
                iLastAbsolutePosition = position;
            }
            else
                motion = delta{ static_cast<scalar>(aInput.lLastX), static_cast<scalar>(aInput.lLastY) };
            if (motion.dx != 0.0 || motion.dy != 0.0)
                MovedRelative.trigger(motion);
        }
 
        mouse_button mouse::convert_button(virtual_key_code_t aVirtualKeyCode)
        {
            switch (aVirtualKeyCode)
            {
            case VK_LBUTTON:
                return mouse_button::Left;
            case VK_RBUTTON:
                return mouse_button::Right;
            case VK_MBUTTON:
                return mouse_button::Middle;
            case VK_XBUTTON1:
                return mouse_button::X1;
            case VK_XBUTTON2:
                return mouse_button::X2;
            default:
                return mouse_button::None;
            }
        }

        mouse::virtual_key_code_t mouse::convert_button(mouse_button aButton)
        {
            switch (aButton)
            {
            case mouse_button::Left:
                return VK_LBUTTON;
            case mouse_button::Right:
                return VK_RBUTTON;
            case mouse_button::Middle:
                return VK_MBUTTON;
            case mouse_button::X1:
                return VK_XBUTTON1;
            case mouse_button::X2:
                return VK_XBUTTON2;
            default:
                return 0u;
            }
        }

        mouse_button mouse::button_from_message(WPARAM aWParam)
        {
            mouse_button result = mouse_button::None;
            if (aWParam & MK_LBUTTON)
                result = result | mouse_button::Left;
            if (aWParam & MK_RBUTTON)
                result = result | mouse_button::Right;
            if (aWParam & MK_MBUTTON)
                result = result | mouse_button::Middle;
            if (aWParam & MK_XBUTTON1)
                result = result | mouse_button::X1;
            if (aWParam & MK_XBUTTON2)
                result = result | mouse_button::X2;
            return result;
        }

        key_modifier mouse::modifiers_from_message(WPARAM aWParam)
        {
            key_modifier result = key_modifier::None;
            if (aWParam & MK_CONTROL)
                result = static_cast<key_modifier>(result | key_modifier::CTRL);
            if (aWParam & MK_SHIFT)
                result = static_cast<key_modifier>(result | key_modifier::SHIFT);
            // (a mouse message's flags have no Alt: the keyboard's state as of the message)
            if (GetKeyState(VK_LMENU) < 0)
                result = static_cast<key_modifier>(result | key_modifier::LALT);
            if (GetKeyState(VK_RMENU) < 0)
                result = static_cast<key_modifier>(result | key_modifier::RALT);
            return result;
        }
    }
}