// default_skin.cpp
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

#include <neolib/task/thread.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/gfx/gradient.hpp>
#include <neogfx/gui/widget/i_widget.hpp>
#include <neogfx/gui/widget/i_tab_container.hpp>
#include <neogfx/gui/widget/default_skin.hpp>

namespace neogfx
{
    namespace
    {
        // a two colour gradient, kept for the colours most recently asked for: a button's face is such a gradient and making one 
        // (a new object in the gradient manager) for every paint of every button was most of the cost of painting a button
        gradient const& two_color_gradient(color const& aStart, color const& aEnd)
        {
            struct entry
            {
                color start;
                color end;
                gradient value;
            };
            std::size_t constexpr Capacity = 32u;
            // (never destroyed: a gradient releases itself through the gradient manager, which may already be gone at exit)
            static std::vector<entry>& sEntries = *new std::vector<entry>{};
            static std::size_t sNext = 0u;
            for (auto const& e : sEntries)
                if (e.start == aStart && e.end == aEnd)
                    return e.value;
            if (sEntries.size() < Capacity)
            {
                sEntries.reserve(Capacity);
                sEntries.push_back(entry{ aStart, aEnd, gradient{ aStart, aEnd } });
                return sEntries.back().value;
            }
            auto& e = sEntries[sNext];
            sNext = (sNext + 1u) % Capacity;
            e = entry{ aStart, aEnd, gradient{ aStart, aEnd } };
            return e.value;
        }
    }

    inline color default_border_color(i_widget const& aWidget)
    {
        auto const result = aWidget.container_background_color().mid(aWidget.palette_color(color_role::Base));
        if (result.similar_intensity(aWidget.container_background_color(), 0.05))
            return result.shaded(0x20);
        return result;
    }

    std::string const& default_skin::name() const
    {
        static const std::string sName = "Lunar";
        return sName;
    }

    bool default_skin::has_fallback() const
    {
        return false;
    }

    i_skin& default_skin::fallback()
    {
        throw no_fallback();
    }

    void default_skin::activate()
    {
    }

    void default_skin::deactivate()
    {
    }

    size default_skin::preferred_size(skin_element aElement, optional_size const& aDesiredSize) const
    {
        switch (aElement)
        {
        case skin_element::CheckBox:
            return (aDesiredSize == std::nullopt ? size{ 3.5_mm, 3.5_mm } : size{ 3.5_mm, 3.5_mm }.max(*aDesiredSize)).ceil();
        case skin_element::RadioButton:
            return (aDesiredSize == std::nullopt ? size{ 3.5_mm, 3.5_mm } : size{ 3.5_mm, 3.5_mm }.max(*aDesiredSize)).ceil();
        case skin_element::ProgressBar:
            return (aDesiredSize == std::nullopt ? size{ 20.0_mm, 3.5_mm } : size{ 20.0_mm, 3.5_mm }.max(*aDesiredSize)).ceil();
        default:
            return {};
        }
    }

    dimension default_skin::push_button_border_width(const i_skinnable_item&, bool, dimension aBorderWidth) const
    {
        // (a default button's frame is the same width: its thicker inner frame is drawn by draw_push_button)
        return aBorderWidth;
    }

    dimension default_skin::window_frame_width(const i_skinnable_item&, dimension aFrameWidth) const
    {
        return aFrameWidth;
    }

    void default_skin::adjust_title_bar_appearance(const i_skinnable_item&, title_bar_appearance&) const
    {
        // (the title bar's usual appearance)
    }

    void default_skin::draw_push_button(i_graphics_context& aGc, const i_skinnable_item& aItem, const i_push_button& aButton, const push_button_appearance& aAppearance) const
    {
        scoped_units su{ aItem.as_widget(), units::Pixels };

        color const& faceColor = aAppearance.faceColor;
        color const colorStart = faceColor.lighter(0x0A);
        color const colorEnd = faceColor;
        color const& outerBorderColor = aAppearance.outerBorderColor;
        color const& innerBorderColor = aAppearance.innerBorderColor;
        auto const& lineStyle = aAppearance.lineStyle;
        auto const penWidth = aAppearance.borderWidth;
        bool const spotColor = aAppearance.spotColor;

        if (aAppearance.borderRadii.has_value())
        {
            pen outline{ outerBorderColor, penWidth, lineStyle.value_or(line_style::Solid) };
            if (outerBorderColor != innerBorderColor || aAppearance.defaultButton)
                outline.set_secondary_color(innerBorderColor);
            if (aAppearance.defaultButton)
                outline.set_secondary_width(penWidth * 2.0); // (a default button: the same outer frame but an inner frame twice as thick)
            rect outlineRect = aAppearance.boundingRect;
            outlineRect.inflate(penWidth / 2.0);
            aGc.draw_ellipse_rect(
                outlineRect,
                aAppearance.borderRadii.value().first,
                aAppearance.borderRadii.value().second,
                outline,
                !spotColor ? 
                    brush{ two_color_gradient(colorStart, colorEnd) } :
                    brush{ faceColor });
        }
        else
        {
            auto const& outlinePath = aAppearance.outline;

            switch (aButton.style())
            {
            case push_button_style::Normal:
            case push_button_style::ButtonBox:
            case push_button_style::Tab:
            case push_button_style::DropList:
            case push_button_style::SpinBox:
                {
                    pen outline{ outerBorderColor, penWidth, lineStyle.value_or(line_style::Solid), false };
                    if (outerBorderColor != innerBorderColor || aAppearance.defaultButton)
                        outline.set_secondary_color(innerBorderColor);
                    if (aAppearance.defaultButton)
                        outline.set_secondary_width(penWidth * 2.0); // (a default button: the same outer frame but an inner frame twice as thick)
                    aGc.draw_path(
                        outlinePath, 
                        outline,
                        !spotColor ? brush{ two_color_gradient(colorStart, colorEnd) } : brush{ faceColor });
                }
                break;
            case push_button_style::Toolbar:
            case push_button_style::TitleBar:
                if (!spotColor)
                    aGc.fill_path(outlinePath, two_color_gradient(colorStart.with_lightness(colorStart.to_hsl().lightness() + 0.1), colorEnd));
                else
                    aGc.fill_path(outlinePath, faceColor);
                break;
            case push_button_style::ItemViewHeader:
                if (!spotColor)
                    aGc.fill_path(outlinePath, two_color_gradient(colorStart, colorEnd));
                else
                    aGc.fill_path(outlinePath, faceColor);
                break;
            }
        }
        if (aItem.as_widget().has_focus())
        {
            rect focusRect = aAppearance.boundingRect;
            focusRect.deflate(2.0, 2.0);
            aGc.draw_focus_rect(focusRect);
        }
    }

    void default_skin::push_button_text_color(const i_skinnable_item&, const i_push_button&, const push_button_appearance&, i_optional<color>& aTextColor) const
    {
        aTextColor.reset();
    }

    void default_skin::draw_scrollbar(i_graphics_context& aGc, const i_skinnable_item& aItem, const i_scrollbar& aScrollbar) const
    {
        if (!aScrollbar.visible() || aScrollbar.auto_hidden())
            return;
        scoped_units su{ aItem.as_widget(), units::Pixels };
        rect const g = aItem.element_rect(skin_element::Scrollbar);
        auto const width = aScrollbar.width();
        color scrollbarColor = aScrollbar.container().scrollbar_color(aScrollbar).shaded(0x30);
        color backgroundColor = scrollbarColor.unshaded(0x30);
        bool const noThumb = (aScrollbar.maximum() - aScrollbar.minimum() <= aScrollbar.page());
        if (aScrollbar.type() == scrollbar_style::Normal)
            aGc.fill_rect(g, backgroundColor);
        else if (aScrollbar.type() == scrollbar_style::Menu)
        {
            auto g1 = g;
            auto g2 = g;
            if (aScrollbar.orientation() == scrollbar_orientation::Vertical)
            {
                g1.cy = width;
                g2.y = g2.y + g2.cy - width;
                g2.cy = g1.cy;
            }
            else
            {
                g1.cx = width;
                g2.x = g2.x + g2.cx - width;
                g2.cx = g1.cx;
            }
            aGc.fill_rect(g1, backgroundColor);
            aGc.fill_rect(g2, backgroundColor);
        }
        else if (aScrollbar.type() == scrollbar_style::Scroller)
        {
            auto g1 = g;
            auto g2 = g;
            if (aScrollbar.orientation() == scrollbar_orientation::Vertical)
            {
                g1.y = g1.y + g1.cy - width * 2.0;
                g1.cy = width;
                g2.y = g2.y + g2.cy - width;
                g2.cy = g1.cy;
            }
            else
            {
                g1.x = g1.x + g1.cx - width * 2.0;
                g1.cx = width;
                g2.x = g2.x + g2.cx - width;
                g2.cx = g1.cx;
            }
            aGc.fill_rect(g1, backgroundColor);
            aGc.fill_rect(g2, backgroundColor);
            if (aScrollbar.position() != aScrollbar.minimum())
            {
                auto fadeRect = g;
                if (aScrollbar.orientation() == scrollbar_orientation::Vertical)
                    fadeRect.cy = width;
                else
                    fadeRect.cx = width;
                aGc.fill_rect(fadeRect, gradient
                    {
                        gradient::color_stop_list{ { 0.0, backgroundColor }, { 1.0, backgroundColor } },
                        gradient::alpha_stop_list{ { 0.0, 0xFF_u8 }, { 1.0, 0x00_u8 } },
                        aScrollbar.orientation() == scrollbar_orientation::Vertical ? gradient_direction::Vertical : gradient_direction::Horizontal
                    });
            }
            if (aScrollbar.position() != aScrollbar.maximum() - aScrollbar.page())
            {
                auto fadeRect = g;
                if (aScrollbar.orientation() == scrollbar_orientation::Vertical)
                {
                    fadeRect.y = fadeRect.y + fadeRect.cy - width * 3.0;
                    fadeRect.cy = width;
                }
                else
                {
                    fadeRect.x = fadeRect.x + fadeRect.cx - width * 3.0;
                    fadeRect.cx = width;
                }
                aGc.fill_rect(fadeRect, gradient
                    {
                        gradient::color_stop_list{ { 0.0, backgroundColor }, { 1.0, backgroundColor } },
                        gradient::alpha_stop_list{ { 0.0, 0x00_u8 },{ 1.0, 0xFF_u8 } },
                        aScrollbar.orientation() == scrollbar_orientation::Vertical ? gradient_direction::Vertical : gradient_direction::Horizontal
                    });
            }
        }

        const dimension padding = 3.0_dip;
        rect rectUpButton = aItem.element_rect(skin_element::ScrollbarUpArrow).deflate(padding, padding);
        rect rectDownButton = aItem.element_rect(skin_element::ScrollbarDownArrow).deflate(padding, padding);
        if (aScrollbar.orientation() == scrollbar_orientation::Vertical)
        {
            coordinate x = std::floor(rectUpButton.center().x);
            coordinate w = 1.0;
            for (coordinate y = 0.0; y < rectUpButton.height(); ++y)
            {
                aGc.fill_rect(rect{ point{ x, std::floor(y + rectUpButton.top()) }, size{ w, 1.0 } },
                    scrollbarColor.shaded(noThumb || aScrollbar.position() == aScrollbar.minimum() ? 0x00 : aScrollbar.clicked_element()== scrollbar_element::UpButton ? 0x60 : aScrollbar.hovering_element() == scrollbar_element::UpButton ? 0x30 : 0x00) );
                aGc.fill_rect(rect{ point{ x, std::floor(rectDownButton.bottom() - y) }, size{ w, 1.0 } },
                    scrollbarColor.shaded(noThumb || aScrollbar.position() == aScrollbar.maximum() - aScrollbar.page() ? 0x00 : aScrollbar.clicked_element() == scrollbar_element::DownButton ? 0x60 : aScrollbar.hovering_element() == scrollbar_element::DownButton ? 0x30 : 0x00));
                x -= 1.0;
                w += 2.0;
            }
        }
        else
        {
            coordinate y = std::floor(rectUpButton.center().y);
            coordinate h = 1.0;
            for (coordinate x = 0.0; x < rectUpButton.width(); ++x)
            {
                aGc.fill_rect(rect{ point{ std::floor(x + rectUpButton.left()), y }, size{ 1.0, h } },
                    scrollbarColor.shaded(noThumb || aScrollbar.position() == aScrollbar.minimum() ? 0x00 : aScrollbar.clicked_element() == scrollbar_element::UpButton ? 0x60 : aScrollbar.hovering_element() == scrollbar_element::UpButton ? 0x30 : 0x00));
                aGc.fill_rect(rect{ point{ std::floor(rectDownButton.right() - x), y }, size{ 1.0, h } },
                    scrollbarColor.shaded(noThumb || aScrollbar.position() == aScrollbar.maximum() - aScrollbar.page() ? 0x00 : aScrollbar.clicked_element() == scrollbar_element::DownButton ? 0x60 : aScrollbar.hovering_element() == scrollbar_element::DownButton ? 0x30 : 0x00));
                y -= 1.0;
                h += 2.0;
            }
        }
        if (aScrollbar.type() == scrollbar_style::Normal && !noThumb)
            aGc.fill_rect(aItem.element_rect(skin_element::ScrollbarThumb).deflate(aScrollbar.orientation() == scrollbar_orientation::Vertical ? padding : 0.0, aScrollbar.orientation() == scrollbar_orientation::Vertical ? 0.0 : padding),
                scrollbarColor.shaded(aScrollbar.clicked_element() == scrollbar_element::Thumb ? 0x60 : aScrollbar.hovering_element() == scrollbar_element::Thumb ? 0x30 : 0x00));;
    }

    void default_skin::draw_check_box(i_graphics_context& aGc, const i_skinnable_item& aItem, const button_checked_state& aCheckedState) const
    {
        auto const& widget = aItem.as_widget();
        scoped_units su{ widget, units::Pixels };
        rect boxRect = aItem.element_rect(skin_element::CheckBox);
        auto enabledAlphaCoefficient = widget.effectively_enabled() ? 1.0 : 0.25;
        color hoverColor = service<i_app>().current_style().palette().color(color_role::Hover).same_lightness_as(widget.base_color().shaded(0x20));
        if (widget.capturing() && widget.capture_position() && aItem.element_rect(skin_element::ClickableArea).contains(*widget.capture_position()))
            widget.base_color().dark() ? hoverColor.lighten(0x20) : hoverColor.darken(0x20);
        color const fillColor = widget.enabled() && !widget.ignore_mouse_events() && aItem.element_rect(skin_element::ClickableArea).contains(widget.capture_position() ? *widget.capture_position() : widget.mouse_position()) ?
            hoverColor : widget.base_color();
        aGc.fill_rect(boxRect, fillColor.with_combined_alpha(enabledAlphaCoefficient));
        color borderColor = default_border_color(widget);
        aGc.draw_rect(boxRect, pen{ borderColor.with_combined_alpha(enabledAlphaCoefficient), 1.0 });
        boxRect.deflate(3.0_dip, 3.0_dip);
        if (aCheckedState != std::nullopt && *aCheckedState == true)
        {
            /* todo: draw tick image eye candy */
            scoped_snap_to_pixel snap{ aGc, false };
            aGc.draw_line(boxRect.top_left(), boxRect.bottom_right(), pen{ service<i_app>().current_style().palette().color(color_role::PrimaryAccent).with_combined_alpha(enabledAlphaCoefficient), 2.0_dip, false });
            aGc.draw_line(boxRect.bottom_left(), boxRect.top_right(), pen{ service<i_app>().current_style().palette().color(color_role::PrimaryAccent).with_combined_alpha(enabledAlphaCoefficient), 2.0_dip, false });
        }
        else if (aCheckedState == std::nullopt)
            aGc.fill_rect(boxRect, service<i_app>().current_style().palette().color(color_role::PrimaryAccent).with_combined_alpha(enabledAlphaCoefficient));
    }

    void default_skin::draw_radio_button(i_graphics_context& aGc, const i_skinnable_item& aItem, const button_checked_state& aCheckedState) const
    {
        auto const& widget = aItem.as_widget();
        scoped_units su{ widget, units::Pixels };
        rect discRect = aItem.element_rect(skin_element::RadioButton);
        auto enabledAlphaCoefficient = widget.effectively_enabled() ? 1.0 : 0.25;
        color borderColor = default_border_color(widget);
        aGc.fill_circle(discRect.center(), discRect.width() / 2.0, borderColor.with_combined_alpha(enabledAlphaCoefficient));
        discRect.deflate(1.0, 1.0);
        color hoverColor = service<i_app>().current_style().palette().color(color_role::Hover).same_lightness_as(widget.base_color().shaded(0x20));
        if (widget.capturing())
            widget.base_color().dark() ? hoverColor.lighten(0x20) : hoverColor.darken(0x20);
        color fillColor = widget.effectively_enabled() && !widget.ignore_mouse_events() && aItem.element_rect(skin_element::ClickableArea).contains(widget.mouse_position()) ?
            hoverColor : widget.base_color();
        aGc.fill_circle(discRect.center(), discRect.width() / 2.0, fillColor.with_combined_alpha(enabledAlphaCoefficient));
        discRect.deflate(3.0_dip, 3.0_dip);
        if (aCheckedState != std::nullopt && *aCheckedState == true)
            aGc.fill_circle(discRect.center(), discRect.width() / 2.0, service<i_app>().current_style().palette().color(color_role::PrimaryAccent).with_combined_alpha(enabledAlphaCoefficient));
    }

    void default_skin::draw_tree_expander(i_graphics_context& aGc, const i_skinnable_item& aItem, bool aExpandedState) const
    {
        auto const expanderRect = aItem.element_rect(skin_element::TreeExpander);
        auto const expanderColor = aItem.element_color(skin_element::TreeExpander) ? aItem.element_color(skin_element::TreeExpander).value() : aItem.is_widget() && aItem.as_widget().has_base_color() ? aItem.as_widget().base_color() : service<i_app>().current_style().palette().color(color_role::Text);
        thread_local neogfx::game::mesh mesh{ {}, neogfx::game::vertices_2d{ 3, neogfx::vec2f{} }, neogfx::game::default_faces(3) };
        auto const d1 = static_cast<float>(3.0_dip);
        auto const d2 = static_cast<float>(1.0_dip);
        if (!aExpandedState)
            mesh.vertices = { vec3f{ -d1 + d2, -d1 - d2 }, vec3f{ d1 - d2, 0.0f }, vec3f{ -d1 + d2, d1 + d2 } };
        else
            mesh.vertices = { vec3f{ -d1, d1 }, vec3f{ d1, -d1 }, vec3f{ d1, d1 } };
        if (!aExpandedState)
            aGc.draw_shape(mesh, expanderRect.center().to_vec3(), expanderColor);
        else
            aGc.fill_shape(mesh, expanderRect.center().to_vec3(), expanderColor);
    }

    void default_skin::draw_slider(i_graphics_context& aGc, const i_skinnable_item& aItem, slider_orientation aOrientation, double aNormalizedValue, bool aDragging, i_optional<color_or_gradient::abstract_type> const& aBarColor) const
    {
        auto const& widget = aItem.as_widget();
        scoped_units su{ widget, units::Pixels };
        optional_color_or_gradient const barColor{ aBarColor };
        rect rectBarBox = aItem.element_rect(skin_element::SliderTrack);
        color ink = widget.background_color().shaded(0x80);
        aGc.fill_rounded_rect(rectBarBox, 2.0, to_brush(barColor ? *barColor : ink));
        rectBarBox.inflate(size{ 1.0, 1.0 });
        aGc.fill_rounded_rect(rectBarBox, 2.0, to_brush(barColor ? *barColor : ink.mid(widget.background_color())));
        rectBarBox.deflate(size{ 1.0, 1.0 });
        rect const rectIndicator = aItem.element_rect(skin_element::SliderThumb);
        point const selection = rectIndicator.center();
        rect selectionRect = rectBarBox;
        if (aOrientation == slider_orientation::Horizontal)
            selectionRect.cx = selection.x - selectionRect.x;
        else
        {
            selectionRect.cy = selectionRect.bottom() - selection.y;
            selectionRect.y = selection.y;
        }
        {
            scoped_scissor ss{ aGc, selectionRect };
            if (aNormalizedValue > 0.0)
                aGc.fill_rounded_rect(rectBarBox, 2.0, to_brush(barColor ? *barColor : service<i_app>().current_style().palette().color(color_role::Selection)));
        }
        color indicatorColor = widget.base_color();
        if (aDragging)
        {
            if (indicatorColor.light(0x40))
                indicatorColor.darken(0x40);
            else
                indicatorColor.lighten(0x40);
        }
        color indicatorBorderColor = indicatorColor.darker(0x40);
        indicatorColor.lighten(0x40);
        aGc.fill_circle(rectIndicator.center(), rectIndicator.width() / 2.0, indicatorBorderColor);
        aGc.fill_circle(rectIndicator.center(), rectIndicator.width() / 2.0 - 1.0, indicatorColor);
    }

    void default_skin::draw_progress_bar(i_graphics_context& aGc, const i_skinnable_item& aItem, const i_progress_bar& aProgressBar) const
    {
        auto const& barRect = aProgressBar.bar_rect();
        auto const color1 = aItem.as_widget().background_color().shaded(0x0B);
        aGc.draw_rounded_rect(barRect, 5.0_dip, pen{ color1.shaded(0x10), 2.0_dip }, color1);
        auto const doneRect = barRect.deflated(delta{ 2.0_dip }).with_cx(barRect.deflated(delta{ 2.0_dip }).cx * ((aProgressBar.value() - aProgressBar.minimum()) / (aProgressBar.maximum() - aProgressBar.minimum())));
        aGc.fill_rounded_rect(doneRect, 5.0_dip, gradient{ gradient::color_stop_list{ { 0.0, color::LightGreen }, { 0.5, color::LightGreen }, { 1.0, color::DarkGreen } }, gradient_direction::Vertical });
        scalar frame = static_cast<scalar>(neolib::this_process::elapsed_ms() % 1000) / 1000.0;
        auto const w = 0.75_cm;
        auto const h = barRect.cy / 1.5;
        auto const frameRect = rect{ point{ barRect.x - w + (barRect.cx + w * 2.0) * frame, barRect.y - h * 0.25 }, size{ w, h } };
        scoped_scissor ss{ aGc, doneRect }; // todo: replace with a stencil
        scoped_filter<blur_filter> filter{ aGc, blur_filter{ frameRect.inflated(size{ w, h }), 2.0, {}, blurring_algorithm::Gaussian, std::min(h * 2.0, 15.0), 4.0} };
        filter.front_buffer().fill_ellipse(frameRect.center(), w * 0.5, h * 0.5, color::LightGreen.with_alpha(0.2));
    }

    void default_skin::draw_separators(i_graphics_context& aGc, const i_skinnable_item& aItem, const i_layout& aLayout) const
    {
        auto ink1 = (aItem.as_widget().has_base_color() ? aItem.as_widget().base_color() : service<i_app>().current_style().palette().color(color_role::Base));
        ink1 = ink1.shaded(0x60);
        auto ink2 = ink1.darker(0x30);
        for (std::uint32_t i = 1u; i < aLayout.count(); ++i) 
        {
            auto const& item1 = aLayout.item_at(i - 1u);
            auto const& item2 = aLayout.item_at(i);
            if (!item1.visible() || !item2.visible())
                continue;
            if (item1.is_layout() && (!item1.as_layout().enabled() || item1.as_layout().count() == 0))
                continue;
            if (item2.is_layout() && (!item2.as_layout().enabled() || item2.as_layout().count() == 0))
                continue;
            auto const sepRect = separator_rect(aLayout, { i - 1u, i });
            if (aLayout.direction() == layout_direction::Horizontal)
            {
                rect const gripRect{ (sepRect.center() - point{ 1.0_dip, 8.5_dip }).ceil(), size{ 2.0_dip, 17.0_dip } };
                for (auto s = gripRect.top_left(); s.y < gripRect.bottom_left().y; s += point{ 0.0, 3.0_dip, })
                {
                    aGc.fill_rect(rect{ s, size{ 2.0_dip, 2.0_dip } }, ink1);
                    aGc.fill_rect(rect{ s, size{ 1.0_dip, 1.0_dip } }, ink2);
                }
            }
            else
            {
                rect const gripRect{ (sepRect.center() - point{ 8.5_dip, 1.0_dip }).ceil(), size{ 17.0_dip, 2.0_dip } };
                for (auto s = gripRect.top_left(); s.x < gripRect.top_right().x; s += point{ 3.0_dip, 0.0 })
                {
                    aGc.fill_rect(rect{ s, size{ 2.0_dip, 2.0_dip } }, ink1);
                    aGc.fill_rect(rect{ s, size{ 1.0_dip, 1.0_dip } }, ink2);
                }
            }
        }
    }

    void default_skin::draw_window_frame(i_graphics_context& aGc, const i_skinnable_item&, const rect& aFrameRect, dimension aFrameWidth, const color& aFrameColor) const
    {
        aGc.draw_rect(aFrameRect, pen{ aFrameColor, aFrameWidth, false });
    }

    void default_skin::draw_title_bar(i_graphics_context&, const i_skinnable_item&, const title_bar_appearance&) const
    {
        // (just the title bar's background)
    }

    void default_skin::draw_title_bar_button(i_graphics_context&, const i_skinnable_item&, widget_part_e, const title_bar_appearance&) const
    {
        // (the button's image is its glyph)
    }

    void default_skin::draw_container_frame(i_graphics_context& aGc, const i_skinnable_item&, const rect& aFrameRect, dimension aFrameWidth, const color& aFrameColor, const color& aInnerFrameColor) const
    {
        auto const lineWidth = aFrameWidth / 2.0;
        rect rectBorder{ aFrameRect };
        rectBorder.deflate(lineWidth, lineWidth);
        aGc.draw_rect(rectBorder, pen{ aInnerFrameColor, lineWidth, false });
        rectBorder.inflate(lineWidth, lineWidth);
        aGc.draw_rect(rectBorder, pen{ aFrameColor, lineWidth, false });
    }

    void default_skin::draw_tab_page_join(i_graphics_context& aGc, const i_skinnable_item& aItem, const i_tab_page& aPage, dimension aFrameWidth, const color& aInnerFrameColor) const
    {
        // a hole in the page's frame the width of the tab, edged with the frame's inner colour
        auto const& page = aItem.as_widget();
        auto const& tab = aPage.tab();
        switch (tab.container().tab_container_style() & tab_container_style::TabAlignmentMask)
        {
        case tab_container_style::TabAlignmentTop:
        case tab_container_style::TabAlignmentBottom:
            {
                auto hole = page.to_client_coordinates(tab.as_widget().non_client_rect().inflate(size{ -aFrameWidth / 2.0, aFrameWidth }).intersection(page.non_client_rect()));
                hole = hole.intersection(page.to_client_coordinates(page.non_client_rect().deflate(size{ aFrameWidth / 2.0, 0.0 })));
                aGc.fill_rect(hole, aInnerFrameColor);
                hole.deflate(size{ aFrameWidth / 2.0, 0.0 });
                aGc.fill_rect(hole, page.background_color());
            }
            break;
        case tab_container_style::TabAlignmentLeft:
        case tab_container_style::TabAlignmentRight:
            {
                auto hole = page.to_client_coordinates(tab.as_widget().non_client_rect().inflate(size{ aFrameWidth, -aFrameWidth / 2.0 }).intersection(page.non_client_rect()));
                hole = hole.intersection(page.to_client_coordinates(page.non_client_rect().deflate(size{ 0.0, aFrameWidth / 2.0 })));
                aGc.fill_rect(hole, aInnerFrameColor);
                hole.deflate(size{ 0.0, aFrameWidth / 2.0 });
                aGc.fill_rect(hole, page.background_color());
            }
            break;
        }
    }
}