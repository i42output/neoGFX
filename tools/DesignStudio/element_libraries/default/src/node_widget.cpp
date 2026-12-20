// node_widget.cpp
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

#include <neogfx/neogfx.hpp>

#include "node_widget.hpp"

namespace neogfx::DesignStudio
{
    node_widget::node_widget(i_element& aElement) :
        iNode{ static_cast<i_node&>(aElement) },
        iLayout{ *this, alignment::Left | alignment::Top },
        iTitleLayout{ iLayout, alignment::Left | alignment::VCenter },
        iPanelLayout{ iLayout, alignment::Top },
        iInputPanel{ iPanelLayout, alignment::Left | alignment::Top },
        iPanelSpacer{ iPanelLayout },
        iOutputPanel{ iPanelLayout, alignment::Right | alignment::Top },
        iTitle{ iTitleLayout, "Node"_t }
    {
        set_padding(neogfx::padding{ 2.0_dip, 2.0_dip, 2.0_dip, 2.0_dip });
        set_minimum_size(size{ 128.0_dip, 128.0_dip });
        iLayout.set_padding(neogfx::padding{ 0.0 });
        iTitleLayout.set_padding(neogfx::padding{ 4.0_dip, 2.0_dip, 4.0_dip, 2.0_dip });
        iTitle.set_size_policy(neogfx::size_policy{ size_constraint::Expanding, size_constraint::Minimum });
        iPanelLayout.set_size_policy(neogfx::size_policy{ size_constraint::Expanding });
        iInputPanel.set_size_policy(neogfx::size_policy{ size_constraint::Expanding });
        iOutputPanel.set_size_policy(neogfx::size_policy{ size_constraint::Expanding });
        iPanelLayout.set_weight(neogfx::size{ 1.0 });
        iInputPanel.set_weight(neogfx::size{ 1.0 });
        iOutputPanel.set_weight(neogfx::size{ 1.0 });
        
        iSink += aElement.context_menu([&](i_menu& aMenu)
        {
        });
        iSink += iNode.input_added([&](i_node_input_pin& aPin) 
        {
            iInputPanel.emplace<node_input_pin_widget>(aPin);
        });
        iSink += iNode.output_added([&](i_node_output_pin& aPin) 
        {
            iOutputPanel.emplace<node_output_pin_widget>(aPin);
        });

        iNode.add_input(*make_ref<node_input_pin>(iNode));
        iNode.add_input(*make_ref<node_input_pin>(iNode));
        iNode.add_input(*make_ref<node_input_pin>(iNode));
        iNode.add_output(*make_ref<node_output_pin>(iNode));

        for (auto& e : iNode.parent())
        {
            auto n = dynamic_cast<i_node*>(&*e);
            if (n && n != &iNode && n->connected_inputs() == 0)
            {
                connect_nodes(*iNode.outputs()[0], *n->inputs()[0]);
                break;
            }
        }
    }

    widget_part node_widget::part(const point& aPosition) const
    {
        return base_type::part(aPosition);
    }

    void node_widget::layout_items(bool aDefer)
    {
        base_type::layout_items(aDefer);
    }

    void node_widget::paint(i_graphics_context& aGc) const
    {
        base_type::paint(aGc);
        auto const nodeColor = palette_color(color_role::Void);
        aGc.draw_rounded_rect(client_rect(), 8.0_dip, nodeColor, nodeColor.with_alpha(0.5));
        scoped_scissor ss{ aGc, node_title_rect() };
        aGc.fill_rounded_rect(node_title_rect(), 8.0_dip, nodeColor.shaded(0x30));
    }

    double node_widget::background_opacity() const
    {
        return 0.0;
    }

    color node_widget::palette_color(color_role aColorRole) const
    {
        return base_type::palette_color(aColorRole);
    }

    const i_widget& node_widget::get_widget_at(const point& aPosition) const
    {
        auto& result = base_type::get_widget_at(aPosition);
        if (&result == this)
            return base_type::parent();
        return result;
    }

    rect node_widget::node_title_rect() const
    {
        return rect{ iTitleLayout.position(), iTitleLayout.extents() };
    }
}
