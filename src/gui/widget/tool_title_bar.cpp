// tool_title_bar.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neogfx/app/i_app.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/gui/widget/tool_title_bar.hpp>

namespace neogfx
{
    tool_title_bar::tool_title_bar(i_standard_layout_container& aContainer, std::string const& aTitle) :
        widget{ aContainer.title_bar_layout() },
        iContainer{ aContainer },
        iUpdater{*this, [this](widget_timer& aTimer)
        {
            aTimer.again();
            update_state();
        }, std::chrono::milliseconds{ 100 } },
        iLayout{ *this },
        iTitle{ iLayout, aTitle, text_widget_type::SingleLine, text_widget_flags::UseFade },
        iPinButton{ iLayout, push_button_style::TitleBar },
        iUnpinButton{ iLayout, push_button_style::TitleBar },
        iCloseButton{ iLayout, push_button_style::TitleBar },
        iStateActive{ false }
    {
        set_padding(neogfx::padding{});
        layout().set_padding(neogfx::padding{ 4.0_dip, 2.0_dip, 4.0_dip, 2.0_dip });
        layout().set_spacing(4.0_dip);

        set_background_opacity(1.0);

        iTitle.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
        iTitle.set_alignment(alignment::Left | alignment::VCenter);

        iPinButton.set_size_policy(neogfx::size_policy{ size_constraint::Minimum, size_constraint::Minimum });
        iUnpinButton.set_size_policy(neogfx::size_policy{ size_constraint::Minimum, size_constraint::Minimum });
        iCloseButton.set_size_policy(neogfx::size_policy{ size_constraint::Minimum, size_constraint::Minimum });

        // (title bar buttons are clicked, never given the focus)
        iPinButton.set_focus_policy(focus_policy::NoFocus);
        iUnpinButton.set_focus_policy(focus_policy::NoFocus);
        iCloseButton.set_focus_policy(focus_policy::NoFocus);

        iPinButton.hide();

        // (closing a tool (e.g. a docked pane) hides it: whatever shows it (e.g. a menu) shows it again)
        iSink += iCloseButton.Clicked([this]()
        {
            if (iContainer.is_widget())
                iContainer.as_widget().hide();
        });

        iSink += service<i_surface_manager>().dpi_changed([this](i_surface&)
        {
            update_textures();
            update_layout();
            update(true);
        });
        iSink += service<i_app>().current_style_changed([this](style_aspect aAspect)
        {
            if ((aAspect & style_aspect::Color) == style_aspect::Color)
                update_textures();
        });

        update_textures();
    }

    push_button& tool_title_bar::pin_button()
    {
        return iPinButton;
    }

    push_button& tool_title_bar::unpin_button()
    {
        return iUnpinButton;
    }

    push_button& tool_title_bar::close_button()
    {
        return iCloseButton;
    }

    void tool_title_bar::mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        if (aButton == mouse_button::Left && &iContainer.as_widget() != &root().as_widget())
            iDragFrom = to_window_coordinates(aPosition);
    }

    void tool_title_bar::mouse_button_released(mouse_button aButton, const point& aPosition)
    {
        widget::mouse_button_released(aButton, aPosition);
        if (aButton == mouse_button::Left)
            iDragFrom = std::nullopt;
    }

    void tool_title_bar::mouse_moved(const point& aPosition, key_modifier aKeyModifier)
    {
        widget::mouse_moved(aPosition, aKeyModifier);
        if (iDragFrom)
            Dragged(to_window_coordinates(aPosition) - *iDragFrom);
    }

    void tool_title_bar::capture_released()
    {
        widget::capture_released();
        iDragFrom = std::nullopt;
    }

    void tool_title_bar::set_icon(i_texture const& aIcon)
    {
        throw unsupported_operation();
    }

    const image_widget& tool_title_bar::icon_widget() const
    {
        throw unsupported_operation();
    }

    image_widget& tool_title_bar::icon_widget()
    {
        throw unsupported_operation();
    }

    i_string const& tool_title_bar::title() const
    {
        return iTitle.text();
    }

    void tool_title_bar::set_title(i_string const& aTitle)
    {
        iTitle.set_text(aTitle);
    }

    const text_widget& tool_title_bar::title_widget() const
    {
        return iTitle;
    }

    text_widget& tool_title_bar::title_widget()
    {
        return iTitle;
    }

    size_policy tool_title_bar::size_policy() const
    {
        if (has_size_policy())
            return widget::size_policy();
        else if (has_fixed_size())
            return size_constraint::Fixed;
        else
            return neogfx::size_policy{ size_constraint::Expanding, size_constraint::Minimum };
    }

    size tool_title_bar::minimum_size(optional_size const& aAvailableSpace) const
    {
        if (has_minimum_size())
            return widget::minimum_size(aAvailableSpace);
        else
            return widget::minimum_size(aAvailableSpace) + size{ 2.0_cm, 0.0 };
    }

    widget_type tool_title_bar::widget_type() const
    {
        return neogfx::widget_type::NonClient;
    }

    widget_part tool_title_bar::part(const point& aPosition) const
    {
        // only the title bar of a top-level tool window drags its window; a docked tool's
        // title bar belongs to a container inside some other window and must not move it
        if (&iContainer.as_widget() == &root().as_widget())
            return widget_part{ root().as_widget(), widget_part::TitleBar };
        return widget::part(aPosition);
    }

    color tool_title_bar::palette_color(color_role aColorRole) const
    {
        if (has_palette_color(aColorRole))
            return widget::palette_color(aColorRole);
        if (aColorRole == color_role::Background)
        {
            if (!iStateActive)
                return widget::container_background_color();
            else
                return service<i_app>().current_style().palette().color(color_role::Selection);
        }
        else if (aColorRole == color_role::Text)
        {
            if (!iStateActive)
                return service<i_app>().current_style().palette().color(color_role::Text);
            else
                return service<i_app>().current_style().palette().color(color_role::SelectedText);
        }
        return widget::palette_color(aColorRole);
    }

    focus_policy tool_title_bar::focus_policy() const
    {
        if (has_focus_policy())
            return widget::focus_policy();
        return neogfx::focus_policy::ClickFocus;
    }

    void tool_title_bar::focus_gained(focus_reason aFocusReason)
    {
        widget::focus_gained(aFocusReason);
        if (has_focus())
            iContainer.as_widget().set_focus(aFocusReason);
    }

    void tool_title_bar::update_textures()
    {
        auto ink = palette_color(color_role::Text);
        auto paper = background_color();
        static std::string const sCloseTexturePattern
        {
            "[10,10]"
            "{0,paper}"
            "{1,ink}"
            "{2,ink_with_alpha}"

            "0000000000"
            "0120000210"
            "0212002120"
            "0021221200"
            "0002112000"
            "0002112000"
            "0021221200"
            "0212002120"
            "0120000210"
            "0000000000"
        };
        static std::string const sUnpinTexturePattern
        {
            "[11,11]"
            "{0,paper}"
            "{1,ink}"
            "{2,ink_with_alpha}"

            "00000000000"
            "00011111000"
            "00010011000"
            "00010011000"
            "00010011000"
            "00010011000"
            "00111111100"
            "00000100000"
            "00000100000"
            "00000100000"
            "00000000000"
        };
        static std::string const sCloseHighDpiTexturePattern
        {
            "[20,20]"
            "{0,paper}"
            "{1,ink}"
            "{2,ink_with_alpha}"

            "00000000000000000000"
            "00000000000000000000"
            "00112000000000021100"
            "00111200000000211100"
            "00211120000002111200"
            "00021112000021112000"
            "00002111200211120000"
            "00000211122111200000"
            "00000021111112000000"
            "00000002111120000000"
            "00000002111120000000"
            "00000021111112000000"
            "00000211122111200000"
            "00002111200211120000"
            "00021112000021112000"
            "00211120000002111200"
            "00111200000000211100"
            "00112000000000021100"
            "00000000000000000000"
            "00000000000000000000"
        };
        static std::string const sUnpinHighDpiTexturePattern
        {
            "[22,22]"
            "{0,paper}"
            "{1,ink}"
            "{2,ink_with_alpha}"

            "0000000000000000000000"
            "0000000000000000000000"
            "0000001111111111000000"
            "0000001111111111000000"
            "0000001100001111000000"
            "0000001100001111000000"
            "0000001100001111000000"
            "0000001100001111000000"
            "0000001100001111000000"
            "0000001100001111000000"
            "0000001100001111000000"
            "0000001100001111000000"
            "0000111111111111110000"
            "0000111111111111110000"
            "0000000000110000000000"
            "0000000000110000000000"
            "0000000000110000000000"
            "0000000000110000000000"
            "0000000000110000000000"
            "0000000000110000000000"
            "0000000000000000000000"
            "0000000000000000000000"
        };
        // (the pin button's (floating: to dock): the unpin button's pin turned on its side)
        static std::string const sPinTexturePattern
        {
            "[11,11]"
            "{0,paper}"
            "{1,ink}"
            "{2,ink_with_alpha}"

            "00000000000"
            "00000000000"
            "00001000000"
            "00001111110"
            "00001000010"
            "01111000010"
            "00001111110"
            "00001111110"
            "00001000000"
            "00000000000"
            "00000000000"
        };
        static std::string const sPinHighDpiTexturePattern
        {
            "[22,22]"
            "{0,paper}"
            "{1,ink}"
            "{2,ink_with_alpha}"

            "0000000000000000000000"
            "0000000000000000000000"
            "0000000000000000000000"
            "0000000000000000000000"
            "0000000011000000000000"
            "0000000011000000000000"
            "0000000011111111111100"
            "0000000011111111111100"
            "0000000011000000001100"
            "0000000011000000001100"
            "0011111111000000001100"
            "0011111111000000001100"
            "0000000011111111111100"
            "0000000011111111111100"
            "0000000011111111111100"
            "0000000011111111111100"
            "0000000011000000000000"
            "0000000011000000000000"
            "0000000000000000000000"
            "0000000000000000000000"
            "0000000000000000000000"
            "0000000000000000000000"
        };
        if (iCloseTexture == std::nullopt || iCloseTexture->first != ink)
        {
            iCloseTexture.emplace(
                ink,
                neogfx::image{
                    dpi_select("neogfx:tool_title_bar::iCloseTexture::"s, "neogfx::tool_title_bar::iCloseHighDpiTexture::"s) + ink.to_string(),
                    dpi_select(sCloseTexturePattern, sCloseHighDpiTexturePattern), { { "paper", color{} }, { "ink", ink }, { "ink_with_alpha", ink.with_alpha(0.5) } }, dpi_select(1.0, 2.0) });
        }
        iCloseButton.set_image(iCloseTexture->second);
        if (iUnpinTexture == std::nullopt || iUnpinTexture->first != ink)
        {
            iUnpinTexture.emplace(
                ink,
                neogfx::image{
                    dpi_select("neogfx:tool_title_bar::iUnpinTexture::"s, "neogfx::tool_title_bar::iUnpinHighDpiTexture::"s) + ink.to_string(),
                    dpi_select(sUnpinTexturePattern, sUnpinHighDpiTexturePattern), { { "paper", color{} }, { "ink", ink }, { "ink_with_alpha", ink.with_alpha(0.5) } }, dpi_select(1.0, 2.0) });
        }
        iUnpinButton.set_image(iUnpinTexture->second);
        if (iPinTexture == std::nullopt || iPinTexture->first != ink)
        {
            iPinTexture.emplace(
                ink,
                neogfx::image{
                    dpi_select("neogfx:tool_title_bar::iPinTexture::"s, "neogfx::tool_title_bar::iPinHighDpiTexture::"s) + ink.to_string(),
                    dpi_select(sPinTexturePattern, sPinHighDpiTexturePattern), { { "paper", color{} }, { "ink", ink }, { "ink_with_alpha", ink.with_alpha(0.5) } }, dpi_select(1.0, 2.0) });
        }
        iPinButton.set_image(iPinTexture->second);
        if (dpi_scale_factor() >= 1.5)
        {
            scoped_units su{ *this, units::Pixels };

            auto const& idealSize = size{ 2.0_mm, 2.0_mm }.ceil();
            iPinButton.image_widget().set_minimum_size(idealSize);
            iUnpinButton.image_widget().set_minimum_size(idealSize);
            iCloseButton.image_widget().set_minimum_size(idealSize);
        }
        update();
    }

    void tool_title_bar::update_state()
    {
        bool stateActive = iContainer.as_widget().has_focus() || iContainer.as_widget().child_has_focus();
        if (iStateActive != stateActive)
        {
            iStateActive = stateActive;
            update();
        }
    }
}