// dockable.cpp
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

#include <neogfx/gui/window/window.hpp>
#include <neogfx/gui/widget/dock.hpp>
#include <neogfx/gui/widget/tool_title_bar.hpp>
#include <neogfx/gui/widget/dockable.hpp>
#include <neogfx/hid/i_mouse.hpp>

namespace neogfx
{
    // a floating pane's window: a tool window whose title bar (with the pane's title) moves it; its pin button docks the pane again 
    // and its close button (or closing it) hides the pane
    class dockable::pane_window : public window
    {
    public:
        pane_window(dockable& aOwner, i_widget& aParent, rect const& aGeometry) :
            window{ aParent, window_placement{ aGeometry }, aOwner.title(), 
                window_style::TitleBar | window_style::Tool | window_style::Resize | window_style::InitiallyRenderable },
            iOwner{ aOwner }
        {
            set_minimum_size(size{ 96.0_dip, 64.0_dip });
            if (auto* titleBar = dynamic_cast<tool_title_bar*>(&title_bar()))
            {
                titleBar->pin_button().show();
                titleBar->unpin_button().hide();
                iButtonSink += titleBar->pin_button().Clicked([this]() { iOwner.dock_back(); });
                iButtonSink += titleBar->close_button().Clicked([this]() { iOwner.hide(); });
            }
        }
    public:
        bool can_close() const override
        {
            // (closed with its owner (e.g. as the app closes: the owner's window closing, its widgets already gone), or not holding the 
            // pane (it is docked): it goes, the pane left as it is (hiding it would lay out a window that is closing, and be remembered))
            auto const* const ownerSurface = has_parent_window() ? parent_window().find_surface() : nullptr;
            bool const ownerClosing = has_parent_window() && 
                (parent_window().is_closed() || (ownerSurface != nullptr && (ownerSurface->is_closing() || ownerSurface->is_closed())));
            if (!iOwner.is_floating() || ownerClosing)
                return true;
            iOwner.hide();
            return false;
        }
    private:
        dockable& iOwner;
        sink iButtonSink;
    };

    dockable::dockable(std::shared_ptr<i_widget> aDockableWidget, string const& aTitle, dock_area aAcceptableDocks) :
        base_type{ neogfx::decoration_style::Tool },
        iTitle{ aTitle },
        iAcceptableDocks{ aAcceptableDocks },
        iDockedWidget{ aDockableWidget },
        iDock{ nullptr }
    {
        set_weight(size{ 1.0 });
        create_title_bar();
        title_bar().set_title(aTitle);
        iTitle.track(aTitle);
        set_client(docked_widget());
        set_padding(neogfx::padding{});

        // (dragged by its title bar off its dock, it floats, its window following the mouse; docked, its unpin button floats it)
        if (auto* titleBar = dynamic_cast<tool_title_bar*>(&title_bar()))
        {
            iSink += titleBar->Dragged([this, titleBar](point const& aDelta)
            {
                if (!is_docked() || aDelta.magnitude() < 8.0_dip)
                    return;
                auto const pressed = titleBar->mouse_position() - aDelta;
                if (titleBar->capturing())
                    titleBar->release_capture(capture_reason::MouseEvent);
                float_at(rect{ service<i_mouse>().position() - pressed, extents() });
                if (is_floating())
                    iBeginMove = pressed;
            });
            iSink += titleBar->unpin_button().Clicked([this]() { float_at(); });
        }
        iSink += VisibilityChanged([this]()
        {
            if (iFloating)
                iFloatingWindow->show(visible());
        });
    }

    dockable::~dockable()
    {
        if (iFloating && has_parent())
            parent().remove(*this, true);
    }

    const neolib::string& dockable::title() const
    {
        return iTitle;
    }

    bool dockable::can_dock(const i_dock& aDock) const
    {
        return (iAcceptableDocks & aDock.area()) != dock_area::None;
    }

    bool dockable::is_docked() const
    {
        return iDock != nullptr;
    }

    const i_dock& dockable::which_dock() const
    {
        if (is_docked())
            return *iDock;
        throw not_docked();
    }

    i_dock& dockable::which_dock()
    {
        if (is_docked())
            return *iDock;
        throw not_docked();
    }

    void dockable::dock(i_dock& aDock)
    {
        dock_at(aDock, static_cast<std::uint32_t>(aDock.items().size()));
    }

    void dockable::dock_at(i_dock& aDock, std::uint32_t aIndex)
    {
        if (is_docked())
            undock();
        bool const wasFloating = iFloating;
        if (iFloating)
        {
            iFloating = false;
            set_drop_target(nullptr);
            title_bar().as_widget().show();
        }
        aDock.add_at(aIndex, ref_ptr{ static_cast<i_dockable&>(*this) }); // (from its window, if floating)
        if (wasFloating)
            iFloatingWindow->hide();
        if (has_layout_manager())
            layout_manager().layout_items();
        iDock = &aDock;
        iLastDock = &aDock;
        Docked(aDock);
        if (wasFloating)
            FloatingChanged();
    }

    void dockable::undock()
    {
        if (!is_docked())
            throw not_docked();
        auto& dock = *iDock;
        auto const& items = dock.items();
        for (std::uint32_t index = 0u; index < items.size(); ++index)
            if (&*items[index] == static_cast<i_dockable*>(this))
                iLastDockIndex = index;
        iLastDock = &dock;
        dock.remove(ref_ptr{ static_cast<i_dockable&>(*this) });
        iDock = nullptr;
        Undocked(dock);
    }

    bool dockable::is_floating() const
    {
        return iFloating;
    }

    optional_rect dockable::floating_geometry() const
    {
        return iFloatingGeometry;
    }

    void dockable::float_at(optional_rect const& aGeometry)
    {
        if (iFloating)
        {
            if (aGeometry)
            {
                iFloatingWindow->set_placement(window_placement{ *aGeometry });
                iFloatingGeometry = *aGeometry;
                iRestingGeometry = std::nullopt;
                FloatingGeometryChanged();
            }
            return;
        }
        // (its window belongs to the window it is docked in (or was))
        i_widget* owner = has_root() ? &root().as_widget() : nullptr;
        if (owner == nullptr && iLastDock != nullptr)
            if (auto* lastDock = dynamic_cast<i_widget*>(iLastDock); lastDock != nullptr && lastDock->has_root())
                owner = &lastDock->root().as_widget();
        if (owner == nullptr || !owner->root().has_native_window())
            return;
        auto const geometry = aGeometry ? *aGeometry : iFloatingGeometry ? *iFloatingGeometry :
            rect{ owner->root().native_window().surface_position() + to_window_coordinates(point{}) + point{ 32.0_dip, 32.0_dip }, extents() };
        if (is_docked())
            undock();
        if (!iFloatingWindow)
            iFloatingWindow = std::make_unique<pane_window>(*this, *owner, geometry);
        else
        {
            iFloatingWindow->set_title_text(title());
            iFloatingWindow->set_placement(window_placement{ geometry });
        }
        title_bar().as_widget().hide();
        iFloatingWindow->client_layout().add(*this);
        iFloating = true;
        iFloatingGeometry = geometry;
        iRestingGeometry = std::nullopt; // (the window's own, as first seen (it may differ from what was asked))
        iBeginMove = std::nullopt;
        iFloatingWindow->show(visible());
        iFloatTracker.emplace(*this, [this](widget_timer& aTimer)
        {
            track_floating();
            if (iFloating)
                aTimer.again();
        }, std::chrono::milliseconds{ 30 });
        FloatingChanged();
        FloatingGeometryChanged();
    }

    i_window& dockable::floating_window()
    {
        if (!iFloatingWindow)
            throw not_floating();
        return *iFloatingWindow;
    }

    void dockable::dock_back()
    {
        if (iLastDock != nullptr)
            dock_at(*iLastDock, iLastDockIndex);
    }

    // while floating: its window dragged (moved with the mouse button down) over a dock shows where it would go there; released 
    // there, it docks; otherwise where its window was left is its floating geometry
    void dockable::track_floating()
    {
        if (!iFloating || !iFloatingWindow->has_native_window())
            return;
        auto& nativeWindow = iFloatingWindow->native_window();
        auto const& mouse = service<i_mouse>();
        // (the button held, or the system moving the window (whose own loop the button state may not be seen from))
        bool const pressed = (mouse.button_state() & mouse_button::Left) == mouse_button::Left || nativeWindow.resizing_or_moving();
        rect const geometry{ nativeWindow.surface_position(), nativeWindow.surface_extents() };
        if (!iRestingGeometry)
            iRestingGeometry = geometry;
        if (iBeginMove)
        {
            auto const at = *iBeginMove;
            iBeginMove = std::nullopt;
            if (pressed)
                nativeWindow.begin_window_move(at);
        }
        if (pressed)
        {
            bool const moving = (geometry.position() != iRestingGeometry->position() && geometry.extents() == iRestingGeometry->extents());
            if (!moving)
                return;
            auto const at = mouse.position();
            for (auto* candidate : dock::docks())
                if (can_dock(*candidate))
                    if (auto const index = candidate->drop_index(at))
                    {
                        set_drop_target(candidate, index);
                        return;
                    }
            set_drop_target(nullptr);
            return;
        }
        if (iDropTarget != nullptr)
        {
            auto& target = *iDropTarget;
            auto const index = iDropIndex;
            set_drop_target(nullptr);
            dock_at(target, index);
            return;
        }
        if (geometry != iRestingGeometry)
        {
            iRestingGeometry = geometry;
            iFloatingGeometry = geometry;
            FloatingGeometryChanged();
        }
    }

    void dockable::set_drop_target(i_dock* aDock, std::optional<std::uint32_t> const& aIndex)
    {
        if (iDropTarget != nullptr && iDropTarget != aDock)
            iDropTarget->set_drop_indicator({});
        iDropTarget = aDock;
        iDropIndex = aIndex.value_or(0u);
        if (iDropTarget != nullptr)
            iDropTarget->set_drop_indicator(aIndex);
    }

    const i_widget& dockable::docked_widget() const
    {
        return *iDockedWidget;
    }

    i_widget& dockable::docked_widget()
    {
        return *iDockedWidget;
    }

    size dockable::minimum_size(optional_size const& aAvailableSpace) const
    {
        auto result = base_type::minimum_size(aAvailableSpace);
        if (!is_docked() || has_minimum_size())
            return result;
        // (its dock can be made narrower (a dock across the window: shorter) than its contents, which are then clipped, but not than its 
        // title bar)
        auto const least = title_bar().as_widget().minimum_size(aAvailableSpace) + internal_spacing().size();
        if ((which_dock().area() & dock_area::Vertical) != dock_area::None)
            result.cx = std::min(result.cx, least.cx);
        else
            result.cy = std::min(result.cy, least.cy);
        return result;
    }

    void dockable::focus_gained(focus_reason aFocusReason)
    {
        base_type::focus_gained(aFocusReason);
        if (has_focus())
            docked_widget().set_focus(aFocusReason);
    }

    color dockable::frame_color() const
    {
        return has_frame_color() ? base_type::frame_color() : base_type::frame_color().shaded(0x08);
    }
}