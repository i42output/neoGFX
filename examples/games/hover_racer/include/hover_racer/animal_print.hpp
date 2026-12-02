/*
neogfx C++ App/Game Engine - Examples - Games - Hover Racer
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

#include <cstdint>
#include <vector>

namespace hover_racer
{
    enum class animal_print
    {
        Tiger,
        Leopard,
        Giraffe,
        Snake,
        Zebra,
        Cheetah,
        Cow
    };

    struct print_colors
    {
        struct rgb
        {
            std::uint8_t red;
            std::uint8_t green;
            std::uint8_t blue;
        };
        rgb base;       // the coat
        rgb pattern;    // stripes, spots, rosette rims, patch borders, scale outlines
        rgb accent;     // rosette centres, patch tints, scale highlights
    };

    // A procedurally generated animal print, aSize x aSize RGBA pixels (rows top to bottom), that tiles seamlessly.
    std::vector<std::uint8_t> generate_print(animal_print aPrint, print_colors const& aColors, std::uint32_t aSize = 256u, std::uint32_t aSeed = 1u);
    // The pixels (as generate_print) encoded as a PNG file (RGBA, 8 bits per channel; uncompressed deflate blocks).
    std::vector<std::uint8_t> encode_png(std::vector<std::uint8_t> const& aPixels, std::uint32_t aWidth, std::uint32_t aHeight);
}
