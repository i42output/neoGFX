// mouse.hpp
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

#pragma once

#include <neogfx/neogfx.hpp>

#include <optional>

#include <neogfx/hid/hid_device.hpp>
#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/hid/i_mouse.hpp>

namespace neogfx
{
    class mouse;

    class mouse_grabber : public i_mouse_handler
    {
    public:
        mouse_grabber(mouse& aMouse);
    public:
        bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) override;
    private:
        mouse& iMouse;
    };

    class mouse : public hid_device<i_mouse>
    {
    public:
        define_declared_event(ButtonPressed, button_pressed, mouse_button)
        define_declared_event(ButtonReleased, button_released, mouse_button)
        define_declared_event(MovedRelative, moved_relative, delta const&)
    private:
        friend class mouse_grabber;
    public:
        mouse(const i_string& aName = string{ "Generic Mouse" });
    public:
        bool cursor_hidden() const override;
        void hide_cursor() override;
        void show_cursor() override;
    public:
        bool pointer_locked() const override;
        i_surface& pointer_lock_target() const override;
        void lock_pointer(i_surface& aTarget) override; // (emulated: see i_mouse)
        void unlock_pointer() override;
        // the pointer has moved (over a window of the app): the motion, while an emulated pointer lock is on
        void emulated_pointer_motion();
    public:
        bool is_mouse_grabbed() const override;
        bool is_mouse_grabbed_by(i_mouse_handler& aMouseHandler) const override;
        bool is_front_grabber(i_mouse_handler& aMouseHandler) const override;
        void grab_mouse(i_mouse_handler& aMouseHandler) override;
        void ungrab_mouse(i_mouse_handler& aMouseHandler) override;
        i_mouse_handler& grabber() const override;
    public:
        // simulated input (e.g. injected by automation): while set, the pointer's position (in the coordinates of position()) and the 
        // buttons held, reported by position() and button_state() in place of the device's own
        void set_simulated_state(std::optional<point> const& aPosition, std::optional<mouse_button> const& aButtons)
        {
            iSimulatedPosition = aPosition;
            iSimulatedButtons = aButtons;
        }
        std::optional<point> const& simulated_position() const
        {
            return iSimulatedPosition;
        }
        std::optional<mouse_button> const& simulated_buttons() const
        {
            return iSimulatedButtons;
        }
    protected:
        // shows or hides the cursor (see hide_cursor)
        virtual void show_native_cursor(bool aShow) = 0;
        // moves the pointer (in the coordinates of position()), if the platform can; false if not
        virtual bool warp_pointer(point const& aPosition);
    protected:
        std::uint32_t iCursorHidden = 0u;
        i_surface* iPointerLockTarget = nullptr;
        bool iPointerLockEmulated = false;
        point iEmulatedPointerPosition;
    private:
        mutable mouse_grabber iGrabber;
        std::deque<i_mouse_handler*> iGrabs;
        std::optional<point> iSimulatedPosition;
        std::optional<mouse_button> iSimulatedButtons;
    };
}