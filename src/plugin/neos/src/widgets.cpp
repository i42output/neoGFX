// widgets.cpp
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
#include <neogfx/gui/dialog/color_dialog.hpp>
#include <neogfx/gui/dialog/dialog.hpp>
#include <neogfx/gui/dialog/font_dialog.hpp>
#include <neogfx/gui/layout/border_layout.hpp>
#include <neogfx/gui/layout/stack_layout.hpp>
#include <neogfx/gui/widget/color_widget.hpp>
#include <neogfx/gui/widget/dock.hpp>
#include <neogfx/gui/widget/dockable.hpp>
#include <neogfx/gui/widget/flashing_button.hpp>
#include <neogfx/gui/widget/font_widget.hpp>
#include <neogfx/gui/widget/gradient_widget.hpp>
#include <neogfx/gui/widget/graph_widget.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/list_view.hpp>
#include <neogfx/gui/widget/slider_box.hpp>
#include <neogfx/gui/widget/splitter.hpp>
#include <neogfx/gui/widget/status_bar.hpp>
#include <neogfx/gui/widget/table_view.hpp>
#include <neogfx/gui/widget/terminal.hpp>
#include <neogfx/gui/widget/text_field.hpp>
#include <neogfx/gui/widget/text_widget.hpp>
#include <neogfx/gui/widget/toolbar.hpp>
#include <neogfx/gui/widget/tree_view.hpp>
#include <neogfx/gui/widget/web_view.hpp>
#include <neogfx/gui/window/context_menu.hpp>
#include <neogfx/gui/window/popup_menu.hpp>

// The API's other widgets, layouts and dialogs (see api.def and api.cpp)

namespace neogfx::neos_runtime
{
    namespace
    {
        color opaque(color const& aColor)
        {
            return aColor.with_alpha(1.0);
        }

        std::string color_text(color const& aColor)
        {
            return opaque(aColor).to_hex_string();
        }

        std::vector<value> font_values(font const& aFont)
        {
            return { aFont.family_name().to_std_string(), static_cast<double>(aFont.size()), from_font_style(aFont.style()) };
        }

        // --- item views

        struct view_state
        {
            bool tree = false;
            ref_ptr<item_model> flat;           ///< (a list's or a table's)
            ref_ptr<item_tree_model> nested;    ///< (a tree's: each item's value is its number)
            std::uintptr_t next = 0u;

            i_item_model& model()
            {
                return tree ? static_cast<i_item_model&>(*nested) : static_cast<i_item_model&>(*flat);
            }
            std::optional<std::uint32_t> find_row(int aItem)
            {
                auto const rows = model().rows();
                if (!tree)
                    return aItem >= 0 && static_cast<std::uint32_t>(aItem) < rows ? static_cast<std::uint32_t>(aItem) : std::optional<std::uint32_t>{};
                for (std::uint32_t row = 0u; row < rows; ++row)
                    if (reinterpret_cast<std::uintptr_t>(nested->item(item_model_index{ row, 0u })) == static_cast<std::uintptr_t>(aItem))
                        return row;
                return {};
            }
            std::uint32_t row(int aItem)
            {
                auto const result = find_row(aItem);
                if (!result)
                    throw error{ "the view has no item " + std::to_string(aItem) };
                return *result;
            }
            int item(std::uint32_t aRow)
            {
                return tree ? static_cast<int>(reinterpret_cast<std::uintptr_t>(nested->item(item_model_index{ aRow, 0u }))) : static_cast<int>(aRow);
            }
        };

        view_state& view_of(object_ptr const& aObject)
        {
            return *static_cast<view_state*>(aObject->state.get());
        }

        std::vector<std::string> cells_of(text aText)
        {
            std::vector<std::string> result;
            std::istringstream cells{ aText != nullptr ? aText : "" };
            for (std::string cell; std::getline(cells, cell, '\t');)
                result.push_back(cell);
            if (result.empty())
                result.emplace_back();
            return result;
        }

        template <typename View>
        void setup_view(object& o, View& w, bool aTree)
        {
            auto const state = std::make_shared<view_state>();
            state->tree = aTree;
            // (the views' own models but for the type that they are held as)
            if (aTree)
            {
                state->nested = make_ref<item_tree_model>();
                w.set_model(to_abstract(static_pointer_cast<i_item_model>(state->nested)));
            }
            else
            {
                state->flat = make_ref<item_model>();
                w.set_model(to_abstract(static_pointer_cast<i_item_model>(state->flat)));
            }
            o.state = state;
            auto* const p = &o;
            auto* const v = static_cast<item_view*>(&w);
            auto* const m = state.get();
            auto const id = o.id;
            auto const s = o.owner;
            o.typed = v;
            o.connect["selection_changed"] = [p, v, m, id, s]()
            {
                p->sink += v->selection_model().current_index_changed([v, m, id, s](optional_item_presentation_model_index const& aCurrent, 
                    optional_item_presentation_model_index const&)
                {
                    emit(s, id, "selection_changed", { static_cast<std::int64_t>(aCurrent != std::nullopt ? 
                        m->item(v->presentation_model().to_item_model_index(*aCurrent).row()) : -1) });
                });
            };
            o.connect["activated"] = [p, v, m, id, s]()
            {
                p->sink += v->CellAction([v, m, id, s](item_presentation_model_index const& aCell)
                {
                    auto const cell = v->presentation_model().to_item_model_index(aCell);
                    emit(s, id, "activated", { static_cast<std::int64_t>(m->item(cell.row())), static_cast<std::int64_t>(cell.column()) });
                });
            };
        }

        // (GUI thread) set an item's cells but its first
        void set_cells(i_item_model& aModel, std::uint32_t aRow, std::vector<std::string> const& aCells)
        {
            for (std::uint32_t column = 1u; column < aCells.size(); ++column)
                aModel.insert_cell_data(item_model_index{ aRow, column }, string{ aCells[column] });
        }

        // --- gradients

        gradient to_gradient(std::vector<color> const& aColors)
        {
            neolib::vector<color> colors;
            for (auto const& c : aColors)
                colors.push_back(c);
            return gradient{ colors, gradient_direction::Horizontal };
        }

        std::vector<color> gradient_colors(text aColors)
        {
            std::vector<color> result;
            for (auto const& name : split_names(aColors))
                result.push_back(to_color(name));
            if (result.size() < 2u)
                throw error{ "a gradient has at least two colours" };
            return result;
        }

        std::string gradient_text(i_gradient const& aGradient)
        {
            std::string result;
            for (auto const& stop : aGradient.color_stops())
                result += (result.empty() ? "" : ", ") + color_text(color{ stop.second() });
            return result;
        }

        // --- graphs

        using graph_type = graph_widget<double, double>;

        // --- docks

        dock_area to_dock_area(std::string const& aArea)
        {
            if (aArea == "left")
                return dock_area::Left;
            if (aArea == "right")
                return dock_area::Right;
            if (aArea == "top")
                return dock_area::Top;
            if (aArea == "bottom")
                return dock_area::Bottom;
            throw error{ "'" + aArea + "' is not a dock's area (\"left\", \"right\", \"top\" or \"bottom\")" };
        }

        struct dockable_state
        {
            std::shared_ptr<widget<>> contents;
            std::shared_ptr<dockable> pane;
        };

        struct context_menu_state
        {
            neogfx::menu menu{ string{}, menu_type::Popup };
            std::unique_ptr<popup_menu> popup;
        };
    }

    namespace api
    {
        // --- dialogs that choose something

        text choose_folder(text title)
        {
            return keep(gui::instance().call([&]()
            {
                return select_folder_dialog(title != nullptr && *title != '\0' ? std::optional<string>{ title } : std::optional<string>{}).value_or(std::string{});
            }));
        }

        text choose_color(text color)
        {
            auto const current = color != nullptr && *color != '\0' ? to_color(color) : neogfx::color{ neogfx::color::Black };
            return keep(gui::instance().call([&]()
            {
                color_dialog chooser{ current };
                return chooser.exec() == dialog_result::Accepted ? color_text(chooser.selected_color()) : std::string{};
            }));
        }

        text choose_font()
        {
            return keep(gui::instance().call([&]()
            {
                font_dialog chooser;
                if (chooser.exec() != dialog_result::Accepted)
                    return std::string{};
                auto const f = chooser.selected_font();
                std::ostringstream result;
                result << f.family_name().to_std_string() << "," << f.size() << "," << from_font_style(f.style());
                return result.str();
            }));
        }

        // --- dialog

        int dialog_new(int parent, text title, double width, double height, text buttons)
        {
            static std::map<std::string, standard_button> const sButtons
            {
                { "ok", standard_button::Ok }, { "cancel", standard_button::Cancel }, { "yes", standard_button::Yes }, { "no", standard_button::No },
                { "close", standard_button::Close }, { "apply", standard_button::Apply }
            };
            check_number(width, "the width");
            check_number(height, "the height");
            std::vector<standard_button> chosen;
            for (auto const& name : split_names(buttons))
                if (auto const b = sButtons.find(name); b != sButtons.end())
                    chosen.push_back(b->second);
                else
                    throw error{ "'" + name + "' is not a dialog's button" };
            auto const p = parent != 0 ? find(parent, "window") : object_ptr{};
            return make("dialog", parent, [&](object& o)
            {
                auto const extents = size{ width > 0.0 ? width : 400.0, height > 0.0 ? height : 300.0 };
                auto w = p != nullptr ? make_ref<dialog>(*p->widget, extents, to_string(title)) : make_ref<dialog>(extents, to_string(title));
                setup_window(o, *w);
                for (auto const b : chosen)
                    w->button_box().add_button(b);
                // (else what is in it is given no room unless some of it expands)
                w->client_layout().set_size_policy(size_constraint::Expanding);
                w->client_widget().set_size_policy(size_constraint::Expanding);
                if (w->client_widget().has_parent_layout())
                    w->client_widget().parent_layout().set_size_policy(size_constraint::Expanding);
                w->set_ready_to_render(true);
            });
        }

        bool dialog_run(int self)
        {
            auto const o = find(self, "dialog");
            if (!o->open)
                throw error{ "the dialog has been closed" };
            struct outcome
            {
                std::atomic<bool> done = false;
                std::atomic<bool> accepted = false;
            };
            auto const result = std::make_shared<outcome>();
            // (not waited for by the GUI thread's call: the dialog's event loop runs in it, and the program's handlers here)
            gui::instance().post([o, result]()
            {
                struct finished { outcome& r; ~finished() { r.done = true; } } const finish{ *result };
                if (o->typed != nullptr)
                    result->accepted = static_cast<dialog&>(as<window>(o)).exec() == dialog_result::Accepted;
            });
            auto const& s = session::current();
            while (!result->done)
            {
                s->wait(10);
                handle_all();
                if (s->quit() || gui::instance().closing())
                    dialog_reject(self);
            }
            handle_all();
            o->open = false;
            return result->accepted;
        }

        void dialog_accept(int self)
        {
            auto const o = find(self, "dialog");
            gui::instance().call([&]() { static_cast<dialog&>(as<window>(o)).accept(); });
        }

        void dialog_reject(int self)
        {
            auto const o = find(self, "dialog");
            gui::instance().call([&]() { static_cast<dialog&>(as<window>(o)).reject(); });
        }

        // --- context menu

        int context_menu_new(int widget)
        {
            auto const w = find(widget, "widget");
            return make("context_menu", widget, [&](object& o)
            {
                auto const state = std::make_shared<context_menu_state>();
                o.state = state;
                o.menu = &state->menu;
                auto* const target = &*w->widget;
                auto* const m = state.get();
                target->set_ignore_mouse_events(false); // (as a label does)
                // (as neogfx::context_menu, but not waiting for it: a menu that has closed has its popup window destroyed after its event)
                m->menu.set_modal(true);
                o.sink += m->menu.closed([w = std::weak_ptr<context_menu_state>{ state }]()
                {
                    gui::instance().post([w]()
                    {
                        auto const closed = w.lock();
                        if (closed == nullptr || closed->menu.is_open())
                            return;
                        closed->popup = nullptr;
                        service<i_context_menu>().deactivate_context_menu();
                    });
                });
                o.sink += target->mouse_event([target, m](neogfx::mouse_event const& e)
                {
                    if (e.type() != mouse_event_type::ButtonReleased || !e.is_right_button() || m->menu.count() == 0u)
                        return;
                    m->popup = nullptr;
                    m->popup = std::make_unique<popup_menu>(*target, 
                        e.position() + target->root().window_position(), m->menu,
                        popup_menu::DEFAULT_STYLE | window_style::DismissOnParentClick);
                    service<i_context_menu>().activate_context_menu(m->menu);
                });
                o.dispose = [m]() { service<i_context_menu>().deactivate_context_menu(); m->popup = nullptr; };
            });
        }

        // --- layouts

        int stack_layout_new(int parent)
        {
            return make_layout<stack_layout>("stack_layout", parent);
        }

        int border_layout_new(int parent)
        {
            auto const id = make_layout<border_layout>("border_layout", parent);
            auto const o = find(id);
            gui::instance().call([&]() { o->contents = &as<border_layout>(o).center(); });
            return id;
        }

        int border_area_new(int border_layout, text position)
        {
            static std::map<std::string, layout_position> const sPositions
            {
                { "top", layout_position::Top }, { "left", layout_position::Left }, { "center", layout_position::Center }, 
                { "right", layout_position::Right }, { "bottom", layout_position::Bottom }
            };
            auto const p = sPositions.find(position != nullptr ? position : "");
            if (p == sPositions.end())
                throw error{ "a border layout's areas are \"top\", \"left\", \"center\", \"right\" and \"bottom\"" };
            auto const parent = find(border_layout, "border_layout");
            return make("border_area", border_layout, [&](object& o)
            {
                auto& area = as<neogfx::border_layout>(parent).part(p->second);
                // (it is the border layout's own)
                o.layout = ref_ptr<i_layout>{ ref_ptr<i_layout>{}, &area };
                o.contents = &area;
                o.typed = &area;
                o.dispose = []() {};
            });
        }

        // --- text and buttons

        void label_set_image(int self, text path)
        {
            auto const o = find(self, "label");
            gui::instance().call([&]() { as<label>(o).set_image(load_image(path)); });
        }

        int text_widget_new(int parent, text text)
        {
            return make_widget<text_widget>("text_widget", parent, [](object& o, text_widget& w)
            {
                o.text = [&w]() -> i_string const& { return w.text(); };
                o.setText = [&w](i_string const& aText) { w.set_text(aText); };
            }, to_string(text));
        }

        text text_widget_text(int self)
        {
            return get_text(self, "text_widget");
        }

        void text_widget_set_text(int self, text text)
        {
            set_text(self, "text_widget", text);
        }

        void button_set_image(int self, text path)
        {
            auto const o = find(self, "button");
            gui::instance().call([&]()
            {
                auto const picture = load_image(path);
                if (o->className == "check_box")
                    as<check_box>(o).set_image(picture);
                else if (o->className == "radio_button")
                    as<radio_button>(o).set_image(picture);
                else if (o->className == "color_widget")
                    throw error{ "a color_widget shows its colour, not an image" };
                else
                    as<push_button>(o).set_image(picture);
            });
        }

        int flashing_button_new(int parent, text text)
        {
            return make_widget<flashing_button, push_button>("flashing_button", parent, 
                [](object& o, flashing_button& w) { button_functions(o, w); }, to_string(text));
        }

        bool flashing_button_blinking(int self)
        {
            auto const o = find(self, "flashing_button");
            return gui::instance().call([&]() { return static_cast<flashing_button&>(as<push_button>(o)).blinking(); });
        }

        void flashing_button_set_blinking(int self, bool blinking)
        {
            auto const o = find(self, "flashing_button");
            gui::instance().call([&]() { static_cast<flashing_button&>(as<push_button>(o)).blink(blinking); });
        }

        int color_widget_new(int parent, text color)
        {
            auto const c = to_color(color);
            return make_widget<color_widget>("color_widget", parent, [&](object& o, color_widget& w)
            {
                button_functions(o, w);
                w.set_color(c);
                auto* const p = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.connect["color_changed"] = [p, &w, id, s]()
                {
                    p->sink += w.ColorChanged([&w, id, s]() { emit(s, id, "color_changed", { color_text(w.color()) }, true); });
                };
            });
        }

        text color_widget_color(int self)
        {
            auto const o = find(self, "color_widget");
            return keep(gui::instance().call([&]() { return color_text(as<color_widget>(o).color()); }));
        }

        void color_widget_set_color(int self, text color)
        {
            auto const o = find(self, "color_widget");
            auto const c = to_color(color);
            gui::instance().call([&]() { as<color_widget>(o).set_color(c); });
        }

        // --- values

        int slider_box_new(int parent, double minimum, double maximum, double value)
        {
            check_range(minimum, maximum);
            return make_widget<double_slider_box>("slider_box", parent, 
                [&](object& o, double_slider_box& w) { value_functions(o, w, minimum, maximum, value); });
        }

        double slider_box_value(int self)
        {
            return get_value(self, "slider_box");
        }

        void slider_box_set_value(int self, double value)
        {
            set_value(self, "slider_box", value);
        }

        void slider_box_set_range(int self, double minimum, double maximum)
        {
            set_range(self, "slider_box", minimum, maximum);
        }

        void slider_box_set_step(int self, double step)
        {
            set_step(self, "slider_box", step);
        }

        // --- text field and terminal

        int text_field_new(int parent, text label, text hint)
        {
            return make_widget<text_field>("text_field", parent, [&](object& o, text_field& w)
            {
                w.label().set_text(to_string(label));
                auto* const p = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.text = [&w]() -> i_string const& { return w.text(); };
                o.setText = [&w](i_string const& aText) { w.set_text(aText); };
                o.connect["text_changed"] = [p, &w, id, s]()
                {
                    p->sink += w.input_box().TextChanged([&w, id, s]() { emit(s, id, "text_changed", { w.text().to_std_string() }, true); });
                };
            }, std::string{ label != nullptr ? label : "" }, std::string{ hint != nullptr ? hint : "" });
        }

        text text_field_text(int self)
        {
            return get_text(self, "text_field");
        }

        void text_field_set_text(int self, text text)
        {
            set_text(self, "text_field", text);
        }

        int terminal_new(int parent)
        {
            return make_widget<terminal>("terminal", parent, [](object& o, terminal& w)
            {
                // (a terminal's cells are all as wide as its widest character, so a proportional font won't do)
                auto const& fonts = service<i_font_manager>();
                [&]()
                {
                    for (auto const* family : { "Consolas", "Cascadia Mono", "Courier New", "DejaVu Sans Mono", "Liberation Mono", "Menlo" })
                        for (std::uint32_t f = 0; f < fonts.font_family_count(); ++f)
                            if (fonts.font_family(f).to_std_string() == family)
                            {
                                w.set_font(font{ string{ family }, font_style::Normal, w.font().size() });
                                return;
                            }
                }();
                w.set_background_color(color::Black);
                auto* const p = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.connect["input"] = [p, &w, id, s]()
                {
                    p->sink += w.Input([id, s](i_string const& aText) { emit(s, id, "input", { aText.to_std_string() }); });
                };
            });
        }

        void terminal_output(int self, text text)
        {
            auto const o = find(self, "terminal");
            gui::instance().call([&]() { as<terminal>(o).output(to_string(text)); });
        }

        // --- item views

        int list_view_new(int parent)
        {
            return make_widget<list_view>("list_view", parent, [](object& o, list_view& w) { setup_view(o, w, false); });
        }

        int table_view_new(int parent, text columns)
        {
            auto const names = split_names(columns);
            if (names.empty())
                throw error{ "a table has at least one column" };
            return make_widget<table_view>("table_view", parent, [&](object& o, table_view& w)
            {
                setup_view(o, w, false);
                auto& model = static_cast<view_state*>(o.state.get())->model();
                for (std::uint32_t column = 0u; column < names.size(); ++column)
                    model.set_column_name(column, string{ names[column] });
            });
        }

        int tree_view_new(int parent)
        {
            return make_widget<tree_view>("tree_view", parent, [](object& o, tree_view& w) { setup_view(o, w, true); });
        }

        int item_view_add_item(int self, text text)
        {
            auto const o = find(self, "item_view");
            auto const cells = cells_of(text);
            return gui::instance().call([&]()
            {
                auto& view = view_of(o);
                if (view.tree)
                {
                    auto const item = ++view.next;
                    auto const position = view.nested->insert_item(static_cast<i_item_model&>(*view.nested).send(), reinterpret_cast<void*>(item), string{ cells[0] });
                    set_cells(view.model(), view.nested->iterator_to_index(position).row(), cells);
                    return static_cast<int>(item);
                }
                auto const row = view.model().rows();
                view.model().insert_item(item_model_index{ row, 0u }, string{ cells[0] });
                set_cells(view.model(), row, cells);
                return static_cast<int>(row);
            });
        }

        void item_view_remove_item(int self, int item)
        {
            auto const o = find(self, "item_view");
            gui::instance().call([&]() { view_of(o).model().erase(item_model_index{ view_of(o).row(item), 0u }); });
        }

        void item_view_clear(int self)
        {
            auto const o = find(self, "item_view");
            gui::instance().call([&]() { view_of(o).model().clear(); });
        }

        int item_view_count(int self)
        {
            auto const o = find(self, "item_view");
            return gui::instance().call([&]() { return static_cast<int>(view_of(o).model().rows()); });
        }

        text item_view_cell(int self, int item, int column)
        {
            auto const o = find(self, "item_view");
            return keep(gui::instance().call([&]()
            {
                auto& model = view_of(o).model();
                auto const row = view_of(o).row(item);
                if (column < 0 || static_cast<std::uint32_t>(column) >= model.columns(item_model_index{ row, 0u }))
                    return std::string{};
                return model.cell_data(item_model_index{ row, static_cast<std::uint32_t>(column) }).to_string().to_std_string();
            }));
        }

        void item_view_set_cell(int self, int item, int column, text text)
        {
            auto const o = find(self, "item_view");
            if (column < 0)
                throw error{ "the view has no column " + std::to_string(column) };
            gui::instance().call([&]()
            {
                auto& model = view_of(o).model();
                auto const row = view_of(o).row(item);
                auto const cell = item_model_index{ row, static_cast<std::uint32_t>(column) };
                if (cell.column() < model.columns(item_model_index{ row, 0u }))
                    model.update_cell_data(cell, to_string(text));
                else
                    model.insert_cell_data(cell, to_string(text));
            });
        }

        int item_view_selected(int self)
        {
            auto const o = find(self, "item_view");
            return gui::instance().call([&]()
            {
                auto& w = as<item_view>(o);
                return w.selection_model().has_current_index() ? 
                    view_of(o).item(w.presentation_model().to_item_model_index(w.selection_model().current_index()).row()) : -1;
            });
        }

        void item_view_set_selected(int self, int selected)
        {
            auto const o = find(self, "item_view");
            gui::instance().call([&]()
            {
                auto& w = as<item_view>(o);
                if (selected < 0)
                {
                    w.selection_model().clear_current_index();
                    return;
                }
                auto const index = item_model_index{ view_of(o).row(selected), 0u };
                if (view_of(o).tree)
                    w.presentation_model().expand_to(index);
                w.selection_model().set_current_index(w.presentation_model().from_item_model_index(index));
            });
        }

        void item_view_set_column_editable(int self, int column, bool editable)
        {
            auto const o = find(self, "item_view");
            if (column < 0)
                throw error{ "the view has no column " + std::to_string(column) };
            gui::instance().call([&]()
            {
                auto& model = as<item_view>(o).presentation_model();
                if (editable)
                    model.set_column_editable(static_cast<std::uint32_t>(column));
                else
                    model.set_column_read_only(static_cast<std::uint32_t>(column));
            });
        }

        int tree_view_add_child(int self, int item, text text)
        {
            auto const o = find(self, "tree_view");
            auto const cells = cells_of(text);
            return gui::instance().call([&]()
            {
                auto& view = view_of(o);
                auto const parent = item_model_index{ view.row(item), 0u };
                auto const added = ++view.next;
                auto const position = view.nested->append_item(parent, reinterpret_cast<void*>(added), string{ cells[0] });
                set_cells(view.model(), view.nested->iterator_to_index(position).row(), cells);
                return static_cast<int>(added);
            });
        }

        void tree_view_expand(int self, int item, bool expanded)
        {
            auto const o = find(self, "tree_view");
            gui::instance().call([&]()
            {
                auto& model = as<item_view>(o).presentation_model();
                auto const index = item_model_index{ view_of(o).row(item), 0u };
                if (!model.has_item_model_index(index))
                    model.expand_to(index);
                if (expanded)
                    model.expand(model.from_item_model_index(index));
                else
                    model.collapse(model.from_item_model_index(index));
            });
        }

        // --- fonts and gradients

        int font_widget_new(int parent)
        {
            return make_widget<font_widget>("font_widget", parent, [](object& o, font_widget& w)
            {
                auto* const p = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.connect["font_changed"] = [p, &w, id, s]()
                {
                    p->sink += w.SelectionChanged([&w, id, s]() { emit(s, id, "font_changed", font_values(w.selected_font()), true); });
                };
            });
        }

        void font_widget_select(int self, text family, double size, text style)
        {
            auto const o = find(self, "font_widget");
            if (!(size > 0.0) || !std::isfinite(size))
                throw error{ "a font's size is more than 0" };
            auto const s = to_font_style(style);
            gui::instance().call([&]() { as<font_widget>(o).select_font(font{ to_string(family), s, size }); });
        }

        int gradient_widget_new(int parent, text colors)
        {
            auto const c = gradient_colors(colors);
            return make_widget<gradient_widget>("gradient_widget", parent, [&](object& o, gradient_widget& w)
            {
                w.set_gradient(to_gradient(c));
                auto* const p = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.connect["gradient_changed"] = [p, &w, id, s]()
                {
                    p->sink += w.GradientChanged([&w, id, s]() { emit(s, id, "gradient_changed", { gradient_text(w.gradient()) }, true); });
                };
            });
        }

        text gradient_widget_colors(int self)
        {
            auto const o = find(self, "gradient_widget");
            return keep(gui::instance().call([&]() { return gradient_text(as<gradient_widget>(o).gradient()); }));
        }

        void gradient_widget_set_colors(int self, text colors)
        {
            auto const o = find(self, "gradient_widget");
            auto const c = gradient_colors(colors);
            gui::instance().call([&]() { as<gradient_widget>(o).set_gradient(to_gradient(c)); });
        }

        // --- containers

        int frame_new(int parent)
        {
            return make_widget<framed_widget<>>("frame", parent, [](object&, framed_widget<>&) {});
        }

        int scroll_area_new(int parent)
        {
            return make_widget<scrollable_widget<framed_widget<widget<>>>>("scroll_area", parent, [](object&, auto&) {});
        }

        int splitter_new(int parent, bool vertical)
        {
            return make_widget<splitter>("splitter", parent, 
                [](object& o, splitter& w)
                {
                    w.set_size_policy(size_constraint::Expanding);
                    o.contents = &w.layout();
                }, 
                (vertical ? splitter_style::Vertical : splitter_style::Horizontal) | splitter_style::DrawGrip);
        }

        int dock_new(int window, text area, double size)
        {
            check_number(size, "the size");
            auto const a = to_dock_area(area != nullptr ? area : "");
            bool const side = a == dock_area::Left || a == dock_area::Right;
            auto const p = find(window, "window");
            return make("dock", window, [&](object& o)
            {
                auto& w = as<neogfx::window>(p);
                auto const extent = size > 0.0 ? size : 200.0;
                auto d = make_ref<dock>(w.dock_layout(a), a, side ? neogfx::size{ extent, 0.0 } : neogfx::size{ 0.0, extent });
                o.widget = d;
                o.typed = &*d;
                widget_events(o);
            });
        }

        int dockable_new(int dock, text title)
        {
            auto const d = find(dock, "dock");
            return make("dockable", dock, [&](object& o)
            {
                auto const state = std::make_shared<dockable_state>();
                state->contents = std::make_shared<widget<>>();
                state->pane = std::make_shared<dockable>(state->contents, to_string(title));
                state->pane->dock(as<neogfx::dock>(d));
                o.state = state;
                auto l = make_ref<vertical_layout>();
                state->contents->set_layout(static_pointer_cast<i_layout>(l));
                o.contents = &*l;
                // (it is held by state)
                o.widget = ref_ptr<i_widget>{ ref_ptr<i_widget>{}, state->contents.get() };
                o.typed = state->contents.get();
                o.dispose = [pane = state->pane.get()]()
                {
                    if (pane->is_docked())
                        pane->undock();
                };
                widget_events(o);
            });
        }

        // --- toolbar and status bar

        int toolbar_new(int parent)
        {
            auto const p = find(parent);
            return make("toolbar", parent, [&](object& o)
            {
                auto w = make_ref<toolbar>();
                (is_a(p->className, "window") ? as<window>(p).toolbar_layout() : contents_of(*p)).add(w);
                o.widget = w;
                o.typed = &*w;
                widget_events(o);
            });
        }

        void toolbar_add_action(int self, int action)
        {
            auto const o = find(self, "toolbar");
            auto const a = find(action, "action");
            gui::instance().call([&]() { as<toolbar>(o).add_action(to_abstract(a->action)); });
        }

        void toolbar_add_separator(int self)
        {
            auto const o = find(self, "toolbar");
            gui::instance().call([&]() { as<toolbar>(o).add_separator(); });
        }

        int status_bar_new(int window)
        {
            auto const p = find(window, "window");
            return make("status_bar", window, [&](object& o)
            {
                auto w = make_ref<status_bar>(as<neogfx::window>(p));
                o.widget = w;
                o.typed = &*w;
                o.contents = &w->normal_layout();
                widget_events(o);
            });
        }

        void status_bar_set_message(int self, text message)
        {
            auto const o = find(self, "status_bar");
            gui::instance().call([&]()
            {
                if (message != nullptr && *message != '\0')
                    as<status_bar>(o).set_message(to_string(message));
                else
                    as<status_bar>(o).clear_message();
            });
        }

        // --- graph

        int graph_new(int parent)
        {
            return make_widget<graph_type>("graph", parent, [](object&, graph_type& w) { w.set_size_policy(size_constraint::Expanding); });
        }

        int graph_add_series(int self, text name, text color)
        {
            auto const o = find(self, "graph");
            auto const c = to_color(color);
            return gui::instance().call([&]()
            {
                auto& w = as<graph_type>(o);
                w.add_series(optional<string>{ to_string(name) }, make_ref<graph_series_appearance>(optional_pen{ pen{ c, 2.0 } }));
                return static_cast<int>(w.series_count()) - 1;
            });
        }

        namespace
        {
            graph_type::series_type& series_of(object_ptr const& aObject, int aSeries)
            {
                auto& w = as<graph_type>(aObject);
                if (aSeries < 0 || static_cast<std::size_t>(aSeries) >= w.series_count())
                    throw error{ "the graph has no series " + std::to_string(aSeries) };
                return w.series(static_cast<graph_type::series_index>(aSeries));
            }
        }

        void graph_add_point(int self, int series, double x, double y)
        {
            auto const o = find(self, "graph");
            check_number(x, "x");
            check_number(y, "y");
            // (not waited for: many are often added at once)
            gui::instance().post([o, series, x, y]()
            {
                if (o->typed == nullptr)
                    return; // (destroyed since)
                series_of(o, series).push_back(graph_type::datum_type{ x, y });
                o->widget->update();
            });
        }

        void graph_clear_series(int self, int series)
        {
            auto const o = find(self, "graph");
            gui::instance().call([&]()
            {
                series_of(o, series).set_data(graph_type::container_type{});
                o->widget->update();
            });
        }

        // --- web view

        int web_view_new(int parent, text url)
        {
            return make_widget<web_view>("web_view", parent, [&](object& o, web_view& w)
            {
                auto* const p = &o;
                auto const id = o.id;
                auto const s = o.owner;
                o.connect["navigated"] = [p, &w, id, s]()
                {
                    p->sink += w.NavigatedTo([id, s](i_string const& aUrl) { emit(s, id, "navigated", { aUrl.to_std_string() }); });
                };
                if (url != nullptr && *url != '\0')
                    w.load_url(to_string(url));
            });
        }

        void web_view_load(int self, text url)
        {
            auto const o = find(self, "web_view");
            gui::instance().call([&]() { as<web_view>(o).load_url(to_string(url)); });
        }
    }
}
