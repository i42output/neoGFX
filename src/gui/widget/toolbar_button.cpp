// toolbar_button.cpp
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

#include <neogfx/app/i_app.hpp>
#include <neogfx/gui/widget/toolbar_button.hpp>

namespace neogfx
{
    toolbar_button::toolbar_button(i_action& aAction) : 
        base_type{ aAction.button_text(), push_button_style::Toolbar }, iAction{ ref_ptr<i_action>{}, &aAction },
        iTooltipTimer{ *this, [this](widget_timer&) { tooltip_timer_expired(); }, tooltip::INITIAL_DELAY, false }
    {
        init();
    }

    toolbar_button::toolbar_button(ref_ptr<i_action> aAction) :
        base_type{ aAction->button_text(), push_button_style::Toolbar }, iAction{ aAction },
        iTooltipTimer{ *this, [this](widget_timer&) { tooltip_timer_expired(); }, tooltip::INITIAL_DELAY, false }
    {
        init();
    }

    toolbar_button::toolbar_button(i_widget& aParent, i_action& aAction) :
        base_type{ aParent, aAction.button_text(), push_button_style::Toolbar }, iAction{ ref_ptr<i_action>{}, &aAction },
        iTooltipTimer{ *this, [this](widget_timer&) { tooltip_timer_expired(); }, tooltip::INITIAL_DELAY, false }
    {
        init();
    }

    toolbar_button::toolbar_button(i_widget& aParent, ref_ptr<i_action> aAction) :
        base_type{ aParent, aAction->button_text(), push_button_style::Toolbar }, iAction{ aAction },
        iTooltipTimer{ *this, [this](widget_timer&) { tooltip_timer_expired(); }, tooltip::INITIAL_DELAY, false }
    {
        init();
    }

    toolbar_button::toolbar_button(i_layout& aLayout, i_action& aAction) :
        base_type{ aLayout, aAction.button_text(), push_button_style::Toolbar }, iAction{ ref_ptr<i_action>{}, &aAction },
        iTooltipTimer{ *this, [this](widget_timer&) { tooltip_timer_expired(); }, tooltip::INITIAL_DELAY, false }
    {
        init();
    }

    toolbar_button::toolbar_button(i_layout& aLayout, ref_ptr<i_action> aAction) :
        base_type{ aLayout, aAction->button_text(), push_button_style::Toolbar }, iAction{ aAction },
        iTooltipTimer{ *this, [this](widget_timer&) { tooltip_timer_expired(); }, tooltip::INITIAL_DELAY, false }
    {
        init();
    }

    toolbar_button::~toolbar_button()
    {
    }

    neogfx::object_type toolbar_button::object_type() const
    {
        return object_type::ToolbarButton;
    }
    
    void toolbar_button::layout_items_completed()
    {
        base_type::layout_items_completed();
        if (capturing())
        {
            point pt = label().position();
            pt += point{ 1.0, 0.0 };
            label().move(pt);
        }
    }

    const i_action& toolbar_button::action() const
    {
        return *iAction;
    }

    i_action& toolbar_button::action()
    {
        return *iAction;
    }

    neogfx::size_policy toolbar_button::size_policy() const
    {
        if (base_type::has_size_policy() || !action().is_separator())
            return base_type::size_policy();
        else if (has_fixed_size())
            return size_constraint::Fixed;
        else
            return neogfx::size_policy{ size_constraint::Minimum, size_constraint::Expanding };
    }

    size toolbar_button::minimum_size(optional_size const& aAvailableSpace) const
    {
        auto result = base_type::minimum_size(aAvailableSpace);
        if (!has_minimum_size() && action().is_separator())
            result = internal_spacing().size() + units_converter{ *this }.from_device_units(size{ 2.0 });
        return result;
    }

    size toolbar_button::maximum_size(optional_size const& aAvailableSpace) const
    {
        auto result = base_type::maximum_size(aAvailableSpace);
        // todo: vertical toolbars
        if (!has_maximum_size() && action().is_separator())
            result = { internal_spacing().size().cx + units_converter{ *this }.from_device_units(2.0), size::max_size().cy };
        return result;
    }

    void toolbar_button::paint(i_graphics_context& aGc) const
    {
        if (!action().is_separator())
            base_type::paint(aGc);
        else
        {
            scoped_units su{ *this, units::Pixels };
            rect line = client_rect();
            // todo: vertical toolbars
            line.x = std::floor(line.center().x);
            line.deflate(0, std::floor(client_rect().height() / 6.0));
            line.cx = 1.0;
            color ink = (has_base_color() ? base_color() : service<i_app>().current_style().palette().color(color_role::Base));
            aGc.fill_rect(line, ink.darker(0x40));
            ++line.x;
            aGc.fill_rect(line, ink.lighter(0x40));
        }
    }

    color toolbar_button::base_color() const
    {
        if (base_type::has_base_color())
            return base_type::base_color();
        return color{};
    }

    focus_policy toolbar_button::focus_policy() const
    {
        if (has_focus_policy())
            return base_type::focus_policy();
        return neogfx::focus_policy::NoFocus;
    }

    void toolbar_button::mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        // Windows hides the tip on button down; a subsequent mouse move re-arms it.
        hide_tooltip();
        base_type::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        layout_items(false);
    }

    void toolbar_button::mouse_button_released(mouse_button aButton, const point& aPosition)
    {
        base_type::mouse_button_released(aButton, aPosition);
        layout_items(false);
    }

    void toolbar_button::mouse_moved(const point& aPosition, key_modifier aKeyModifier)
    {
        base_type::mouse_moved(aPosition, aKeyModifier);
        if (action().is_separator() || action().tool_tip_text().empty())
            return;
        if (iTooltip != nullptr)
        {
            // Tip stays up while the pointer moves within the tool; it auto-pops once the pointer
            // has been stationary for AUTOPOP_DELAY.
            iTooltipTimer.set_duration(tooltip::AUTOPOP_DELAY);
            iTooltipTimer.reset();
        }
        else if (!capturing())
        {
            // Pointer must be stationary for the show delay before the tip appears.
            iTooltipTimer.reset();
        }
    }

    void toolbar_button::mouse_entered(const point& aPosition)
    {
        base_type::mouse_entered(aPosition);
        if (action().is_separator() || action().tool_tip_text().empty())
            return;
        // RESHOW_DELAY if another tip was visible a moment ago, else INITIAL_DELAY.
        iTooltipTimer.set_duration(tooltip::show_delay());
        iTooltipTimer.reset();
    }

    void toolbar_button::mouse_left()
    {
        hide_tooltip();
        base_type::mouse_left();
    }

    void toolbar_button::handle_clicked()
    {
        base_type::handle_clicked();
        if (action().is_enabled() && !action().is_separator())
        {
            action().triggered()();
            if (action().is_checkable())
            {
                if (is_checked())
                    action().check();
                else
                    action().uncheck();
            }
        }
    }

    void toolbar_button::init()
    {
        set_size_policy(neogfx::size_policy{ size_constraint::Minimum, size_constraint::Minimum });

        iSink += action().changed([this]() { update_state(); });
        update_state();
        iSink += action().enabled([this]() { enable(); });
        iSink += action().disabled([this]() { disable(); });
        enable(action().is_enabled());
        auto update_checked = [this]()
        {
            if (is_checked())
            {
                action().check();
                image_widget().set_image(action().checked_image());
            }
            else
            {
                action().uncheck();
                image_widget().set_image(action().image());
            }
        };
        iSink += Checked(update_checked);
        iSink += Unchecked(update_checked);
        iSink += action().checked([this]() {set_checked(true); });
        iSink += action().unchecked([this]() {set_checked(false); });
        set_checked(action().is_checked());
    }

    void toolbar_button::tooltip_timer_expired()
    {
        if (iTooltip == nullptr)
        {
            if (!entered() || capturing() || action().is_separator() || action().tool_tip_text().empty())
                return;
            iTooltip = std::make_unique<tooltip>(*this, action().tool_tip_text());
            iTooltip->show();
            iTooltipTimer.set_duration(tooltip::AUTOPOP_DELAY);
            iTooltipTimer.again();
        }
        else
            hide_tooltip(); // autopop
    }

    void toolbar_button::hide_tooltip()
    {
        iTooltipTimer.cancel();
        iTooltipTimer.set_duration(tooltip::INITIAL_DELAY);
        iTooltip.reset();
    }

    void toolbar_button::update_state()
    {
        if (action().is_checkable())
            set_checkable();
        // its image or, for an action that has none, its text (otherwise the button would be empty)
        label().set_placement(action().image().is_empty() ? label_placement::TextHorizontal : label_placement::ImageVertical);
        set_text(action().button_text());
        set_image(action().image());
        image_widget().set_aspect_ratio(aspect_ratio::KeepExpanding);
    }
}