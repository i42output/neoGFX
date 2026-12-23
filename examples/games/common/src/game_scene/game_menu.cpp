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

#include <game_scene/game_menu.hpp>

#include <algorithm>
#include <iomanip>
#include <sstream>

#include <neogfx/gfx/graphics_context.hpp>

namespace neogames::scene
{
    using neogfx::point;
    using neogfx::color;

    neogfx::rect menu_item_rect(neogfx::i_graphics_context const& aMeasure, neogfx::rect const& aClient, menu const& aMenu, menu_style const& aStyle,
        std::size_t aItem)
    {
        scalar widest = 0.0;
        for (auto const& item : aMenu.items)
            widest = std::max(widest, aMeasure.text_extent(neogfx::string{ item }, aStyle.row).cx);
        scalar const width = std::max(aStyle.narrowest, widest + aStyle.room);
        return neogfx::rect{ point{ (aClient.width() - width) / 2.0, aClient.height() * aStyle.top + aStyle.spacing * static_cast<scalar>(aItem) },
            neogfx::size{ width, aStyle.height } };
    }

    std::optional<std::size_t> menu_item_at(neogfx::i_graphics_context const& aMeasure, neogfx::rect const& aClient, menu const& aMenu,
        menu_style const& aStyle, neogfx::point const& aPosition)
    {
        for (std::size_t i = 0u; i < aMenu.items.size(); ++i)
        {
            auto const r = menu_item_rect(aMeasure, aClient, aMenu, aStyle, i);
            if (aPosition.x >= r.x && aPosition.x < r.x + r.cx && aPosition.y >= r.y && aPosition.y < r.y + r.cy)
                return i;
        }
        return std::nullopt;
    }

    void paint_menu(neogfx::i_graphics_context& aGc, neogfx::rect const& aClient, menu const& aMenu, menu_style const& aStyle)
    {
        // n.b. game coordinates: y up, origin at the bottom left (the items' rects are client coordinates: flipped)
        scalar const w = aClient.width();
        scalar const h = aClient.height();
        auto centred = [&](std::string const& aText, neogfx::font const& aFont, color const& aColor, scalar aY)
        {
            neogfx::string const label{ aText };
            auto const extents = aGc.text_extent(label, aFont);
            // (the outline fades with the text: a faded label is fainter, not darker)
            aGc.draw_text(point{ (w - extents.cx) / 2.0, aY }, label, aFont, neogfx::text_format{ aColor, neogfx::text_effect{ neogfx::text_effect_type::Outline,
                color::Black.with_alpha(aColor.alpha<scalar>()), 2.0 } });
            return extents;
        };
        aGc.fill_rect(aClient, color::Black.with_alpha(aMenu.dim));
        auto const titleY = h * aStyle.titleAt;
        centred(aMenu.title, aStyle.title, aStyle.accent, titleY);
        if (!aMenu.subtitle.empty())
            centred(aMenu.subtitle, aStyle.small, color::White.with_alpha(0.85), titleY - 20.0);
        for (std::size_t i = 0u; i < aMenu.items.size(); ++i)
        {
            auto const r = menu_item_rect(aGc, aClient, aMenu, aStyle, i);
            neogfx::rect const shown{ point{ r.x, h - r.y - r.cy }, neogfx::size{ r.cx, r.cy } };
            bool const selected = i == aMenu.selected;
            aGc.fill_rect(shown, selected ? aStyle.accent.with_alpha(0.32) : color::Black.with_alpha(0.35));
            if (selected)
                aGc.fill_rect(neogfx::rect{ shown.top_left(), neogfx::size{ 4.0, shown.cy } }, aStyle.accent);
            auto const extents = aGc.text_extent(neogfx::string{ aMenu.items[i] }, aStyle.row);
            centred(aMenu.items[i], aStyle.row, selected ? aStyle.accent : color::White, shown.y + (shown.cy - extents.cy) / 2.0);
        }
        if (!aMenu.hint.empty())
            centred(aMenu.hint, aStyle.small, color::White.with_alpha(0.75), 24.0);
    }

    menu_action navigate(menu& aMenu, bool aUp, bool aDown, bool aLeft, bool aRight, bool aSelect, bool aBack)
    {
        auto const items = aMenu.items.size();
        if (items != 0u)
        {
            if (aUp)
                aMenu.selected = (aMenu.selected + items - 1u) % items;
            if (aDown)
                aMenu.selected = (aMenu.selected + 1u) % items;
        }
        if (aBack)
            return menu_action::Back;
        if (aSelect)
            return menu_action::Select;
        if (aLeft || aRight)
            return aLeft ? menu_action::Previous : menu_action::Next;
        return menu_action::None;
    }

    void paint_text_box(neogfx::i_graphics_context& aGc, neogfx::rect const& aClient, std::vector<std::string> const& aLines, neogfx::font const& aFont)
    {
        scalar width = 0.0;
        for (auto const& line : aLines)
            width = std::max(width, aGc.text_extent(neogfx::string{ line }, aFont).cx);
        scalar const lineHeight = aGc.text_extent(neogfx::string{ "0" }, aFont).cy;
        // (y up)
        scalar const margin = 8.0;
        neogfx::rect const box{ point{ margin, aClient.height() - lineHeight * aLines.size() - margin * 3.0 },
            neogfx::size{ width + margin * 2.0, lineHeight * aLines.size() + margin * 2.0 } };
        aGc.fill_rect(box, color{ 0x00, 0x00, 0x00, 0xB0 });
        scalar y = box.bottom() - margin - lineHeight;
        for (auto const& line : aLines)
        {
            aGc.draw_text(point{ box.x + margin, y }, neogfx::string{ line }, aFont, neogfx::text_format{ color::White });
            y -= lineHeight;
        }
    }

    std::vector<std::string> frame_statistics(scalar aFps, scalar aPotentialFps, scalar aFrameMs, neogfx::rect const& aClient,
        scalar aHorizontalDpi, scalar aVerticalDpi)
    {
        auto const number = [](scalar aValue, int aDecimals)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(aDecimals) << aValue;
            return oss.str();
        };
        return {
            "FPS " + number(aFps, 1) + " (rendering alone: " + number(aPotentialFps, 1) + ")",
            "frame " + number(aFrameMs, 2) + " ms   view " +
                std::to_string(static_cast<int>(aHorizontalDpi / 96.0 * aClient.width())) + " x " +
                std::to_string(static_cast<int>(aVerticalDpi / 96.0 * aClient.height())) + " px" };
    }
}
