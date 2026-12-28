-- cube.lua
-- neoGFX from Lua, run by neos:
--
--   neos --plugin neogfx cube.lua

local window = neogfx.window("neoGFX from Lua", 560, 480)
local layout = neogfx.vertical_layout(window)
local scene = neogfx.scene(layout)
scene:set_camera(2, 2, 4)
local cube = scene:add_box(1.5, 1.5, 1.5, "Crimson, Orange, Gold, SeaGreen, DodgerBlue, MediumOrchid")

local row = neogfx.horizontal_layout(layout)
neogfx.label(row, "Speed")
local speed = neogfx.slider(row, 0, 5, 1)
local reverse = neogfx.push_button(row, "Reverse")
local direction = 1

local function spin()
    scene:set_spin(cube, 0.6 * speed.value * direction, speed.value * direction, 0)
end

speed:value_changed(function(value) spin() end)
reverse:clicked(function()
    direction = -direction
    print("reversed")
    spin()
end)
spin()

neogfx.exec()
print("finished")
