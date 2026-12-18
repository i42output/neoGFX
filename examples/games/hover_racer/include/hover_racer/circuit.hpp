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

#include <hover_racer/hover_racer.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace hover_racer
{
    // water (docks, a river) on the ground beside and under the circuit: an axis aligned rectangle (x, z)
    struct water_area
    {
        scalar minX;
        scalar minZ;
        scalar maxX;
        scalar maxZ;
    };

    // A circuit, as made in Design Studio: a scene (assets/<circuit>.gltf; see hover_racer.dsproj) whose game components
    // (NEOGFX_game: see neogfx/game/scene_components.hpp) say what it is; everything else (the deck, the scenery) is made
    // from it when it is raced. World space as track's (metres, +y up):
    //   "circuit" (the scene's root): "name", "description" and "order" (where it comes in the menu, lowest first)
    //   "control_point": a point the centreline passes through, in the order of their "order"s (a closed loop)
    //   "start_line": where the start/finish line is (the centreline's nearest point to it)
    //   "boost_pad": a boost pad on the deck (at its nearest point on the centreline, and its offset across the deck)
    //   "water": water on the ground (docks, a river): the node's box (a unit box, scaled), from above
    struct circuit
    {
        std::string name;
        std::string description;
        scalar order = 0.0;
        std::vector<vec3> controlPoints;
        vec3 start;
        std::vector<vec3> boostPads;
        std::vector<water_area> water;
    };

    // the circuit in a scene's file (.gltf or .glb); throws std::runtime_error if it can't be read or isn't a circuit
    circuit read_circuit(std::filesystem::path const& aFile);
    // the circuits in a folder's scenes (those that are circuits), in their order; throws std::runtime_error if there are none
    std::vector<circuit> read_circuits(std::filesystem::path const& aFolder);
}
