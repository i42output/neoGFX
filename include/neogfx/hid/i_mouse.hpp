    // i_mouse.hpp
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

#include <atomic>
#include <memory>
#include <vector>
#include <neolib/core/variant.hpp>

#include <neogfx/core/geometrical.hpp>
#include <neogfx/core/event.hpp>
#include <neogfx/hid/i_hid_device.hpp>

namespace neogfx
{
    enum class mouse_button : std::uint32_t
    {
        None    = 0x00,
        Left    = 0x01,
        Right   = 0x02,
        Middle  = 0x04,
        X1      = 0x08,
        X2      = 0x10,
        Other   = 0x20
    };

    enum class mouse_wheel : std::uint32_t
    {
        None        = 0x00,
        Vertical    = 0x01,
        Horizontal    = 0x02
    };

    enum class mouse_system_cursor
    {
        Arrow,
        IBeam,
        Wait,
        Crosshair,
        WaitArrow,
        SizeNWSE,
        SizeNESW,
        SizeWE,
        SizeNS,
        SizeAll,
        No,
        Hand
    };

    // A custom mouse cursor: its image (32-bit RGBA, straight (not premultiplied) alpha, rows top down), the image's DPI scale (on 
    // Wayland, its buffer's scale), and its hotspot (in the image's pixels). Cursors with the same id are the same cursor: a window 
    // manager makes the native cursor once for each id (see next_id).
    struct custom_mouse_cursor
    {
        std::uint64_t id = 0u;
        basic_size<std::uint32_t> extents;
        std::shared_ptr<std::vector<std::uint8_t> const> pixels;
        basic_point<std::uint32_t> hotspot;
        dimension dpiScale = 1.0;

        static std::uint64_t next_id()
        {
            static std::atomic<std::uint64_t> sNextId = 1u;
            return sNextId++;
        }
        bool operator==(custom_mouse_cursor const& aOther) const
        {
            return id == aOther.id;
        }
    };

    class mouse_cursor
    {
    public:
        typedef neolib::variant<mouse_system_cursor, custom_mouse_cursor> cursor_type;
    public:
        struct wrong_type : std::logic_error { wrong_type() : std::logic_error("neogfx::mouse_cursor::wrong_type") {} };
    public:
        mouse_cursor(mouse_system_cursor aSystemCursor) : iType(aSystemCursor)
        {
        }
        mouse_cursor(custom_mouse_cursor const& aCustomCursor) : iType(aCustomCursor)
        {
        }
    public:
        bool is_system_cursor() const
        {
            return std::holds_alternative<mouse_system_cursor>(iType);
        }
        mouse_system_cursor system_cursor() const
        {
            if (is_system_cursor())
                return std::get<mouse_system_cursor>(iType);
            throw wrong_type();
        }
        bool is_custom_cursor() const
        {
            return std::holds_alternative<custom_mouse_cursor>(iType);
        }
        custom_mouse_cursor const& custom_cursor() const
        {
            if (is_custom_cursor())
                return std::get<custom_mouse_cursor>(iType);
            throw wrong_type();
        }
        bool operator==(mouse_cursor const& aOther) const
        {
            if (is_system_cursor() != aOther.is_system_cursor())
                return false;
            return is_system_cursor() ? system_cursor() == aOther.system_cursor() : custom_cursor() == aOther.custom_cursor();
        }
    public:
        cursor_type iType;
    };

    inline mouse_button operator|(mouse_button aLhs, mouse_button aRhs)
    {
        return static_cast<mouse_button>(static_cast<std::uint32_t>(aLhs) | static_cast<std::uint32_t>(aRhs));
    }

    inline mouse_button operator&(mouse_button aLhs, mouse_button aRhs)
    {
        return static_cast<mouse_button>(static_cast<std::uint32_t>(aLhs)& static_cast<std::uint32_t>(aRhs));
    }

    inline mouse_button operator~(mouse_button aLhs)
    {
        return static_cast<mouse_button>(~static_cast<std::uint32_t>(aLhs));
    }

    inline mouse_button& operator|=(mouse_button& aLhs, mouse_button aRhs)
    {
        aLhs = aLhs | aRhs;
        return aLhs;
    }

    inline mouse_button& operator&=(mouse_button& aLhs, mouse_button aRhs)
    {
        aLhs = aLhs & aRhs;
        return aLhs;
    }

    inline mouse_wheel operator|(mouse_wheel aLhs, mouse_wheel aRhs)
    {
        return static_cast<mouse_wheel>(static_cast<std::uint32_t>(aLhs) | static_cast<std::uint32_t>(aRhs));
    }

    inline mouse_wheel operator&(mouse_wheel aLhs, mouse_wheel aRhs)
    {
        return static_cast<mouse_wheel>(static_cast<std::uint32_t>(aLhs)& static_cast<std::uint32_t>(aRhs));
    }

    inline mouse_wheel operator~(mouse_wheel aLhs)
    {
        return static_cast<mouse_wheel>(~static_cast<std::uint32_t>(aLhs));
    }

    class i_surface;

    enum class mouse_capture_type : std::uint32_t
    {
        None,
        Normal,
        Raw
    };

    class i_mouse_handler
    {
    public:
        virtual bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) = 0;
    };

    class i_mouse : public i_hid_device, public i_service
    {
    public:
        typedef i_mouse abstract_type;
    public:
        declare_event(button_pressed, mouse_button)
        declare_event(button_released, mouse_button)
        declare_event(moved_relative, delta const&) // while the pointer is locked: the device's own motion (unaccelerated, in counts)
    public:
        struct not_capturing : std::logic_error { not_capturing() : std::logic_error{ "neogfx::i_mouse::not_capturing" } {} };
        struct already_capturing : std::logic_error { already_capturing() : std::logic_error{ "neogfx::i_mouse::already_capturing" } {} };
        struct bad_surface : std::logic_error { bad_surface() : std::logic_error{ "neogfx::i_mouse::bad_surface" } {} };
        struct no_grab : std::logic_error { no_grab() : std::logic_error("neogfx::i_mouse::no_grab") {} };
        struct already_grabbed : std::logic_error { already_grabbed() : std::logic_error("neogfx::i_mouse::already_grabbed") {} };
        struct pointer_not_locked : std::logic_error { pointer_not_locked() : std::logic_error("neogfx::i_mouse::pointer_not_locked") {} };
        struct pointer_lock_not_supported : std::runtime_error { pointer_lock_not_supported() : std::runtime_error("neogfx::i_mouse::pointer_lock_not_supported") {} };
    public:
        virtual point position() const = 0;
        virtual mouse_button button_state() const = 0;
    public:
        virtual bool capturing() const = 0;
        virtual i_surface& capture_target() const = 0;
        virtual mouse_capture_type capture_type() const = 0;
        virtual void capture(i_surface& aTarget, bool aLockCursor = true) = 0;
        virtual void capture_raw(i_surface& aTarget, bool aLockCursor = true) = 0;
        virtual void release_capture() = 0;
    public:
        // The mouse cursor, hidden over every window of the app. Hiding nests: the cursor is shown again once each hide_cursor
        // has been matched by a show_cursor.
        virtual bool cursor_hidden() const = 0;
        virtual void hide_cursor() = 0;
        virtual void show_cursor() = 0;
    public:
        // Pointer lock (for mouse look): the cursor is hidden and held still over the target surface, and the mouse's motion is
        // reported by moved_relative instead (buttons and the wheel are reported as usual). Independent of capture. The lock is
        // released by unlock_pointer, or by the system when the target surface loses focus or is destroyed.
        // Where the system has no pointer lock, neoGFX emulates it: the cursor hidden, the motion the change in the pointer's
        // position, and the pointer moved back to the target's centre after each move where the system allows that (not
        // Wayland, where an emulated lock stops at the target's edges).
        virtual bool pointer_locked() const = 0;
        virtual i_surface& pointer_lock_target() const = 0;
        virtual void lock_pointer(i_surface& aTarget) = 0; // throws pointer_lock_not_supported where a platform can't even emulate it
        virtual void unlock_pointer() = 0;
    public:
        virtual bool is_mouse_grabbed() const = 0;
        virtual bool is_mouse_grabbed_by(i_mouse_handler& aMouseHandler) const = 0;
        virtual bool is_front_grabber(i_mouse_handler& aMouseHandler) const = 0;
        virtual void grab_mouse(i_mouse_handler& aMouseHandler) = 0;
        virtual void ungrab_mouse(i_mouse_handler& aMouseHandler) = 0;
        virtual i_mouse_handler& grabber() const = 0;
    public:
        bool is_button_pressed(mouse_button aButton) const
        {
            return (button_state() & aButton) == aButton;
        }
    public:
        static uuid const& iid() { static uuid const sIid{ 0xe974988, 0xcfe0, 0x46e8, 0xaad0, { 0xaf, 0xaa, 0x7a, 0x92, 0x7a, 0xf6 } }; return sIid; }
    };
}