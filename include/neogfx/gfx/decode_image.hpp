// decode_image.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2015, 2020 Leigh Johnston.  All Rights Reserved.
  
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
#include <vector>

#include <neogfx/core/geometrical.hpp>

namespace neogfx
{
    // A PNG or JPEG image in memory decoded to RGBA pixels; false if it isn't one or can't be decoded. For use on any thread: unlike 
    // neogfx::image it doesn't use the resource manager.
    bool decode_image(void const* aData, std::size_t aSize, std::vector<std::uint8_t>& aPixels, neogfx::size& aExtents);
}
