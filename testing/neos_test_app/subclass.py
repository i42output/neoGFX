# subclass.py
# Widgets of a program's own, made from neoGFX's by deriving from them, from Python, run by neos:
#
#   neos subclass.py [--check]
#
# --check: check them, print the result and end

import math
import sys

import neogfx


class counter(neogfx.push_button):
    """A push button that counts its clicks: a method named on_<event> handles the event."""

    def __init__(self, parent, name):
        super().__init__(parent, f"{name}: 0")
        self.name = name
        self.count = 0

    def on_clicked(self):
        self.count += 1
        self.text = f"{self.name}: {self.count}"


class step_counter(counter):
    """A counter that counts in steps, and says so in a label."""

    def __init__(self, parent, name, step, label):
        super().__init__(parent, name)
        self.step = step
        self.label = label

    def on_clicked(self):
        self.count += self.step - 1
        super().on_clicked()
        self.label.text = f"{self.name} went up by {self.step}"


class dial(neogfx.canvas):
    """A widget that draws itself: a dial that is turned with the mouse."""

    def __init__(self, parent, colour="SteelBlue", changed=None):
        super().__init__(parent)
        self.colour = colour
        self.changed = changed
        self.held = False
        self._value = 0.25
        self.draw()

    @property
    def value(self):
        return self._value

    @value.setter
    def value(self, value):
        self._value = min(max(value, 0.0), 1.0)
        self.draw()
        if self.changed:
            self.changed(self._value)

    def draw(self):
        x, y = self.width / 2, self.height / 2
        radius = max(min(x, y) - 8, 1)
        self.clear("White")
        self.fill_circle(x, y, radius, self.colour)
        angle = math.radians(135 + 270 * self.value)
        self.draw_line(x, y, x + radius * math.cos(angle), y + radius * math.sin(angle), "White", 4)
        self.draw_text(x - 14, y + radius / 2, f"{self.value:.0%}", "White")
        self.present()

    def on_resized(self, width, height):
        self.draw()

    def on_mouse_down(self, x, y, button):
        self.held = True
        self.turn(x, y)

    def on_mouse_move(self, x, y):
        if self.held:
            self.turn(x, y)

    def on_mouse_up(self, x, y, button):
        self.held = False

    def turn(self, x, y):
        angle = math.degrees(math.atan2(y - self.height / 2, x - self.width / 2))
        self.value = min((angle - 135) % 360, 270) / 270


class main_window(neogfx.window):
    def __init__(self):
        super().__init__("neoGFX widgets of Python's own", 480, 420)
        self.said = neogfx.label(self, "Click a counter, or turn a dial")
        row = neogfx.horizontal_layout(self)
        self.ones = counter(row, "Ones")
        self.tens = step_counter(row, "Tens", 10, self.said)
        row = neogfx.horizontal_layout(self)
        self.dials = [dial(row, colour, self.dial_changed) for colour in ("SteelBlue", "Crimson")]

    def dial_changed(self, value):
        self.said.text = f"A dial is at {value:.0%}"

    def on_closed(self):
        print("closed")


def check(window):
    failures = []

    def expect(what, value, wanted):
        if value != wanted:
            failures.append(f"{what}: {value!r}, not {wanted!r}")

    def expect_error(what, kind, function):
        try:
            function()
        except kind:
            return
        except Exception as e:
            failures.append(f"{what}: {type(e).__name__}: {e}")
            return
        failures.append(f"{what}: no {kind.__name__}")

    expect("isinstance", [isinstance(window.tens, c) for c in (counter, neogfx.push_button, neogfx.button, neogfx.widget, neogfx.label)],
           [True, True, True, True, False])
    expect("issubclass", issubclass(step_counter, neogfx.object), True)
    expect("a property of the base's", window.ones.text, "Ones: 0")
    window.ones.on_clicked()
    window.tens.on_clicked()
    window.tens.on_clicked()
    expect("ones", (window.ones.count, window.ones.text), (1, "Ones: 1"))
    expect("tens", (window.tens.count, window.tens.text, window.said.text), (20, "Tens: 20", "Tens went up by 10"))
    window.dials[0].value = 0.5
    expect("a property of the class's own", (window.dials[0].value, window.said.text), (0.5, "A dial is at 50%"))
    expect("equal", (window.ones == window.ones, window.ones == window.tens), (True, False))
    expect("a set and a dict", ({window.ones: 1}[window.ones], len({window.ones, window.tens, window.ones})), (1, 2))

    class ticker(neogfx.timer):
        ticks = 0

        def on_tick(self, seconds):
            self.ticks += 1
            self.sender = neogfx.event_object()

    ticking = ticker(5)
    while ticking.ticks < 3:
        neogfx.process_events(100)
    expect("an event's object", ticking.sender is ticking, True)
    ticking.destroy()
    expect("destroyed", ticking.exists, False)

    class shouting(neogfx.label):
        @property
        def text(self):
            return super().text.upper()

        @text.setter
        def text(self, text):
            neogfx.label.text.__set__(self, text + "!")

        def set_colour(self, colour):
            self.foreground_color = colour

    loud = shouting(window, "quiet")
    expect("a property overridden", loud.text, "QUIET")
    loud.text = "hello"
    expect("a property overridden, set", loud.text, "HELLO!")

    class forgetful(neogfx.label):
        def __init__(self, parent):
            self.text = "too soon"

    class abstract(neogfx.widget):
        pass

    expect_error("super().__init__() not called", RuntimeError, lambda: forgetful(window))
    expect_error("a widget of no kind", TypeError, lambda: abstract(window))
    expect_error("made twice", RuntimeError, lambda: loud.__init__(window, "again"))
    expect_error("a property that cannot be set", AttributeError, lambda: setattr(loud, "width", 5))
    expect_error("no such attribute", AttributeError, lambda: loud.nothing)
    print("\n".join(failures) if failures else "all as expected")
    return len(failures)


window = main_window()
if "--check" in sys.argv:
    neogfx.quit(1 if check(window) else 0)
sys.exit(neogfx.exec())
