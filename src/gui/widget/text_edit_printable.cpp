// text_edit_printable.cpp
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

#include <neogfx/neogfx.hpp>

#include <neogfx/gui/widget/text_edit_printable.hpp>

namespace neogfx
{
    text_edit_printable::text_edit_printable(text_edit const& aSource, decorator const& aDecorator) :
        iSource{ aSource }, iDecorator{ aDecorator }
    {
    }

    text_edit_printable::~text_edit_printable()
    {
    }

    void text_edit_printable::lay_out(print_layout const& aLayout)
    {
        iLayout = aLayout;
        // (a new copy each time: it's laid out as it's filled; it's in the source's window, but never seen, for the window's metrics)
        iCopy = std::make_unique<text_edit>(const_cast<text_edit&>(iSource).root().as_widget(), frame_style::NoFrame);
        iCopy->hide();
        iCopy->set_read_only(true);
        iCopy->set_padding(neogfx::padding{});
        iCopy->set_page_rect(rect{ point{}, aLayout.area.extents() });
        iSource.make_print_copy(*iCopy, aLayout.scale);
        iPages = iCopy->print_pages(aLayout.area.cy);
    }

    std::uint32_t text_edit_printable::page_count() const
    {
        return static_cast<std::uint32_t>(iPages.size());
    }

    void text_edit_printable::draw_page(i_graphics_context& aGc, std::uint32_t aPage) const
    {
        iCopy->draw_print_page(aGc, iLayout.area.top_left(), iPages.at(aPage));
        if (iDecorator)
            iDecorator(aGc, iLayout, aPage, page_count());
    }
}
