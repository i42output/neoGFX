// neogfx.js
//
// neogfx C++ App/Game Engine
// Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
//
// Made by tools/generate_bindings.py from src/api.def: do not edit.
//
// neoGFX for JavaScript programs run by neos (the neoGFX neos runtime plugin, neos.runtime.neogfx): the global neogfx.
// Linked before the program by neos --plugin neogfx program.js (see README.md)

var neogfx = (() => {
    const objects = new Map();
    const raw = args => args.map(a => a instanceof object ? a.handle : a);
    // (a new object's handle, from its class's constructor to those of the classes that it extends)
    class made { constructor(handle) { this.handle = handle; } }
    const make = (args, f) => args[0] instanceof made ? args[0] : new made(f(...raw(args)));
    // (a program's class that extends one of these: its methods named on_<event>, e.g. on_clicked, are the events' handlers)
    const connect = self => {
        if (classes.has(self.constructor))
            return;
        for (let c = self.constructor; c !== null; c = Object.getPrototypeOf(c))
            for (const event of classes.get(c) ?? [])
                if (typeof self["on_" + event] === "function")
                    neogfx_on(self.handle, event, (...args) => self["on_" + event](...args));
    };

    class object {
        constructor(made) { this.handle = made.handle; objects.set(this.handle, this); connect(this); }
        // Destroy the object, and those in it.
        destroy(...args /*  */) { neogfx_object_destroy(this.handle, ...raw(args)); objects.delete(this.handle); }
        // Whether the object exists.
        get exists() { return neogfx_object_exists(this.handle); }
        // Queue an event of the object's for next_event.
        listen(...args /* event */) { neogfx_object_listen(this.handle, ...raw(args)); }
        // Call a function of the program's by its name (with no arguments: see event_value, ...) when an event of the object's happens. The
        // program must be a linked one (see bindings/README.md).
        on_call(...args /* event, function */) { neogfx_object_on_call(this.handle, ...raw(args)); }
    }

    class timer extends object {
        // A timer that ticks (its event: tick) every interval milliseconds.
        constructor(...args /* interval */) { super(make(args, neogfx_timer_new)); }
        start(...args /*  */) { neogfx_timer_start(this.handle, ...raw(args)); }
        stop(...args /*  */) { neogfx_timer_stop(this.handle, ...raw(args)); }
        // event: handler(seconds)
        tick(handler) { neogfx_on(this.handle, "tick", handler); return handler; }
    }

    class menu extends object {
        // A menu: of a window's menu bar, or in another menu.
        constructor(...args /* parent, title */) { super(make(args, neogfx_menu_new)); }
        add_separator(...args /*  */) { neogfx_menu_add_separator(this.handle, ...raw(args)); }
    }

    class context_menu extends menu {
        // A menu that is shown when the widget is clicked with the right mouse button.
        constructor(...args /* widget */) { super(make(args, neogfx_context_menu_new)); }
    }

    class action extends object {
        // Something to do (its event: triggered): an item of a menu, or a button of a toolbar.
        constructor(...args /* parent, text, image */) { super(make(args, neogfx_action_new)); }
        get enabled() { return neogfx_action_enabled(this.handle); }
        set enabled(value) { neogfx_action_set_enabled(this.handle, value); }
        set_enabled(...args /* enabled */) { neogfx_action_set_enabled(this.handle, ...raw(args)); }
        // event: handler()
        triggered(handler) { neogfx_on(this.handle, "triggered", handler); return handler; }
    }

    class layout extends object {
        set_spacing(...args /* x, y */) { neogfx_layout_set_spacing(this.handle, ...raw(args)); }
        // The space around the layout's contents.
        set_padding(...args /* left, top, right, bottom */) { neogfx_layout_set_padding(this.handle, ...raw(args)); }
        // Add a space that takes up what is left over.
        add_spacer(...args /*  */) { neogfx_layout_add_spacer(this.handle, ...raw(args)); }
    }

    class vertical_layout extends layout {
        // Layouts: in a window, a group box, a tab page, another widget or another layout.
        constructor(...args /* parent */) { super(make(args, neogfx_vertical_layout_new)); }
    }

    class horizontal_layout extends layout {
        constructor(...args /* parent */) { super(make(args, neogfx_horizontal_layout_new)); }
    }

    class grid_layout extends layout {
        // Its cells are filled along each row in turn.
        constructor(...args /* parent, rows, columns */) { super(make(args, neogfx_grid_layout_new)); }
    }

    class flow_layout extends layout {
        constructor(...args /* parent */) { super(make(args, neogfx_flow_layout_new)); }
    }

    class stack_layout extends layout {
        // Each of its contents fills it: those that are visible are drawn over each other.
        constructor(...args /* parent */) { super(make(args, neogfx_stack_layout_new)); }
    }

    class border_layout extends layout {
        // A layout with an area on each side and one in the centre.
        constructor(...args /* parent */) { super(make(args, neogfx_border_layout_new)); }
    }

    class border_area extends layout {
        // An area of a border layout: "top", "left", "center", "right" or "bottom".
        constructor(...args /* border_layout, position */) { super(make(args, neogfx_border_area_new)); }
    }

    class widget extends object {
        get visible() { return neogfx_widget_visible(this.handle); }
        set visible(value) { neogfx_widget_set_visible(this.handle, value); }
        set_visible(...args /* visible */) { neogfx_widget_set_visible(this.handle, ...raw(args)); }
        get enabled() { return neogfx_widget_enabled(this.handle); }
        set enabled(value) { neogfx_widget_set_enabled(this.handle, value); }
        set_enabled(...args /* enabled */) { neogfx_widget_set_enabled(this.handle, ...raw(args)); }
        get width() { return neogfx_widget_width(this.handle); }
        get height() { return neogfx_widget_height(this.handle); }
        get opacity() { return neogfx_widget_opacity(this.handle); }
        set opacity(value) { neogfx_widget_set_opacity(this.handle, value); }
        set_opacity(...args /* opacity */) { neogfx_widget_set_opacity(this.handle, ...raw(args)); }
        set_minimum_size(...args /* width, height */) { neogfx_widget_set_minimum_size(this.handle, ...raw(args)); }
        set_maximum_size(...args /* width, height */) { neogfx_widget_set_maximum_size(this.handle, ...raw(args)); }
        set_fixed_size(...args /* width, height */) { neogfx_widget_set_fixed_size(this.handle, ...raw(args)); }
        // How much of the space left over the widget takes, relative to those beside it.
        set_weight(...args /* horizontal, vertical */) { neogfx_widget_set_weight(this.handle, ...raw(args)); }
        // Colours are "#RRGGBB", "#RRGGBBAA" or names (e.g. "Orange").
        set background_color(value) { neogfx_widget_set_background_color(this.handle, value); }
        set_background_color(...args /* color */) { neogfx_widget_set_background_color(this.handle, ...raw(args)); }
        set foreground_color(value) { neogfx_widget_set_foreground_color(this.handle, value); }
        set_foreground_color(...args /* color */) { neogfx_widget_set_foreground_color(this.handle, ...raw(args)); }
        // A font: its family, its size (points) and its style ("bold", "italic", "bold italic" or "").
        set_font(...args /* family, size, style */) { neogfx_widget_set_font(this.handle, ...raw(args)); }
        focus(...args /*  */) { neogfx_widget_focus(this.handle, ...raw(args)); }
        // event: handler(width, height)
        resized(handler) { neogfx_on(this.handle, "resized", handler); return handler; }
        // event: handler(x, y, button)
        mouse_down(handler) { neogfx_on(this.handle, "mouse_down", handler); return handler; }
        // event: handler(x, y, button)
        mouse_up(handler) { neogfx_on(this.handle, "mouse_up", handler); return handler; }
        // event: handler(x, y)
        mouse_move(handler) { neogfx_on(this.handle, "mouse_move", handler); return handler; }
        // event: handler(scan_code)
        key_down(handler) { neogfx_on(this.handle, "key_down", handler); return handler; }
        // event: handler(scan_code)
        key_up(handler) { neogfx_on(this.handle, "key_up", handler); return handler; }
    }

    class window extends widget {
        constructor(...args /* title, width, height */) { super(make(args, neogfx_window_new)); }
        get title() { return neogfx_window_title(this.handle); }
        set title(value) { neogfx_window_set_title(this.handle, value); }
        set_title(...args /* title */) { neogfx_window_set_title(this.handle, ...raw(args)); }
        get is_open() { return neogfx_window_is_open(this.handle); }
        close(...args /*  */) { neogfx_window_close(this.handle, ...raw(args)); }
        // event: handler()
        closed(handler) { neogfx_on(this.handle, "closed", handler); return handler; }
    }

    class dialog extends window {
        // A dialog, of the window parent (0: none). buttons: those of its button box, separated by commas ("ok", "cancel", "yes", "no",
        // "close", "apply").
        constructor(...args /* parent, title, width, height, buttons */) { super(make(args, neogfx_dialog_new)); }
        // Show the dialog and wait for it, calling the events' handlers: true if it was accepted (e.g. with its OK button).
        run(...args /*  */) { return neogfx_dialog_run(this.handle, ...raw(args)); }
        accept(...args /*  */) { neogfx_dialog_accept(this.handle, ...raw(args)); }
        reject(...args /*  */) { neogfx_dialog_reject(this.handle, ...raw(args)); }
    }

    class label extends widget {
        constructor(...args /* parent, text */) { super(make(args, neogfx_label_new)); }
        get text() { return neogfx_label_text(this.handle); }
        set text(value) { neogfx_label_set_text(this.handle, value); }
        set_text(...args /* text */) { neogfx_label_set_text(this.handle, ...raw(args)); }
        set image(value) { neogfx_label_set_image(this.handle, value); }
        set_image(...args /* path */) { neogfx_label_set_image(this.handle, ...raw(args)); }
    }

    class text_widget extends widget {
        // Text alone (a label is text and a picture).
        constructor(...args /* parent, text */) { super(make(args, neogfx_text_widget_new)); }
        get text() { return neogfx_text_widget_text(this.handle); }
        set text(value) { neogfx_text_widget_set_text(this.handle, value); }
        set_text(...args /* text */) { neogfx_text_widget_set_text(this.handle, ...raw(args)); }
    }

    class button extends widget {
        get text() { return neogfx_button_text(this.handle); }
        set text(value) { neogfx_button_set_text(this.handle, value); }
        set_text(...args /* text */) { neogfx_button_set_text(this.handle, ...raw(args)); }
        get checked() { return neogfx_button_checked(this.handle); }
        set checked(value) { neogfx_button_set_checked(this.handle, value); }
        set_checked(...args /* checked */) { neogfx_button_set_checked(this.handle, ...raw(args)); }
        set image(value) { neogfx_button_set_image(this.handle, value); }
        set_image(...args /* path */) { neogfx_button_set_image(this.handle, ...raw(args)); }
        // event: handler()
        clicked(handler) { neogfx_on(this.handle, "clicked", handler); return handler; }
        // event: handler(checked)
        toggled(handler) { neogfx_on(this.handle, "toggled", handler); return handler; }
    }

    class push_button extends button {
        constructor(...args /* parent, text */) { super(make(args, neogfx_push_button_new)); }
    }

    class flashing_button extends push_button {
        // A button that can flash.
        constructor(...args /* parent, text */) { super(make(args, neogfx_flashing_button_new)); }
        get blinking() { return neogfx_flashing_button_blinking(this.handle); }
        set blinking(value) { neogfx_flashing_button_set_blinking(this.handle, value); }
        set_blinking(...args /* blinking */) { neogfx_flashing_button_set_blinking(this.handle, ...raw(args)); }
    }

    class check_box extends button {
        constructor(...args /* parent, text, checked */) { super(make(args, neogfx_check_box_new)); }
    }

    class radio_button extends button {
        constructor(...args /* parent, text, checked */) { super(make(args, neogfx_radio_button_new)); }
    }

    class color_widget extends button {
        // A button that shows a colour, and asks for another when it is clicked.
        constructor(...args /* parent, color */) { super(make(args, neogfx_color_widget_new)); }
        get color() { return neogfx_color_widget_color(this.handle); }
        set color(value) { neogfx_color_widget_set_color(this.handle, value); }
        set_color(...args /* color */) { neogfx_color_widget_set_color(this.handle, ...raw(args)); }
        // event: handler(color)
        color_changed(handler) { neogfx_on(this.handle, "color_changed", handler); return handler; }
    }

    class slider extends widget {
        constructor(...args /* parent, minimum, maximum, value */) { super(make(args, neogfx_slider_new)); }
        get value() { return neogfx_slider_value(this.handle); }
        set value(value) { neogfx_slider_set_value(this.handle, value); }
        set_value(...args /* value */) { neogfx_slider_set_value(this.handle, ...raw(args)); }
        set_range(...args /* minimum, maximum */) { neogfx_slider_set_range(this.handle, ...raw(args)); }
        set step(value) { neogfx_slider_set_step(this.handle, value); }
        set_step(...args /* step */) { neogfx_slider_set_step(this.handle, ...raw(args)); }
        // event: handler(value)
        value_changed(handler) { neogfx_on(this.handle, "value_changed", handler); return handler; }
    }

    class spin_box extends widget {
        constructor(...args /* parent, minimum, maximum, value */) { super(make(args, neogfx_spin_box_new)); }
        get value() { return neogfx_spin_box_value(this.handle); }
        set value(value) { neogfx_spin_box_set_value(this.handle, value); }
        set_value(...args /* value */) { neogfx_spin_box_set_value(this.handle, ...raw(args)); }
        set_range(...args /* minimum, maximum */) { neogfx_spin_box_set_range(this.handle, ...raw(args)); }
        set step(value) { neogfx_spin_box_set_step(this.handle, value); }
        set_step(...args /* step */) { neogfx_spin_box_set_step(this.handle, ...raw(args)); }
        // event: handler(value)
        value_changed(handler) { neogfx_on(this.handle, "value_changed", handler); return handler; }
    }

    class slider_box extends widget {
        // A slider and a spin box with the same value.
        constructor(...args /* parent, minimum, maximum, value */) { super(make(args, neogfx_slider_box_new)); }
        get value() { return neogfx_slider_box_value(this.handle); }
        set value(value) { neogfx_slider_box_set_value(this.handle, value); }
        set_value(...args /* value */) { neogfx_slider_box_set_value(this.handle, ...raw(args)); }
        set_range(...args /* minimum, maximum */) { neogfx_slider_box_set_range(this.handle, ...raw(args)); }
        set step(value) { neogfx_slider_box_set_step(this.handle, value); }
        set_step(...args /* step */) { neogfx_slider_box_set_step(this.handle, ...raw(args)); }
        // event: handler(value)
        value_changed(handler) { neogfx_on(this.handle, "value_changed", handler); return handler; }
    }

    class progress_bar extends widget {
        constructor(...args /* parent, minimum, maximum, value */) { super(make(args, neogfx_progress_bar_new)); }
        get value() { return neogfx_progress_bar_value(this.handle); }
        set value(value) { neogfx_progress_bar_set_value(this.handle, value); }
        set_value(...args /* value */) { neogfx_progress_bar_set_value(this.handle, ...raw(args)); }
        set_range(...args /* minimum, maximum */) { neogfx_progress_bar_set_range(this.handle, ...raw(args)); }
    }

    class text_edit extends widget {
        constructor(...args /* parent, text */) { super(make(args, neogfx_text_edit_new)); }
        get text() { return neogfx_text_edit_text(this.handle); }
        set text(value) { neogfx_text_edit_set_text(this.handle, value); }
        set_text(...args /* text */) { neogfx_text_edit_set_text(this.handle, ...raw(args)); }
        get read_only() { return neogfx_text_edit_read_only(this.handle); }
        set read_only(value) { neogfx_text_edit_set_read_only(this.handle, value); }
        set_read_only(...args /* read_only */) { neogfx_text_edit_set_read_only(this.handle, ...raw(args)); }
        // event: handler(text)
        text_changed(handler) { neogfx_on(this.handle, "text_changed", handler); return handler; }
    }

    class line_edit extends text_edit {
        constructor(...args /* parent, text */) { super(make(args, neogfx_line_edit_new)); }
    }

    class text_field extends widget {
        // A line edit with a label and a hint.
        constructor(...args /* parent, label, hint */) { super(make(args, neogfx_text_field_new)); }
        get text() { return neogfx_text_field_text(this.handle); }
        set text(value) { neogfx_text_field_set_text(this.handle, value); }
        set_text(...args /* text */) { neogfx_text_field_set_text(this.handle, ...raw(args)); }
        // event: handler(text)
        text_changed(handler) { neogfx_on(this.handle, "text_changed", handler); return handler; }
    }

    class terminal extends widget {
        // A terminal: what is typed in it is its event input; what is output to it can have ANSI escape sequences.
        constructor(...args /* parent */) { super(make(args, neogfx_terminal_new)); }
        output(...args /* text */) { neogfx_terminal_output(this.handle, ...raw(args)); }
        // event: handler(text)
        input(handler) { neogfx_on(this.handle, "input", handler); return handler; }
    }

    class drop_list extends widget {
        constructor(...args /* parent */) { super(make(args, neogfx_drop_list_new)); }
        add_item(...args /* text */) { neogfx_drop_list_add_item(this.handle, ...raw(args)); }
        clear(...args /*  */) { neogfx_drop_list_clear(this.handle, ...raw(args)); }
        get count() { return neogfx_drop_list_count(this.handle); }
        // The index of the item selected (-1: none).
        get selected() { return neogfx_drop_list_selected(this.handle); }
        set selected(value) { neogfx_drop_list_set_selected(this.handle, value); }
        set_selected(...args /* selected */) { neogfx_drop_list_set_selected(this.handle, ...raw(args)); }
        // event: handler(index)
        selection_changed(handler) { neogfx_on(this.handle, "selection_changed", handler); return handler; }
    }

    class item_view extends widget {
        // Add an item, at the end: its text, or that of its cells separated by tabs. The result is the item.
        add_item(...args /* text */) { return neogfx_item_view_add_item(this.handle, ...raw(args)); }
        remove_item(...args /* item */) { neogfx_item_view_remove_item(this.handle, ...raw(args)); }
        clear(...args /*  */) { neogfx_item_view_clear(this.handle, ...raw(args)); }
        get count() { return neogfx_item_view_count(this.handle); }
        cell(...args /* item, column */) { return neogfx_item_view_cell(this.handle, ...raw(args)); }
        set_cell(...args /* item, column, text */) { neogfx_item_view_set_cell(this.handle, ...raw(args)); }
        get selected() { return neogfx_item_view_selected(this.handle); }
        set selected(value) { neogfx_item_view_set_selected(this.handle, value); }
        set_selected(...args /* selected */) { neogfx_item_view_set_selected(this.handle, ...raw(args)); }
        // Whether the cells of a column can be edited.
        set_column_editable(...args /* column, editable */) { neogfx_item_view_set_column_editable(this.handle, ...raw(args)); }
        // event: handler(item)
        selection_changed(handler) { neogfx_on(this.handle, "selection_changed", handler); return handler; }
        // event: handler(item, column)
        activated(handler) { neogfx_on(this.handle, "activated", handler); return handler; }
    }

    class list_view extends item_view {
        // Views of items (-1: no item). A list's or a table's item is its row; a tree's is a number that stays the item's.
        constructor(...args /* parent */) { super(make(args, neogfx_list_view_new)); }
    }

    class table_view extends item_view {
        // A table: its columns' names, separated by commas.
        constructor(...args /* parent, columns */) { super(make(args, neogfx_table_view_new)); }
    }

    class tree_view extends item_view {
        constructor(...args /* parent */) { super(make(args, neogfx_tree_view_new)); }
        // Add an item in another.
        add_child(...args /* item, text */) { return neogfx_tree_view_add_child(this.handle, ...raw(args)); }
        expand(...args /* item, expanded */) { neogfx_tree_view_expand(this.handle, ...raw(args)); }
    }

    class font_widget extends widget {
        // A font chooser. A font is its family, its size (points) and its style ("bold", "italic", "bold italic" or "").
        constructor(...args /* parent */) { super(make(args, neogfx_font_widget_new)); }
        select(...args /* family, size, style */) { neogfx_font_widget_select(this.handle, ...raw(args)); }
        // event: handler(family, size, style)
        font_changed(handler) { neogfx_on(this.handle, "font_changed", handler); return handler; }
    }

    class gradient_widget extends widget {
        // A gradient editor: the gradient's colours, separated by commas.
        constructor(...args /* parent, colors */) { super(make(args, neogfx_gradient_widget_new)); }
        get colors() { return neogfx_gradient_widget_colors(this.handle); }
        set colors(value) { neogfx_gradient_widget_set_colors(this.handle, value); }
        set_colors(...args /* colors */) { neogfx_gradient_widget_set_colors(this.handle, ...raw(args)); }
        // event: handler(colors)
        gradient_changed(handler) { neogfx_on(this.handle, "gradient_changed", handler); return handler; }
    }

    class group_box extends widget {
        constructor(...args /* parent, text */) { super(make(args, neogfx_group_box_new)); }
        get text() { return neogfx_group_box_text(this.handle); }
        set text(value) { neogfx_group_box_set_text(this.handle, value); }
        set_text(...args /* text */) { neogfx_group_box_set_text(this.handle, ...raw(args)); }
    }

    class frame extends widget {
        // A frame around what is put in it.
        constructor(...args /* parent */) { super(make(args, neogfx_frame_new)); }
    }

    class scroll_area extends widget {
        // What is put in it scrolls, if it does not fit.
        constructor(...args /* parent */) { super(make(args, neogfx_scroll_area_new)); }
    }

    class splitter extends widget {
        // What is put in it is resized by dragging what separates it.
        constructor(...args /* parent, vertical */) { super(make(args, neogfx_splitter_new)); }
    }

    class dock extends widget {
        // A dock, at an edge of a window ("left", "right", "top" or "bottom"): its width (or height).
        constructor(...args /* window, area, size */) { super(make(args, neogfx_dock_new)); }
    }

    class dockable extends widget {
        // What is put in a dock: it can be dragged to another, or out of them all.
        constructor(...args /* dock, title */) { super(make(args, neogfx_dockable_new)); }
    }

    class toolbar extends widget {
        // A toolbar: in a window it is under the menu bar. Its buttons are actions (see action_new).
        constructor(...args /* parent */) { super(make(args, neogfx_toolbar_new)); }
        // Add a button for a menu's action.
        add_action(...args /* action */) { neogfx_toolbar_add_action(this.handle, ...raw(args)); }
        add_separator(...args /*  */) { neogfx_toolbar_add_separator(this.handle, ...raw(args)); }
    }

    class status_bar extends widget {
        // A window's status bar.
        constructor(...args /* window */) { super(make(args, neogfx_status_bar_new)); }
        // Its message ("": none).
        set message(value) { neogfx_status_bar_set_message(this.handle, value); }
        set_message(...args /* message */) { neogfx_status_bar_set_message(this.handle, ...raw(args)); }
    }

    class tab_container extends widget {
        constructor(...args /* parent */) { super(make(args, neogfx_tab_container_new)); }
    }

    class tab_page extends widget {
        constructor(...args /* container, text */) { super(make(args, neogfx_tab_page_new)); }
        select(...args /*  */) { neogfx_tab_page_select(this.handle, ...raw(args)); }
    }

    class image extends widget {
        // A picture: the path of a PNG or JPEG file.
        constructor(...args /* parent, path */) { super(make(args, neogfx_image_new)); }
        set path(value) { neogfx_image_set_path(this.handle, value); }
        set_path(...args /* path */) { neogfx_image_set_path(this.handle, ...raw(args)); }
    }

    class graph extends widget {
        // A line graph.
        constructor(...args /* parent */) { super(make(args, neogfx_graph_new)); }
        // Add a series: its name and its colour. The result is the series.
        add_series(...args /* name, color */) { return neogfx_graph_add_series(this.handle, ...raw(args)); }
        add_point(...args /* series, x, y */) { neogfx_graph_add_point(this.handle, ...raw(args)); }
        clear_series(...args /* series */) { neogfx_graph_clear_series(this.handle, ...raw(args)); }
    }

    class web_view extends widget {
        // A web page (needs neoGFX's web_view plugin).
        constructor(...args /* parent, url */) { super(make(args, neogfx_web_view_new)); }
        load(...args /* url */) { neogfx_web_view_load(this.handle, ...raw(args)); }
        // event: handler(url)
        navigated(handler) { neogfx_on(this.handle, "navigated", handler); return handler; }
    }

    class canvas extends widget {
        // A canvas to draw on. What is drawn is kept: clear starts a new picture, the draw_ and fill_ functions add to it, and present shows it.
        constructor(...args /* parent */) { super(make(args, neogfx_canvas_new)); }
        clear(...args /* color */) { neogfx_canvas_clear(this.handle, ...raw(args)); }
        draw_line(...args /* x1, y1, x2, y2, color, line_width */) { neogfx_canvas_draw_line(this.handle, ...raw(args)); }
        draw_rect(...args /* x, y, width, height, color, line_width */) { neogfx_canvas_draw_rect(this.handle, ...raw(args)); }
        fill_rect(...args /* x, y, width, height, color */) { neogfx_canvas_fill_rect(this.handle, ...raw(args)); }
        draw_circle(...args /* x, y, radius, color, line_width */) { neogfx_canvas_draw_circle(this.handle, ...raw(args)); }
        fill_circle(...args /* x, y, radius, color */) { neogfx_canvas_fill_circle(this.handle, ...raw(args)); }
        fill_triangle(...args /* x1, y1, x2, y2, x3, y3, color */) { neogfx_canvas_fill_triangle(this.handle, ...raw(args)); }
        draw_text(...args /* x, y, text, color */) { neogfx_canvas_draw_text(this.handle, ...raw(args)); }
        present(...args /*  */) { neogfx_canvas_present(this.handle, ...raw(args)); }
    }

    class scene extends widget {
        // A canvas that shows a 3D scene of nodes: x right, y up, z towards the viewer. The left mouse button orbits the camera, the right one
        // pans it and the wheel moves it in and out.
        constructor(...args /* parent */) { super(make(args, neogfx_scene_new)); }
        // Add an empty node (to turn or move others by), in the node parent (0: none). The result is the node.
        add_node(...args /* parent */) { return neogfx_scene_add_node(this.handle, ...raw(args)); }
        // Add a box, in the node parent (0: none): its colour, or those of its six faces (+x, -x, +y, -y, +z, -z) separated by commas. The
        // result is its node.
        add_box(...args /* width, height, depth, colors, parent */) { return neogfx_scene_add_box(this.handle, ...raw(args)); }
        // Add a glTF file's (.gltf, .glb) scene, in the node parent (0: none). The result is its node.
        add_model(...args /* path, parent */) { return neogfx_scene_add_model(this.handle, ...raw(args)); }
        set_position(...args /* node, x, y, z */) { neogfx_scene_set_position(this.handle, ...raw(args)); }
        // Turn a node: about x, then y, then z (radians).
        set_rotation(...args /* node, x, y, z */) { neogfx_scene_set_rotation(this.handle, ...raw(args)); }
        set_scale(...args /* node, x, y, z */) { neogfx_scene_set_scale(this.handle, ...raw(args)); }
        // Keep a node turning, about each axis (radians a second; all 0: stop), with no more to do.
        set_spin(...args /* node, x, y, z */) { neogfx_scene_set_spin(this.handle, ...raw(args)); }
        // Where the camera is, and what it looks at.
        set_camera(...args /* x, y, z, target_x, target_y, target_z */) { neogfx_scene_set_camera(this.handle, ...raw(args)); }
        // The direction towards the light.
        set_light(...args /* x, y, z */) { neogfx_scene_set_light(this.handle, ...raw(args)); }
        set lighting(value) { neogfx_scene_set_lighting(this.handle, value); }
        set_lighting(...args /* lighting */) { neogfx_scene_set_lighting(this.handle, ...raw(args)); }
    }

    // (each class's events)
    const classes = new Map([
        [object, []],
        [timer, ["tick"]],
        [menu, []],
        [context_menu, []],
        [action, ["triggered"]],
        [layout, []],
        [vertical_layout, []],
        [horizontal_layout, []],
        [grid_layout, []],
        [flow_layout, []],
        [stack_layout, []],
        [border_layout, []],
        [border_area, []],
        [widget, ["resized", "mouse_down", "mouse_up", "mouse_move", "key_down", "key_up"]],
        [window, ["closed"]],
        [dialog, []],
        [label, []],
        [text_widget, []],
        [button, ["clicked", "toggled"]],
        [push_button, []],
        [flashing_button, []],
        [check_box, []],
        [radio_button, []],
        [color_widget, ["color_changed"]],
        [slider, ["value_changed"]],
        [spin_box, ["value_changed"]],
        [slider_box, ["value_changed"]],
        [progress_bar, []],
        [text_edit, ["text_changed"]],
        [line_edit, []],
        [text_field, ["text_changed"]],
        [terminal, ["input"]],
        [drop_list, ["selection_changed"]],
        [item_view, ["selection_changed", "activated"]],
        [list_view, []],
        [table_view, []],
        [tree_view, []],
        [font_widget, ["font_changed"]],
        [gradient_widget, ["gradient_changed"]],
        [group_box, []],
        [frame, []],
        [scroll_area, []],
        [splitter, []],
        [dock, []],
        [dockable, []],
        [toolbar, []],
        [status_bar, []],
        [tab_container, []],
        [tab_page, []],
        [image, []],
        [graph, []],
        [web_view, ["navigated"]],
        [canvas, []],
        [scene, []]
    ]);

    return {
        object, timer, menu, context_menu, action, layout, vertical_layout, horizontal_layout, grid_layout, flow_layout, stack_layout, border_layout, border_area, widget, window, dialog, label, text_widget, button, push_button, flashing_button, check_box, radio_button, color_widget, slider, spin_box, slider_box, progress_bar, text_edit, line_edit, text_field, terminal, drop_list, item_view, list_view, table_view, tree_view, font_widget, gradient_widget, group_box, frame, scroll_area, splitter, dock, dockable, toolbar, status_bar, tab_container, tab_page, image, graph, web_view, canvas, scene,
        // The plugin's version.
        version: (...args) => neogfx_version(...raw(args)),
        // Start neoGFX: the app's name and its command line options, separated by spaces (e.g. "--gl", "--software"). Optional: neoGFX starts
        // when it is first used. In a neoGFX app that runs the program the app is the one there is, and this does nothing.
        init: (...args) => neogfx_init(...raw(args)),
        // Whether a neoGFX app is running the program (its windows are then the app's).
        hosted: (...args) => neogfx_hosted(...raw(args)),
        // Run until the program's windows have all been closed, or quit is called, calling the events' handlers. The result is quit's code.
        exec: (...args) => neogfx_exec(...raw(args)),
        // End exec.
        quit: (...args) => neogfx_quit(...raw(args)),
        // Call the handlers of the events that have happened, first waiting (up to timeout milliseconds) for one if there is none. False when
        // exec would end.
        process_events: (...args) => neogfx_process_events(...raw(args)),
        // Take the next event of those listened to (see object_listen), waiting (up to timeout milliseconds; -1: until there is one, or exec
        // would end) if there is none. True if there was one: event_object, event_name, ... describe it.
        next_event: (...args) => neogfx_next_event(...raw(args)),
        // Whether the program has windows open and quit has not been called (what ends exec).
        running: (...args) => neogfx_running(...raw(args)),
        // The event being handled: the object whose it is.
        event_object: () => objects.get(neogfx_event_object()),
        // The event being handled: its name (e.g. "clicked").
        event_name: (...args) => neogfx_event_name(...raw(args)),
        // The event being handled: its number (its first parameter that is a number or a bool; 0 if none).
        event_value: (...args) => neogfx_event_value(...raw(args)),
        // The event being handled: its text (its first parameter that is a string; "" if none).
        event_text: (...args) => neogfx_event_text(...raw(args)),
        // The event being handled: its first parameter (e.g. a mouse event's x).
        event_x: (...args) => neogfx_event_x(...raw(args)),
        // The event being handled: its second parameter (e.g. a mouse event's y).
        event_y: (...args) => neogfx_event_y(...raw(args)),
        // The event being handled: its third parameter (e.g. a mouse event's button: 1 left, 2 right, 4 middle).
        event_z: (...args) => neogfx_event_z(...raw(args)),
        // The seconds since the plugin was loaded.
        time: (...args) => neogfx_time(...raw(args)),
        // Show a message and wait for it to be dismissed.
        message_box: (...args) => neogfx_message_box(...raw(args)),
        // Ask a yes or no question: true if yes.
        question: (...args) => neogfx_question(...raw(args)),
        // Ask for a file to open: its path ("" if cancelled).
        open_file: (...args) => neogfx_open_file(...raw(args)),
        // Ask for a file to save to: its path ("" if cancelled).
        save_file: (...args) => neogfx_save_file(...raw(args)),
        // Ask for a folder: its path ("" if cancelled).
        choose_folder: (...args) => neogfx_choose_folder(...raw(args)),
        // Ask for a colour, starting with color: "#RRGGBB" ("" if cancelled).
        choose_color: (...args) => neogfx_choose_color(...raw(args)),
        // Ask for a font: its family, size and style, separated by commas ("" if cancelled).
        choose_font: (...args) => neogfx_choose_font(...raw(args)),
    };
})();
