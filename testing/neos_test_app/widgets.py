# widgets.py
# Every widget that the neoGFX bindings have, from Python, run by neos: what each tells of is shown in the status bar.
#
#   neos widgets.py [--check]
#
# --check: also check what the widgets say of themselves, print the result and end

import math
import sys

import neogfx

window = neogfx.window("neoGFX widgets from Python", 1100, 760)
status = neogfx.status_bar(window)


def tell(what):
    def handler(*values):
        status.set_message(f"{what}: {', '.join(str(v) for v in values)}" if values else what)
    return handler


# menus and a toolbar (which share an action)
file_menu = neogfx.menu(window, "&File")
beep = neogfx.action(file_menu, "Say &hello")
beep.triggered(tell("hello"))
file_menu.add_separator()
leave = neogfx.action(file_menu, "E&xit")
leave.triggered(window.close)
more = neogfx.menu(file_menu, "More")
neogfx.action(more, "Nothing").enabled = False
toolbar = neogfx.toolbar(window)
toolbar.add_action(beep)
toolbar.add_separator()
question = neogfx.action(toolbar, "Ask")
question.triggered(lambda: tell("answer")(neogfx.question("neoGFX", "Is this Python?")))

# docks
dock = neogfx.dock(window, "left", 220)
pane = neogfx.dockable(dock, "Tree")
tree = neogfx.tree_view(pane)
animals = tree.add_item("Animals")
dolphins = tree.add_child(animals, "Dolphins")
orca = tree.add_child(dolphins, "O. orca")
kitten = tree.add_child(animals, "Kitten")
plants = tree.add_item("Plants")
tree.expand(animals, True)
tree.selection_changed(lambda item: tell("tree")(tree.cell(item, 0) if item >= 0 else "none"))

tabs = neogfx.tab_container(window)

# buttons and values
page = neogfx.tab_page(tabs, "Buttons and values")
columns = neogfx.horizontal_layout(page)
box = neogfx.group_box(columns, "Buttons")
push = neogfx.push_button(box, "Push button")
push.clicked(tell("push button"))
flash = neogfx.flashing_button(box, "Flashing button")
flash.blinking = True
flash.clicked(lambda: setattr(flash, "blinking", not flash.blinking))
check = neogfx.check_box(box, "Check box", True)
check.toggled(tell("check box"))
first = neogfx.radio_button(box, "Radio button 1", True)
second = neogfx.radio_button(box, "Radio button 2")
second.toggled(tell("radio button 2"))
swatch = neogfx.color_widget(box, "#336699")
swatch.color_changed(tell("colour"))
neogfx.vertical_layout(box).add_spacer()

box = neogfx.group_box(columns, "Values")
slider = neogfx.slider(box, 0, 100, 25)
slider.value_changed(lambda v: (tell("slider")(v), setattr(progress, "value", v)))
spin = neogfx.spin_box(box, 0, 10, 5)
spin.value_changed(tell("spin box"))
both = neogfx.slider_box(box, 0, 1, 0.5)
both.value_changed(tell("slider box"))
progress = neogfx.progress_bar(box, 0, 100, 25)
gradient = neogfx.gradient_widget(box, "Red, Gold, Green")
gradient.gradient_changed(tell("gradient"))
neogfx.vertical_layout(box).add_spacer()

# text
page = neogfx.tab_page(tabs, "Text")
label = neogfx.label(page, "A label")
plain = neogfx.text_widget(page, "A text widget")
plain.set_font("DejaVu Sans", 16, "bold italic")
plain.foreground_color = "SteelBlue"
line = neogfx.line_edit(page, "A line edit")
line.text_changed(tell("line edit"))
field = neogfx.text_field(page, "A text field", "its hint")
field.text_changed(tell("text field"))
text = neogfx.text_edit(page, "A text edit\nof more than one line")
context = neogfx.context_menu(label)
neogfx.action(context, "From the context menu").triggered(tell("context menu"))
choice = neogfx.drop_list(page)
for name in ("One", "Two", "Three"):
    choice.add_item(name)
choice.selected = 1
choice.selection_changed(tell("drop list"))

# items
page = neogfx.tab_page(tabs, "Items")
split = neogfx.splitter(page)
listing = neogfx.list_view(split)
for name in ("Red", "Green", "Blue"):
    listing.add_item(name)
listing.selection_changed(tell("list"))
table = neogfx.table_view(split, "Name, Size, Colour")
table.add_item("Apple\t7\tRed")
table.add_item("Pear\t9\tGreen")
table.add_item("Plum\t4\tPurple")
table.set_column_editable(0, True)
table.activated(tell("table (item, column)"))

# layouts
page = neogfx.tab_page(tabs, "Layouts")
border = neogfx.border_layout(page)
for area in ("top", "left", "center", "right", "bottom"):
    neogfx.push_button(neogfx.border_area(border, area), area)
grid = neogfx.grid_layout(page, 2, 3)
for i in range(6):
    neogfx.push_button(grid, f"{i // 3}, {i % 3}")
flow = neogfx.flow_layout(page)
for i in range(8):
    neogfx.push_button(flow, f"flow {i}")
stack = neogfx.stack_layout(page)
neogfx.label(stack, "in a stack")
framed = neogfx.frame(page)
neogfx.label(framed, "in a frame")
scroll = neogfx.scroll_area(page)
scroll.set_fixed_size(240, 160)
for i in range(30):
    neogfx.label(scroll, f"line {i} of a scroll area")

# drawing
page = neogfx.tab_page(tabs, "Drawing")
row = neogfx.horizontal_layout(page)
canvas = neogfx.canvas(row)
canvas.clear("White")
canvas.fill_rect(20, 20, 100, 60, "SteelBlue")
canvas.draw_rect(20, 20, 100, 60, "Black", 3)
canvas.fill_circle(200, 60, 40, "#FF800080")
canvas.draw_circle(200, 60, 40, "Red")
canvas.fill_triangle(40, 200, 120, 120, 200, 200, "SeaGreen")
canvas.draw_line(20, 220, 240, 100, "Purple", 2)
canvas.draw_text(20, 240, "drawn on a canvas", "Black")
canvas.present()
canvas.mouse_down(tell("canvas (x, y, button)"))
canvas.mouse_move(tell("canvas (x, y)"))
scene = neogfx.scene(row)
scene.set_camera(2, 2, 4)
scene.set_spin(scene.add_box(1.5, 1.5, 1.5, "Crimson, Orange, Gold, SeaGreen, DodgerBlue, MediumOrchid"), 0.6, 1, 0)
graph = neogfx.graph(page)
sine = graph.add_series("sine", "Red")
cosine = graph.add_series("cosine", "Blue")
for i in range(100):
    graph.add_point(sine, i / 10, math.sin(i / 10))
    graph.add_point(cosine, i / 10, math.cos(i / 10))

# others
page = neogfx.tab_page(tabs, "Others")
terminal = neogfx.terminal(page)
terminal.output("A terminal: \x1b[32mgreen\x1b[0m, \x1b[1mbold\x1b[0m\r\n")
terminal.input(terminal.output)
fonts = neogfx.font_widget(page)
fonts.font_changed(tell("font"))


def run_dialog():
    dialog = neogfx.dialog(window, "A dialog", 320, 160, "ok, cancel")
    name = neogfx.line_edit(dialog, "Name")
    accepted = dialog.run()
    tell("dialog")(accepted, name.text)
    dialog.destroy()
    return accepted


neogfx.push_button(page, "Dialog").clicked(lambda: run_dialog())
neogfx.push_button(page, "Choose a colour").clicked(lambda: tell("colour")(neogfx.choose_color(swatch.color)))
neogfx.push_button(page, "Choose a font").clicked(lambda: tell("font")(neogfx.choose_font()))
neogfx.push_button(page, "Message").clicked(lambda: neogfx.message_box("neoGFX", "Hello from Python"))


def check_all():
    failures = []

    def expect(what, actual, expected):
        if actual != expected:
            failures.append(f"{what}: {actual!r}, not {expected!r}")

    def expect_error(what, function, kind):
        try:
            function()
            failures.append(f"{what}: no {kind.__name__}")
        except kind:
            pass

    label.text = "Changed"
    expect("label", label.text, "Changed")
    label.text = "\u00e9 \u4e2d\u6587"
    expect("label (Unicode)", label.text, "\u00e9 \u4e2d\u6587")
    expect("window title", window.title, "neoGFX widgets from Python")
    expect("check box", check.checked, True)
    check.checked = False
    expect("check box unchecked", check.checked, False)
    second.checked = True
    expect("radio buttons", (first.checked, second.checked), (False, True))
    expect("flashing button", flash.blinking, True)
    expect("colour", swatch.color.upper(), "#336699")
    slider.value = 40
    expect("slider", round(slider.value, 6), 40)
    spin.value = 7
    expect("spin box", round(spin.value, 6), 7)
    both.value = 0.25
    expect("slider box", round(both.value, 6), 0.25)
    progress.value = 60
    expect("progress bar", progress.value, 60)
    expect("gradient", gradient.colors.upper().count("#"), 3)
    line.text = "typed"
    expect("line edit", line.text, "typed")
    expect("text edit", text.text, "A text edit\nof more than one line")
    field.text = "field"
    expect("text field", field.text, "field")
    expect("text widget", plain.text, "A text widget")
    expect("drop list", (choice.count, choice.selected), (3, 1))
    expect("list", listing.count, 3)
    listing.selected = 2
    expect("list's selection", listing.selected, 2)
    listing.remove_item(0)
    expect("list after removing", (listing.count, listing.cell(0, 0)), (2, "Green"))
    expect("table", (table.cell(1, 0), table.cell(1, 1), table.cell(2, 2)), ("Pear", "9", "Purple"))
    table.set_cell(1, 1, "10")
    expect("table's cell", table.cell(1, 1), "10")
    expect("tree", (tree.count, tree.cell(orca, 0)), (5, "O. orca"))
    tree.selected = kitten
    expect("tree's selection", tree.selected, kitten)
    tree.remove_item(dolphins)
    expect("tree after removing", (tree.count, tree.cell(kitten, 0)), (3, "Kitten"))
    expect("action", (beep.enabled, question.enabled), (True, True))
    push.enabled = False
    expect("enabled", push.enabled, False)
    push.enabled = True
    expect("isinstance", (isinstance(flash, neogfx.push_button), isinstance(flash, neogfx.label)), (True, False))
    expect("keywords", neogfx.label(parent=page, text="by name").text, "by name")

    expect_error("wrong type", lambda: neogfx.label(page, 5), RuntimeError)
    expect_error("too many arguments", lambda: neogfx.label(page, "a", "b"), TypeError)
    expect_error("unknown attribute", lambda: label.nothing, AttributeError)
    expect_error("read only", lambda: setattr(label, "width", 5), AttributeError)
    expect_error("bad colour", lambda: canvas.clear("not a colour"), RuntimeError)
    expect_error("bad range", lambda: neogfx.slider(page, 5, 1), RuntimeError)
    expect_error("missing item", lambda: table.cell(99, 0), RuntimeError)
    expect_error("missing image", lambda: neogfx.image(page, "/nowhere/nothing.png"), RuntimeError)
    gone = neogfx.push_button(page, "gone")
    gone.destroy()
    expect("destroyed", gone.exists, False)
    expect_error("using what is destroyed", lambda: gone.text, RuntimeError)

    # (an exception that a handler raises comes out of exec, or process_events)
    ticks = []
    timer = neogfx.timer(10)

    @timer.tick
    def tick(seconds):
        ticks.append(seconds)
        if len(ticks) == 3:
            raise ValueError("from a handler")

    def handle():
        while True:
            neogfx.process_events(100)
    expect_error("a handler's exception", handle, ValueError)
    expect("ticks", len(ticks), 3)
    timer.destroy()

    print("\n".join(failures) if failures else "all as expected")
    return len(failures)


if "--check" in sys.argv:
    failed = check_all()
    neogfx.quit(1 if failed else 0)

sys.exit(neogfx.exec())
