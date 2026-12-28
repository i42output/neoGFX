-- neogfx.lua
--
-- neogfx C++ App/Game Engine
-- Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
--
-- Made by tools/generate_bindings.py from src/api.def: do not edit.
--
-- neoGFX for Lua programs run by neos (the neoGFX neos runtime plugin, neos.runtime.neogfx): the global neogfx.
-- Linked before the program by neos --plugin neogfx program.lua (see README.md)

neogfx = {}

local objects = setmetatable({}, { __mode = "v" })
local kept = {} -- (the objects of the program's classes: kept until they are destroyed)
local classes = {}
local class_key = {} -- (where an object has its class: no field of a program's)

local function raw(...)
    local args = table.pack(...)
    for i = 1, args.n do
        if type(args[i]) == "table" and rawget(args[i], "handle") then
            args[i] = args[i].handle
        end
    end
    return table.unpack(args, 1, args.n)
end

local function handle_of(self)
    return rawget(self, "handle") or error("a " .. rawget(self, class_key).name .. "'s init has not called its base class's init", 3)
end

local metatable = {
    __index = function(self, name)
        local class = rawget(self, class_key)
        while class do
            local method = rawget(class.methods, name)
            if method ~= nil then
                return method
            end
            local get = class.get[name]
            if get then
                return get(handle_of(self))
            end
            class = class.base
        end
    end,
    __newindex = function(self, name, value)
        local class = rawget(self, class_key)
        local derived = class.derived
        while class do
            local set = class.set[name]
            if set then
                return set(handle_of(self), value)
            end
            class = class.base
        end
        if not derived then
            error("a " .. rawget(self, class_key).name .. " has no '" .. tostring(name) .. "' that can be set", 2)
        end
        rawset(self, name, value) -- (a field of a program's class's object)
    end,
    __eq = function(a, b) return rawequal(a, b) or a.handle == b.handle end,
    __tostring = function(self) return "neogfx." .. rawget(self, class_key).name .. " " .. tostring(rawget(self, "handle")) end
}

-- a class: what it is called to make an object of it (neogfx.push_button(parent, "OK")), and has its methods
local function make_class(name, base)
    local c = { name = name, base = base, get = {}, set = {}, events = {} }
    c.methods = setmetatable({}, {
        __index = base and base.methods,
        __call = function(_, ...)
            local self = setmetatable({ [class_key] = c }, metatable)
            self:init(...)
            handle_of(self)
            return self
        end,
        __tostring = function() return "class neogfx." .. name end
    })
    -- a class of the program's that extends this one: its methods are defined in it (function counter:shout() ... end); its init, if it 
    -- has one, calls this one's with the object and this one's arguments (neogfx.push_button.init(self, parent, "OK")); its methods named 
    -- on_<event>, e.g. on_clicked, are the events' handlers
    c.methods.subclass = function(_, name)
        local d = make_class(name or c.name, c)
        d.derived = true
        return d.methods
    end
    return c
end

local function class(name, base, new)
    local c = make_class(name, classes[base])
    classes[name] = c
    neogfx[name] = c.methods
    c.methods.init = function(self, ...)
        if not new then
            error("cannot make a '" .. name .. "' (it is what others are kinds of)", 3)
        elseif rawget(self, "handle") then
            error("the " .. rawget(self, class_key).name .. " has been made already", 2)
        end
        local handle = new(raw(...))
        rawset(self, "handle", handle)
        objects[handle] = self
        local k = rawget(self, class_key)
        if k.derived then
            kept[handle] = self
            while k do
                for _, event in ipairs(k.events) do
                    if self["on_" .. event] then
                        neogfx_on(handle, event, function(...) return self["on_" .. event](self, ...) end)
                    end
                end
                k = k.base
            end
        end
    end
    return c
end

local function method(f)
    return function(self, ...) return f(handle_of(self), raw(...)) end
end

local function event(c, name)
    c.events[#c.events + 1] = name
    return function(self, handler)
        neogfx_on(handle_of(self), name, handler)
        return handler
    end
end

local c

c = class("object", "none", nil)
-- Destroy the object, and those in it.
c.methods.destroy = function(self)
    neogfx_object_destroy(handle_of(self))
    kept[self.handle] = nil
end
-- Whether the object exists.
c.get.exists = neogfx_object_exists
-- Queue an event of the object's for next_event.
c.methods.listen = method(neogfx_object_listen) -- (event)
-- Call a function of the program's by its name (with no arguments: see event_value, ...) when an event of the object's happens. The
-- program must be a linked one (see bindings/README.md).
c.methods.on_call = method(neogfx_object_on_call) -- (event, function)

-- A timer that ticks (its event: tick) every interval milliseconds.
-- neogfx.timer(interval)
c = class("timer", "object", neogfx_timer_new)
c.methods.start = method(neogfx_timer_start) -- ()
c.methods.stop = method(neogfx_timer_stop) -- ()
c.methods.tick = event(c, "tick") -- handler(seconds)

-- A menu: of a window's menu bar, or in another menu.
-- neogfx.menu(parent, title)
c = class("menu", "object", neogfx_menu_new)
c.methods.add_separator = method(neogfx_menu_add_separator) -- ()

-- A menu that is shown when the widget is clicked with the right mouse button.
-- neogfx.context_menu(widget)
c = class("context_menu", "menu", neogfx_context_menu_new)

-- Something to do (its event: triggered): an item of a menu, or a button of a toolbar.
-- neogfx.action(parent, text, image)
c = class("action", "object", neogfx_action_new)
c.get.enabled = neogfx_action_enabled
c.set.enabled = neogfx_action_set_enabled
c.methods.set_enabled = method(neogfx_action_set_enabled) -- (enabled)
c.methods.triggered = event(c, "triggered") -- handler()

c = class("layout", "object", nil)
c.methods.set_spacing = method(neogfx_layout_set_spacing) -- (x, y)
-- The space around the layout's contents.
c.methods.set_padding = method(neogfx_layout_set_padding) -- (left, top, right, bottom)
-- Add a space that takes up what is left over.
c.methods.add_spacer = method(neogfx_layout_add_spacer) -- ()

-- Layouts: in a window, a group box, a tab page, another widget or another layout.
-- neogfx.vertical_layout(parent)
c = class("vertical_layout", "layout", neogfx_vertical_layout_new)

-- neogfx.horizontal_layout(parent)
c = class("horizontal_layout", "layout", neogfx_horizontal_layout_new)

-- Its cells are filled along each row in turn.
-- neogfx.grid_layout(parent, rows, columns)
c = class("grid_layout", "layout", neogfx_grid_layout_new)

-- neogfx.flow_layout(parent)
c = class("flow_layout", "layout", neogfx_flow_layout_new)

-- Each of its contents fills it: those that are visible are drawn over each other.
-- neogfx.stack_layout(parent)
c = class("stack_layout", "layout", neogfx_stack_layout_new)

-- A layout with an area on each side and one in the centre.
-- neogfx.border_layout(parent)
c = class("border_layout", "layout", neogfx_border_layout_new)

-- An area of a border layout: "top", "left", "center", "right" or "bottom".
-- neogfx.border_area(border_layout, position)
c = class("border_area", "layout", neogfx_border_area_new)

c = class("widget", "object", nil)
c.get.visible = neogfx_widget_visible
c.set.visible = neogfx_widget_set_visible
c.methods.set_visible = method(neogfx_widget_set_visible) -- (visible)
c.get.enabled = neogfx_widget_enabled
c.set.enabled = neogfx_widget_set_enabled
c.methods.set_enabled = method(neogfx_widget_set_enabled) -- (enabled)
c.get.width = neogfx_widget_width
c.get.height = neogfx_widget_height
c.get.opacity = neogfx_widget_opacity
c.set.opacity = neogfx_widget_set_opacity
c.methods.set_opacity = method(neogfx_widget_set_opacity) -- (opacity)
c.methods.set_minimum_size = method(neogfx_widget_set_minimum_size) -- (width, height)
c.methods.set_maximum_size = method(neogfx_widget_set_maximum_size) -- (width, height)
c.methods.set_fixed_size = method(neogfx_widget_set_fixed_size) -- (width, height)
-- How much of the space left over the widget takes, relative to those beside it.
c.methods.set_weight = method(neogfx_widget_set_weight) -- (horizontal, vertical)
-- Colours are "#RRGGBB", "#RRGGBBAA" or names (e.g. "Orange").
c.set.background_color = neogfx_widget_set_background_color
c.methods.set_background_color = method(neogfx_widget_set_background_color) -- (color)
c.set.foreground_color = neogfx_widget_set_foreground_color
c.methods.set_foreground_color = method(neogfx_widget_set_foreground_color) -- (color)
-- A font: its family, its size (points) and its style ("bold", "italic", "bold italic" or "").
c.methods.set_font = method(neogfx_widget_set_font) -- (family, size, style)
c.methods.focus = method(neogfx_widget_focus) -- ()
c.methods.resized = event(c, "resized") -- handler(width, height)
c.methods.mouse_down = event(c, "mouse_down") -- handler(x, y, button)
c.methods.mouse_up = event(c, "mouse_up") -- handler(x, y, button)
c.methods.mouse_move = event(c, "mouse_move") -- handler(x, y)
c.methods.key_down = event(c, "key_down") -- handler(scan_code)
c.methods.key_up = event(c, "key_up") -- handler(scan_code)

-- neogfx.window(title, width, height)
c = class("window", "widget", neogfx_window_new)
c.get.title = neogfx_window_title
c.set.title = neogfx_window_set_title
c.methods.set_title = method(neogfx_window_set_title) -- (title)
c.get.is_open = neogfx_window_is_open
c.methods.close = method(neogfx_window_close) -- ()
c.methods.closed = event(c, "closed") -- handler()

-- A dialog, of the window parent (0: none). buttons: those of its button box, separated by commas ("ok", "cancel", "yes", "no",
-- "close", "apply").
-- neogfx.dialog(parent, title, width, height, buttons)
c = class("dialog", "window", neogfx_dialog_new)
-- Show the dialog and wait for it, calling the events' handlers: true if it was accepted (e.g. with its OK button).
c.methods.run = method(neogfx_dialog_run) -- ()
c.methods.accept = method(neogfx_dialog_accept) -- ()
c.methods.reject = method(neogfx_dialog_reject) -- ()

-- neogfx.label(parent, text)
c = class("label", "widget", neogfx_label_new)
c.get.text = neogfx_label_text
c.set.text = neogfx_label_set_text
c.methods.set_text = method(neogfx_label_set_text) -- (text)
c.set.image = neogfx_label_set_image
c.methods.set_image = method(neogfx_label_set_image) -- (path)

-- Text alone (a label is text and a picture).
-- neogfx.text_widget(parent, text)
c = class("text_widget", "widget", neogfx_text_widget_new)
c.get.text = neogfx_text_widget_text
c.set.text = neogfx_text_widget_set_text
c.methods.set_text = method(neogfx_text_widget_set_text) -- (text)

c = class("button", "widget", nil)
c.get.text = neogfx_button_text
c.set.text = neogfx_button_set_text
c.methods.set_text = method(neogfx_button_set_text) -- (text)
c.get.checked = neogfx_button_checked
c.set.checked = neogfx_button_set_checked
c.methods.set_checked = method(neogfx_button_set_checked) -- (checked)
c.set.image = neogfx_button_set_image
c.methods.set_image = method(neogfx_button_set_image) -- (path)
c.methods.clicked = event(c, "clicked") -- handler()
c.methods.toggled = event(c, "toggled") -- handler(checked)

-- neogfx.push_button(parent, text)
c = class("push_button", "button", neogfx_push_button_new)

-- A button that can flash.
-- neogfx.flashing_button(parent, text)
c = class("flashing_button", "push_button", neogfx_flashing_button_new)
c.get.blinking = neogfx_flashing_button_blinking
c.set.blinking = neogfx_flashing_button_set_blinking
c.methods.set_blinking = method(neogfx_flashing_button_set_blinking) -- (blinking)

-- neogfx.check_box(parent, text, checked)
c = class("check_box", "button", neogfx_check_box_new)

-- neogfx.radio_button(parent, text, checked)
c = class("radio_button", "button", neogfx_radio_button_new)

-- A button that shows a colour, and asks for another when it is clicked.
-- neogfx.color_widget(parent, color)
c = class("color_widget", "button", neogfx_color_widget_new)
c.get.color = neogfx_color_widget_color
c.set.color = neogfx_color_widget_set_color
c.methods.set_color = method(neogfx_color_widget_set_color) -- (color)
c.methods.color_changed = event(c, "color_changed") -- handler(color)

-- neogfx.slider(parent, minimum, maximum, value)
c = class("slider", "widget", neogfx_slider_new)
c.get.value = neogfx_slider_value
c.set.value = neogfx_slider_set_value
c.methods.set_value = method(neogfx_slider_set_value) -- (value)
c.methods.set_range = method(neogfx_slider_set_range) -- (minimum, maximum)
c.set.step = neogfx_slider_set_step
c.methods.set_step = method(neogfx_slider_set_step) -- (step)
c.methods.value_changed = event(c, "value_changed") -- handler(value)

-- neogfx.spin_box(parent, minimum, maximum, value)
c = class("spin_box", "widget", neogfx_spin_box_new)
c.get.value = neogfx_spin_box_value
c.set.value = neogfx_spin_box_set_value
c.methods.set_value = method(neogfx_spin_box_set_value) -- (value)
c.methods.set_range = method(neogfx_spin_box_set_range) -- (minimum, maximum)
c.set.step = neogfx_spin_box_set_step
c.methods.set_step = method(neogfx_spin_box_set_step) -- (step)
c.methods.value_changed = event(c, "value_changed") -- handler(value)

-- A slider and a spin box with the same value.
-- neogfx.slider_box(parent, minimum, maximum, value)
c = class("slider_box", "widget", neogfx_slider_box_new)
c.get.value = neogfx_slider_box_value
c.set.value = neogfx_slider_box_set_value
c.methods.set_value = method(neogfx_slider_box_set_value) -- (value)
c.methods.set_range = method(neogfx_slider_box_set_range) -- (minimum, maximum)
c.set.step = neogfx_slider_box_set_step
c.methods.set_step = method(neogfx_slider_box_set_step) -- (step)
c.methods.value_changed = event(c, "value_changed") -- handler(value)

-- neogfx.progress_bar(parent, minimum, maximum, value)
c = class("progress_bar", "widget", neogfx_progress_bar_new)
c.get.value = neogfx_progress_bar_value
c.set.value = neogfx_progress_bar_set_value
c.methods.set_value = method(neogfx_progress_bar_set_value) -- (value)
c.methods.set_range = method(neogfx_progress_bar_set_range) -- (minimum, maximum)

-- neogfx.text_edit(parent, text)
c = class("text_edit", "widget", neogfx_text_edit_new)
c.get.text = neogfx_text_edit_text
c.set.text = neogfx_text_edit_set_text
c.methods.set_text = method(neogfx_text_edit_set_text) -- (text)
c.get.read_only = neogfx_text_edit_read_only
c.set.read_only = neogfx_text_edit_set_read_only
c.methods.set_read_only = method(neogfx_text_edit_set_read_only) -- (read_only)
c.methods.text_changed = event(c, "text_changed") -- handler(text)

-- neogfx.line_edit(parent, text)
c = class("line_edit", "text_edit", neogfx_line_edit_new)

-- A line edit with a label and a hint.
-- neogfx.text_field(parent, label, hint)
c = class("text_field", "widget", neogfx_text_field_new)
c.get.text = neogfx_text_field_text
c.set.text = neogfx_text_field_set_text
c.methods.set_text = method(neogfx_text_field_set_text) -- (text)
c.methods.text_changed = event(c, "text_changed") -- handler(text)

-- A terminal: what is typed in it is its event input; what is output to it can have ANSI escape sequences.
-- neogfx.terminal(parent)
c = class("terminal", "widget", neogfx_terminal_new)
c.methods.output = method(neogfx_terminal_output) -- (text)
c.methods.input = event(c, "input") -- handler(text)

-- neogfx.drop_list(parent)
c = class("drop_list", "widget", neogfx_drop_list_new)
c.methods.add_item = method(neogfx_drop_list_add_item) -- (text)
c.methods.clear = method(neogfx_drop_list_clear) -- ()
c.get.count = neogfx_drop_list_count
-- The index of the item selected (-1: none).
c.get.selected = neogfx_drop_list_selected
c.set.selected = neogfx_drop_list_set_selected
c.methods.set_selected = method(neogfx_drop_list_set_selected) -- (selected)
c.methods.selection_changed = event(c, "selection_changed") -- handler(index)

c = class("item_view", "widget", nil)
-- Add an item, at the end: its text, or that of its cells separated by tabs. The result is the item.
c.methods.add_item = method(neogfx_item_view_add_item) -- (text)
c.methods.remove_item = method(neogfx_item_view_remove_item) -- (item)
c.methods.clear = method(neogfx_item_view_clear) -- ()
c.get.count = neogfx_item_view_count
c.methods.cell = method(neogfx_item_view_cell) -- (item, column)
c.methods.set_cell = method(neogfx_item_view_set_cell) -- (item, column, text)
c.get.selected = neogfx_item_view_selected
c.set.selected = neogfx_item_view_set_selected
c.methods.set_selected = method(neogfx_item_view_set_selected) -- (selected)
-- Whether the cells of a column can be edited.
c.methods.set_column_editable = method(neogfx_item_view_set_column_editable) -- (column, editable)
c.methods.selection_changed = event(c, "selection_changed") -- handler(item)
c.methods.activated = event(c, "activated") -- handler(item, column)

-- Views of items (-1: no item). A list's or a table's item is its row; a tree's is a number that stays the item's.
-- neogfx.list_view(parent)
c = class("list_view", "item_view", neogfx_list_view_new)

-- A table: its columns' names, separated by commas.
-- neogfx.table_view(parent, columns)
c = class("table_view", "item_view", neogfx_table_view_new)

-- neogfx.tree_view(parent)
c = class("tree_view", "item_view", neogfx_tree_view_new)
-- Add an item in another.
c.methods.add_child = method(neogfx_tree_view_add_child) -- (item, text)
c.methods.expand = method(neogfx_tree_view_expand) -- (item, expanded)

-- A font chooser. A font is its family, its size (points) and its style ("bold", "italic", "bold italic" or "").
-- neogfx.font_widget(parent)
c = class("font_widget", "widget", neogfx_font_widget_new)
c.methods.select = method(neogfx_font_widget_select) -- (family, size, style)
c.methods.font_changed = event(c, "font_changed") -- handler(family, size, style)

-- A gradient editor: the gradient's colours, separated by commas.
-- neogfx.gradient_widget(parent, colors)
c = class("gradient_widget", "widget", neogfx_gradient_widget_new)
c.get.colors = neogfx_gradient_widget_colors
c.set.colors = neogfx_gradient_widget_set_colors
c.methods.set_colors = method(neogfx_gradient_widget_set_colors) -- (colors)
c.methods.gradient_changed = event(c, "gradient_changed") -- handler(colors)

-- neogfx.group_box(parent, text)
c = class("group_box", "widget", neogfx_group_box_new)
c.get.text = neogfx_group_box_text
c.set.text = neogfx_group_box_set_text
c.methods.set_text = method(neogfx_group_box_set_text) -- (text)

-- A frame around what is put in it.
-- neogfx.frame(parent)
c = class("frame", "widget", neogfx_frame_new)

-- What is put in it scrolls, if it does not fit.
-- neogfx.scroll_area(parent)
c = class("scroll_area", "widget", neogfx_scroll_area_new)

-- What is put in it is resized by dragging what separates it.
-- neogfx.splitter(parent, vertical)
c = class("splitter", "widget", neogfx_splitter_new)

-- A dock, at an edge of a window ("left", "right", "top" or "bottom"): its width (or height).
-- neogfx.dock(window, area, size)
c = class("dock", "widget", neogfx_dock_new)

-- What is put in a dock: it can be dragged to another, or out of them all.
-- neogfx.dockable(dock, title)
c = class("dockable", "widget", neogfx_dockable_new)

-- A toolbar: in a window it is under the menu bar. Its buttons are actions (see action_new).
-- neogfx.toolbar(parent)
c = class("toolbar", "widget", neogfx_toolbar_new)
-- Add a button for a menu's action.
c.methods.add_action = method(neogfx_toolbar_add_action) -- (action)
c.methods.add_separator = method(neogfx_toolbar_add_separator) -- ()

-- A window's status bar.
-- neogfx.status_bar(window)
c = class("status_bar", "widget", neogfx_status_bar_new)
-- Its message ("": none).
c.set.message = neogfx_status_bar_set_message
c.methods.set_message = method(neogfx_status_bar_set_message) -- (message)

-- neogfx.tab_container(parent)
c = class("tab_container", "widget", neogfx_tab_container_new)

-- neogfx.tab_page(container, text)
c = class("tab_page", "widget", neogfx_tab_page_new)
c.methods.select = method(neogfx_tab_page_select) -- ()

-- A picture: the path of a PNG or JPEG file.
-- neogfx.image(parent, path)
c = class("image", "widget", neogfx_image_new)
c.set.path = neogfx_image_set_path
c.methods.set_path = method(neogfx_image_set_path) -- (path)

-- A line graph.
-- neogfx.graph(parent)
c = class("graph", "widget", neogfx_graph_new)
-- Add a series: its name and its colour. The result is the series.
c.methods.add_series = method(neogfx_graph_add_series) -- (name, color)
c.methods.add_point = method(neogfx_graph_add_point) -- (series, x, y)
c.methods.clear_series = method(neogfx_graph_clear_series) -- (series)

-- A web page (needs neoGFX's web_view plugin).
-- neogfx.web_view(parent, url)
c = class("web_view", "widget", neogfx_web_view_new)
c.methods.load = method(neogfx_web_view_load) -- (url)
c.methods.navigated = event(c, "navigated") -- handler(url)

-- A canvas to draw on. What is drawn is kept: clear starts a new picture, the draw_ and fill_ functions add to it, and present shows it.
-- neogfx.canvas(parent)
c = class("canvas", "widget", neogfx_canvas_new)
c.methods.clear = method(neogfx_canvas_clear) -- (color)
c.methods.draw_line = method(neogfx_canvas_draw_line) -- (x1, y1, x2, y2, color, line_width)
c.methods.draw_rect = method(neogfx_canvas_draw_rect) -- (x, y, width, height, color, line_width)
c.methods.fill_rect = method(neogfx_canvas_fill_rect) -- (x, y, width, height, color)
c.methods.draw_circle = method(neogfx_canvas_draw_circle) -- (x, y, radius, color, line_width)
c.methods.fill_circle = method(neogfx_canvas_fill_circle) -- (x, y, radius, color)
c.methods.fill_triangle = method(neogfx_canvas_fill_triangle) -- (x1, y1, x2, y2, x3, y3, color)
c.methods.draw_text = method(neogfx_canvas_draw_text) -- (x, y, text, color)
c.methods.present = method(neogfx_canvas_present) -- ()

-- A canvas that shows a 3D scene of nodes: x right, y up, z towards the viewer. The left mouse button orbits the camera, the right one
-- pans it and the wheel moves it in and out.
-- neogfx.scene(parent)
c = class("scene", "widget", neogfx_scene_new)
-- Add an empty node (to turn or move others by), in the node parent (0: none). The result is the node.
c.methods.add_node = method(neogfx_scene_add_node) -- (parent)
-- Add a box, in the node parent (0: none): its colour, or those of its six faces (+x, -x, +y, -y, +z, -z) separated by commas. The
-- result is its node.
c.methods.add_box = method(neogfx_scene_add_box) -- (width, height, depth, colors, parent)
-- Add a glTF file's (.gltf, .glb) scene, in the node parent (0: none). The result is its node.
c.methods.add_model = method(neogfx_scene_add_model) -- (path, parent)
c.methods.set_position = method(neogfx_scene_set_position) -- (node, x, y, z)
-- Turn a node: about x, then y, then z (radians).
c.methods.set_rotation = method(neogfx_scene_set_rotation) -- (node, x, y, z)
c.methods.set_scale = method(neogfx_scene_set_scale) -- (node, x, y, z)
-- Keep a node turning, about each axis (radians a second; all 0: stop), with no more to do.
c.methods.set_spin = method(neogfx_scene_set_spin) -- (node, x, y, z)
-- Where the camera is, and what it looks at.
c.methods.set_camera = method(neogfx_scene_set_camera) -- (x, y, z, target_x, target_y, target_z)
-- The direction towards the light.
c.methods.set_light = method(neogfx_scene_set_light) -- (x, y, z)
c.set.lighting = neogfx_scene_set_lighting
c.methods.set_lighting = method(neogfx_scene_set_lighting) -- (lighting)

-- The plugin's version.
neogfx.version = neogfx_version -- ()
-- Start neoGFX: the app's name and its command line options, separated by spaces (e.g. "--gl", "--software"). Optional: neoGFX starts
-- when it is first used. In a neoGFX app that runs the program the app is the one there is, and this does nothing.
neogfx.init = neogfx_init -- (name, options)
-- Whether a neoGFX app is running the program (its windows are then the app's).
neogfx.hosted = neogfx_hosted -- ()
-- Run until the program's windows have all been closed, or quit is called, calling the events' handlers. The result is quit's code.
neogfx.exec = neogfx_exec -- ()
-- End exec.
neogfx.quit = neogfx_quit -- (code)
-- Call the handlers of the events that have happened, first waiting (up to timeout milliseconds) for one if there is none. False when
-- exec would end.
neogfx.process_events = neogfx_process_events -- (timeout)
-- Take the next event of those listened to (see object_listen), waiting (up to timeout milliseconds; -1: until there is one, or exec
-- would end) if there is none. True if there was one: event_object, event_name, ... describe it.
neogfx.next_event = neogfx_next_event -- (timeout)
-- Whether the program has windows open and quit has not been called (what ends exec).
neogfx.running = neogfx_running -- ()
-- The event being handled: the object whose it is.
neogfx.event_object = function() return objects[neogfx_event_object()] end
-- The event being handled: its name (e.g. "clicked").
neogfx.event_name = neogfx_event_name -- ()
-- The event being handled: its number (its first parameter that is a number or a bool; 0 if none).
neogfx.event_value = neogfx_event_value -- ()
-- The event being handled: its text (its first parameter that is a string; "" if none).
neogfx.event_text = neogfx_event_text -- ()
-- The event being handled: its first parameter (e.g. a mouse event's x).
neogfx.event_x = neogfx_event_x -- ()
-- The event being handled: its second parameter (e.g. a mouse event's y).
neogfx.event_y = neogfx_event_y -- ()
-- The event being handled: its third parameter (e.g. a mouse event's button: 1 left, 2 right, 4 middle).
neogfx.event_z = neogfx_event_z -- ()
-- The seconds since the plugin was loaded.
neogfx.time = neogfx_time -- ()
-- Show a message and wait for it to be dismissed.
neogfx.message_box = neogfx_message_box -- (title, text)
-- Ask a yes or no question: true if yes.
neogfx.question = neogfx_question -- (title, text)
-- Ask for a file to open: its path ("" if cancelled).
neogfx.open_file = neogfx_open_file -- (title)
-- Ask for a file to save to: its path ("" if cancelled).
neogfx.save_file = neogfx_save_file -- (title)
-- Ask for a folder: its path ("" if cancelled).
neogfx.choose_folder = neogfx_choose_folder -- (title)
-- Ask for a colour, starting with color: "#RRGGBB" ("" if cancelled).
neogfx.choose_color = neogfx_choose_color -- (color)
-- Ask for a font: its family, size and style, separated by commas ("" if cancelled).
neogfx.choose_font = neogfx_choose_font -- ()
