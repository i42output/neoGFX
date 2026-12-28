// neogfx.h
//
// neogfx C++ App/Game Engine
// Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
//
// Made by tools/generate_bindings.py from src/api.def: do not edit.
//
// neoGFX for C programs run by neos (the neoGFX neos runtime plugin, neos.runtime.neogfx).
// The program must be linked with the plugin: neos --plugin neogfx program.c (see README.md)

#ifndef NEOS_NEOGFX_H
#define NEOS_NEOGFX_H

#include <stdbool.h>

/* the events of each class of object (see neogfx_object_on_call and neogfx_object_listen):
   timer: "tick" (double seconds)
   action: "triggered"
   window: "closed"
   widget: "resized" (double width, double height)
   widget: "mouse_down" (double x, double y, int button)
   widget: "mouse_up" (double x, double y, int button)
   widget: "mouse_move" (double x, double y)
   widget: "key_down" (int scan_code)
   widget: "key_up" (int scan_code)
   button: "clicked"
   button: "toggled" (bool checked)
   slider: "value_changed" (double value)
   spin_box: "value_changed" (double value)
   text_edit: "text_changed" (char const* text)
   drop_list: "selection_changed" (int index)
   slider_box: "value_changed" (double value)
   text_field: "text_changed" (char const* text)
   terminal: "input" (char const* text)
   item_view: "selection_changed" (int item)
   item_view: "activated" (int item, int column)
   color_widget: "color_changed" (char const* color)
   font_widget: "font_changed" (char const* family, double size, char const* style)
   gradient_widget: "gradient_changed" (char const* colors)
   web_view: "navigated" (char const* url)
*/

// The plugin's version.
#define neogfx_version neogfx_c_version
char const* neogfx_version(void);
// Start neoGFX: the app's name and its command line options, separated by spaces (e.g. "--gl", "--software"). Optional: neoGFX starts
// when it is first used. In a neoGFX app that runs the program the app is the one there is, and this does nothing.
void neogfx_init(char const* name, char const* options);
// Whether a neoGFX app is running the program (its windows are then the app's).
bool neogfx_hosted(void);
// Run until the program's windows have all been closed, or quit is called, calling the events' handlers. The result is quit's code.
int neogfx_exec(void);
// End exec.
void neogfx_quit(int code);
// Call the handlers of the events that have happened, first waiting (up to timeout milliseconds) for one if there is none. False when
// exec would end.
bool neogfx_process_events(int timeout);
// Take the next event of those listened to (see object_listen), waiting (up to timeout milliseconds; -1: until there is one, or exec
// would end) if there is none. True if there was one: event_object, event_name, ... describe it.
bool neogfx_next_event(int timeout);
// Whether the program has windows open and quit has not been called (what ends exec).
bool neogfx_running(void);
// The event being handled: the object whose it is.
int neogfx_event_object(void);
// The event being handled: its name (e.g. "clicked").
#define neogfx_event_name neogfx_c_event_name
char const* neogfx_event_name(void);
// The event being handled: its number (its first parameter that is a number or a bool; 0 if none).
double neogfx_event_value(void);
// The event being handled: its text (its first parameter that is a string; "" if none).
#define neogfx_event_text neogfx_c_event_text
char const* neogfx_event_text(void);
// The event being handled: its first parameter (e.g. a mouse event's x).
double neogfx_event_x(void);
// The event being handled: its second parameter (e.g. a mouse event's y).
double neogfx_event_y(void);
// The event being handled: its third parameter (e.g. a mouse event's button: 1 left, 2 right, 4 middle).
double neogfx_event_z(void);
// The seconds since the plugin was loaded.
double neogfx_time(void);
// Show a message and wait for it to be dismissed.
void neogfx_message_box(char const* title, char const* text);
// Ask a yes or no question: true if yes.
bool neogfx_question(char const* title, char const* text);
// Ask for a file to open: its path ("" if cancelled).
#define neogfx_open_file neogfx_c_open_file
char const* neogfx_open_file(char const* title);
// Ask for a file to save to: its path ("" if cancelled).
#define neogfx_save_file neogfx_c_save_file
char const* neogfx_save_file(char const* title);
// Ask for a folder: its path ("" if cancelled).
#define neogfx_choose_folder neogfx_c_choose_folder
char const* neogfx_choose_folder(char const* title);
// Ask for a colour, starting with color: "#RRGGBB" ("" if cancelled).
#define neogfx_choose_color neogfx_c_choose_color
char const* neogfx_choose_color(char const* color);
// Ask for a font: its family, size and style, separated by commas ("" if cancelled).
#define neogfx_choose_font neogfx_c_choose_font
char const* neogfx_choose_font(void);
// Destroy the object, and those in it.
void neogfx_object_destroy(int self);
// Whether the object exists.
bool neogfx_object_exists(int self);
// Queue an event of the object's for next_event.
void neogfx_object_listen(int self, char const* event);
// Call a function of the program's by its name (with no arguments: see event_value, ...) when an event of the object's happens. The
// program must be a linked one (see bindings/README.md).
void neogfx_object_on_call(int self, char const* event, char const* function);
// A timer that ticks (its event: tick) every interval milliseconds.
int neogfx_timer_new(int interval);
void neogfx_timer_start(int self);
void neogfx_timer_stop(int self);
// A menu: of a window's menu bar, or in another menu.
int neogfx_menu_new(int parent, char const* title);
void neogfx_menu_add_separator(int self);
// A menu that is shown when the widget is clicked with the right mouse button.
int neogfx_context_menu_new(int widget);
// Something to do (its event: triggered): an item of a menu, or a button of a toolbar.
int neogfx_action_new(int parent, char const* text, char const* image);
bool neogfx_action_enabled(int self);
void neogfx_action_set_enabled(int self, bool enabled);
void neogfx_layout_set_spacing(int self, double x, double y);
// The space around the layout's contents.
void neogfx_layout_set_padding(int self, double left, double top, double right, double bottom);
// Add a space that takes up what is left over.
void neogfx_layout_add_spacer(int self);
// Layouts: in a window, a group box, a tab page, another widget or another layout.
int neogfx_vertical_layout_new(int parent);
int neogfx_horizontal_layout_new(int parent);
// Its cells are filled along each row in turn.
int neogfx_grid_layout_new(int parent, int rows, int columns);
int neogfx_flow_layout_new(int parent);
// Each of its contents fills it: those that are visible are drawn over each other.
int neogfx_stack_layout_new(int parent);
// A layout with an area on each side and one in the centre.
int neogfx_border_layout_new(int parent);
// An area of a border layout: "top", "left", "center", "right" or "bottom".
int neogfx_border_area_new(int border_layout, char const* position);
bool neogfx_widget_visible(int self);
void neogfx_widget_set_visible(int self, bool visible);
bool neogfx_widget_enabled(int self);
void neogfx_widget_set_enabled(int self, bool enabled);
double neogfx_widget_width(int self);
double neogfx_widget_height(int self);
double neogfx_widget_opacity(int self);
void neogfx_widget_set_opacity(int self, double opacity);
void neogfx_widget_set_minimum_size(int self, double width, double height);
void neogfx_widget_set_maximum_size(int self, double width, double height);
void neogfx_widget_set_fixed_size(int self, double width, double height);
// How much of the space left over the widget takes, relative to those beside it.
void neogfx_widget_set_weight(int self, double horizontal, double vertical);
// Colours are "#RRGGBB", "#RRGGBBAA" or names (e.g. "Orange").
void neogfx_widget_set_background_color(int self, char const* color);
void neogfx_widget_set_foreground_color(int self, char const* color);
// A font: its family, its size (points) and its style ("bold", "italic", "bold italic" or "").
void neogfx_widget_set_font(int self, char const* family, double size, char const* style);
void neogfx_widget_focus(int self);
int neogfx_window_new(char const* title, double width, double height);
#define neogfx_window_title neogfx_c_window_title
char const* neogfx_window_title(int self);
void neogfx_window_set_title(int self, char const* title);
bool neogfx_window_is_open(int self);
void neogfx_window_close(int self);
// A dialog, of the window parent (0: none). buttons: those of its button box, separated by commas ("ok", "cancel", "yes", "no",
// "close", "apply").
int neogfx_dialog_new(int parent, char const* title, double width, double height, char const* buttons);
// Show the dialog and wait for it, calling the events' handlers: true if it was accepted (e.g. with its OK button).
bool neogfx_dialog_run(int self);
void neogfx_dialog_accept(int self);
void neogfx_dialog_reject(int self);
int neogfx_label_new(int parent, char const* text);
#define neogfx_label_text neogfx_c_label_text
char const* neogfx_label_text(int self);
void neogfx_label_set_text(int self, char const* text);
void neogfx_label_set_image(int self, char const* path);
// Text alone (a label is text and a picture).
int neogfx_text_widget_new(int parent, char const* text);
#define neogfx_text_widget_text neogfx_c_text_widget_text
char const* neogfx_text_widget_text(int self);
void neogfx_text_widget_set_text(int self, char const* text);
int neogfx_push_button_new(int parent, char const* text);
int neogfx_check_box_new(int parent, char const* text, bool checked);
int neogfx_radio_button_new(int parent, char const* text, bool checked);
#define neogfx_button_text neogfx_c_button_text
char const* neogfx_button_text(int self);
void neogfx_button_set_text(int self, char const* text);
bool neogfx_button_checked(int self);
void neogfx_button_set_checked(int self, bool checked);
void neogfx_button_set_image(int self, char const* path);
// A button that can flash.
int neogfx_flashing_button_new(int parent, char const* text);
bool neogfx_flashing_button_blinking(int self);
void neogfx_flashing_button_set_blinking(int self, bool blinking);
// A button that shows a colour, and asks for another when it is clicked.
int neogfx_color_widget_new(int parent, char const* color);
#define neogfx_color_widget_color neogfx_c_color_widget_color
char const* neogfx_color_widget_color(int self);
void neogfx_color_widget_set_color(int self, char const* color);
int neogfx_slider_new(int parent, double minimum, double maximum, double value);
double neogfx_slider_value(int self);
void neogfx_slider_set_value(int self, double value);
void neogfx_slider_set_range(int self, double minimum, double maximum);
void neogfx_slider_set_step(int self, double step);
int neogfx_spin_box_new(int parent, double minimum, double maximum, double value);
double neogfx_spin_box_value(int self);
void neogfx_spin_box_set_value(int self, double value);
void neogfx_spin_box_set_range(int self, double minimum, double maximum);
void neogfx_spin_box_set_step(int self, double step);
// A slider and a spin box with the same value.
int neogfx_slider_box_new(int parent, double minimum, double maximum, double value);
double neogfx_slider_box_value(int self);
void neogfx_slider_box_set_value(int self, double value);
void neogfx_slider_box_set_range(int self, double minimum, double maximum);
void neogfx_slider_box_set_step(int self, double step);
int neogfx_progress_bar_new(int parent, double minimum, double maximum, double value);
double neogfx_progress_bar_value(int self);
void neogfx_progress_bar_set_value(int self, double value);
void neogfx_progress_bar_set_range(int self, double minimum, double maximum);
int neogfx_text_edit_new(int parent, char const* text);
int neogfx_line_edit_new(int parent, char const* text);
#define neogfx_text_edit_text neogfx_c_text_edit_text
char const* neogfx_text_edit_text(int self);
void neogfx_text_edit_set_text(int self, char const* text);
bool neogfx_text_edit_read_only(int self);
void neogfx_text_edit_set_read_only(int self, bool read_only);
// A line edit with a label and a hint.
int neogfx_text_field_new(int parent, char const* label, char const* hint);
#define neogfx_text_field_text neogfx_c_text_field_text
char const* neogfx_text_field_text(int self);
void neogfx_text_field_set_text(int self, char const* text);
// A terminal: what is typed in it is its event input; what is output to it can have ANSI escape sequences.
int neogfx_terminal_new(int parent);
void neogfx_terminal_output(int self, char const* text);
int neogfx_drop_list_new(int parent);
void neogfx_drop_list_add_item(int self, char const* text);
void neogfx_drop_list_clear(int self);
int neogfx_drop_list_count(int self);
// The index of the item selected (-1: none).
int neogfx_drop_list_selected(int self);
void neogfx_drop_list_set_selected(int self, int selected);
// Views of items (-1: no item). A list's or a table's item is its row; a tree's is a number that stays the item's.
int neogfx_list_view_new(int parent);
// A table: its columns' names, separated by commas.
int neogfx_table_view_new(int parent, char const* columns);
int neogfx_tree_view_new(int parent);
// Add an item, at the end: its text, or that of its cells separated by tabs. The result is the item.
int neogfx_item_view_add_item(int self, char const* text);
void neogfx_item_view_remove_item(int self, int item);
void neogfx_item_view_clear(int self);
int neogfx_item_view_count(int self);
#define neogfx_item_view_cell neogfx_c_item_view_cell
char const* neogfx_item_view_cell(int self, int item, int column);
void neogfx_item_view_set_cell(int self, int item, int column, char const* text);
int neogfx_item_view_selected(int self);
void neogfx_item_view_set_selected(int self, int selected);
// Whether the cells of a column can be edited.
void neogfx_item_view_set_column_editable(int self, int column, bool editable);
// Add an item in another.
int neogfx_tree_view_add_child(int self, int item, char const* text);
void neogfx_tree_view_expand(int self, int item, bool expanded);
// A font chooser. A font is its family, its size (points) and its style ("bold", "italic", "bold italic" or "").
int neogfx_font_widget_new(int parent);
void neogfx_font_widget_select(int self, char const* family, double size, char const* style);
// A gradient editor: the gradient's colours, separated by commas.
int neogfx_gradient_widget_new(int parent, char const* colors);
#define neogfx_gradient_widget_colors neogfx_c_gradient_widget_colors
char const* neogfx_gradient_widget_colors(int self);
void neogfx_gradient_widget_set_colors(int self, char const* colors);
int neogfx_group_box_new(int parent, char const* text);
#define neogfx_group_box_text neogfx_c_group_box_text
char const* neogfx_group_box_text(int self);
void neogfx_group_box_set_text(int self, char const* text);
// A frame around what is put in it.
int neogfx_frame_new(int parent);
// What is put in it scrolls, if it does not fit.
int neogfx_scroll_area_new(int parent);
// What is put in it is resized by dragging what separates it.
int neogfx_splitter_new(int parent, bool vertical);
// A dock, at an edge of a window ("left", "right", "top" or "bottom"): its width (or height).
int neogfx_dock_new(int window, char const* area, double size);
// What is put in a dock: it can be dragged to another, or out of them all.
int neogfx_dockable_new(int dock, char const* title);
// A toolbar: in a window it is under the menu bar. Its buttons are actions (see action_new).
int neogfx_toolbar_new(int parent);
// Add a button for a menu's action.
void neogfx_toolbar_add_action(int self, int action);
void neogfx_toolbar_add_separator(int self);
// A window's status bar.
int neogfx_status_bar_new(int window);
// Its message ("": none).
void neogfx_status_bar_set_message(int self, char const* message);
int neogfx_tab_container_new(int parent);
int neogfx_tab_page_new(int container, char const* text);
void neogfx_tab_page_select(int self);
// A picture: the path of a PNG or JPEG file.
int neogfx_image_new(int parent, char const* path);
void neogfx_image_set_path(int self, char const* path);
// A line graph.
int neogfx_graph_new(int parent);
// Add a series: its name and its colour. The result is the series.
int neogfx_graph_add_series(int self, char const* name, char const* color);
void neogfx_graph_add_point(int self, int series, double x, double y);
void neogfx_graph_clear_series(int self, int series);
// A web page (needs neoGFX's web_view plugin).
int neogfx_web_view_new(int parent, char const* url);
void neogfx_web_view_load(int self, char const* url);
// A canvas to draw on. What is drawn is kept: clear starts a new picture, the draw_ and fill_ functions add to it, and present shows it.
int neogfx_canvas_new(int parent);
void neogfx_canvas_clear(int self, char const* color);
void neogfx_canvas_draw_line(int self, double x1, double y1, double x2, double y2, char const* color, double line_width);
void neogfx_canvas_draw_rect(int self, double x, double y, double width, double height, char const* color, double line_width);
void neogfx_canvas_fill_rect(int self, double x, double y, double width, double height, char const* color);
void neogfx_canvas_draw_circle(int self, double x, double y, double radius, char const* color, double line_width);
void neogfx_canvas_fill_circle(int self, double x, double y, double radius, char const* color);
void neogfx_canvas_fill_triangle(int self, double x1, double y1, double x2, double y2, double x3, double y3, char const* color);
void neogfx_canvas_draw_text(int self, double x, double y, char const* text, char const* color);
void neogfx_canvas_present(int self);
// A canvas that shows a 3D scene of nodes: x right, y up, z towards the viewer. The left mouse button orbits the camera, the right one
// pans it and the wheel moves it in and out.
int neogfx_scene_new(int parent);
// Add an empty node (to turn or move others by), in the node parent (0: none). The result is the node.
int neogfx_scene_add_node(int self, int parent);
// Add a box, in the node parent (0: none): its colour, or those of its six faces (+x, -x, +y, -y, +z, -z) separated by commas. The
// result is its node.
int neogfx_scene_add_box(int self, double width, double height, double depth, char const* colors, int parent);
// Add a glTF file's (.gltf, .glb) scene, in the node parent (0: none). The result is its node.
int neogfx_scene_add_model(int self, char const* path, int parent);
void neogfx_scene_set_position(int self, int node, double x, double y, double z);
// Turn a node: about x, then y, then z (radians).
void neogfx_scene_set_rotation(int self, int node, double x, double y, double z);
void neogfx_scene_set_scale(int self, int node, double x, double y, double z);
// Keep a node turning, about each axis (radians a second; all 0: stop), with no more to do.
void neogfx_scene_set_spin(int self, int node, double x, double y, double z);
// Where the camera is, and what it looks at.
void neogfx_scene_set_camera(int self, double x, double y, double z, double target_x, double target_y, double target_z);
// The direction towards the light.
void neogfx_scene_set_light(int self, double x, double y, double z);
void neogfx_scene_set_lighting(int self, bool lighting);

#endif /* NEOS_NEOGFX_H */
