// automation.hpp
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

#pragma once

#include <neogfx/neogfx.hpp>

#include <cstdint>
#include <memory>

namespace neogfx
{
    // A server, on this machine only (127.0.0.1), for driving and inspecting a running app from outside (e.g. by an AI agent, through
    // an MCP bridge): its windows, its widgets (found by path, text, type or id; their geometry, size policies and state), its actions
    // (menus and toolbars: triggered by name), input (mouse and keyboard, injected through the windows' normal event handling) and
    // what it shows (captured as PNG). Built only with the CMake option NEOGFX_AUTOMATION (which defines NEOGFX_AUTOMATION), and
    // off unless an app makes one (e.g. Design Studio, started with --automation).
    //
    // Protocol: JSON, one message per line (CRLF or LF). A request is {"id": <number>, "method": <string>, "params": {...}}; its reply
    // is {"id": <same>, "result": <value>} or {"id": <same>, "error": <string>}. Methods (all coordinates in pixels, relative to the
    // client area of the top-level window that holds them; a widget's "path" is "<window index>:<child index>/<child index>/...", which
    // changes as widgets are added or removed, or its "handle" ("#<hex>", as tree and find give), which lasts while the widget does):
    //   windows                                   the top-level and nested windows
    //   tree     {window?, path?, depth?, all?}   widgets (all: hidden ones too) with geometry, size policy, min/max size and state
    //   find     {text?, type?, id?, window?}     widgets whose text, type or id contains the text given (case ignored)
    //   actions  {}                               the actions in menus and toolbars: text, enabled, checkable, checked
    //   trigger  {action}                         trigger the (first enabled) action whose text is that (case and '&' ignored)
    //   click    {path | x, y, window?, button?, double?, modifiers?}
    //   drag     {from: {path | x, y}, to: {path | x, y}, window?, button?, steps?, interval?, modifiers?}
    //                                             paced (interval ms between steps, default 16), replied to when done
    //   press    {path | x, y, window?, button?, modifiers?}   a button held down (until release)
    //   release  {path? | x?, y?, button?}        where it is now unless given
    //   move     {path | x, y, window?}           (dragging if a button is held)
    //   scroll   {path | x, y, window?, delta, horizontal?, modifiers?}
    //   key      {keys}                           e.g. "Escape", "Ctrl+A", "Shift+F5", "Delete"; sent to the active window
    //   key_down {keys}, key_up {keys}            a key held down (e.g. "Shift" while dragging), and let go
    // While input is injected, and while buttons or keys are held, the mouse and keyboard services report it (the simulated pointer's
    // position, the buttons and keys held, the modifiers) to code that asks them (see mouse::set_simulated_state and
    // keyboard::set_simulated_state). Capture is from what the window shows: Windows (PrintWindow) and X11; not yet Wayland.
    //   type     {text}                           text input to the active window's focused widget
    //   focus    {path}
    //   text     {path, text?}                    a text widget's text (set if text given)
    //   capture  {path? | x, y, cx, cy, window?}  PNG (base64) of a widget, an area or the whole window
    //   wait     {ms}                             reply after letting the app run (layout, render) for that long
    class automation
    {
    public:
        static constexpr std::uint16_t DefaultPort = 47612u;
    public:
        automation(std::uint16_t aPort = DefaultPort);
        ~automation();
    public:
        std::uint16_t port() const;
    private:
        class impl;
        std::unique_ptr<impl> iImpl;
    };
}
