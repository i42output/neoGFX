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

#include <cstdint>
#include <optional>
#include <vector>

#include <game_scene/level.hpp>

namespace neogames::scene
{
    // Ways across a level's floor for something of a given size (e.g. walking to where a player clicked, or a monster finding its
    // way round a wall): a grid over the level (cells of aCell metres) of the places on the floor (at aFloor) where it fits, between
    // its colliders, and the shortest way between two of them (A*, then straightened). For levels whose floor is (mostly) flat:
    // what is above the floor by more than aStepHeight blocks the way.
    class navigation
    {
    public:
        navigation(level const& aLevel, scalar aFloor, scalar aRadius, scalar aHeight, scalar aStepHeight, scalar aCell = 0.5);
    public:
        bool walkable(vec3 const& aPoint) const;
        // the way from aFrom to aTo: the points to walk to in turn (aFrom not included; the last is aTo, or the nearest place to it
        // that can be reached); std::nullopt if there is none
        std::optional<std::vector<vec3>> path(vec3 const& aFrom, vec3 const& aTo) const;
        // is the straight line between two points walkable?
        bool direct(vec3 const& aFrom, vec3 const& aTo) const;
    private:
        struct cell { int x; int z; };
        std::optional<cell> cell_of(vec3 const& aPoint) const;
        vec3 centre_of(cell const& aCell, scalar aY) const;
        bool open(int aX, int aZ) const;
        std::optional<cell> nearest_open(cell const& aCell, int aSearch) const;
        bool line(cell const& aFrom, cell const& aTo) const;
    private:
        scalar iFloor;
        scalar iCell;
        scalar iOriginX;
        scalar iOriginZ;
        int iWidth = 0;
        int iDepth = 0;
        std::vector<std::uint8_t> iOpen;
    };
}
