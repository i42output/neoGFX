/*
neogfx C++ App/Game Engine - Examples - Games - Common - Scenes
Copyright(C) 2026 Leigh Johnston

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

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <neogfx/core/geometrical.hpp>
#include <neogfx/gfx/color.hpp>
#include <neogfx/gfx/text/font.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>

namespace neogames::scene
{
    using neogfx::scalar;

    // A game's menu, drawn over its view (e.g. its main menu, over a demo; its pause menu; its settings): a title (and a line
    // under it), its items in a column (each as wide as the widest needs), one selected (by the keyboard: see navigate; or by the
    // mouse over it: see menu_item_at), and a hint along the bottom; the view behind it dimmed. What its items are, and what
    // choosing one does, is the game's.
    struct menu
    {
        std::string title;
        std::string subtitle;           // (under its title; none if empty)
        std::vector<std::string> items;
        std::size_t selected = 0u;
        std::string hint;               // (along the bottom; none if empty)
        scalar dim = 0.2;               // (how dark the view behind it is made: 0 .. 1)
    };

    struct menu_style
    {
        neogfx::font title;
        neogfx::font row;
        neogfx::font small;
        neogfx::color accent{ 0xFF, 0x9A, 0x3C };
        scalar narrowest = 320.0;       // (an item's width: at least this; else the widest's, with room either side)
        scalar room = 80.0;
        scalar height = 46.0;           // (an item's)
        scalar spacing = 58.0;          // (from one item to the next)
        scalar top = 0.48;              // (where its first item is: a share of the view's height, from its top)
        scalar titleAt = 0.68;          // (where its title is: a share of the view's height, from its bottom)
    };

    // an item's rect (in client coordinates: y down) in a view's client rect (its text measured with aMeasure), and the item at a
    // point (if any)
    neogfx::rect menu_item_rect(neogfx::i_graphics_context const& aMeasure, neogfx::rect const& aClient, menu const& aMenu, menu_style const& aStyle,
        std::size_t aItem);
    std::optional<std::size_t> menu_item_at(neogfx::i_graphics_context const& aMeasure, neogfx::rect const& aClient, menu const& aMenu,
        menu_style const& aStyle, neogfx::point const& aPosition);
    // the menu drawn (n.b. in game coordinates: y up, its origin at the bottom left of aClient)
    void paint_menu(neogfx::i_graphics_context& aGc, neogfx::rect const& aClient, menu const& aMenu, menu_style const& aStyle);

    // what a key (pressed since the last frame) does to a menu: up and down move its selection (round from one end to the other);
    // the rest are what the game does with its selected item
    enum class menu_action { None, Select, Back, Previous, Next };
    menu_action navigate(menu& aMenu, bool aUp, bool aDown, bool aLeft, bool aRight, bool aSelect, bool aBack);

    // lines of text in a box at the top left of a view (e.g. its statistics: see frame_statistics)
    void paint_text_box(neogfx::i_graphics_context& aGc, neogfx::rect const& aClient, std::vector<std::string> const& aLines, neogfx::font const& aFont);
    // a view's frame rate and times: its window's frames a second (and its rendering's alone), its time between frames (aFrameMs,
    // milliseconds) and its size in pixels (aClient's, at its window's DPI)
    std::vector<std::string> frame_statistics(scalar aFps, scalar aPotentialFps, scalar aFrameMs, neogfx::rect const& aClient,
        scalar aHorizontalDpi, scalar aVerticalDpi);
}
