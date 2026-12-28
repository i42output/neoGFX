# script.py
# The Python script embedded in the neos test app: its window, widgets and spinning cube are the app's (see main.cpp)

import neogfx

print("Python: hosted by a neoGFX app:", neogfx.hosted())

window = neogfx.window("Script (Python)", 560, 480)
layout = neogfx.vertical_layout(window)
scene = neogfx.scene(layout)
scene.set_camera(2, 2, 4)
cube = scene.add_box(1.5, 1.5, 1.5, "Crimson, Orange, Gold, SeaGreen, DodgerBlue, MediumOrchid")

row = neogfx.horizontal_layout(layout)
neogfx.label(row, "Speed")
speed = neogfx.slider(row, 0, 5, 1)
reverse = neogfx.push_button(row, "Reverse")
direction = 1


def spin():
    # (the cube is kept turning by neoGFX: there is nothing to do for each frame)
    scene.set_spin(cube, 0.6 * speed.value * direction, speed.value * direction, 0)


@reverse.clicked
def reversed():
    global direction
    direction = -direction
    print("Python: reversed")
    spin()


speed.value_changed(lambda value: spin())
spin()

neogfx.exec()
print("Python: finished")
