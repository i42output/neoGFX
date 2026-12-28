// objects.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.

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

#include "runtime.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

#include <neogfx/app/action.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gfx/image.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/gui/layout/flow_layout.hpp>
#include <neogfx/gui/layout/grid_layout.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/widget/check_box.hpp>
#include <neogfx/gui/widget/drop_list.hpp>
#include <neogfx/gui/widget/group_box.hpp>
#include <neogfx/gui/widget/image_widget.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/menu_bar.hpp>
#include <neogfx/gui/widget/progress_bar.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/radio_button.hpp>
#include <neogfx/gui/widget/slider.hpp>
#include <neogfx/gui/widget/spin_box.hpp>
#include <neogfx/gui/widget/tab_page.hpp>
#include <neogfx/gui/widget/tab_page_container.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/gui/window/window.hpp>

// The objects that the API's functions make and use (see api.cpp and widgets.cpp)

namespace neogfx::neos_runtime
{
    // --- objects

    struct drawing
    {
        enum class shape { Line, Rect, FillRect, Circle, FillCircle, FillTriangle, Text } shape;
        std::array<double, 6> p = {};
        double width = 1.0;
        color ink;
        string text = {};
    };

    struct canvas_state
    {
        // (what is being drawn (the program's thread), and what is shown (the GUI thread))
        color nextBackground = color::Black;
        std::vector<drawing> next;
        color background = color::Black;
        std::vector<drawing> shown;
    };

    struct scene_node
    {
        scene_graph::index index = scene_graph::invalid_index;
        vec3 position = {};
        vec3 rotation = {};
        vec3 scale = { 1.0, 1.0, 1.0 };
        vec3 spin = {};
    };

    struct scene_state
    {
        std::shared_ptr<scene_graph_3d> graph;
        scene_graph::index root = scene_graph::invalid_index;
        scene_graph::index camera = scene_graph::invalid_index;
        std::vector<scene_node> nodes;                      ///< (by number, from 1)
        std::chrono::steady_clock::time_point last;
        std::optional<widget_timer> frames;
    };

    // An object of the program's: the neoGFX one, made, used and destroyed on the GUI thread (but for what is marked otherwise), 
    // and what the languages do with it, whichever neoGFX class it is.
    struct object
    {
        int id = 0;                                         // (any thread: these do not change)
        std::string className;
        int parent = 0;
        std::shared_ptr<session> owner;
        // (the program's threads: under sMutex)
        std::map<std::string, std::vector<function_ptr>> handlers;
        std::shared_ptr<void> kept;             ///< (see keep_with)
        std::set<std::string> listened;
        std::set<std::string> connected;
        std::atomic<bool> open = false;                     // (a window that has not been closed: any thread)
        // (the GUI thread)
        ref_ptr<i_widget> widget;
        ref_ptr<i_layout> layout;                           // (the object is one)
        i_layout* contents = nullptr;                       // (where what is put in it goes)
        ref_ptr<i_action> action;
        i_menu* menu = nullptr;
        std::shared_ptr<neolib::callback_timer> timer;
        std::shared_ptr<canvas_state> canvas;
        std::shared_ptr<scene_state> scene;
        std::shared_ptr<void> state;                        // (what else its class needs)
        std::function<void()> dispose;                      // (how it is taken out of what it is in, if not as a widget usually is)
        void* typed = nullptr;                              // (the widget, as the type that the class's functions use it as)
        std::function<i_string const&()> text;
        std::function<void(i_string const&)> setText;
        std::function<bool()> checked;
        std::function<void(bool)> setChecked;
        std::function<double()> value;
        std::function<void(double)> setValue;
        std::function<void(double, double)> setRange;
        std::function<void(double)> setStep;
        std::map<std::string, std::function<void()>> connect; // (by event: what has the object tell of it)
        neogfx::sink sink;
    };
    using object_ptr = std::shared_ptr<object>;

    inline std::mutex sMutex;
    inline std::map<int, object_ptr> sObjects;
    inline int sNextId = 1;

    inline object_ptr find(int aObject)
    {
        std::lock_guard<std::mutex> lock{ sMutex };
        auto const existing = sObjects.find(aObject);
        if (existing == sObjects.end())
            throw error{ aObject == 0 ? "no object given" : "object " + std::to_string(aObject) + " does not exist (or has been destroyed)" };
        return existing->second;
    }

    inline bool is_a(std::string_view aClass, std::string_view const& aBase)
    {
        for (;;)
        {
            if (aClass == aBase)
                return true;
            auto const c = find_class(aClass);
            if (c == nullptr)
                return false;
            aClass = c->base;
        }
    }

    inline object_ptr find(int aObject, std::string_view const& aClass)
    {
        auto o = find(aObject);
        if (!is_a(o->className, aClass))
            throw error{ "object " + std::to_string(aObject) + " is a " + o->className + ", not a " + std::string{ aClass } };
        return o;
    }

    template <typename T>
    T& as(object_ptr const& aObject)
    {
        return *static_cast<T*>(aObject->typed);
    }

    inline string to_string(text aText)
    {
        return string{ aText != nullptr ? aText : "" };
    }

    inline color to_color(std::string const& aColor)
    {
        // (checked here: sRGB_color takes what it does not know as black)
        if (aColor.empty())
            throw error{ "a colour is needed (\"#RRGGBB\", \"#RRGGBBAA\" or a name)" };
        if (aColor[0] == '#')
        {
            auto const digits = aColor.size() - 1u;
            if ((digits != 3u && digits != 4u && digits != 6u && digits != 8u) || 
                aColor.find_first_not_of("0123456789abcdefABCDEF", 1u) != std::string::npos)
                throw error{ "'" + aColor + "' is not a colour" };
            return color{ aColor };
        }
        auto const named = color::from_name(aColor);
        if (named == std::nullopt)
            throw error{ "'" + aColor + "' is not a colour" };
        return *named;
    }

    inline color to_color(text aColor)
    {
        return to_color(std::string{ aColor != nullptr ? aColor : "" });
    }

    inline void check_number(double aValue, char const* aWhat)
    {
        if (!std::isfinite(aValue))
            throw error{ std::string{ aWhat } + " is not a finite number" };
    }

    // make an object: aMake (on the GUI thread) makes the neoGFX one
    template <typename F>
    int make(char const* aClass, int aParent, F&& aMake)
    {
        auto o = std::make_shared<object>();
        o->className = aClass;
        o->parent = aParent;
        o->owner = session::current();
        {
            std::lock_guard<std::mutex> lock{ sMutex };
            o->id = sNextId++;
        }
        gui::instance().call([&]() { aMake(*o); });
        std::lock_guard<std::mutex> lock{ sMutex };
        sObjects[o->id] = o;
        return o->id;
    }

    // (GUI thread) tell of an event of an object's
    inline void emit(std::shared_ptr<session> const& aSession, int aObject, char const* aEvent, std::vector<value> aArguments = {}, bool aLatestOnly = false)
    {
        aSession->push(event{ aObject, aEvent, std::move(aArguments) }, aLatestOnly);
    }

    // (GUI thread) where what is put in an object goes: its layout (made if it has none)
    inline i_layout& contents_of(object& aParent)
    {
        if (aParent.contents == nullptr)
        {
            if (aParent.widget == nullptr)
                throw error{ "a " + aParent.className + " cannot contain others" };
            auto l = make_ref<vertical_layout>();
            aParent.widget->set_layout(static_pointer_cast<i_layout>(l));
            aParent.contents = &*l;
        }
        return *aParent.contents;
    }

    // (GUI thread) the events that every widget has
    inline void widget_events(object& aObject)
    {
        auto* const o = &aObject;   // (what connect holds is the object's own)
        auto& w = *o->widget;
        auto const id = o->id;
        auto const s = o->owner;
        o->connect["resized"] = [o, &w, id, s]()
        {
            o->sink += w.size_changed([&w, id, s]() { emit(s, id, "resized", { w.extents().cx, w.extents().cy }, true); });
        };
        auto const mouse = [o, &w, id, s](char const* aEvent, mouse_event_type aType, mouse_event_type aOther)
        {
            return [o, &w, id, s, aEvent, aType, aOther]()
            {
                o->sink += w.mouse_event([&w, id, s, aEvent, aType, aOther](neogfx::mouse_event const& e)
                {
                    if (e.type() != aType && e.type() != aOther)
                        return;
                    // (the event's position is the window's: the widget's own is given, as its contents are drawn)
                    auto const position = w.to_client_coordinates(e.position());
                    std::vector<value> arguments{ position.x, position.y };
                    bool const move = aType == mouse_event_type::Moved;
                    if (!move)
                        arguments.push_back(static_cast<std::int64_t>(e.mouse_button()));
                    emit(s, id, aEvent, std::move(arguments), move);
                });
            };
        };
        o->connect["mouse_down"] = mouse("mouse_down", mouse_event_type::ButtonClicked, mouse_event_type::ButtonDoubleClicked);
        o->connect["mouse_up"] = mouse("mouse_up", mouse_event_type::ButtonReleased, mouse_event_type::ButtonReleased);
        o->connect["mouse_move"] = mouse("mouse_move", mouse_event_type::Moved, mouse_event_type::Moved);
        auto const key = [o, &w, id, s](char const* aEvent, keyboard_event_type aType)
        {
            return [o, &w, id, s, aEvent, aType]()
            {
                w.set_focus_policy(focus_policy::StrongFocus);
                o->sink += w.keyboard_event([id, s, aEvent, aType](neogfx::keyboard_event const& e)
                {
                    if (e.type() == aType)
                        emit(s, id, aEvent, { static_cast<std::int64_t>(e.scan_code()) });
                });
            };
        };
        o->connect["key_down"] = key("key_down", keyboard_event_type::KeyPressed);
        o->connect["key_up"] = key("key_up", keyboard_event_type::KeyReleased);
    }

    // make an object that is a widget, in aParent; aSetup is given the object and the widget
    template <typename T, typename Typed = T, typename F, typename... Args>
    int make_widget(char const* aClass, int aParent, F&& aSetup, Args const&... aArguments)
    {
        auto const parent = find(aParent);
        return make(aClass, aParent, [&](object& o)
        {
            auto w = make_ref<T>(aArguments...);
            contents_of(*parent).add(w);
            o.widget = w;
            o.typed = static_cast<Typed*>(&*w);
            widget_events(o);
            aSetup(o, *w);
        });
    }

    template <typename T>
    int make_layout(char const* aClass, int aParent, T* = nullptr)
    {
        auto const parent = find(aParent);
        return make(aClass, aParent, [&](object& o)
        {
            auto l = make_ref<T>();
            contents_of(*parent).add(l);
            o.layout = l;
            o.contents = &*l;
            o.typed = &*l;
        });
    }

    template <typename T>
    void button_functions(object& o, T& w)
    {
        auto* const p = &o;
        auto const id = o.id;
        auto const s = o.owner;
        o.text = [&w]() -> i_string const& { return w.text(); };
        o.setText = [&w](i_string const& aText) { w.set_text(aText); };
        o.checked = [&w]() { return w.is_checked(); };
        o.setChecked = [&w](bool aChecked) { w.set_checked(aChecked); };
        o.connect["clicked"] = [p, &w, id, s]() { p->sink += w.Clicked([id, s]() { emit(s, id, "clicked"); }); };
        o.connect["toggled"] = [p, &w, id, s]() { p->sink += w.Toggled([&w, id, s]() { emit(s, id, "toggled", { w.is_checked() }); }); };
    }

    template <typename T>
    void value_functions(object& o, T& w, double aMinimum, double aMaximum, double aValue)
    {
        auto* const p = &o;
        auto const id = o.id;
        auto const s = o.owner;
        o.value = [&w]() { return static_cast<double>(w.value()); };
        o.setValue = [&w](double aNewValue) { w.set_value(aNewValue); };
        o.setRange = [&w](double aNewMinimum, double aNewMaximum) { w.set_minimum(aNewMinimum); w.set_maximum(aNewMaximum); };
        o.setRange(aMinimum, aMaximum);
        if constexpr (requires { w.set_step(0.0); })
        {
            o.setStep = [&w](double aStep)
            {
                w.set_step(aStep);
                // (a spin box shows as many decimal places as its step has: its text as it now is)
                if constexpr (requires { w.text_box().set_text(w.value_to_string()); })
                    w.text_box().set_text(w.value_to_string());
            };
            o.setStep((aMaximum - aMinimum) / 100.0);
        }
        o.setValue(std::min(std::max(aValue, aMinimum), aMaximum));
        if constexpr (requires { w.ValueChanged([]() {}); })
            o.connect["value_changed"] = [p, &w, id, s]()
            {
                p->sink += w.ValueChanged([&w, id, s]() { emit(s, id, "value_changed", { static_cast<double>(w.value()) }, true); });
            };
    }

    inline void check_range(double aMinimum, double aMaximum)
    {
        check_number(aMinimum, "the minimum");
        check_number(aMaximum, "the maximum");
        if (!(aMinimum < aMaximum))
            throw error{ "the minimum is not less than the maximum" };
    }

    inline text get_text(int aObject, char const* aClass)
    {
        auto const o = find(aObject, aClass);
        return keep(gui::instance().call([&]() { return o->text().to_std_string(); }));
    }

    inline void set_text(int aObject, char const* aClass, text aText)
    {
        auto const o = find(aObject, aClass);
        gui::instance().call([&]() { o->setText(to_string(aText)); });
    }

    inline double get_value(int aObject, char const* aClass)
    {
        auto const o = find(aObject, aClass);
        return gui::instance().call([&]() { return o->value(); });
    }

    inline void set_value(int aObject, char const* aClass, double aValue)
    {
        auto const o = find(aObject, aClass);
        check_number(aValue, "the value");
        gui::instance().call([&]() { o->setValue(aValue); });
    }

    inline void set_range(int aObject, char const* aClass, double aMinimum, double aMaximum)
    {
        auto const o = find(aObject, aClass);
        check_range(aMinimum, aMaximum);
        gui::instance().call([&]() { o->setRange(aMinimum, aMaximum); });
    }

    inline void set_step(int aObject, char const* aClass, double aStep)
    {
        auto const o = find(aObject, aClass);
        if (!(aStep > 0.0) || !std::isfinite(aStep))
            throw error{ "a step is more than 0" };
        gui::instance().call([&]() { o->setStep(aStep); });
    }

    // (GUI thread)
    inline neogfx::image load_image(text aPath)
    {
        neogfx::image result{ to_string(aPath) };
        if (!result.available())
            throw error{ std::string{ "the image '" } + (aPath != nullptr ? aPath : "") + "' cannot be loaded" };
        return result;
    }

    // a list's names (separated by commas)
    inline std::vector<std::string> split_names(text aNames)
    {
        std::vector<std::string> result;
        std::istringstream names{ aNames != nullptr ? aNames : "" };
        for (std::string name; std::getline(names, name, ',');)
        {
            name.erase(0u, name.find_first_not_of(' '));
            name.erase(name.find_last_not_of(' ') + 1u);
            result.push_back(name);
        }
        return result;
    }

    // a window's functions and events
    void setup_window(object& aObject, window& aWindow);

    font_style to_font_style(text aStyle);
    std::string from_font_style(font_style aStyle);

    // call the handlers of the events that have happened: false if there were none
    bool handle_all();
}
