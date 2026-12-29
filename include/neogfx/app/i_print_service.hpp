// i_print_service.hpp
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
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <neogfx/core/geometrical.hpp>
#include <neogfx/gfx/color.hpp>

namespace neogfx
{
    // how pages are sent to the printer
    enum class print_method : std::uint32_t
    {
        Images,         // each page as a picture: exactly as neoGFX draws it
        TextAndShapes   // as text, shapes and pictures: sharper, smaller, and text can be selected if it's printed to a PDF file (what
                        // can't be described so, e.g. shader effects, is sent as pictures)
    };

    enum class page_orientation : std::uint32_t
    {
        Portrait,
        Landscape
    };

    enum class print_sides : std::uint32_t
    {
        One,
        TwoLongEdge,
        TwoShortEdge
    };

    // lengths are in millimetres
    struct paper_type
    {
        std::string name;
        size extents; // portrait

        bool operator==(paper_type const&) const = default;
    };

    std::vector<paper_type> const& standard_papers();

    struct printer_info
    {
        std::string id;
        std::string name;
        bool isDefault = false;
        bool color = true;
        bool duplex = false;
        std::vector<paper_type> papers;
    };

    struct print_settings
    {
        std::string title;
        std::string printer;    // a printer's id (empty: the default printer)
        std::string file;       // if not empty: make this PDF file instead of using a printer
        paper_type paper = { "A4", size{ 210.0, 297.0 } };
        page_orientation orientation = page_orientation::Portrait;
        margin margins = margin{ 20.0 };
        print_method method = print_method::TextAndShapes;
        std::uint32_t resolution = 300u; // dots per inch
        std::uint32_t copies = 1u;
        bool color = true;
        print_sides sides = print_sides::One;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> pages; // first and last (from 1) of each range (empty: all of them)

        size page_extents() const // of the sheet as it's read
        {
            return orientation == page_orientation::Portrait ? paper.extents : size{ paper.extents.cy, paper.extents.cx };
        }
        dimension to_dots(dimension aMillimetres) const
        {
            return aMillimetres / 25.4 * resolution;
        }
    };

    // What a page is made of. Coordinates are dots (see print_settings::resolution) from the page's top left, y down.

    struct print_path
    {
        struct segment
        {
            enum type_e : std::uint32_t { Move, Line, Curve, Close } type;
            point p[3]; // Curve: two control points and the end
        };
        std::vector<segment> segments;

        print_path& move_to(point const& p) { segments.push_back({ segment::Move, { p } }); return *this; }
        print_path& line_to(point const& p) { segments.push_back({ segment::Line, { p } }); return *this; }
        print_path& curve_to(point const& c1, point const& c2, point const& p) { segments.push_back({ segment::Curve, { c1, c2, p } }); return *this; }
        print_path& close() { segments.push_back({ segment::Close, {} }); return *this; }
    };

    struct print_gradient
    {
        bool radial = false;
        point from;     // radial: the centre
        point to;       // radial: a point on the edge
        std::vector<std::pair<scalar, color>> stops;
    };

    using print_paint = std::variant<color, print_gradient>;

    struct print_stroke
    {
        print_paint paint;
        dimension width = 1.0;
        std::vector<dimension> dash;
    };

    struct print_glyph
    {
        std::uint32_t index;    // in the font
        point origin;           // on the baseline
        std::u32string text;    // what it stands for, if known
    };

    struct print_glyph_run
    {
        void const* fontData;       // the font file's contents
        std::size_t fontDataSize;
        std::uint32_t fontIndex;    // of the font in a collection
        std::string fontName;
        dimension emSize;           // in dots
        bool emulatedBold = false;
        bool emulatedItalic = false;
        color ink;
        std::vector<print_glyph> glyphs;
    };

    struct print_image
    {
        std::uint32_t width;
        std::uint32_t height;
        std::vector<std::uint8_t> pixels; // red, green, blue, alpha (not premultiplied); the top row first
    };

    class i_print_job
    {
    public:
        virtual ~i_print_job() = default; // (a job that isn't ended is cancelled)
    public:
        virtual void begin_page() = 0;
        virtual void push_clip(rect const& aRect) = 0;
        virtual void pop_clip() = 0;
        virtual void fill(print_path const& aPath, print_paint const& aPaint) = 0;
        virtual void stroke(print_path const& aPath, print_stroke const& aStroke) = 0;
        virtual void draw_glyphs(print_glyph_run const& aRun) = 0;
        virtual void draw_image(rect const& aRect, print_image const& aImage) = 0;
        virtual void end_page() = 0;
        virtual void end() = 0; // sends it
    };

    class i_print_service : public i_service
    {
    public:
        struct print_error : std::runtime_error { print_error(std::string const& aReason) : std::runtime_error{ "neogfx::i_print_service::print_error: " + aReason } {} };
    public:
        virtual ~i_print_service() = default;
    public:
        virtual std::vector<printer_info> printers() const = 0; // (none if there are none or the system can't print)
        virtual std::unique_ptr<i_print_job> start_job(print_settings const& aSettings) = 0;
    public:
        static uuid const& iid() { static uuid const sIid{ 0x3c0e5a71, 0x9d1b, 0x4c56, 0xb1f4, { 0x5e, 0x2a, 0x77, 0xd0, 0x6b, 0x93 } }; return sIid; }
    };

    std::unique_ptr<i_print_job> start_pdf_job(print_settings const& aSettings); // to aSettings.file, on any platform
}
