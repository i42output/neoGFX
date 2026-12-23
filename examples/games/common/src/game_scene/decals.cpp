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

#include <game_scene/decals.hpp>

#include <algorithm>
#include <cmath>

namespace neogames::scene
{
    namespace sg = neogfx::scene_graph;

    void decals::make(sg::scene_graph_3d& aGraph, sg::index aMesh, std::size_t aCount, std::string const& aName, sg::index aScene)
    {
        for (std::size_t i = 0u; i < aCount; ++i)
        {
            iNodes.push_back(aGraph.add_node(aName + " " + std::to_string(i + 1u), vec3{}, neogfx::vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 },
                sg::invalid_index, aMesh));
            aGraph.scene(aScene).nodes().push_back(iNodes.back());
        }
    }

    void decals::place(sg::i_scene_graph& aGraph, vec3 const& aPoint, vec3 const& aNormal, scalar aRoll, scalar aOffset)
    {
        if (iNodes.empty())
            return;
        auto const up = std::abs(aNormal.y) > 0.9 ? vec3{ 0.0, 0.0, 1.0 } : vec3{ 0.0, 1.0, 0.0 };
        auto const facing = sg::scene_graph_3d::multiply(sg::scene_graph_3d::look_at(aPoint, aPoint - aNormal, up),
            sg::scene_graph_3d::axis_angle(vec3{ 0.0, 0.0, 1.0 }, aRoll));
        aGraph.node(iNodes[iNext]).set_trs(sg::i_node::trs_transform{ aPoint + aNormal * aOffset, facing });
        iNext = (iNext + 1u) % iNodes.size();
        iUsed = std::max(iUsed, iNext == 0u ? iNodes.size() : iNext);
    }

    std::vector<sg::index> const& decals::nodes() const
    {
        return iNodes;
    }

    std::vector<sg::index> decals::unused() const
    {
        return std::vector<sg::index>{ iNodes.begin() + static_cast<std::ptrdiff_t>(iUsed), iNodes.end() };
    }
}
