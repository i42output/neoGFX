// window_bits.hpp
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

#include <neogfx/core/geometrical.hpp>
#include <neogfx/hid/video_mode.hpp>

namespace neogfx
{
    enum class window_style : std::uint64_t
    {
        Invalid                     = 0x0000000000000000,
        NoDecoration                = 0x0000000000000001,    // No decoration at all (useful for splash screens, for example)
        TitleBar                    = 0x0000000000000002,    // The window has a titlebar
        NativeTitleBar              = 0x0000000000000004,    // The window has a native titlebar
        SystemMenu                  = 0x0000000000000008,
        MinimizeBox                 = 0x0000000000000010,
        MaximizeBox                 = 0x0000000000000020,
        Resize                      = 0x0000000000000040,    // The window can be resized and has a maximize button
        SizeGrip                    = 0x0000000000000080,
        Close                       = 0x0000000000000100,    // The window has a close button
        Nested                      = 0x0000000000000200,    // The window is not a native desktop window but a part of an existing one
        Fullscreen                  = 0x0000000000000400,    // The window is shown in fullscreen mode; this style cannot be combined with others, and requires a valid video mode
        Main                        = 0x0000000000000800,    // The window is a main window so may go fullscreen or change video mode
        Dialog                      = 0x0000000000001000,
        Popup                       = 0x0000000000002000,    // The window is a popup
        Menu                        = 0x0000000000004000,
        HorizontalMenuLayout        = 0x0000000001000000,    // Layout menu horizontally (mainly used if window is a horizontal popup menu)
        DropShadow                  = 0x0000000100000000,
        Tool                        = 0x0000010000000000,    // The window shouldn't appear on the operating system taskbar
        Modal                       = 0x0000020000000000,
        ApplicationModal            = 0x0000040000000000,
        NoActivate                  = 0x0000080000000000,
        RequiresOwnerFocus          = 0x0000100000000000,
        DismissOnOwnerClick         = 0x0000200000000000,
        DismissOnParentClick        = 0x0000400000000000,
        HideOnOwnerClick            = 0x0000800000000000,
        HideOnParentClick           = 0x0001000000000000,
        InitiallyHidden             = 0x0002000000000000,
        InitiallyCentered           = 0x0004000000000000,    // Center on desktop or parent
        InitiallyRenderable         = 0x0008000000000000,
        SizeToContents              = 0x0010000000000000,
        MinimumSizeToContents       = 0x0020000000000000,    // The window can't be resized smaller than its contents' minimum size (rather than its contents scrolling)
        AlwaysOnTop                 = 0x0040000000000000,    // The window stays in front of other windows, other programs' included (not on Wayland, where a program can't ask for that)
        Weak                        = 0x8000000000000000,
        Default                     = Main | TitleBar | SystemMenu | Menu | MinimizeBox | MaximizeBox | Resize | SizeGrip | Close | DropShadow | InitiallyCentered | InitiallyRenderable,
        DefaultDialog               = (Default | Dialog) & ~(InitiallyRenderable | Main | Menu),
        DefaultNonResizableDialog   = DefaultDialog & ~Resize,
        SplashScreen                = NoDecoration | InitiallyCentered | InitiallyRenderable
    };

    inline constexpr window_style operator~(window_style aStyle)
    {
        return static_cast<window_style>(~static_cast<std::uint64_t>(aStyle));
    }

    inline constexpr window_style operator|(window_style aLhs, window_style aRhs)
    {
        return static_cast<window_style>(static_cast<std::uint64_t>(aLhs) | static_cast<std::uint64_t>(aRhs));
    }

    inline constexpr window_style operator&(window_style aLhs, window_style aRhs)
    {
        return static_cast<window_style>(static_cast<std::uint64_t>(aLhs) & static_cast<std::uint64_t>(aRhs));
    }

    inline constexpr window_style& operator|=(window_style& aLhs, window_style aRhs)
    {
        return aLhs = static_cast<window_style>(static_cast<std::uint64_t>(aLhs) | static_cast<std::uint64_t>(aRhs));
    }

    inline constexpr window_style& operator&=(window_style& aLhs, window_style aRhs)
    {
        return aLhs = static_cast<window_style>(static_cast<std::uint64_t>(aLhs) & static_cast<std::uint64_t>(aRhs));
    }

    enum class window_state : std::uint32_t
    {
        Normal      = 0x00000000,
        Iconized    = 0x00000001,
        Maximized   = 0x00000002
    };

    enum class window_alert : std::uint32_t
    {
        None            = 0x00000000,
        Caption         = 0x00000001,
        Taskbar         = 0x00000002,
        NoForeground    = 0x00000010,
        All             = Caption | Taskbar
    };

    inline constexpr window_alert operator~(window_alert aStyle)
    {
        return static_cast<window_alert>(~static_cast<std::uint32_t>(aStyle));
    }

    inline constexpr window_alert operator|(window_alert aLhs, window_alert aRhs)
    {
        return static_cast<window_alert>(static_cast<std::uint32_t>(aLhs) | static_cast<std::uint32_t>(aRhs));
    }

    inline constexpr window_alert operator&(window_alert aLhs, window_alert aRhs)
    {
        return static_cast<window_alert>(static_cast<std::uint32_t>(aLhs) & static_cast<std::uint32_t>(aRhs));
    }

    inline constexpr window_alert& operator|=(window_alert& aLhs, window_alert aRhs)
    {
        return aLhs = static_cast<window_alert>(static_cast<std::uint32_t>(aLhs) | static_cast<std::uint32_t>(aRhs));
    }

    inline constexpr window_alert& operator&=(window_alert& aLhs, window_alert aRhs)
    {
        return aLhs = static_cast<window_alert>(static_cast<std::uint32_t>(aLhs) & static_cast<std::uint32_t>(aRhs));
    }
}

begin_declare_enum(neogfx::window_style)
declare_enum_string(neogfx::window_style, Invalid)
declare_enum_string(neogfx::window_style, NoDecoration)
declare_enum_string(neogfx::window_style, TitleBar)
declare_enum_string(neogfx::window_style, NativeTitleBar)
declare_enum_string(neogfx::window_style, SystemMenu)
declare_enum_string(neogfx::window_style, MinimizeBox)
declare_enum_string(neogfx::window_style, MaximizeBox)
declare_enum_string(neogfx::window_style, Resize)
declare_enum_string(neogfx::window_style, SizeGrip)
declare_enum_string(neogfx::window_style, Close)
declare_enum_string(neogfx::window_style, Nested)
declare_enum_string(neogfx::window_style, Fullscreen)
declare_enum_string(neogfx::window_style, Main)
declare_enum_string(neogfx::window_style, Dialog)
declare_enum_string(neogfx::window_style, Popup)
declare_enum_string(neogfx::window_style, Menu)
declare_enum_string(neogfx::window_style, Tool)
declare_enum_string(neogfx::window_style, AlwaysOnTop)
declare_enum_string(neogfx::window_style, HorizontalMenuLayout)
declare_enum_string(neogfx::window_style, DropShadow)
declare_enum_string(neogfx::window_style, Modal)
declare_enum_string(neogfx::window_style, ApplicationModal)
declare_enum_string(neogfx::window_style, NoActivate)
declare_enum_string(neogfx::window_style, RequiresOwnerFocus)
declare_enum_string(neogfx::window_style, DismissOnOwnerClick)
declare_enum_string(neogfx::window_style, DismissOnParentClick)
declare_enum_string(neogfx::window_style, HideOnOwnerClick)
declare_enum_string(neogfx::window_style, HideOnParentClick)
declare_enum_string(neogfx::window_style, InitiallyHidden)
declare_enum_string(neogfx::window_style, InitiallyCentered)
declare_enum_string(neogfx::window_style, InitiallyRenderable)
declare_enum_string(neogfx::window_style, SizeToContents)
declare_enum_string(neogfx::window_style, MinimumSizeToContents)
declare_enum_string(neogfx::window_style, Weak)
declare_enum_string(neogfx::window_style, Default)
declare_enum_string(neogfx::window_style, DefaultDialog)
declare_enum_string(neogfx::window_style, DefaultNonResizableDialog)
end_declare_enum(neogfx::window_style)

begin_declare_enum(neogfx::window_state)
declare_enum_string(neogfx::window_state, Normal)
declare_enum_string(neogfx::window_state, Iconized)
declare_enum_string(neogfx::window_state, Maximized)
end_declare_enum(neogfx::window_state)

begin_declare_enum(neogfx::window_alert)
declare_enum_string(neogfx::window_alert, None)
declare_enum_string(neogfx::window_alert, Caption)
declare_enum_string(neogfx::window_alert, Taskbar)
declare_enum_string(neogfx::window_alert, NoForeground)
declare_enum_string(neogfx::window_alert, All)
end_declare_enum(neogfx::window_alert)

namespace neogfx
{
    class window_placement
    {
    public:
        struct geometry_not_specified : std::logic_error { geometry_not_specified() : std::logic_error{ "neogfx::window_placement::geometry_not_specified" } {} };
        struct invalid_state : std::logic_error { invalid_state() : std::logic_error{ "neogfx::window_placement::invalid_state" } {} };
    public:
        window_placement() :
            iPositionSpecified{},
            iSizeSpecified{},
            iNormalGeometry{},
            iIconizedGeometry{},
            iMaximizedGeometry{},
            iVideoMode{},
            iState{window_state::Normal}
        {
        }
        window_placement(
            const rect& aNormalGeometry,
            const optional_rect& aIconizedGeometry = rect{},
            const optional_rect& aMaximizedGeometry = {},
            const optional_video_mode& aVideoMode = {},
            window_state aState = window_state::Normal) :
            iPositionSpecified{ true },
            iSizeSpecified{ true },
            iNormalGeometry{ aNormalGeometry },
            iIconizedGeometry{ aIconizedGeometry },
            iMaximizedGeometry{ aMaximizedGeometry },
            iVideoMode{ aVideoMode },
            iState{ aState }
        {
            check_state();
        }
        window_placement(
            const point& aNormalPosition,
            const optional_rect& aIconizedGeometry = rect{},
            const optional_rect& aMaximizedGeometry = {},
            const optional_video_mode& aVideoMode = {},
            window_state aState = window_state::Normal) :
            iPositionSpecified{ true },
            iSizeSpecified{ false },
            iNormalGeometry{ aNormalPosition },
            iIconizedGeometry{ aIconizedGeometry },
            iMaximizedGeometry{ aMaximizedGeometry },
            iVideoMode{ aVideoMode },
            iState{ aState }
        {
            check_state();
        }
        window_placement(
            const point& aNormalTopLeft,
            const point& aNormalBottomRight,
            const optional_rect& aIconizedGeometry = rect{},
            const optional_rect& aMaximizedGeometry = {},
            const optional_video_mode& aVideoMode = {},
            window_state aState = window_state::Normal) :
            iPositionSpecified{ true },
            iSizeSpecified{ true },
            iNormalGeometry{ rect{ aNormalTopLeft, aNormalBottomRight } },
            iIconizedGeometry{ aIconizedGeometry },
            iMaximizedGeometry{ aMaximizedGeometry },
            iVideoMode{ aVideoMode },
            iState{ aState }
        {
            check_state();
        }
        window_placement(
            const point& aNormalPosition,
            const size& aNormalSize,
            const optional_rect& aIconizedGeometry = rect{},
            const optional_rect& aMaximizedGeometry = {},
            const optional_video_mode& aVideoMode = {},
            window_state aState = window_state::Normal) :
            iPositionSpecified{ true },
            iSizeSpecified{ true },
            iNormalGeometry{ rect{ aNormalPosition, aNormalSize } },
            iIconizedGeometry{ aIconizedGeometry },
            iMaximizedGeometry{ aMaximizedGeometry },
            iVideoMode{ aVideoMode },
            iState{ aState }
        {
            check_state();
        }
        window_placement(
            const size& aNormalGeometry,
            const optional_rect& aIconizedGeometry = rect{},
            const optional_rect& aMaximizedGeometry = {},
            const optional_video_mode& aVideoMode = {},
            window_state aState = window_state::Normal) :
            iPositionSpecified{ false },
            iSizeSpecified{ true },
            iNormalGeometry{ aNormalGeometry },
            iIconizedGeometry{ aIconizedGeometry },
            iMaximizedGeometry{ aMaximizedGeometry },
            iVideoMode{ aVideoMode },
            iState{ aState }
        {
            check_state();
        }
        window_placement(
            const video_mode& aVideoMode) :
            iPositionSpecified{ true },
            iSizeSpecified{ true },
            iNormalGeometry{ rect{ aVideoMode.resolution() } },
            iIconizedGeometry{ rect{} },
            iMaximizedGeometry{ rect{ aVideoMode.resolution() } },
            iVideoMode{ aVideoMode },
            iState{ window_state::Normal }
        {
            check_state();
        }
    public:
        bool position_specified() const
        {
            return iPositionSpecified;
        }
        bool size_specified() const
        {
            return iSizeSpecified;
        }
        const optional_rect& normal_geometry() const
        {
            check_state();
            return iNormalGeometry;
        }
        const optional_rect& iconized_geometry() const
        { 
            check_state();
            return iIconizedGeometry;
        }
        const optional_rect& maximized_geometry() const 
        { 
            check_state();
            return iMaximizedGeometry;
        }
        const optional_video_mode& video_mode() const
        {
            check_state();
            return iVideoMode;
        }
        window_state state() const
        {
            check_state();
            return iState;
        }
        window_placement& set_normal_geometry(const optional_rect& aNormalGeometry)
        {
            iPositionSpecified = !!aNormalGeometry;
            iNormalGeometry = aNormalGeometry;
            return *this;
        }
        window_placement& set_iconized_geometry(const optional_rect& aIconizedGeometry)
        {
            iIconizedGeometry = aIconizedGeometry;
            return *this;
        }
        window_placement& set_maximized_geometry(const optional_rect& aMaximizedGeometry)
        {
            iMaximizedGeometry = aMaximizedGeometry;
            return *this;
        }
        window_placement& set_video_mode(const optional_video_mode& aVideoMode)
        {
            iVideoMode = aVideoMode;
            return *this;
        }
        window_placement& set_state(window_state aState)
        {
            iState = aState;
            return *this;
        }
    public:
        static window_placement default_placement();
    private:
        void check_state() const
        {
            switch (iState)
            {
            case window_state::Normal:
                if (!iNormalGeometry)
                    throw geometry_not_specified();
                break;
            case window_state::Iconized:
                if (!iIconizedGeometry)
                    throw geometry_not_specified();
                break;
            case window_state::Maximized:
                if (!iMaximizedGeometry)
                    throw geometry_not_specified();
                break;
            default:
                throw invalid_state();
            }
        }
    private:
        bool iPositionSpecified;
        bool iSizeSpecified;
        optional_rect iNormalGeometry;
        optional_rect iIconizedGeometry;
        optional_rect iMaximizedGeometry;
        optional_video_mode iVideoMode;
        window_state iState;
    };

    typedef std::optional<window_placement> optional_window_placement;
}