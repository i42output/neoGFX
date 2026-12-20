// dock.cpp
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
#include <neogfx/gui/widget/dock.hpp>
#include <neogfx/gui/widget/i_dockable.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/window/i_native_window.hpp>

namespace neogfx
{
    namespace
    {
        std::vector<dock*>& dock_registry()
        {
            static std::vector<dock*> sDocks;
            return sDocks;
        }
    }

    dock::dock(i_widget& aParent, dock_area aArea, optional_size const& aInitialSize, optional_size const& aInitialWeight) :
        base_type{ neogfx::decoration_style::Dock | neogfx::decoration_style::Resizable, aParent, 
            ((aArea & dock_area::Vertical) != dock_area::None ? splitter_style::Vertical : splitter_style::Horizontal) | splitter_style::DrawGrip }, 
        iArea { aArea }
    {
        if (aInitialSize)
            parent_layout().set_fixed_size(aInitialSize);
        if (aInitialWeight)
            parent_layout().set_weight(aInitialWeight);
        init();
    }

    dock::dock(i_layout& aLayout, dock_area aArea, optional_size const& aInitialSize, optional_size const& aInitialWeight) :
        base_type{ neogfx::decoration_style::Dock | neogfx::decoration_style::Resizable, aLayout, 
            ((aArea & dock_area::Vertical) != dock_area::None ? splitter_style::Vertical : splitter_style::Horizontal) | splitter_style::DrawGrip },
        iArea{ aArea }
    {
        if (aInitialSize)
            parent_layout().set_fixed_size(aInitialSize);
        if (aInitialWeight)
            parent_layout().set_weight(aInitialWeight);
        init();
    }

    dock::~dock()
    {
        std::erase(dock_registry(), this);
    }

    std::vector<dock*> const& dock::docks()
    {
        return dock_registry();
    }

    dock_area dock::area() const
    {
        return iArea;
    }

    void dock::set_area(dock_area aArea)
    {
        if (iArea != aArea)
        {
            iArea = aArea;
            update_layout(false, false);
        }
    }

    const dock::item_list& dock::items() const
    {
        return iItems;
    }

    std::optional<std::uint32_t> dock::drop_index(point const& aDesktopPosition) const
    {
        if (!effectively_visible() || !has_root() || !root().has_native_window())
            return {};
        auto const position = aDesktopPosition - root().native_window().surface_position() - to_window_coordinates(point{});
        if (!client_rect().contains(position))
            return {};
        // (before the first item shown whose middle is beyond the position, else after them all)
        bool const vertical = (layout().direction() == layout_direction::Vertical);
        for (std::uint32_t index = 0u; index < iItems.size(); ++index)
        {
            auto const& item = iItems[index]->as_widget();
            if (!item.visible())
                continue;
            auto const middle = rect{ item.position(), item.extents() }.center();
            if ((vertical ? position.y : position.x) < (vertical ? middle.y : middle.x))
                return index;
        }
        return static_cast<std::uint32_t>(iItems.size());
    }

    void dock::set_drop_indicator(std::optional<std::uint32_t> const& aIndex)
    {
        if (iDropIndicator != aIndex)
        {
            iDropIndicator = aIndex;
            update(true);
        }
    }

    void dock::add(const abstract_item& aItem)
    {
        add_at(static_cast<std::uint32_t>(iItems.size()), aItem);
    }

    void dock::add_at(std::uint32_t aIndex, const abstract_item& aItem)
    {
        aIndex = std::min<std::uint32_t>(aIndex, static_cast<std::uint32_t>(iItems.size()));
        // (in the layout, before the widget of the item that follows it)
        layout_item_index layoutIndex = layout().count();
        if (aIndex < iItems.size())
            if (auto const next = layout().find(iItems[aIndex]->as_widget()))
                layoutIndex = *next;
        iItems.insert(std::next(iItems.begin(), aIndex), aItem);
        try
        {
            layout().add_at(layoutIndex, aItem->as_widget());
        }
        catch (...)
        {
            iItems.erase(std::next(iItems.begin(), aIndex));
            throw;
        }
    }

    void dock::remove(const abstract_item& aItem)
    {
        auto existing = std::find(iItems.begin(), iItems.end(), aItem);
        if (existing == iItems.end())
            throw item_not_found();
        layout().remove(aItem->as_widget());
        iItems.erase(existing);
    }

    neogfx::size_policy dock::size_policy() const
    {
        if (has_size_policy())
            return base_type::size_policy();
        if ((area() & dock_area::Horizontal) != dock_area::None)
        {
            if ((autoscale() & neogfx::autoscale::Active) == neogfx::autoscale::Active)
                return neogfx::size_policy{ size_constraint::Expanding, size_constraint::MinimumExpanding };
            else
                return neogfx::size_policy{ size_constraint::Expanding, size_constraint::Fixed };
        }
        else if ((area() & dock_area::Vertical) != dock_area::None)
        {
            if ((autoscale() & neogfx::autoscale::Active) == neogfx::autoscale::Active)
                return neogfx::size_policy{ size_constraint::MinimumExpanding, size_constraint::Expanding };
            else
                return neogfx::size_policy{ size_constraint::Fixed, size_constraint::Expanding };
        }
        return base_type::size_policy();
    }

    widget_part dock::part(const point& aPosition) const
    {
        // the edge that resizes it is all of the gap (with the grip in the middle of it) between it and what it is docked beside: our 
        // padding and theirs, which is the same size
        auto const bounds = to_client_coordinates(non_client_rect());
        auto const gap = internal_spacing();
        switch (area())
        {
        case dock_area::Left:
            if (rect{ point{ bounds.right() - gap.right, bounds.top() }, size{ gap.right * 2.0, bounds.height() } }.contains(aPosition))
                return widget_part{ *this, widget_part::BorderRight };
            break;
        case dock_area::Right:
            if (rect{ point{ bounds.left() - gap.left, bounds.top() }, size{ gap.left * 2.0, bounds.height() } }.contains(aPosition))
                return widget_part{ *this, widget_part::BorderLeft };
            break;
        case dock_area::Top:
            if (rect{ point{ bounds.left(), bounds.bottom() - gap.bottom }, size{ bounds.width(), gap.bottom * 2.0 } }.contains(aPosition))
                return widget_part{ *this, widget_part::BorderBottom };
            break;
        case dock_area::Bottom:
            if (rect{ point{ bounds.left(), bounds.top() - gap.top }, size{ bounds.width(), gap.top * 2.0 } }.contains(aPosition))
                return widget_part{ *this, widget_part::BorderTop };
            break;
        default:
            break;
        }
        return base_type::part(aPosition);
    }

    bool dock::part_active(widget_part aPart) const
    {
        switch (aPart.part)
        {
        case widget_part::BorderLeft:
            return area() == dock_area::Right;
        case widget_part::BorderTop:
            return area() == dock_area::Bottom;
        case widget_part::BorderRight:
            return area() == dock_area::Left;
        case widget_part::BorderBottom:
            return area() == dock_area::Top;
        case widget_part::Border:
        case widget_part::BorderTopLeft:
        case widget_part::BorderTopRight:
        case widget_part::BorderBottomRight:
        case widget_part::BorderBottomLeft:
            return false;
        }
        return base_type::part_active(aPart);
    }

    color dock::palette_color(color_role aColorRole) const
    {
        if (has_palette_color(aColorRole))
            return base_type::palette_color(aColorRole);
        if (aColorRole == color_role::Background)
                return container_background_color();
        return base_type::palette_color(aColorRole);
    }

    bool dock::show(bool aVisible)
    {
        bool result = base_type::show(aVisible);
        if (visible())
            parent_layout().enable();
        else
            parent_layout().disable();
        fix_weightings(false);
        update_layout();
        return result;
    }

    void dock::paint(i_graphics_context& aGc) const
    {
        base_type::paint(aGc);
        if (!iDropIndicator)
            return;
        // (a line in the gap where the pane would go: before the first item shown from the index, else after the last shown)
        bool const vertical = (layout().direction() == layout_direction::Vertical);
        scalar const gap = std::max<scalar>(vertical ? layout().spacing().cy : layout().spacing().cx, 2.0_dip);
        scalar const thickness = std::min<scalar>(gap, 3.0_dip);
        auto const client = client_rect();
        std::optional<scalar> at;
        for (std::uint32_t index = *iDropIndicator; index < iItems.size() && !at; ++index)
            if (iItems[index]->as_widget().visible())
            {
                auto const& item = iItems[index]->as_widget();
                at = (vertical ? item.position().y : item.position().x) - gap / 2.0;
            }
        if (!at)
            for (std::uint32_t index = std::min<std::uint32_t>(*iDropIndicator, static_cast<std::uint32_t>(iItems.size())); index-- > 0u && !at;)
                if (iItems[index]->as_widget().visible())
                {
                    auto const& item = iItems[index]->as_widget();
                    at = (vertical ? item.position().y + item.extents().cy : item.position().x + item.extents().cx) + gap / 2.0;
                }
        if (!at)
            at = vertical ? client.center().y : client.center().x;
        auto const line = vertical ?
            rect{ point{ client.left(), *at - thickness / 2.0 }, size{ client.width(), thickness } } :
            rect{ point{ *at - thickness / 2.0, client.top() }, size{ thickness, client.height() } };
        aGc.fill_rect(line, palette_color(color_role::Selection));
    }

    void dock::init()
    {
        dock_registry().push_back(this);
        parent_layout().set_autoscale(neogfx::autoscale::LockFixedSize);
        iParentLayoutSizePolicyDelegate.emplace(
            get_property(parent_layout(), "SizePolicy"), SizePolicy,
            [this]() -> optional_size_policy { return size_policy(); });
        set_padding(service<i_app>().current_style().padding(padding_role::Dock));
        layout().set_padding(neogfx::padding{}, false);
        layout().set_spacing(padding().top_left().to_vec2() * 2.0, false);
        set_background_opacity(1.0);
        update_layout();
    }
}