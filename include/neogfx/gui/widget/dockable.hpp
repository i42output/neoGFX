// dockable.hpp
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

#include <string>

#include <neolib/task/timer.hpp>

#include <neogfx/gui/widget/i_dock.hpp>
#include <neogfx/gui/widget/i_dockable.hpp>
#include <neogfx/gui/widget/framed_widget.hpp>
#include <neogfx/gui/widget/decorated.hpp>
#include <neogfx/gui/widget/timer.hpp>

namespace neogfx
{
    class dockable : public decorated<framed_widget<>, reference_counted<i_dockable>>
    {
        meta_object(decorated<framed_widget<>, reference_counted<i_dockable>>)
    public:
        define_declared_event(Docked, docked, i_dock&)
        define_declared_event(Undocked, undocked, i_dock&)
        define_declared_event(FloatingChanged, floating_changed)
        define_declared_event(FloatingGeometryChanged, floating_geometry_changed)
    public:
        typedef i_dockable abstract_type;
    private:
        class pane_window;
    public:
        dockable(std::shared_ptr<i_widget> aDockableWidget, string const& aTitle = string{}, dock_area aAcceptableDocks = dock_area::Any);
        ~dockable();
    public:
        const neolib::string& title() const override;
    public:
        bool can_dock(const i_dock& aDock) const override;
        bool is_docked() const override;
        const i_dock& which_dock() const override;
        i_dock& which_dock() override;
        void dock(i_dock& aDock) override;
        void dock_at(i_dock& aDock, std::uint32_t aIndex) override;
        void undock() override;
    public:
        bool is_floating() const override;
        optional_rect floating_geometry() const override;
        void float_at(optional_rect const& aGeometry = {}) override;
        i_window& floating_window(); // (throws not_floating if never floated)
    public:
        const i_widget& docked_widget() const override;
        i_widget& docked_widget() override;
    public:
        size minimum_size(optional_size const& aAvailableSpace = {}) const override;
    protected:
        void focus_gained(focus_reason aFocusReason) override;
    protected:
        color frame_color() const override;
    public:
        template <typename WidgetType>
        const WidgetType& docked_widget() const
        {
            return static_cast<const WidgetType&>(docked_widget());
        }
        template <typename WidgetType>
        WidgetType& docked_widget()
        {
            return static_cast<WidgetType&>(docked_widget());
        }
    private:
        void dock_back();
        void track_floating();
        void set_drop_target(i_dock* aDock, std::optional<std::uint32_t> const& aIndex = {});
    private:
        translatable<string> iTitle; // (the title bar keeps its own up to date)
        dock_area iAcceptableDocks;
        std::shared_ptr<i_widget> iDockedWidget;
        i_dock* iDock;
        i_dock* iLastDock = nullptr; // (where the pin button of its window docks it while floating)
        std::uint32_t iLastDockIndex = 0u;
        std::unique_ptr<pane_window> iFloatingWindow; // (kept while docked, hidden, for when it floats again)
        bool iFloating = false;
        optional_rect iFloatingGeometry;
        optional_rect iRestingGeometry; // (the window's while the mouse button is up (as first seen): changed while down (moving), it is being dragged)
        optional_point iBeginMove; // (dragged off its dock: the window's drag to begin (window coordinates))
        i_dock* iDropTarget = nullptr;
        std::uint32_t iDropIndex = 0u;
        std::optional<widget_timer> iFloatTracker;
        sink iSink;
    };

    struct not_floating : std::logic_error { not_floating() : std::logic_error{ "neogfx::not_floating" } {} };

    template <typename WidgetType, typename... Args>
    inline dockable make_dockable(string const& aTitle = string{}, dock_area aAcceptableDocks = dock_area::Any, Args&&... aArgs)
    {
        return dockable{ std::make_shared<WidgetType>(std::forward<Args>(aArgs)...), aTitle, aAcceptableDocks };
    }
    template <typename WidgetType, typename... Args>
    static std::shared_ptr<i_dockable> make_shared_dockable(string const& aTitle = string{}, dock_area aAcceptableDocks = dock_area::Any, Args&&... aArgs)
    {
        return std::make_shared<dockable>(std::make_shared<WidgetType>(std::forward<Args>(aArgs)...), aTitle, aAcceptableDocks);
    }
}