// api.cpp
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

#include "objects.hpp"

#include <neogfx/app/file_dialog.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
#include <neogfx/gui/widget/toolbar.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>

namespace neogfx::neos_runtime
{
    namespace
    {
        // --- 3D scenes (the GUI thread)

        scene_node& node_of(scene_state& aScene, int aNode)
        {
            if (aNode < 1 || static_cast<std::size_t>(aNode) > aScene.nodes.size())
                throw error{ "the scene has no node " + std::to_string(aNode) };
            return aScene.nodes[static_cast<std::size_t>(aNode) - 1u];
        }

        scene_graph::index parent_node(scene_state& aScene, int aParent)
        {
            return aParent == 0 ? aScene.root : node_of(aScene, aParent).index;
        }

        int add_scene_node(scene_state& aScene, scene_graph::index aIndex)
        {
            aScene.nodes.push_back(scene_node{ aIndex });
            return static_cast<int>(aScene.nodes.size());
        }

        void place(scene_state& aScene, scene_node const& aNode)
        {
            // (about x, then y, then z)
            auto const rotation = scene_graph_3d::multiply(scene_graph_3d::axis_angle(vec3{ 0.0, 0.0, 1.0 }, aNode.rotation.z),
                scene_graph_3d::multiply(scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, aNode.rotation.y), 
                    scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, aNode.rotation.x)));
            aScene.graph->set_transform(aNode.index, aNode.position, rotation, aNode.scale);
        }

        void look_from(scene_state& aScene, vec3 const& aEye, vec3 const& aTarget)
        {
            // (looking straight up or down: another way up)
            auto const d = aTarget - aEye;
            bool const vertical = std::abs(d.x) < 1.0e-9 && std::abs(d.z) < 1.0e-9;
            aScene.graph->set_transform(aScene.camera, aEye, 
                scene_graph_3d::look_at(aEye, aTarget, vertical ? vec3{ 0.0, 0.0, -1.0 } : vec3{ 0.0, 1.0, 0.0 }));
        }

        // change a node's placing: not waited for (a program that animates does this for every frame)
        template <typename F>
        void change_node(int aScene, int aNode, F&& aChange)
        {
            auto const o = find(aScene, "scene");
            gui::instance().post([o, aNode, aChange]()
            {
                if (o->scene == nullptr || o->widget == nullptr)
                    return; // (destroyed since)
                auto& node = node_of(*o->scene, aNode);
                aChange(node);
                place(*o->scene, node);
                o->widget->update();
            });
        }

        void check_vector(double x, double y, double z)
        {
            check_number(x, "x");
            check_number(y, "y");
            check_number(z, "z");
        }

        // --- canvases (the program's thread)

        void draw(int aCanvas, enum drawing::shape aShape, std::array<double, 6> const& aPlace, text aColor, double aWidth = 1.0, string aText = {})
        {
            auto const o = find(aCanvas, "canvas");
            for (auto p : aPlace)
                check_number(p, "a coordinate");
            check_number(aWidth, "the line's width");
            o->canvas->next.push_back(drawing{ aShape, aPlace, aWidth > 0.0 ? aWidth : 1.0, to_color(aColor), std::move(aText) });
        }

        void paint(canvas_state const& aCanvas, i_widget const& aWidget, i_graphics_context& aGc)
        {
            auto const all = aWidget.client_rect(false);
            // (what is drawn outside the canvas is not seen)
            scoped_scissor const clip{ aGc, aWidget.default_clip_rect().intersection(all) };
            aGc.fill_rect(all, aCanvas.background);
            for (auto const& d : aCanvas.shown)
            {
                auto const& p = d.p;
                switch (d.shape)
                {
                case drawing::shape::Line: aGc.draw_line(point{ p[0], p[1] }, point{ p[2], p[3] }, pen{ d.ink, d.width }); break;
                case drawing::shape::Rect: aGc.draw_rect(rect{ point{ p[0], p[1] }, size{ p[2], p[3] } }, pen{ d.ink, d.width }); break;
                case drawing::shape::FillRect: aGc.fill_rect(rect{ point{ p[0], p[1] }, size{ p[2], p[3] } }, d.ink); break;
                case drawing::shape::Circle: aGc.draw_circle(point{ p[0], p[1] }, p[2], pen{ d.ink, d.width }); break;
                case drawing::shape::FillCircle: aGc.fill_circle(point{ p[0], p[1] }, p[2], d.ink); break;
                case drawing::shape::FillTriangle: 
                    aGc.fill_triangle(point{ p[0], p[1] }, point{ p[2], p[3] }, point{ p[4], p[5] }, d.ink); 
                    break;
                case drawing::shape::Text: aGc.draw_text(point{ p[0], p[1] }, d.text, aWidget.font(), text_format{ d.ink }); break;
                }
            }
        }

        // --- events

        // (a handler has failed, its language having raised its error: what called the handlers fails too)
        struct raised {};

        // call an event's handlers: false if it has none
        bool handle(event const& aEvent)
        {
            std::vector<function_ptr> handlers;
            {
                std::lock_guard<std::mutex> lock{ sMutex };
                auto const o = sObjects.find(aEvent.object);
                if (o == sObjects.end())
                    return true; // (destroyed since)
                if (auto const h = o->second->handlers.find(aEvent.name); h != o->second->handlers.end())
                    handlers = h->second;
            }
            auto const& s = session::current();
            for (auto const& h : handlers)
            {
                // (the event again for each: a handler may handle others (e.g. by calling process_events))
                s->current_event = aEvent;
                if (!h->call(aEvent.arguments))
                    throw raised{};
            }
            return !handlers.empty();
        }

        void connect(object_ptr const& aObject, std::string const& aEvent)
        {
            if (!has_event(aObject->className, aEvent))
                throw error{ "a " + aObject->className + " has no event '" + aEvent + "'" };
            {
                std::lock_guard<std::mutex> lock{ sMutex };
                if (!aObject->connected.insert(aEvent).second)
                    return;
            }
            gui::instance().call([&]()
            {
                if (auto const c = aObject->connect.find(aEvent); c != aObject->connect.end())
                    c->second();
            });
        }

        // destroy objects (given each after those that it is in)
        void destroy(std::vector<object_ptr> aObjects)
        {
            if (aObjects.empty())
                return;
            // (the program's functions are the program's thread's)
            for (auto const& o : aObjects)
            {
                o->handlers.clear();
                o->kept = nullptr;
            }
            auto const gone = [&aObjects]()
            {
                for (auto i = aObjects.rbegin(); i != aObjects.rend(); ++i)
                {
                    auto& o = **i;
                    o.sink.clear();
                    o.connect.clear();
                    o.timer = nullptr;
                    if (o.scene != nullptr)
                        o.scene->frames.reset();
                    if (o.action != nullptr && o.menu != nullptr)
                        for (std::uint32_t item = 0u; item < o.menu->count(); ++item)
                            if (o.menu->item_at(item).type() == menu_item_type::Action && &o.menu->item_at(item).action() == &*o.action)
                            {
                                o.menu->remove_at(item);
                                break;
                            }
                    if (o.dispose)
                        o.dispose();
                    else if (is_a(o.className, "window"))
                    {
                        if (o.open.exchange(false))
                            as<window>(*i).close();
                    }
                    else if (o.widget != nullptr && o.widget->has_parent_layout())
                        o.widget->parent_layout().remove(*o.widget);
                    else if (o.layout != nullptr && o.layout->has_parent_layout())
                        o.layout->parent_layout().remove(*o.layout);
                    o.dispose = nullptr;
                    o.text = nullptr;
                    o.setText = nullptr;
                    o.checked = nullptr;
                    o.setChecked = nullptr;
                    o.value = nullptr;
                    o.setValue = nullptr;
                    o.setRange = nullptr;
                    o.setStep = nullptr;
                    o.typed = nullptr;
                    o.menu = nullptr;
                    o.contents = nullptr;
                    o.scene = nullptr;
                    o.action = nullptr;
                    o.state = nullptr; // (before the widget: what it holds may be in it)
                    o.widget = nullptr;
                    o.layout = nullptr;
                }
            };
            gui::instance().call(gone);
        }
    }

    bool handle_all()
    {
        auto const& s = session::current();
        bool did = false;
        while (!s->quit())
        {
            auto const e = s->pop();
            if (!e)
                break;
            handle(*e);
            did = true;
        }
        return did;
    }

    void setup_window(object& aObject, window& aWindow)
    {
        aObject.widget = ref_ptr<i_widget>{ aWindow };
        aObject.typed = &aWindow;
        aObject.contents = &aWindow.client_layout();
        aObject.open = true;
        widget_events(aObject);
        auto* const p = &aObject;
        auto const id = aObject.id;
        auto const s = aObject.owner;
        // (always told of: it is what ends exec)
        aObject.sink += aWindow.Closed([p, id, s]()
        {
            p->open = false;
            emit(s, id, "closed");
        });
    }

    font_style to_font_style(text aStyle)
    {
        std::string const s = aStyle != nullptr ? aStyle : "";
        if (s.empty())
            return font_style::Normal;
        if (s == "bold")
            return font_style::Bold;
        if (s == "italic")
            return font_style::Italic;
        if (s == "bold italic")
            return font_style::BoldItalic;
        throw error{ "'" + s + "' is not a font style (\"bold\", \"italic\" or \"bold italic\")" };
    }

    std::string from_font_style(font_style aStyle)
    {
        bool const bold = (aStyle & font_style::Bold) == font_style::Bold;
        bool const italic = (aStyle & font_style::Italic) == font_style::Italic;
        return bold ? (italic ? "bold italic" : "bold") : (italic ? "italic" : "");
    }

    void on(int aObject, std::string const& aEvent, function_ptr aHandler)
    {
        auto const o = find(aObject);
        if (aHandler == nullptr)
            throw error{ "the handler of '" + aEvent + "' is not a function" };
        connect(o, aEvent);
        std::lock_guard<std::mutex> lock{ sMutex };
        o->handlers[aEvent].push_back(std::move(aHandler));
    }

    void keep_with(int aObject, std::shared_ptr<void> aKept)
    {
        find(aObject)->kept = std::move(aKept);
    }

    std::string object_class(int aObject)
    {
        std::lock_guard<std::mutex> lock{ sMutex };
        auto const existing = sObjects.find(aObject);
        return existing != sObjects.end() ? existing->second->className : std::string{};
    }

    // (the end of the calling thread's program: its objects)
    void end_program()
    {
        auto const s = session::end_current();
        if (s != nullptr && gui::instance().started())
        {
            std::vector<object_ptr> objects;
            {
                std::lock_guard<std::mutex> lock{ sMutex };
                for (auto o = sObjects.begin(); o != sObjects.end();)
                    if (o->second->owner == s)
                    {
                        objects.push_back(o->second);
                        o = sObjects.erase(o);
                    }
                    else
                        ++o;
            }
            try
            {
                destroy(std::move(objects));
            }
            catch (...)
            {
                // (the app has ended: they went with it)
            }
        }
        if (s != nullptr && !session::any())
            gui::instance().stop();
    }

    // --- the API (see api.def)

    namespace api
    {
        text version()
        {
            return "1.0.0";
        }

        void init(text name, text options)
        {
            gui::instance().start(name != nullptr ? name : "", options != nullptr ? options : "");
        }

        bool hosted()
        {
            return gui::instance().hosted();
        }

        int exec()
        {
            auto const s = session::current();
            while (running())
            {
                s->wait(-1);
                handle_all();
            }
            // (the last window's closed handlers)
            handle_all();
            auto const code = s->quit_code();
            s->reset_quit();
            return code;
        }

        void quit(int code)
        {
            session::current()->quit(code);
        }

        bool process_events(int timeout)
        {
            auto const s = session::current();
            s->wait(std::max(timeout, 0));
            handle_all();
            return running();
        }

        bool next_event(int timeout)
        {
            auto const s = session::current();
            auto const start = std::chrono::steady_clock::now();
            for (;;)
            {
                int remaining = -1;
                if (timeout >= 0)
                    remaining = std::max(0, timeout - static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start).count()));
                else if (!running())
                    remaining = 0; // (there will be no more: only those that have happened)
                if (!s->wait(remaining))
                {
                    if (remaining == -1)
                        continue;
                    return false;
                }
                auto const e = s->pop();
                if (!e)
                    continue;
                bool listened = false;
                {
                    std::lock_guard<std::mutex> lock{ sMutex };
                    if (auto const o = sObjects.find(e->object); o != sObjects.end())
                        listened = o->second->listened.contains(e->name);
                }
                handle(*e);
                if (listened)
                {
                    s->current_event = *e;
                    return true;
                }
            }
        }

        bool running()
        {
            auto const s = session::current();
            if (s->quit() || !gui::instance().started() || gui::instance().closing())
                return false;
            std::lock_guard<std::mutex> lock{ sMutex };
            return std::any_of(sObjects.begin(), sObjects.end(), [&s](auto const& o) { return o.second->owner == s && o.second->open; });
        }

        int event_object()
        {
            return session::current()->current_event.object;
        }

        text event_name()
        {
            return keep(session::current()->current_event.name);
        }

        namespace
        {
            std::optional<double> number(value const& aValue)
            {
                if (auto const b = std::get_if<bool>(&aValue))
                    return *b ? 1.0 : 0.0;
                if (auto const i = std::get_if<std::int64_t>(&aValue))
                    return static_cast<double>(*i);
                if (auto const d = std::get_if<double>(&aValue))
                    return *d;
                return {};
            }

            double event_argument(std::size_t aIndex)
            {
                auto const& arguments = session::current()->current_event.arguments;
                return aIndex < arguments.size() ? number(arguments[aIndex]).value_or(0.0) : 0.0;
            }
        }

        double event_value()
        {
            for (auto const& a : session::current()->current_event.arguments)
                if (auto const n = number(a))
                    return *n;
            return 0.0;
        }

        text event_text()
        {
            for (auto const& a : session::current()->current_event.arguments)
                if (auto const t = std::get_if<std::string>(&a))
                    return keep(*t);
            return "";
        }

        double event_x()
        {
            return event_argument(0u);
        }

        double event_y()
        {
            return event_argument(1u);
        }

        double event_z()
        {
            return event_argument(2u);
        }

        double time()
        {
            static auto const sStart = std::chrono::steady_clock::now();
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - sStart).count();
        }

        void message_box(text title, text text)
        {
            gui::instance().call([&]() { neogfx::message_box::information(to_string(title), to_string(text)); });
        }

        bool question(text title, text text)
        {
            return gui::instance().call([&]() { return neogfx::message_box::question(to_string(title), to_string(text)) == standard_button::Yes; });
        }

        text open_file(text title)
        {
            return keep(gui::instance().call([&]()
            {
                file_dialog_spec spec;
                if (title != nullptr && *title != '\0')
                    spec.title = title;
                auto const chosen = open_file_dialog(spec);
                return chosen && !chosen->empty() ? chosen->front() : std::string{};
            }));
        }

        text save_file(text title)
        {
            return keep(gui::instance().call([&]()
            {
                file_dialog_spec spec;
                if (title != nullptr && *title != '\0')
                    spec.title = title;
                return save_file_dialog(spec).value_or(std::string{});
            }));
        }

        // --- object

        void object_destroy(int self)
        {
            find(self);
            std::vector<object_ptr> objects;
            {
                std::lock_guard<std::mutex> lock{ sMutex };
                // (an object is made after the one that it is in)
                std::set<int> gone{ self };
                for (auto o = sObjects.begin(); o != sObjects.end();)
                    if (gone.contains(o->first) || gone.contains(o->second->parent))
                    {
                        gone.insert(o->first);
                        objects.push_back(o->second);
                        o = sObjects.erase(o);
                    }
                    else
                        ++o;
            }
            destroy(std::move(objects));
        }

        bool object_exists(int self)
        {
            return !object_class(self).empty();
        }

        void object_listen(int self, text event)
        {
            auto const o = find(self);
            connect(o, event);
            std::lock_guard<std::mutex> lock{ sMutex };
            o->listened.insert(event);
        }

        // --- timer

        int timer_new(int interval)
        {
            if (interval < 1)
                throw error{ "a timer's interval is at least 1 millisecond" };
            return make("timer", 0, [&](object& o)
            {
                auto const id = o.id;
                auto const s = o.owner;
                auto const start = std::chrono::steady_clock::now();
                o.timer = std::make_shared<neolib::callback_timer>(service<neolib::i_async_task>(), [id, s, start](neolib::callback_timer& aTimer)
                    {
                        aTimer.again();
                        // (ticks that the program has not kept up with are one)
                        emit(s, id, "tick", { std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() }, true);
                    }, std::chrono::milliseconds{ interval });
            });
        }

        void timer_start(int self)
        {
            auto const o = find(self, "timer");
            gui::instance().call([&]() { o->timer->again_if(); });
        }

        void timer_stop(int self)
        {
            auto const o = find(self, "timer");
            gui::instance().call([&]() { o->timer->cancel(); });
        }

        // --- menus

        int menu_new(int parent, text title)
        {
            auto const p = find(parent);
            if (!is_a(p->className, "window") && !is_a(p->className, "menu"))
                throw error{ "a menu is a window's or another menu's" };
            return make("menu", parent, [&](object& o)
            {
                if (p->menu == nullptr)
                {
                    // (made in the window, as it needs to be: it is then held here, not by the window's layout)
                    auto const bar = std::make_shared<ref_ptr<menu_bar>>(make_ref<menu_bar>(as<window>(p).menu_layout()));
                    p->state = bar;
                    p->menu = &**bar;
                }
                o.menu = &p->menu->add_sub_menu(to_string(title));
            });
        }

        void menu_add_separator(int self)
        {
            auto const o = find(self, "menu");
            gui::instance().call([&]() { o->menu->add_separator(); });
        }

        int action_new(int parent, text text, neos_runtime::text image)
        {
            auto const p = find(parent);
            if (p->menu == nullptr && p->className != "toolbar")
                throw error{ "an action is a menu's or a toolbar's" };
            return make("action", parent, [&](object& o)
            {
                o.action = make_ref<neogfx::action>(to_string(text));
                if (image != nullptr && *image != '\0')
                    o.action->set_image(load_image(image));
                if (p->className == "toolbar")
                    as<toolbar>(p).add_action(to_abstract(o.action));
                else
                {
                    o.menu = p->menu;
                    p->menu->insert_action_at(p->menu->count(), o.action);
                }
                auto* const self = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.connect["triggered"] = [self, id, s]() { self->sink += self->action->triggered([id, s]() { emit(s, id, "triggered"); }); };
            });
        }

        bool action_enabled(int self)
        {
            auto const o = find(self, "action");
            return gui::instance().call([&]() { return o->action->is_enabled(); });
        }

        void action_set_enabled(int self, bool enabled)
        {
            auto const o = find(self, "action");
            gui::instance().call([&]() { o->action->enable(enabled); });
        }

        // --- layouts

        void layout_set_spacing(int self, double x, double y)
        {
            auto const o = find(self, "layout");
            gui::instance().call([&]() { o->layout->set_spacing(size{ x, y }); });
        }

        void layout_set_padding(int self, double left, double top, double right, double bottom)
        {
            auto const o = find(self, "layout");
            gui::instance().call([&]() { o->layout->set_padding(neogfx::padding{ left, top, right, bottom }); });
        }

        void layout_add_spacer(int self)
        {
            auto const o = find(self, "layout");
            gui::instance().call([&]() { o->layout->add_spacer(); });
        }

        int vertical_layout_new(int parent)
        {
            return make_layout<vertical_layout>("vertical_layout", parent);
        }

        int horizontal_layout_new(int parent)
        {
            return make_layout<horizontal_layout>("horizontal_layout", parent);
        }

        int grid_layout_new(int parent, int rows, int columns)
        {
            if (rows < 1 || columns < 1)
                throw error{ "a grid layout has at least one row and one column" };
            auto const id = make_layout<grid_layout>("grid_layout", parent);
            auto const o = find(id);
            gui::instance().call([&]() { as<grid_layout>(o).set_dimensions(static_cast<std::uint32_t>(rows), static_cast<std::uint32_t>(columns)); });
            return id;
        }

        int flow_layout_new(int parent)
        {
            return make_layout<flow_layout>("flow_layout", parent);
        }

        // --- widget

        bool widget_visible(int self)
        {
            auto const o = find(self, "widget");
            return gui::instance().call([&]() { return o->widget->visible(); });
        }

        void widget_set_visible(int self, bool visible)
        {
            auto const o = find(self, "widget");
            gui::instance().call([&]() { o->widget->show(visible); });
        }

        bool widget_enabled(int self)
        {
            auto const o = find(self, "widget");
            return gui::instance().call([&]() { return o->widget->enabled(); });
        }

        void widget_set_enabled(int self, bool enabled)
        {
            auto const o = find(self, "widget");
            gui::instance().call([&]() { o->widget->enable(enabled); });
        }

        double widget_width(int self)
        {
            auto const o = find(self, "widget");
            return gui::instance().call([&]() -> double { return o->widget->extents().cx; });
        }

        double widget_height(int self)
        {
            auto const o = find(self, "widget");
            return gui::instance().call([&]() -> double { return o->widget->extents().cy; });
        }

        double widget_opacity(int self)
        {
            auto const o = find(self, "widget");
            return gui::instance().call([&]() { return o->widget->opacity(); });
        }

        void widget_set_opacity(int self, double opacity)
        {
            auto const o = find(self, "widget");
            check_number(opacity, "the opacity");
            gui::instance().call([&]() { o->widget->set_opacity(std::min(std::max(opacity, 0.0), 1.0)); o->widget->update(); });
        }

        void widget_set_minimum_size(int self, double width, double height)
        {
            auto const o = find(self, "widget");
            gui::instance().call([&]() { o->widget->set_minimum_size(size{ width, height }); });
        }

        void widget_set_maximum_size(int self, double width, double height)
        {
            auto const o = find(self, "widget");
            gui::instance().call([&]() { o->widget->set_maximum_size(size{ width, height }); });
        }

        void widget_set_fixed_size(int self, double width, double height)
        {
            auto const o = find(self, "widget");
            gui::instance().call([&]() { o->widget->set_fixed_size(size{ width, height }); });
        }

        void widget_set_weight(int self, double horizontal, double vertical)
        {
            auto const o = find(self, "widget");
            gui::instance().call([&]() { o->widget->set_weight(size{ horizontal, vertical }); });
        }

        void widget_set_background_color(int self, text color)
        {
            auto const o = find(self, "widget");
            auto const c = to_color(color);
            gui::instance().call([&]() { o->widget->set_background_color(c); o->widget->update(); });
        }

        void widget_set_foreground_color(int self, text color)
        {
            auto const o = find(self, "widget");
            auto const c = to_color(color);
            gui::instance().call([&]() { o->widget->set_foreground_color(c); o->widget->update(); });
        }

        void widget_set_font(int self, text family, double size, text style)
        {
            auto const o = find(self, "widget");
            if (!(size > 0.0) || !std::isfinite(size))
                throw error{ "a font's size is more than 0" };
            auto const fontStyle = to_font_style(style);
            gui::instance().call([&]() { o->widget->set_font(font{ to_string(family), fontStyle, size }); });
        }

        void widget_focus(int self)
        {
            auto const o = find(self, "widget");
            gui::instance().call([&]() { o->widget->set_focus(); });
        }

        // --- window

        int window_new(text title, double width, double height)
        {
            check_number(width, "the width");
            check_number(height, "the height");
            return make("window", 0, [&](object& o)
            {
                auto w = width > 0.0 && height > 0.0 ?
                    make_ref<window>(window_placement{ size{ width, height } }, to_string(title)) :
                    make_ref<window>(to_string(title));
                setup_window(o, *w);
            });
        }

        text window_title(int self)
        {
            auto const o = find(self, "window");
            return keep(gui::instance().call([&]() { return as<window>(o).title_text().to_std_string(); }));
        }

        void window_set_title(int self, text title)
        {
            auto const o = find(self, "window");
            gui::instance().call([&]() { as<window>(o).set_title_text(to_string(title)); });
        }

        bool window_is_open(int self)
        {
            return find(self, "window")->open;
        }

        void window_close(int self)
        {
            auto const o = find(self, "window");
            if (o->open)
                gui::instance().call([&]() { as<window>(o).close(); });
        }

        // --- label

        int label_new(int parent, text text)
        {
            return make_widget<label>("label", parent, [](object& o, label& w)
            {
                o.text = [&w]() -> i_string const& { return w.text(); };
                o.setText = [&w](i_string const& aText) { w.set_text(aText); };
            }, to_string(text));
        }

        text label_text(int self)
        {
            return get_text(self, "label");
        }

        void label_set_text(int self, text text)
        {
            set_text(self, "label", text);
        }

        // --- buttons

        int push_button_new(int parent, text text)
        {
            return make_widget<push_button>("push_button", parent, [](object& o, push_button& w) { button_functions(o, w); }, to_string(text));
        }

        int check_box_new(int parent, text text, bool checked)
        {
            return make_widget<check_box>("check_box", parent, [&](object& o, check_box& w)
            {
                button_functions(o, w);
                w.set_checked(checked);
            }, to_string(text));
        }

        int radio_button_new(int parent, text text, bool checked)
        {
            return make_widget<radio_button>("radio_button", parent, [&](object& o, radio_button& w)
            {
                button_functions(o, w);
                // (it was made on its own, so checked: now it is one of a group, in which one is, the first unless another is given)
                bool other = false;
                for (auto* b = w.next_button(); b != &w; b = b->next_button())
                    other = other || b->is_on();
                if (checked)
                {
                    w.uncheck();
                    w.check();
                }
                else if (other)
                    w.uncheck();
            }, to_string(text));
        }

        text button_text(int self)
        {
            return get_text(self, "button");
        }

        void button_set_text(int self, text text)
        {
            set_text(self, "button", text);
        }

        bool button_checked(int self)
        {
            auto const o = find(self, "button");
            return gui::instance().call([&]() { return o->checked(); });
        }

        void button_set_checked(int self, bool checked)
        {
            auto const o = find(self, "button");
            gui::instance().call([&]() { o->setChecked(checked); });
        }

        // --- widgets with values

        int slider_new(int parent, double minimum, double maximum, double value)
        {
            check_range(minimum, maximum);
            return make_widget<double_slider>("slider", parent, [&](object& o, double_slider& w) { value_functions(o, w, minimum, maximum, value); });
        }

        double slider_value(int self)
        {
            return get_value(self, "slider");
        }

        void slider_set_value(int self, double value)
        {
            set_value(self, "slider", value);
        }

        void slider_set_range(int self, double minimum, double maximum)
        {
            set_range(self, "slider", minimum, maximum);
        }

        void slider_set_step(int self, double step)
        {
            set_step(self, "slider", step);
        }

        int spin_box_new(int parent, double minimum, double maximum, double value)
        {
            check_range(minimum, maximum);
            return make_widget<double_spin_box>("spin_box", parent, [&](object& o, double_spin_box& w) { value_functions(o, w, minimum, maximum, value); });
        }

        double spin_box_value(int self)
        {
            return get_value(self, "spin_box");
        }

        void spin_box_set_value(int self, double value)
        {
            set_value(self, "spin_box", value);
        }

        void spin_box_set_range(int self, double minimum, double maximum)
        {
            set_range(self, "spin_box", minimum, maximum);
        }

        void spin_box_set_step(int self, double step)
        {
            set_step(self, "spin_box", step);
        }

        int progress_bar_new(int parent, double minimum, double maximum, double value)
        {
            check_range(minimum, maximum);
            return make_widget<progress_bar>("progress_bar", parent, [&](object& o, progress_bar& w) { value_functions(o, w, minimum, maximum, value); });
        }

        double progress_bar_value(int self)
        {
            return get_value(self, "progress_bar");
        }

        void progress_bar_set_value(int self, double value)
        {
            set_value(self, "progress_bar", value);
        }

        void progress_bar_set_range(int self, double minimum, double maximum)
        {
            set_range(self, "progress_bar", minimum, maximum);
        }

        // --- text

        namespace
        {
            void text_functions(object& o, text_edit& w, text aText)
            {
                auto* const p = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.text = [&w]() -> i_string const& { return w.text(); };
                o.setText = [&w](i_string const& aNewText) { w.set_text(aNewText); };
                o.connect["text_changed"] = [p, &w, id, s]()
                {
                    p->sink += w.TextChanged([&w, id, s]() { emit(s, id, "text_changed", { w.text().to_std_string() }, true); });
                };
                w.set_text(to_string(aText));
            }
        }

        int text_edit_new(int parent, text text)
        {
            return make_widget<text_edit>("text_edit", parent, [&](object& o, text_edit& w) { text_functions(o, w, text); });
        }

        int line_edit_new(int parent, text text)
        {
            return make_widget<line_edit, text_edit>("line_edit", parent, [&](object& o, line_edit& w) { text_functions(o, w, text); });
        }

        text text_edit_text(int self)
        {
            return get_text(self, "text_edit");
        }

        void text_edit_set_text(int self, text text)
        {
            set_text(self, "text_edit", text);
        }

        bool text_edit_read_only(int self)
        {
            auto const o = find(self, "text_edit");
            return gui::instance().call([&]() { return as<text_edit>(o).read_only(); });
        }

        void text_edit_set_read_only(int self, bool read_only)
        {
            auto const o = find(self, "text_edit");
            gui::instance().call([&]() { as<text_edit>(o).set_read_only(read_only); });
        }

        // --- drop list

        int drop_list_new(int parent)
        {
            return make_widget<drop_list>("drop_list", parent, [](object& o, drop_list& w)
            {
                auto* const p = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.connect["selection_changed"] = [p, &w, id, s]()
                {
                    p->sink += w.SelectionChanged([id, s](optional_item_model_index const& aIndex)
                    {
                        emit(s, id, "selection_changed", { aIndex != std::nullopt ? static_cast<std::int64_t>(aIndex->row()) : std::int64_t{ -1 } });
                    });
                };
            });
        }

        void drop_list_add_item(int self, text text)
        {
            auto const o = find(self, "drop_list");
            gui::instance().call([&]()
            {
                auto& model = as<drop_list>(o).model();
                model.insert_item(item_model_index{ model.rows() }, to_string(text));
            });
        }

        void drop_list_clear(int self)
        {
            auto const o = find(self, "drop_list");
            gui::instance().call([&]() { as<drop_list>(o).model().clear(); });
        }

        int drop_list_count(int self)
        {
            auto const o = find(self, "drop_list");
            return gui::instance().call([&]() { return static_cast<int>(as<drop_list>(o).model().rows()); });
        }

        int drop_list_selected(int self)
        {
            auto const o = find(self, "drop_list");
            return gui::instance().call([&]()
            {
                auto& w = as<drop_list>(o);
                return w.has_selection() ? static_cast<int>(w.selection().row()) : -1;
            });
        }

        void drop_list_set_selected(int self, int selected)
        {
            auto const o = find(self, "drop_list");
            gui::instance().call([&]()
            {
                auto& w = as<drop_list>(o);
                if (selected < 0 || static_cast<std::uint32_t>(selected) >= w.model().rows())
                    throw error{ "the list has no item " + std::to_string(selected) };
                w.selection_model().set_current_index(item_presentation_model_index{ static_cast<std::uint32_t>(selected) });
                w.accept_selection();
            });
        }

        // --- containers

        int group_box_new(int parent, text text)
        {
            return make_widget<group_box>("group_box", parent, [](object& o, group_box& w)
            {
                o.contents = &w.with_item_layout<vertical_layout>();
                o.text = [&w]() -> i_string const& { return w.text(); };
                o.setText = [&w](i_string const& aText) { w.set_text(aText); };
            }, to_string(text));
        }

        text group_box_text(int self)
        {
            return get_text(self, "group_box");
        }

        void group_box_set_text(int self, text text)
        {
            set_text(self, "group_box", text);
        }

        int tab_container_new(int parent)
        {
            return make_widget<tab_page_container<>>("tab_container", parent, [](object&, tab_page_container<>&) {});
        }

        int tab_page_new(int container, text text)
        {
            auto const c = find(container, "tab_container");
            return make("tab_page", container, [&](object& o)
            {
                auto& page = as<tab_page_container<>>(c).add_tab_page(to_string(text));
                // (its references as a tab page, which its container has, are not those as a widget: the last of the latter is not its end)
                page.as_widget().pin();
                o.widget = ref_ptr<i_widget>{ page.as_widget() };
                o.dispose = []() {}; // (it goes with its container)
                o.typed = &page;
                auto l = make_ref<vertical_layout>();
                page.as_widget().set_layout(static_pointer_cast<i_layout>(l));
                o.contents = &*l;
                widget_events(o);
            });
        }

        void tab_page_select(int self)
        {
            auto const o = find(self, "tab_page");
            gui::instance().call([&]() { as<i_tab_page>(o).tab().select(); });
        }

        // --- image

        int image_new(int parent, text path)
        {
            return make_widget<image_widget>("image", parent, [&](object&, image_widget& w)
            {
                if (path != nullptr && *path != '\0')
                    w.set_image(load_image(path));
            });
        }

        void image_set_path(int self, text path)
        {
            auto const o = find(self, "image");
            gui::instance().call([&]() { as<image_widget>(o).set_image(load_image(path)); });
        }

        // --- canvas

        int canvas_new(int parent)
        {
            return make_widget<widget<>>("canvas", parent, [](object& o, widget<>& w)
            {
                o.canvas = std::make_shared<canvas_state>();
                w.set_size_policy(size_constraint::Expanding);
                w.set_padding(neogfx::padding{});
                o.sink += w.Painting([canvas = o.canvas, &w](i_graphics_context& aGc) { paint(*canvas, w, aGc); });
            });
        }

        void canvas_clear(int self, text color)
        {
            auto const o = find(self, "canvas");
            o->canvas->nextBackground = to_color(color);
            o->canvas->next.clear();
        }

        void canvas_draw_line(int self, double x1, double y1, double x2, double y2, text color, double line_width)
        {
            draw(self, drawing::shape::Line, { x1, y1, x2, y2 }, color, line_width);
        }

        void canvas_draw_rect(int self, double x, double y, double width, double height, text color, double line_width)
        {
            draw(self, drawing::shape::Rect, { x, y, width, height }, color, line_width);
        }

        void canvas_fill_rect(int self, double x, double y, double width, double height, text color)
        {
            draw(self, drawing::shape::FillRect, { x, y, width, height }, color);
        }

        void canvas_draw_circle(int self, double x, double y, double radius, text color, double line_width)
        {
            draw(self, drawing::shape::Circle, { x, y, radius }, color, line_width);
        }

        void canvas_fill_circle(int self, double x, double y, double radius, text color)
        {
            draw(self, drawing::shape::FillCircle, { x, y, radius }, color);
        }

        void canvas_fill_triangle(int self, double x1, double y1, double x2, double y2, double x3, double y3, text color)
        {
            draw(self, drawing::shape::FillTriangle, { x1, y1, x2, y2, x3, y3 }, color);
        }

        void canvas_draw_text(int self, double x, double y, text text, neos_runtime::text color)
        {
            draw(self, drawing::shape::Text, { x, y }, color, 1.0, to_string(text));
        }

        void canvas_present(int self)
        {
            auto const o = find(self, "canvas");
            // (not waited for: a program that animates does this for every frame)
            gui::instance().post([o, background = o->canvas->nextBackground, picture = o->canvas->next]() mutable
            {
                if (o->widget == nullptr)
                    return; // (destroyed since)
                o->canvas->background = background;
                o->canvas->shown = std::move(picture);
                o->widget->update();
            });
        }

        // --- scene

        int scene_new(int parent)
        {
            return make_widget<scene_graph_canvas>("scene", parent, [](object& o, scene_graph_canvas& w)
            {
                o.scene = std::make_shared<scene_state>();
                auto& s = *o.scene;
                s.graph = std::make_shared<scene_graph_3d>();
                auto& g = *s.graph;
                s.root = g.add_node("root", vec3{});
                s.camera = g.add_node("camera", vec3{});
                look_from(s, vec3{ 0.0, 0.0, 5.0 }, vec3{});
                g.node(s.camera).set_camera(g.add_perspective_camera(to_rad(45.0), 0.1, 1000.0, "camera"));
                g.add_scene("scene", { s.root, s.camera });
                w.set_background_color(color::Black);
                w.set_size_policy(size_constraint::Expanding);
                w.set_graph(s.graph);
                w.set_lighting(true);
                // (the nodes that are kept turning: turned as each frame is drawn, for as long as has passed)
                auto* const state = &s;
                o.sink += w.Animating([state]()
                {
                    auto const now = std::chrono::steady_clock::now();
                    auto const elapsed = std::chrono::duration<double>(now - state->last).count();
                    state->last = now;
                    if (!state->frames)
                        return;
                    for (auto& node : state->nodes)
                        if (node.spin != vec3{})
                        {
                            node.rotation += node.spin * elapsed;
                            place(*state, node);
                        }
                });
            });
        }

        int scene_add_node(int self, int parent)
        {
            auto const o = find(self, "scene");
            return gui::instance().call([&]()
            {
                auto& s = *o->scene;
                auto const index = s.graph->add_node({}, vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, parent_node(s, parent));
                return add_scene_node(s, index);
            });
        }

        int scene_add_box(int self, double width, double height, double depth, text colors, int parent)
        {
            auto const o = find(self, "scene");
            check_vector(width, height, depth);
            std::vector<color> faces;
            for (auto const& name : split_names(colors))
                faces.push_back(to_color(name));
            if (faces.size() != 1u && faces.size() != 6u)
                throw error{ "a box has one colour or six (" + std::to_string(faces.size()) + " given)" };
            return gui::instance().call([&]()
            {
                auto& s = *o->scene;
                auto const extents = vec3{ width, height, depth };
                auto const mesh = faces.size() == 1u ? s.graph->add_box(extents, faces[0]) :
                    s.graph->add_box(extents, { faces[0], faces[1], faces[2], faces[3], faces[4], faces[5] });
                auto const index = s.graph->add_node({}, vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, parent_node(s, parent), mesh);
                o->widget->update();
                return add_scene_node(s, index);
            });
        }

        int scene_add_model(int self, text path, int parent)
        {
            auto const o = find(self, "scene");
            return gui::instance().call([&]()
            {
                auto& s = *o->scene;
                auto const p = parent_node(s, parent);
                file::gltf const model{ std::string{ path != nullptr ? path : "" } };
                auto const index = s.graph->add_node({}, vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, p);
                s.graph->append(model.model(), index);
                o->widget->update();
                return add_scene_node(s, index);
            });
        }

        void scene_set_position(int self, int node, double x, double y, double z)
        {
            check_vector(x, y, z);
            change_node(self, node, [v = vec3{ x, y, z }](scene_node& aNode) { aNode.position = v; });
        }

        void scene_set_rotation(int self, int node, double x, double y, double z)
        {
            check_vector(x, y, z);
            change_node(self, node, [v = vec3{ x, y, z }](scene_node& aNode) { aNode.rotation = v; });
        }

        void scene_set_scale(int self, int node, double x, double y, double z)
        {
            check_vector(x, y, z);
            change_node(self, node, [v = vec3{ x, y, z }](scene_node& aNode) { aNode.scale = v; });
        }

        void scene_set_spin(int self, int node, double x, double y, double z)
        {
            auto const o = find(self, "scene");
            check_vector(x, y, z);
            gui::instance().call([&]()
            {
                auto& s = *o->scene;
                node_of(s, node).spin = vec3{ x, y, z };
                bool const spinning = std::any_of(s.nodes.begin(), s.nodes.end(), [](scene_node const& n) { return n.spin != vec3{}; });
                if (!spinning)
                    s.frames.reset();
                else if (!s.frames)
                {
                    s.last = std::chrono::steady_clock::now();
                    auto* const w = &*o->widget;
                    s.frames.emplace(*w, [w](widget_timer& aTimer)
                    {
                        aTimer.again();
                        w->update();
                    }, std::chrono::milliseconds{ 8 });
                }
            });
        }

        void scene_set_camera(int self, double x, double y, double z, double target_x, double target_y, double target_z)
        {
            auto const o = find(self, "scene");
            check_vector(x, y, z);
            check_vector(target_x, target_y, target_z);
            if (x == target_x && y == target_y && z == target_z)
                throw error{ "the camera is where it looks at" };
            gui::instance().call([&]()
            {
                look_from(*o->scene, vec3{ x, y, z }, vec3{ target_x, target_y, target_z });
                as<scene_graph_canvas>(o).reset_view();
                o->widget->update();
            });
        }

        void scene_set_light(int self, double x, double y, double z)
        {
            auto const o = find(self, "scene");
            check_vector(x, y, z);
            if (x == 0.0 && y == 0.0 && z == 0.0)
                throw error{ "the direction of the light is no direction" };
            gui::instance().call([&]() { as<scene_graph_canvas>(o).set_light_direction(vec3{ x, y, z }.normalized()); o->widget->update(); });
        }

        void scene_set_lighting(int self, bool lighting)
        {
            auto const o = find(self, "scene");
            gui::instance().call([&]() { as<scene_graph_canvas>(o).set_lighting(lighting); o->widget->update(); });
        }
    }
}
