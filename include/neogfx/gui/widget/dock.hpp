// dock.hpp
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

#pragma once

#include <neogfx/neogfx.hpp>

#include <neolib/core/vector.hpp>

#include <neogfx/gui/widget/splitter.hpp>
#include <neogfx/gui/widget/i_dock.hpp>
#include <neogfx/gui/widget/i_dockable.hpp>
#include <neogfx/gui/widget/decorated.hpp>

namespace neogfx
{
    class dock : public decorated<splitter, i_dock>
    {
        meta_object(decorated<splitter, i_dock>)
    public:
        using item = ref_ptr<i_dockable>;
        using item_list = neolib::vector<item>;
    private:
        using abstract_item = maybe_abstract_t<item>;
    public:
        dock(i_widget& aParent, dock_area aArea, optional_size const& aInitialSize = {}, optional_size const& aInitialWeight = {});
        dock(i_layout& aLayout, dock_area aArea, optional_size const& aInitialSize = {}, optional_size const& aInitialWeight = {});
        ~dock();
    public:
        // (the docks that exist (e.g. where a floating pane may be dropped))
        static std::vector<dock*> const& docks();
    public:
        dock_area area() const override;
        void set_area(dock_area aArea) override;
    public:
        const item_list& items() const override;
    public:
        std::optional<std::uint32_t> drop_index(point const& aDesktopPosition) const override;
        void set_drop_indicator(std::optional<std::uint32_t> const& aIndex) override;
    private:
        void add(const abstract_item& aItem) override;
        void add_at(std::uint32_t aIndex, const abstract_item& aItem) override;
        void remove(const abstract_item& aItem) override;
    public:
        neogfx::size_policy size_policy() const override;
    public:
        widget_part part(const point& aPosition) const override;
        bool part_active(widget_part aPart) const override;
    public:
        color palette_color(color_role aColorRole) const override;
    public:
        using base_type::show;
        bool show(bool aVisible) override;
    protected:
        void paint(i_graphics_context& aGc) const override;
    private:
        void init();
    private:
        dock_area iArea;
        item_list iItems;
        std::optional<std::uint32_t> iDropIndicator;
        std::optional<property_delegate<optional_size_policy>> iParentLayoutSizePolicyDelegate;
    };
}