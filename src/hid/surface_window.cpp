// surface_window.cpp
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

#include <neolib/core/scoped.hpp>

#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/hid/surface_window.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gui/widget/i_widget.hpp>
#include <neogfx/gui/window/i_window.hpp>
#include <neogfx/gui/window/i_native_window.hpp>
#include <neogfx/hid/i_native_surface.hpp>

namespace neogfx
{
    constexpr dimension DEFAULT_DPI = 96.0;

    namespace
    {
        // the widget that has captured the mouse, for its native window's mouse events: this surface's capturing widget, else another
        // surface's on the same native window (a nested window shares its host's native window): without it, a nested window's
        // captured mouse's events would go to whatever is under the mouse, its capturing widget missing its button release, and the
        // capture never released (no WM_CAPTURECHANGED: the native window doesn't change); none if the mouse isn't captured
        i_widget* mouse_capturer(surface_window const& aSurface)
        {
            if (aSurface.has_capturing_widget())
                return &aSurface.capturing_widget();
            auto& mouse = service<i_mouse>();
            if (!mouse.capturing() || !aSurface.has_native_window())
                return nullptr;
            // (its owner checked to be a surface still)
            auto& surfaces = service<i_surface_manager>();
            for (std::size_t s = 0u; s < surfaces.surface_count(); ++s)
                if (&surfaces.surface(s) == &mouse.capture_target())
                {
                    auto& target = mouse.capture_target().as_surface_window();
                    if (&target != &aSurface && target.has_capturing_widget() && target.has_native_window() &&
                        target.native_window().native_handle() == aSurface.native_window().native_handle())
                        return &target.capturing_widget();
                    break;
                }
            return nullptr;
        }
    }

    surface_window::surface_window(i_window& aWindow, std::function<void(i_surface_window&)> aNativeWindowCreator) :
        iWindow{ aWindow }, 
        iRenderingEngine{ service<i_rendering_engine>() },
        iNativeWindowClosing{ false },
        iClosing{ false },
        iClosed{ false },
        iCapturingWidget{ nullptr },
        iClickedWidget{ nullptr }
    {
        aNativeWindowCreator(*this);
        service<i_surface_manager>().add_surface(*this);
        set_alive();
    }

    surface_window::~surface_window()
    {
        close();
        // (destroyed while closing (its window destroyed by a handler of the window's closed event, e.g. released by its owner, which 
        // close() is in the middle of): it has closed, so those tracking it (e.g. a native window's entered window) are told)
        if (!iClosed)
        {
            iClosed = true;
            Closed();
        }
    }

    window_style surface_window::style() const
    {
        return as_window().style();
    }

    void surface_window::set_style(window_style aStyle)
    {
        as_window().set_style(aStyle);
    }

    dimension surface_window::horizontal_dpi() const
    {
        return has_native_window() ? native_surface().horizontal_dpi() : DEFAULT_DPI;
    }

    dimension surface_window::vertical_dpi() const
    {
        return has_native_window() ? native_surface().vertical_dpi() : DEFAULT_DPI;
    }

    dimension surface_window::ppi() const
    {
        return has_native_window() ? native_surface().ppi() : DEFAULT_DPI;
    }

    bool surface_window::metrics_available() const
    {
        return has_native_window() && native_surface().metrics_available();
    }

    size surface_window::extents() const
    {
        return has_native_window() ? native_surface().extents() : size{};
    }

    dimension surface_window::em_size() const
    {
        return has_native_window() ? native_surface().em_size() : 0; /* todo */
    }

    bool surface_window::device_metrics_available() const
    {
        return has_native_window();
    }

    const i_device_metrics& surface_window::device_metrics() const
    {
        return metrics_available() ? native_surface() : service<i_surface_manager>().display().metrics();
    }

    i_rendering_engine& surface_window::rendering_engine() const
    {
        return iRenderingEngine;
    }

    bool surface_window::is_strong() const
    {
        return as_window().is_strong();
    }

    bool surface_window::is_weak() const
    {
        return as_window().is_weak();
    }

    bool surface_window::can_close() const
    {
        return as_window().can_close();
    }

    bool surface_window::is_closed() const
    {
        return iClosed;
    }

    void surface_window::close()
    {
        if (iClosing || iClosed)
            return;
        destroyed_flag destroyed{ *this };
        iClosing = true;
        Closing();
        if (destroyed)
            return;
        as_window().close();
        if (destroyed)
            return;
        if (has_native_window() && !iNativeWindowClosing)
        {
            native_window().close();
            if (destroyed)
                return;
        }
        iClosed = true;
        Closed();
        if (destroyed)
            return;
        set_destroyed();
    }

    bool surface_window::has_parent_surface() const
    {
        return native_window().has_parent();
    }

    const i_surface& surface_window::parent_surface() const
    {
        return native_window().parent().surface_window();
    }
    
    i_surface& surface_window::parent_surface()
    {
        return const_cast<i_surface&>(to_const(*this).parent_surface());
    }

    bool surface_window::is_owner_of(const i_surface& aChildSurface) const
    {
        const i_surface* s = &aChildSurface;
        if (s == this)
            return false;
        while (s->has_parent_surface())
        {
            s = &s->parent_surface();
            if (s == this)
                return true;
        }
        return false;
    }

    bool surface_window::is_window() const
    {
        return true;
    }

    bool surface_window::is_nested_window() const
    {
        return is_window() && as_window().is_nested();
    }

    const i_surface_window& surface_window::as_surface_window() const
    {
        return *this;
    }

    i_surface_window& surface_window::as_surface_window()
    {
        return *this;
    }

    surface_type surface_window::surface_type() const
    {
        return neogfx::surface_type::Window;
    }

    neogfx::logical_coordinate_system surface_window::logical_coordinate_system() const
    {
        return native_surface().logical_coordinate_system();
    }

    void surface_window::set_logical_coordinate_system(neogfx::logical_coordinate_system aSystem)
    {
        native_surface().set_logical_coordinate_system(aSystem);
    }

    logical_coordinates surface_window::logical_coordinates() const
    {
        return native_surface().logical_coordinates();
    }

    void surface_window::set_logical_coordinates(const neogfx::logical_coordinates& aCoordinates)
    {
        native_surface().set_logical_coordinates(aCoordinates);
    }

    double surface_window::z_order() const
    {
        if (is_window())
            return service<i_window_manager>().z_order(as_window());
        return 0.0;
    }

    void surface_window::layout_surface()
    {
        as_widget().layout_items();
    }

    void surface_window::invalidate_surface(const rect& aInvalidatedRect, bool aInternal)
    {
        native_surface().invalidate(aInvalidatedRect);
        if (!aInternal)
            as_widget().update(aInvalidatedRect);
    }

    bool surface_window::has_invalidated_areas() const
    {
        return native_surface().has_invalidated_areas();
    }

    i_vector<rect> const& surface_window::invalidated_areas() const
    {
        return native_surface().invalidated_areas();
    }

    rect const& surface_window::invalidated_area() const
    {
        return native_surface().invalidated_area();
    }

    void surface_window::validate()
    {
        native_surface().validate();
    }

    double surface_window::rendering_priority() const
    {
        std::uint32_t surfacesThatCanRender = 0;
        for (std::size_t i = 0; i < service<i_surface_manager>().surface_count(); ++i)
            if (service<i_surface_manager>().surface(i).has_native_surface() && service<i_surface_manager>().surface(i).native_surface().can_render())
                ++surfacesThatCanRender;
        if (surfacesThatCanRender == 1 && native_surface().can_render())
            return 1.0;
        return as_window().rendering_priority();
    }

    void surface_window::render_surface()
    {
        if (has_native_surface())
            native_surface().render(true);
    }

    void surface_window::pause_rendering()
    {
        if (has_native_surface())
            native_surface().pause();
    }

    void surface_window::resume_rendering()
    {
        if (has_native_surface())
            native_surface().resume();
    }

    bool surface_window::has_native_window() const
    {
        return iNativeWindow != nullptr;
    }

    const i_native_window& surface_window::native_window() const
    {
        if (!has_native_window())
            throw no_native_window();
        return *iNativeWindow;
    }

    i_native_window& surface_window::native_window()
    {
        return const_cast<i_native_window&>(to_const(*this).native_window());
    }

    void surface_window::set_native_window(i_native_window& aNativeWindow)
    {
        iNativeWindow.reset(&aNativeWindow);
        iNativeWindowDestroyed.emplace(*iNativeWindow);
    }

    bool surface_window::has_native_surface() const
    {
        return has_native_window() && native_window().attached();
    }

    const i_native_surface& surface_window::native_surface() const
    {
        if (!has_native_surface())
            throw no_native_surface();
        return native_window().attachment();
    }

    i_native_surface& surface_window::native_surface()
    {
        return const_cast<i_native_surface&>(to_const(*this).native_surface());
    }

    void surface_window::handle_dpi_changed()
    {
        as_window().surface().dpi_changed()();
    }

    point surface_window::surface_position() const
    {
        return native_window().surface_position();
    }

    void surface_window::move_surface(const point& aPosition)
    {
        native_window().move_surface(aPosition);
    }

    size surface_window::surface_extents() const
    {
        return native_window().surface_extents();
    }

    void surface_window::resize_surface(const size& aExtents)
    {
        native_window().resize_surface(aExtents);
    }

    double surface_window::surface_opacity() const
    {
        return native_window().opacity();
    }

    void surface_window::set_surface_opacity(double aOpacity)
    {
        native_window().set_opacity(aOpacity);
    }

    double surface_window::surface_transparency() const
    {
        return native_window().transparency();
    }

    void surface_window::set_surface_transparency(double aTransparency)
    {
        native_window().set_transparency(aTransparency);
    }

    bool surface_window::has_clicked_widget() const
    {
        return iClickedWidget != nullptr;
    }

    i_widget& surface_window::clicked_widget() const
    {
        if (iClickedWidget == nullptr)
            throw widget_not_clicked();
        return *iClickedWidget;
    }

    bool surface_window::has_capturing_widget() const
    {
        return iCapturingWidget != nullptr;
    }

    i_widget& surface_window::capturing_widget() const
    {
        if (iCapturingWidget == nullptr)
            throw widget_not_capturing();
        return *iCapturingWidget;
    }

    void surface_window::set_capture(i_widget& aWidget)
    {
        if (iCapturingWidget != &aWidget)
        {
            if (iCapturingWidget != nullptr)
                release_capture(*iCapturingWidget);
            iCapturingWidget = &aWidget;
            native_window().set_capture(aWidget.capture_locks_cursor());
            aWidget.captured();
            as_widget().mouse_entered(as_window().mouse_position());
        }
    }

    void surface_window::release_capture(i_widget& aWidget)
    {
        if (iCapturingWidget != &aWidget)
            throw widget_not_capturing();
        native_window().release_capture();
        iCapturingWidget = nullptr;
        // (no more while its window or its native window is being destroyed (e.g. the native window released by the window's
        // destructor, which takes the capture from it): the widget and the window may be gone, in part, and the mouse enters
        // nothing)
        if (!as_window().is_alive() || !native_window().is_alive())
            return;
        aWidget.capture_released();
        as_widget().mouse_entered(as_window().mouse_position());
    }

    void surface_window::non_client_set_capture(i_widget& aWidget)
    {
        if (iCapturingWidget != &aWidget)
        {
            iCapturingWidget = &aWidget;
            native_window().non_client_set_capture();
            aWidget.captured();
            as_widget().mouse_entered(as_window().mouse_position());
        }
    }

    void surface_window::non_client_release_capture(i_widget& aWidget)
    {
        if (iCapturingWidget != &aWidget)
            throw widget_not_capturing();
        native_window().non_client_release_capture();
        iCapturingWidget = nullptr;
        aWidget.capture_released();
        as_widget().mouse_entered(as_window().mouse_position());
    }

    mouse_event_location surface_window::current_mouse_event_location() const
    {
        if (native_window().has_current_event())
        {
            if (std::holds_alternative<neogfx::mouse_event>(native_window().current_event()))
                return mouse_event_location::Client;
            else if (std::holds_alternative<neogfx::non_client_mouse_event>(native_window().current_event()))
                return mouse_event_location::NonClient;
        }
        return mouse_event_location::None;
    }

    bool surface_window::is_closing() const
    {
        return iNativeWindowClosing;
    }

    bool surface_window::native_window_can_close() const
    {
        return can_close();
    }

    void surface_window::native_window_closing()
    {
        iNativeWindowClosing = true;
        close();
        service<i_surface_manager>().remove_surface(*this);
    }

    void surface_window::native_window_closed()
    {
        if (!iNativeWindowClosing)
            native_window_closing();
    }

    void surface_window::native_window_focus_gained()
    {
        as_widget().update(true);
        native_window().activate();
        if (as_window().has_focused_widget())
            as_window().focused_widget().focus_gained(focus_reason::WindowActivation);
        else
        {
            // nothing holds the focus (the window may have had no focusable widget, or been asked for
            // focus before it was visible, when widget::set_focus is a no-op) so give it to the first
            // widget that will take it, otherwise keyboard input has nowhere to go
            auto& windowWidget = as_window().as_widget();
            i_widget* w = &windowWidget.after();
            while (w != &windowWidget && !w->can_set_focus(focus_reason::Tab))
                w = &w->after();
            if (w->can_set_focus(focus_reason::Tab))
                w->set_focus(focus_reason::WindowActivation);
        }
        if (is_nested_window())
            parent_surface().as_surface_window().as_window().set_focused_widget(as_window().as_widget(), focus_reason::WindowActivation);
    }

    void surface_window::native_window_focus_lost()
    {
        as_widget().update(true);
        native_window().deactivate();
        for (std::size_t i = 0; i < service<i_window_manager>().window_count();)
        {
            i_window& w = service<i_window_manager>().window(i);
            if (!w.dismissed() && as_window().is_owner_of(w) && w.requires_owner_focus())
            {
                if (w.dismissal_type() == i_window::CloseOnDismissal)
                    i = 0;
                else
                    ++i;
                w.dismiss();
            }
            else
                ++i;
        }
        if (as_window().has_focused_widget())
            as_window().focused_widget().focus_lost(focus_reason::WindowActivation);
        if (has_capturing_widget())
            release_capture(capturing_widget());
        else
            native_window().release_capture();
        auto& mouse = service<i_mouse>();
        if (mouse.pointer_locked() && &mouse.pointer_lock_target() == this)
            mouse.unlock_pointer();
    }

    void surface_window::native_window_resizing()
    {
        as_widget().resize(native_window().surface_extents());
        native_surface().invalidate(rect{surface_extents()});
        native_window().render();
    }

    void surface_window::native_window_resized()
    {
        as_widget().resize(native_window().surface_extents());
        native_surface().invalidate(rect{ surface_extents() });
        native_window().render();
    }

    void surface_window::native_window_moving()
    {
        as_widget().move(native_window().surface_position());
    }

    void surface_window::native_window_moved()
    {
        as_widget().move(native_window().surface_position());
    }

    double surface_window::native_window_rendering_priority() const
    {
        return rendering_priority();
    }

    bool surface_window::native_window_ready_to_render() const
    {
        return as_widget().ready_to_render();
    }

    void surface_window::native_window_render(i_vector<rect> const& aInvalidatedAreas) const
    {
        graphics_context gc{ *this };

        if (iRenderingEngine.is_stencil_based_invalidation_on())
        {
            scoped_stencil_update ssu{ gc };
            for (auto const& area : aInvalidatedAreas)
                gc.fill_rect(area, color::Black);
        }

        as_widget().render_ex(gc);
    }

    void surface_window::native_window_dismiss_children()
    {
        as_window().dismiss_children();
    }

    void surface_window::native_window_mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        if (!event_consumed(w.mouse_event()(std::get<mouse_event>(native_window().current_event()))))
            w.mouse_wheel_scrolled(aWheel, aPosition - w.origin(), aDelta, aKeyModifier);
    }

    void surface_window::native_window_mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        neolib::scoped_pointer<i_widget> sp{ iClickedWidget, &w };
        if (!event_consumed(w.mouse_event()(std::get<mouse_event>(native_window().current_event()))))
        {
            w.root().dismiss_children(&w);
            w.root().update_click_focus(w, aPosition);
            w.mouse_button_clicked(aButton, aPosition - w.origin(), aKeyModifier);
        }
    }

    void surface_window::native_window_mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        neolib::scoped_pointer<i_widget> sp{ iClickedWidget, &w };
        if (!event_consumed(w.mouse_event()(std::get<mouse_event>(native_window().current_event()))))
        {
            w.root().dismiss_children(&w);
            w.root().update_click_focus(w, aPosition);
            w.mouse_button_double_clicked(aButton, aPosition - w.origin(), aKeyModifier);
        }
    }

    void surface_window::native_window_mouse_button_click(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        neolib::scoped_pointer<i_widget> sp{ iClickedWidget, &w };
        if (!event_consumed(w.mouse_event()(std::get<mouse_event>(native_window().current_event()))))
            w.mouse_button_click(aButton, aPosition - w.origin(), aKeyModifier);
    }

    void surface_window::native_window_mouse_button_double_click(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        neolib::scoped_pointer<i_widget> sp{ iClickedWidget, &w };
        if (!event_consumed(w.mouse_event()(std::get<mouse_event>(native_window().current_event()))))
            w.mouse_button_double_click(aButton, aPosition - w.origin(), aKeyModifier);
    }

    void surface_window::native_window_mouse_button_released(mouse_button aButton, const point& aPosition)
    {
        auto* const capturer = mouse_capturer(*this);
        i_widget& w = (capturer == nullptr ? widget_for_mouse_event(aPosition) : *capturer);
        if (!event_consumed(w.mouse_event()(std::get<mouse_event>(native_window().current_event()))))
            w.mouse_button_released(aButton, aPosition - w.origin());
    }

    void surface_window::native_window_mouse_moved(const point& aPosition, key_modifier aKeyModifier)
    {
        as_widget().mouse_entered(aPosition);
        auto* const capturer = mouse_capturer(*this);
        i_widget& w = (capturer == nullptr ? widget_for_mouse_event(aPosition) : *capturer);
        if (!event_consumed(w.mouse_event()(std::get<mouse_event>(native_window().current_event()))))
        {
            point widgetPos = aPosition - w.origin();
            w.mouse_moved(widgetPos, aKeyModifier);
        }
    }

    void surface_window::native_window_non_client_mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        if (!w.ignore_non_client_mouse_events() && !event_consumed(w.non_client_mouse_event()(std::get<non_client_mouse_event>(native_window().current_event()))))
            w.mouse_wheel_scrolled(aWheel, aPosition - w.origin(), aDelta, aKeyModifier);
    }

    void surface_window::native_window_non_client_mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        if (!w.ignore_non_client_mouse_events() && !event_consumed(w.non_client_mouse_event()(std::get<non_client_mouse_event>(native_window().current_event()))))
        {
            w.root().dismiss_children(&w);
            w.root().update_click_focus(w, aPosition);
            w.mouse_button_clicked(aButton, aPosition - w.origin(), aKeyModifier);
        }
    }

    void surface_window::native_window_non_client_mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        w.root().dismiss_children(&w);
        if (!w.ignore_non_client_mouse_events() && !event_consumed(w.non_client_mouse_event()(std::get<non_client_mouse_event>(native_window().current_event()))))
            w.mouse_button_double_clicked(aButton, aPosition - w.origin(), aKeyModifier);
    }

    void surface_window::native_window_non_client_mouse_button_click(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        if (!w.ignore_non_client_mouse_events() && !event_consumed(w.non_client_mouse_event()(std::get<non_client_mouse_event>(native_window().current_event()))))
            w.mouse_button_click(aButton, aPosition - w.origin(), aKeyModifier);
    }

    void surface_window::native_window_non_client_mouse_button_double_click(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        i_widget& w = widget_for_mouse_event(aPosition);
        if (!w.ignore_non_client_mouse_events() && !event_consumed(w.non_client_mouse_event()(std::get<non_client_mouse_event>(native_window().current_event()))))
            w.mouse_button_double_click(aButton, aPosition - w.origin(), aKeyModifier);
    }

    void surface_window::native_window_non_client_mouse_button_released(mouse_button aButton, const point& aPosition)
    {
        auto* const capturer = mouse_capturer(*this);
        i_widget& w = (capturer == nullptr ? widget_for_mouse_event(aPosition) : *capturer);
        if (!w.ignore_non_client_mouse_events() && !event_consumed(w.non_client_mouse_event()(std::get<non_client_mouse_event>(native_window().current_event()))))
            w.mouse_button_released(aButton, aPosition - w.origin());
    }

    void surface_window::native_window_non_client_mouse_moved(const point& aPosition, key_modifier aKeyModifier)
    {
        as_widget().mouse_entered(aPosition);
        auto* const capturer = mouse_capturer(*this);
        i_widget& w = (capturer == nullptr ? widget_for_mouse_event(aPosition) : *capturer);
        if (!w.ignore_non_client_mouse_events() && !event_consumed(w.non_client_mouse_event()(std::get<non_client_mouse_event>(native_window().current_event()))))
            w.mouse_moved(aPosition - w.origin(), aKeyModifier);
    }

    void surface_window::native_window_mouse_entered(const point& aPosition)
    {
        as_widget().mouse_entered(aPosition);
    }

    void surface_window::native_window_mouse_left()
    {
        as_widget().mouse_left();
    }

    widget_part surface_window::native_window_hit_test(const point& aPosition) const
    {
        const i_widget& w = widget_for_mouse_event(aPosition, true);
        auto const part = w.hit_test(aPosition - w.origin());
        if (w.part_active(part) && &part.widget == &as_widget())
            return part;
        return widget_part{ as_widget(), widget_part::Client };
    }

    rect surface_window::native_window_widget_part_rect(widget_part_e aWidgetPart) const
    {
        return as_window().widget_part_rect(aWidgetPart);
    }

    void surface_window::native_window_key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier)
    {
        auto& targetWindow = as_window();
        auto& targetWidget = targetWindow.as_widget();
        i_widget* start = &targetWidget;
        if (targetWindow.has_focused_widget())
            start = &targetWindow.focused_widget();
        if (aScanCode == ScanCode_TAB)
        {
            i_widget* w = start;
            while (w->has_parent() && (w->focus_policy() & focus_policy::ConsumeTabKey) != focus_policy::ConsumeTabKey)
                w = &w->parent();
            if ((w->focus_policy() & focus_policy::ConsumeTabKey) == focus_policy::ConsumeTabKey)
                start = w;
        }
        if (aScanCode == ScanCode_TAB && (start->focus_policy() & focus_policy::ConsumeTabKey) != focus_policy::ConsumeTabKey)
        {
            i_widget* w = start;
            auto next = (aKeyModifier & key_modifier::SHIFT) == key_modifier::None ?
                [](i_widget* current) { return &current->after(); } : [](i_widget* current) { return &current->before(); };
            for (w = next(w); w != start && !w->can_set_focus(focus_reason::Tab); w = next(w))
                ;
            if ((w->can_set_focus(focus_reason::Tab)))
                w->set_focus(focus_reason::Tab);
        }
        else
        {
            auto can_consume = [aScanCode](const i_widget& aWidget)
            {
                if (aScanCode == ScanCode_TAB)
                    return (aWidget.focus_policy() & focus_policy::ConsumeTabKey) == focus_policy::ConsumeTabKey;
                else if (aScanCode == ScanCode_RETURN || aScanCode == ScanCode_KEYPAD_ENTER)
                    return (aWidget.focus_policy() & focus_policy::ConsumeReturnKey) == focus_policy::ConsumeReturnKey;
                else
                    return true;
            };
            auto reject = [&](i_widget*& w)
            {
                if (w == &targetWidget)
                    return false;
                i_widget& check = *w;
                w = &w->parent();
                if (!can_consume(check))
                    return true;
                destroyed_flag parentDestroyed{ *w };
                destroyed_flag destroyed{ check };
                if (event_consumed(check.keyboard_event()(std::get<keyboard_event>(native_window().current_event()))))
                    return false;
                if (destroyed)
                {
                    if (parentDestroyed)
                        w = nullptr;
                    return false;
                }
                if (!check.key_pressed(aScanCode, aKeyCode, aKeyModifier))
                    return true;
                if (destroyed)
                {
                    if (parentDestroyed)
                        w = nullptr;
                    return false;
                }
                return false;
            };
            if (aScanCode != ScanCode_TAB || !can_consume(*start) || reject(start))
            {
                if (targetWindow.has_focused_widget())
                {
                    i_widget* w = &targetWindow.focused_widget();
                    while (reject(w))
                        ;
                    if (w == nullptr)
                        return;
                    destroyed_flag destroyed{ *this };
                    if (w == &targetWidget && can_consume(targetWidget) && !event_consumed(targetWidget.keyboard_event()(std::get<keyboard_event>(native_window().current_event()))) && !destroyed)
                        targetWidget.key_pressed(aScanCode, aKeyCode, aKeyModifier);
                }
                else if (can_consume(targetWidget) && !event_consumed(targetWidget.keyboard_event()(std::get<keyboard_event>(native_window().current_event()))))
                    targetWidget.key_pressed(aScanCode, aKeyCode, aKeyModifier);
            }
        }
    }

    void surface_window::native_window_key_released(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier)
    {
        auto& targetWindow = as_window();
        auto& targetWidget = targetWindow.as_widget();
        auto can_consume = [aScanCode](const i_widget& aWidget)
        {
            if (aScanCode == ScanCode_TAB)
                return (aWidget.focus_policy() & focus_policy::ConsumeTabKey) == focus_policy::ConsumeTabKey;
            else if (aScanCode == ScanCode_RETURN || aScanCode == ScanCode_KEYPAD_ENTER)
                return (aWidget.focus_policy() & focus_policy::ConsumeReturnKey) == focus_policy::ConsumeReturnKey;
            else
                return true;
        };
        if (targetWindow.has_focused_widget())
        {
            i_widget* w = &targetWindow.focused_widget();
            while ((!can_consume(*w) || event_consumed(w->keyboard_event()(std::get<keyboard_event>(native_window().current_event()))) || 
                !w->key_released(aScanCode, aKeyCode, aKeyModifier)) && w != &targetWidget)
                w = &w->parent();
            if (w == &targetWidget && can_consume(targetWidget) && !event_consumed(targetWidget.keyboard_event()(std::get<keyboard_event>(native_window().current_event()))))
                targetWidget.key_released(aScanCode, aKeyCode, aKeyModifier);
        }
        else if (can_consume(targetWidget) && !event_consumed(targetWidget.keyboard_event()(std::get<keyboard_event>(native_window().current_event()))))
            targetWidget.key_released(aScanCode, aKeyCode, aKeyModifier);
    }

    void surface_window::native_window_text_input(i_string const& aText)
    {
        auto& targetWindow = as_window();
        auto& targetWidget = targetWindow.as_widget();
        auto send = [&](i_string const& aText)
        {
            auto can_consume = [&aText](i_widget& aWidget)
            {
                if (aText == "\t" && (aWidget.focus_policy() & focus_policy::ConsumeTabKey) != focus_policy::ConsumeTabKey)
                    return false;
                else if ((aText == "\r" || aText == "\n") && (aWidget.focus_policy() & focus_policy::ConsumeReturnKey) != focus_policy::ConsumeReturnKey)
                    return false;
                return true;
            };
            if (targetWindow.has_focused_widget())
            {
                i_widget* w = &targetWindow.focused_widget();
                while ((!can_consume(*w) || event_consumed(w->keyboard_event()(std::get<keyboard_event>(native_window().current_event()))) || 
                    !w->text_input(aText)) && w != &targetWidget)
                    w = &w->parent();
                if (w == &targetWidget && can_consume(targetWidget) && !event_consumed(targetWidget.keyboard_event()(std::get<keyboard_event>(native_window().current_event()))))
                    targetWidget.text_input(aText);
            }
            else if (can_consume(targetWidget) && !event_consumed(targetWidget.keyboard_event()(std::get<keyboard_event>(native_window().current_event()))))
                targetWidget.text_input(aText);
        };
        auto utf32 = neolib::utf8_to_utf32(aText);
        if (neolib::utf16::is_high_surrogate(utf32[0]))
            iSurrogatePairPart = utf32[0];
        else if (neolib::utf16::is_low_surrogate(utf32[0]) && iSurrogatePairPart != std::nullopt)
        {
            char16_t utf16[] = { static_cast<char16_t>(*iSurrogatePairPart), static_cast<char16_t>(neolib::utf8_to_utf32(aText)[0]) };
            iSurrogatePairPart = std::nullopt;
            send(to_string(neolib::utf16_to_utf8(std::u16string(&utf16[0], 2))));
        }
        else
            send(aText);
    }

    void surface_window::native_window_sys_text_input(i_string const& aText)
    {
        auto& targetWindow = as_window();
        auto& targetWidget = targetWindow.as_widget();
        if (as_window().has_focused_widget())
        {
            i_widget* w = &as_window().focused_widget();
            while ((event_consumed(w->keyboard_event()(std::get<keyboard_event>(native_window().current_event()))) || 
                !w->sys_text_input(aText)) && w != &targetWidget)
                w = &w->parent();
            if (w == &targetWidget && !event_consumed(targetWidget.keyboard_event()(std::get<keyboard_event>(native_window().current_event()))))
                targetWidget.sys_text_input(aText);
        }
        else
            targetWidget.sys_text_input(aText);
    }

    mouse_cursor surface_window::native_window_mouse_cursor() const
    {
        auto const mousePosition = as_window().mouse_position() + as_window().origin();
        auto const* const capturer = mouse_capturer(*this);
        const i_widget& widgetUnderMouse = (capturer == nullptr ? widget_for_mouse_event(mousePosition, true) : *capturer);
        if (widgetUnderMouse.effectively_disabled())
            return mouse_system_cursor::Arrow;
        return widgetUnderMouse.mouse_cursor();
    }

    void surface_window::native_window_title_text_changed(i_string const& aTitleText)
    {
        // (not the window's own title echoed back (e.g. WM_SETTEXT): setting it again would end the title's live translation)
        if (as_window().title_text() != aTitleText)
            as_window().set_title_text(aTitleText);
    }

    const i_window& surface_window::as_window() const
    {
        return iWindow;
    }

    i_window& surface_window::as_window()
    {
        return iWindow;
    }

    const i_widget& surface_window::as_widget() const
    {
        return as_window().as_widget();
    }

    i_widget& surface_window::as_widget()
    {
        return as_window().as_widget();
    }

    const i_window& surface_window::window_at_position(const point& aPosition, bool aForMouseEvent) const
    {
        return service<i_surface_manager>().surface_at_position(*this, aPosition, aForMouseEvent).as_surface_window().as_window();
    }

    i_window& surface_window::window_at_position(const point& aPosition, bool aForMouseEvent)
    {
        return const_cast<i_window&>(to_const(*this).window_at_position(aPosition, aForMouseEvent));
    }

    const i_widget& surface_window::widget_for_mouse_event(const point& aPosition, bool aForHitTest) const
    {
        auto& candidateWindow = window_at_position(aPosition, true);
        return candidateWindow.as_widget().widget_for_mouse_event(aPosition, aForHitTest);
    }

    i_widget& surface_window::widget_for_mouse_event(const point& aPosition, bool aForHitTest)
    {
        return const_cast<i_widget&>(to_const(*this).widget_for_mouse_event(aPosition, aForHitTest));
    }

}