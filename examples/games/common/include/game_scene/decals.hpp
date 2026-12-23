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

#include <cstddef>
#include <string>
#include <vector>

#include <neogfx/gfx/scene_graph.hpp>

#include <game_scene/level.hpp>

namespace neogames::scene
{
    // Decals (e.g. bullet holes, or scorch marks): a pool of nodes (each a mesh: a decal's, facing +z) made once in a scene graph,
    // placed on surfaces in turn, the oldest reused once all have been; those not yet placed are to be hidden (see unused).
    class decals
    {
    public:
        // the pool made: aCount nodes (named aName and a number, from 1), each aMesh, in the scene aScene (its root nodes)
        void make(neogfx::scene_graph::scene_graph_3d& aGraph, neogfx::scene_graph::index aMesh, std::size_t aCount, std::string const& aName,
            neogfx::scene_graph::index aScene);
        // the next placed on a surface (its point and its normal (unit length): just off it, by aOffset), turned aRoll (radians) about
        // its normal
        void place(neogfx::scene_graph::i_scene_graph& aGraph, vec3 const& aPoint, vec3 const& aNormal, scalar aRoll, scalar aOffset = 0.002);
        // all of them, and those not yet placed
        std::vector<neogfx::scene_graph::index> const& nodes() const;
        std::vector<neogfx::scene_graph::index> unused() const;
    private:
        std::vector<neogfx::scene_graph::index> iNodes;
        std::size_t iNext = 0u;
        std::size_t iUsed = 0u;
    };
}
