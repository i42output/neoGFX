// code_images.hpp
/*
  neoGFX Design Studio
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

#include <neogfx/neogfx.hpp>

#include <set>
#include <string>

#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/gfx/image.hpp>

namespace neogfx::DesignStudio::code_images
{
    // The images of the script editor's toolbar's, and the main toolbar's code, buttons: SVGs, each a resource of its own, rasterised 
    // larger than the largest toolbar icon size (so sharp at any)
    inline image svg_image(char const* aName, char const* aSvg)
    {
        string const uri{ std::string{ ":/neogfx/DesignStudio/default_nel/resources/" } + aName };
        static std::set<std::string> sAdded;
        if (sAdded.insert(uri.to_std_string()).second)
            service<i_resource_manager>().add_resource(uri, aSvg, std::char_traits<char>::length(aSvg));
        return image{ uri };
    }

    // (a hammer)
    inline image build()
    {
        return svg_image("code_build.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M13.5 9.5 L4.5 18.5\" fill=\"none\" stroke=\"#FFCF70\" stroke-width=\"3\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<path d=\"M20.7 10.1 L17.1 13.7 L9.3 5.9 L12.9 2.3 Z\" fill=\"#FFCF70\" stroke=\"#FFCF70\" stroke-width=\"1\" stroke-linejoin=\"round\"/>"
            "</svg>");
    }

    // (crossed)
    inline image cancel_build()
    {
        return svg_image("code_cancel_build.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M13.5 9.5 L4.5 18.5\" fill=\"none\" stroke=\"#FFCF70\" stroke-width=\"3\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<path d=\"M20.7 10.1 L17.1 13.7 L9.3 5.9 L12.9 2.3 Z\" fill=\"#FFCF70\" stroke=\"#FFCF70\" stroke-width=\"1\" stroke-linejoin=\"round\"/>"
            "<path d=\"M14.5 15.5 L20.5 21.5\" fill=\"none\" stroke=\"#F48771\" stroke-width=\"2.5\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<path d=\"M20.5 15.5 L14.5 21.5\" fill=\"none\" stroke=\"#F48771\" stroke-width=\"2.5\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "</svg>");
    }

    // (the Run button's triangle, filled)
    inline image debug()
    {
        return svg_image("script_debug.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M6.5 6 Q6.5 4.5 7.82 5.21 L19.18 11.29 Q20.5 12 19.18 12.71 L7.82 18.79 Q6.5 19.5 6.5 18 Z\" fill=\"#94F591\" stroke=\"#94F591\" stroke-width=\"2\" stroke-linejoin=\"round\"/>"
            "</svg>");
    }

    // (a light green outlined play triangle, its corners slightly rounded)
    inline image run()
    {
        return svg_image("script_run.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M6.5 6 Q6.5 4.5 7.82 5.21 L19.18 11.29 Q20.5 12 19.18 12.71 L7.82 18.79 Q6.5 19.5 6.5 18 Z\" fill=\"none\" stroke=\"#94F591\" stroke-width=\"2\" stroke-linejoin=\"round\"/>"
            "</svg>");
    }

    // (two bars)
    inline image pause()
    {
        return svg_image("code_pause.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M8 5.5 V18.5\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"4\" stroke-linecap=\"round\"/>"
            "<path d=\"M16 5.5 V18.5\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"4\" stroke-linecap=\"round\"/>"
            "</svg>");
    }

    // (a red square)
    inline image stop()
    {
        return svg_image("code_stop.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M6 6 L18 6 L18 18 L6 18 Z\" fill=\"#F48771\" stroke=\"#F48771\" stroke-width=\"2\" stroke-linejoin=\"round\"/>"
            "</svg>");
    }

    // (an arrow down into a statement (a dot))
    inline image step_into()
    {
        return svg_image("script_step_into.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M12 2.5 V13\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<path d=\"M7.5 9 L12 13.5 L16.5 9\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<circle cx=\"12\" cy=\"19\" r=\"2.5\" fill=\"#75BEFF\"/>"
            "</svg>");
    }

    // (an arc over it)
    inline image step_over()
    {
        return svg_image("script_step_over.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M4 13 A8 8 0 0 1 19.5 10\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<path d=\"M20.5 4.5 L19.7 10.4 L14 9.2\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<circle cx=\"12\" cy=\"19\" r=\"2.5\" fill=\"#75BEFF\"/>"
            "</svg>");
    }

    // (an arrow up out of it)
    inline image step_out()
    {
        return svg_image("script_step_out.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M12 14.5 V3\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<path d=\"M7.5 7 L12 2.5 L16.5 7\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<circle cx=\"12\" cy=\"19.5\" r=\"2.5\" fill=\"#75BEFF\"/>"
            "</svg>");
    }
}
