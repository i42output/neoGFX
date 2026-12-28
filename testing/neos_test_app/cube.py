# cube.py
# neoGFX from Python, run by neos: a window, widgets and a spinning 3D cube in a canvas widget.
#
#   neos cube.py
#
# (needs the neoGFX neos runtime plugin: see src/plugin/neos/bindings/README.md)

import math
import sys

import neogfx

FACES = "Crimson, Orange, Gold, SeaGreen, DodgerBlue, MediumOrchid"

window = neogfx.window("neoGFX from Python", 800, 600)

columns = neogfx.horizontal_layout(window)
scene = neogfx.scene(columns)
scene.set_weight(4, 1)
scene.set_camera(0, 1.5, 5)
cube = scene.add_box(1.6, 1.6, 1.6, FACES)

controls = neogfx.group_box(columns, "Cube")
controls.set_weight(1, 1)

neogfx.label(controls, "Speed")
speed = neogfx.slider(controls, 0, 5, 1)
neogfx.label(controls, "Size")
size = neogfx.spin_box(controls, 0.5, 2, 1)
size.set_step(0.1)
spinning = neogfx.check_box(controls, "Spinning", checked=True)
lighting = neogfx.check_box(controls, "Lighting", True)
neogfx.label(controls, "Background")
background = neogfx.drop_list(controls)
for name in ("Black", "MidnightBlue", "DarkSlateGray"):
    background.add_item(name)
background.selected = 0
reset = neogfx.push_button(controls, "Reset")
neogfx.vertical_layout(controls).add_spacer()
status = neogfx.label(controls, "")

angle = 0.0
last = neogfx.time()
frames = 0


def turn():
    scene.set_rotation(cube, angle * 0.6, angle, 0)


timer = neogfx.timer(16)


@timer.tick
def tick(seconds):
    global angle, last, frames
    now = neogfx.time()
    if spin:
        angle = (angle + (now - last) * rate) % (20 * math.pi)
        turn()
    last = now
    frames += 1
    if frames % 30 == 0:
        status.text = f"{math.degrees(angle) % 360:.0f} degrees"


# (kept here as they change, rather than asked of the widgets at each tick)
spin = True
rate = speed.value


@speed.value_changed
def speed_changed(value):
    global rate
    rate = value


@size.value_changed
def size_changed(value):
    scene.set_scale(cube, value, value, value)


@spinning.toggled
def spinning_toggled(checked):
    global spin
    spin = checked


@background.selection_changed
def background_changed(index):
    if index >= 0:
        scene.background_color = ("Black", "MidnightBlue", "DarkSlateGray")[index]


lighting.toggled(scene.set_lighting)


@reset.clicked
def reset_clicked():
    global angle
    angle = 0.0
    speed.value = 1
    size.value = 1
    spinning.checked = True
    turn()


window.closed(lambda: print(f"closed after {frames} ticks"))

sys.exit(neogfx.exec())
