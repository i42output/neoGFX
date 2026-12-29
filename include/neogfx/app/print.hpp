// print.hpp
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

#include <neogfx/app/i_print_service.hpp>
#include <neogfx/gfx/texture.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/gfx/text/font.hpp>

namespace neogfx
{
    // Pages are drawn in the printer's dots. Fonts are made for the screen, so a font for printing is bigger (see font()).
    struct print_layout
    {
        size extents;       // the sheet, in dots
        rect area;          // within its margins
        scalar scale;       // a printer's dots in one of the screen's pixels

        neogfx::font font(neogfx::font const& aScreenFont) const { return aScreenFont.with_size(aScreenFont.size() * scale); }
        dimension from_screen(dimension aPixels) const { return aPixels * scale; }
    };

    print_layout to_print_layout(print_settings const& aSettings);

    // something that can be printed: laid out once for the settings, then its pages (from 0) drawn as often and in whatever order needed
    class i_printable
    {
    public:
        virtual ~i_printable() = default;
    public:
        virtual void lay_out(print_layout const& aLayout) = 0;
        virtual std::uint32_t page_count() const = 0;
        virtual void draw_page(i_graphics_context& aGc, std::uint32_t aPage) const = 0;
    };

    texture make_print_texture(size const& aExtents); // to draw on with the y coordinate going down

    // (both need a window to exist, as that is what provides the graphics hardware)
    texture draw_print_page(i_printable const& aPrintable, print_settings const& aSettings, std::uint32_t aPage); // on white paper; as aPrintable was last laid out
    void print(i_printable& aPrintable, print_settings const& aSettings); // throws i_print_service::print_error
}
