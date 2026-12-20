// node_widget.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2020 Leigh Johnston
  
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

#include <random>

#include <neogfx/gui/widget/widget.hpp>
#include <neogfx/gui/layout/spacer.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/image_widget.hpp>
#include <neogfx/tools/DesignStudio/i_element.hpp>
#include <neogfx/tools/DesignStudio/node.hpp>

namespace neogfx::DesignStudio
{
    template <typename PinType>
    class node_pin_widget : public widget<>, public i_pin_widget
    {
        typedef widget<> base_type;
    public:
        node_pin_widget(PinType& aPin) :
            iPin{ aPin },
            iLayout{ *this, alignment::Left | alignment::VCenter },
            iPinIcon{ iLayout, image{ ":/neogfx/DesignStudio/default_nel/resources/circle-outline.png" } }
        {
            iPinIcon.set_fixed_size(size{ 12.0_dip });
            iPin.set_widget(*this);
            iSink += iPin.get().connection_added([&](i_node_connection&)
            {
                iPinIcon.set_image(image{ iPin.connected() ? ":/neogfx/DesignStudio/default_nel/resources/circle.png" : ":/neogfx/DesignStudio/default_nel/resources/circle-outline.png" });
            });
            iSink += iPin.get().connection_removed([&](i_node_connection&)
            {
                iPinIcon.set_image(image{ iPin.connected() ? ":/neogfx/DesignStudio/default_nel/resources/circle.png" : ":/neogfx/DesignStudio/default_nel/resources/circle-outline.png" });
            });
        }
    public:
        color_or_gradient color() const override
        {
            return iPinIcon.image_color() != none ? iPinIcon.image_color() : palette_color(color_role::Text);
        }
        i_widget const& icon() const override
        {
            return iPinIcon;
        }
        i_widget& icon() override
        {
            return iPinIcon;
        }
    private:
        PinType& iPin;
        horizontal_layout iLayout;
        image_widget iPinIcon;
        sink iSink;
    };

    class node_input_pin_widget : public node_pin_widget<i_node_input_pin>
    {
        typedef node_pin_widget<i_node_input_pin> base_type;
    public:
        using base_type::base_type;
    };

    class node_output_pin_widget : public node_pin_widget<i_node_output_pin>
    {
        typedef node_pin_widget<i_node_output_pin> base_type;
    public:
        using base_type::base_type;
    };

    class node_widget : public widget<>
    {
        typedef widget<> base_type;
    public:
        node_widget(i_element& aElement);
    protected:
        widget_part part(const point& aPosition) const override;
    protected:
        void layout_items(bool aDefer = false) override;
    protected:
        void paint(i_graphics_context& aGc) const override;
    protected:
        double background_opacity() const override;
        color palette_color(color_role aColorRole) const override;
    protected:
        const i_widget& get_widget_at(const point& aPosition) const override;
    private:
        rect node_title_rect() const;
    private:
        i_node& iNode;
        sink iSink;
        vertical_layout iLayout;
        vertical_layout iTitleLayout;
        horizontal_layout iPanelLayout;
        vertical_layout iInputPanel;
        horizontal_spacer iPanelSpacer;
        vertical_layout iOutputPanel;
        label iTitle;
    };

    template <>
    struct element_traits<node_widget> : element_traits<i_element>
    {
        typedef node base;
    };
}
