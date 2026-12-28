-- subclass.lua
-- Widgets of a program's own, made from neoGFX's by deriving from them, from Lua, run by neos:
--
--   neos --plugin neogfx subclass.lua

local counter = neogfx.push_button:subclass("counter")

function counter:init(parent, name)
    neogfx.push_button.init(self, parent, name .. ": 0")
    self.name = name
    self.count = 0
end

-- (a method named on_<event> handles the event)
function counter:on_clicked()
    self.count = self.count + 1
    self.text = self.name .. ": " .. self.count
end

-- a counter that counts in tens
local tens = counter:subclass("tens")

function tens:on_clicked()
    self.count = self.count + 9
    counter.on_clicked(self)
end

-- a widget that draws itself: where the mouse is
local pointer = neogfx.canvas:subclass("pointer")

function pointer:draw(x, y)
    self:clear("White")
    self:fill_circle(x, y, 12, "SeaGreen")
    self:draw_text(8, 8, ("%.0f, %.0f"):format(x, y), "Black")
    self:present()
end

function pointer:on_resized(width, height) self:draw(width / 2, height / 2) end
function pointer:on_mouse_move(x, y) self:draw(x, y) end

local window = neogfx.window("neoGFX widgets of Lua's own", 420, 320)
local one, ten = counter(window, "Ones"), tens(window, "Tens")
pointer(window)
one:on_clicked()
ten:on_clicked()
print(one.text, ten.text, tostring(ten):match("%a+%.%a+"))
neogfx.exec()
print("finished")
