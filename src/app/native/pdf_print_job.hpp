// pdf_print_job.hpp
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

#include <fstream>
#include <map>
#include <set>

namespace neogfx
{
    class pdf_print_job : public i_print_job
    {
    private:
        struct font_resource
        {
            void const* data;
            std::size_t size;
            std::uint32_t index;
            std::string name;
            std::size_t object;
            std::map<std::uint32_t, std::u32string> glyphs; // those used, and what they stand for
        };
    public:
        pdf_print_job(print_settings const& aSettings, std::string const& aPath);
        ~pdf_print_job();
    public:
        void begin_page() final;
        void push_clip(rect const& aRect) final;
        void pop_clip() final;
        void fill(print_path const& aPath, print_paint const& aPaint) final;
        void stroke(print_path const& aPath, print_stroke const& aStroke) final;
        void draw_glyphs(print_glyph_run const& aRun) final;
        void draw_image(rect const& aRect, print_image const& aImage) final;
        void end_page() final;
        void end() override;
    private:
        std::size_t new_object();
        void write_object(std::size_t aObject, std::string const& aContents);
        void write_stream(std::size_t aObject, std::string const& aDictionary, std::string const& aData);
        void write_font(font_resource const& aFont);
        std::string position(point const& aPoint) const;
        std::string alpha(double aAlpha);
        std::string shading(print_gradient const& aGradient);
        std::string path(print_path const& aPath) const;
        font_resource& font(print_glyph_run const& aRun, std::size_t& aId);
    private:
        print_settings iSettings;
        std::string iPath;
        std::ofstream iFile;
        std::vector<std::size_t> iOffsets; // by object number less 1
        std::size_t iCatalog = 0;
        std::size_t iPages = 0;
        std::vector<std::size_t> iPageObjects;
        std::vector<font_resource> iFonts;
        std::string iContents;
        std::set<std::size_t> iPageFonts;
        std::map<std::string, std::size_t> iPageImages;
        std::map<std::string, std::string> iPageStates;
        std::map<std::string, std::string> iPageShadings;
        double iScale;
        size iExtents; // points
        bool iEnded = false;
    };
}
