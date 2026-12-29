// text_edit_printable.hpp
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

#include <functional>
#include <memory>

#include <neogfx/app/print.hpp>
#include <neogfx/gui/widget/text_edit.hpp>

namespace neogfx
{
    // prints what's in a text_edit, laid out for the paper: the text_edit isn't changed, nor how it looks on the screen
    class text_edit_printable : public i_printable
    {
    public:
        // draws what goes around the text (e.g. page numbers); the page is from 0
        using decorator = std::function<void(i_graphics_context& aGc, print_layout const& aLayout, std::uint32_t aPage, std::uint32_t aPageCount)>;
    public:
        explicit text_edit_printable(text_edit const& aSource, decorator const& aDecorator = {}); // the source must be in a window
        ~text_edit_printable();
    public:
        void lay_out(print_layout const& aLayout) override;
        std::uint32_t page_count() const override;
        void draw_page(i_graphics_context& aGc, std::uint32_t aPage) const override;
    private:
        text_edit const& iSource;
        decorator iDecorator;
        print_layout iLayout;
        std::unique_ptr<text_edit> iCopy;
        std::vector<text_edit::print_page> iPages;
    };
}
