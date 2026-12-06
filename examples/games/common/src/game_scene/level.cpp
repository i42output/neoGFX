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

#include <game_scene/level.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include <neogfx/support/file/gfx/gltf.hpp>
#include <neogfx/game/scene_components.hpp>

namespace neogames::scene
{
    namespace sg = neogfx::scene_graph;

    namespace
    {
        constexpr scalar Epsilon = 1e-6;

        vec3 transform_point(neogfx::mat44 const& aMatrix, vec3 const& aPoint)
        {
            // column major: aMatrix[column][row]
            return vec3{
                aMatrix[0][0] * aPoint.x + aMatrix[1][0] * aPoint.y + aMatrix[2][0] * aPoint.z + aMatrix[3][0],
                aMatrix[0][1] * aPoint.x + aMatrix[1][1] * aPoint.y + aMatrix[2][1] * aPoint.z + aMatrix[3][1],
                aMatrix[0][2] * aPoint.x + aMatrix[1][2] * aPoint.y + aMatrix[2][2] * aPoint.z + aMatrix[3][2] };
        }

        vec3 transform_direction(neogfx::mat44 const& aMatrix, vec3 const& aDirection)
        {
            return vec3{
                aMatrix[0][0] * aDirection.x + aMatrix[1][0] * aDirection.y + aMatrix[2][0] * aDirection.z,
                aMatrix[0][1] * aDirection.x + aMatrix[1][1] * aDirection.y + aMatrix[2][1] * aDirection.z,
                aMatrix[0][2] * aDirection.x + aMatrix[1][2] * aDirection.y + aMatrix[2][2] * aDirection.z };
        }

        // the axis aligned (world) box of a local box under a transformation
        box world_box(neogfx::mat44 const& aWorld, vec3 const& aMin, vec3 const& aMax, std::string const& aName)
        {
            box result{ vec3{ std::numeric_limits<scalar>::max(), std::numeric_limits<scalar>::max(), std::numeric_limits<scalar>::max() },
                vec3{ std::numeric_limits<scalar>::lowest(), std::numeric_limits<scalar>::lowest(), std::numeric_limits<scalar>::lowest() }, aName };
            for (int corner = 0; corner < 8; ++corner)
            {
                vec3 const local{ (corner & 1) ? aMax.x : aMin.x, (corner & 2) ? aMax.y : aMin.y, (corner & 4) ? aMax.z : aMin.z };
                auto const world = transform_point(aWorld, local);
                for (std::uint32_t a = 0; a < 3; ++a)
                {
                    result.min[a] = std::min(result.min[a], world[a]);
                    result.max[a] = std::max(result.max[a], world[a]);
                }
            }
            return result;
        }

        // the local bounds of a node's mesh (its primitives' POSITION accessors' min and max)
        std::optional<std::pair<vec3, vec3>> mesh_bounds(sg::i_scene_graph const& aGraph, sg::index aMesh)
        {
            if (aMesh >= aGraph.mesh_count())
                return {};
            std::optional<std::pair<vec3, vec3>> result;
            auto const& mesh = aGraph.mesh(aMesh);
            for (std::uint32_t p = 0; p < mesh.primitive_count(); ++p)
            {
                auto const& attributes = mesh.primitive(p).attributes();
                if (!attributes.has_attribute(sg::vertex_attribute::POSITION))
                    continue;
                auto const accessorIndex = attributes.attribute(sg::vertex_attribute::POSITION);
                if (accessorIndex >= aGraph.accessor_count())
                    continue;
                auto const& accessor = aGraph.accessor(accessorIndex);
                if (accessor.min().size() < 3u || accessor.max().size() < 3u)
                    continue;
                vec3 const min{ accessor.min()[0], accessor.min()[1], accessor.min()[2] };
                vec3 const max{ accessor.max()[0], accessor.max()[1], accessor.max()[2] };
                if (!result)
                    result.emplace(min, max);
                else
                    for (std::uint32_t a = 0; a < 3; ++a)
                    {
                        result->first[a] = std::min(result->first[a], min[a]);
                        result->second[a] = std::max(result->second[a], max[a]);
                    }
            }
            return result;
        }

        std::string node_name(sg::i_node const& aNode)
        {
            return aNode.name().has_value() ? aNode.name().value().to_std_string() : std::string{};
        }
    }

    bool box::contains(vec3 const& aPoint) const
    {
        return aPoint.x >= min.x && aPoint.x <= max.x && aPoint.y >= min.y && aPoint.y <= max.y && aPoint.z >= min.z && aPoint.z <= max.z;
    }

    bool box::intersects(box const& aOther) const
    {
        // (touching isn't intersecting: something standing on a floor is clear of it)
        return min.x < aOther.max.x - Epsilon && max.x > aOther.min.x + Epsilon &&
            min.y < aOther.max.y - Epsilon && max.y > aOther.min.y + Epsilon &&
            min.z < aOther.max.z - Epsilon && max.z > aOther.min.z + Epsilon;
    }

    level::level(std::string const& aUri) :
        iUri{ aUri }
    {
        try
        {
            neogfx::file::gltf file{ aUri };
            iModel = file.shared_model();
            iWarnings = file.warnings();
        }
        catch (std::exception const& e)
        {
            throw load_error{ "neogames::scene::level: cannot load '" + aUri + "': " + e.what() };
        }
        build();
    }

    level::level(std::shared_ptr<sg::scene_graph_model> aModel) :
        iModel{ std::move(aModel) }
    {
        build();
    }

    sg::scene_graph_model const& level::model() const
    {
        return *iModel;
    }

    std::string const& level::uri() const
    {
        return iUri;
    }

    std::shared_ptr<sg::scene_graph_model> const& level::shared_model() const
    {
        return iModel;
    }

    std::vector<std::string> const& level::warnings() const
    {
        return iWarnings;
    }

    std::vector<box> const& level::solids() const
    {
        return iSolids;
    }

    std::vector<spawn_point> level::spawn_points(std::string_view aTeam) const
    {
        std::vector<spawn_point> result;
        for (auto const& s : iSpawnPoints)
            if (aTeam.empty() || s.team.empty() || s.team == aTeam)
                result.push_back(s);
        return result;
    }

    box const& level::bounds() const
    {
        return iBounds;
    }

    void level::build()
    {
        iSolids.clear();
        iSpawnPoints.clear();
        auto const& graph = *iModel;
        auto const scene = graph.active_scene();
        if (scene == sg::invalid_index)
        {
            iWarnings.push_back("the level has no scene");
            return;
        }
        auto const world = sg::world_transformations(graph, scene);
        for (sg::index n = 0u; n < graph.node_count() && n < world.size(); ++n)
        {
            if (!world[n])
                continue;
            auto const& node = graph.node(n);
            for (auto const& component : neogfx::game::scene_components(node))
            {
                if (component.name() == "collider")
                {
                    auto const extents = component.numbers("extents");
                    if (extents.size() == 3u)
                    {
                        vec3 const half{ extents[0] / 2.0, extents[1] / 2.0, extents[2] / 2.0 };
                        iSolids.push_back(world_box(*world[n], -half, half, node_name(node)));
                    }
                    else if (auto const bounds = node.has_mesh() ? mesh_bounds(graph, node.mesh()) : std::nullopt)
                        iSolids.push_back(world_box(*world[n], bounds->first, bounds->second, node_name(node)));
                    else
                        iWarnings.push_back("collider '" + node_name(node) + "' has neither a mesh nor extents (ignored)");
                }
                else if (component.name() == "spawn_point")
                {
                    auto const& w = *world[n];
                    auto const forward = transform_direction(w, vec3{ 0.0, 0.0, -1.0 });
                    iSpawnPoints.push_back(spawn_point{ vec3{ w[3][0], w[3][1], w[3][2] }, std::atan2(-forward.x, -forward.z), component.text("team") });
                }
            }
        }
        if (iSolids.empty())
            iBounds = box{};
        else
        {
            iBounds = iSolids.front();
            for (auto const& s : iSolids)
                for (std::uint32_t a = 0; a < 3; ++a)
                {
                    iBounds.min[a] = std::min(iBounds.min[a], s.min[a]);
                    iBounds.max[a] = std::max(iBounds.max[a], s.max[a]);
                }
            iBounds.node.clear();
        }
    }

    std::optional<ray_hit> level::raycast(vec3 const& aOrigin, vec3 const& aDirection, scalar aMaxDistance) const
    {
        auto const length = aDirection.magnitude();
        if (length < Epsilon)
            return {};
        auto const direction = aDirection / length;
        std::optional<ray_hit> nearest;
        for (std::size_t i = 0; i < iSolids.size(); ++i)
        {
            auto const& s = iSolids[i];
            // slabs
            scalar tNear = 0.0;
            scalar tFar = aMaxDistance;
            std::uint32_t nearAxis = 3;
            scalar nearSign = 0.0;
            bool missed = false;
            for (std::uint32_t a = 0; a < 3 && !missed; ++a)
            {
                if (std::abs(direction[a]) < Epsilon)
                {
                    if (aOrigin[a] < s.min[a] || aOrigin[a] > s.max[a])
                        missed = true;
                    continue;
                }
                auto t1 = (s.min[a] - aOrigin[a]) / direction[a];
                auto t2 = (s.max[a] - aOrigin[a]) / direction[a];
                scalar sign = -1.0;
                if (t1 > t2)
                {
                    std::swap(t1, t2);
                    sign = 1.0;
                }
                if (t1 > tNear)
                {
                    tNear = t1;
                    nearAxis = a;
                    nearSign = sign;
                }
                tFar = std::min(tFar, t2);
                if (tNear > tFar)
                    missed = true;
            }
            // (a ray starting inside a solid hits it at once)
            if (missed || (nearest && tNear >= nearest->distance))
                continue;
            vec3 normal{};
            if (nearAxis < 3)
                normal[nearAxis] = nearSign;
            nearest = ray_hit{ tNear, aOrigin + direction * tNear, normal, i };
        }
        return nearest;
    }

    bool level::clear(box const& aBox) const
    {
        return std::none_of(iSolids.begin(), iSolids.end(), [&](box const& s) { return s.intersects(aBox); });
    }

    box level::body(vec3 const& aFeet, scalar aRadius, scalar aHeight)
    {
        return box{ vec3{ aFeet.x - aRadius, aFeet.y, aFeet.z - aRadius }, vec3{ aFeet.x + aRadius, aFeet.y + aHeight, aFeet.z + aRadius }, {} };
    }

    vec3 level::move(vec3 const& aFeet, vec3 const& aDelta, scalar aRadius, scalar aHeight, scalar aStepHeight, bool& aGrounded) const
    {
        aGrounded = false;
        // in steps no larger than the body, so nothing is tunnelled through
        auto const length = aDelta.magnitude();
        auto const steps = std::max(1, static_cast<int>(std::ceil(length / std::max(aRadius * 0.5, 0.05))));
        auto const step = aDelta / static_cast<scalar>(steps);
        auto position = aFeet;
        for (int i = 0; i < steps; ++i)
        {
            // vertical: stop on landing (or on hitting a ceiling)
            {
                auto candidate = position;
                candidate.y += step.y;
                if (clear(body(candidate, aRadius, aHeight)))
                    position = candidate;
                else
                {
                    if (step.y < 0.0)
                    {
                        aGrounded = true;
                        // settle onto the surface hit
                        scalar top = position.y + step.y;
                        auto const probe = body(candidate, aRadius, aHeight);
                        for (auto const& s : iSolids)
                            if (s.intersects(probe))
                                top = std::max(top, s.max.y);
                        auto settled = position;
                        settled.y = top;
                        if (clear(body(settled, aRadius, aHeight)))
                            position = settled;
                    }
                }
            }
            // horizontal, each axis, stepping up low obstacles
            for (std::uint32_t a : { 0u, 2u })
            {
                if (std::abs(step[a]) < Epsilon)
                    continue;
                auto candidate = position;
                candidate[a] += step[a];
                if (clear(body(candidate, aRadius, aHeight)))
                {
                    position = candidate;
                    continue;
                }
                if (aStepHeight > 0.0)
                {
                    auto stepped = candidate;
                    stepped.y += aStepHeight;
                    auto raised = position;
                    raised.y += aStepHeight;
                    if (clear(body(raised, aRadius, aHeight)) && clear(body(stepped, aRadius, aHeight)))
                    {
                        // then down onto what was stepped on
                        scalar top = position.y;
                        auto const probe = body(candidate, aRadius, aHeight);
                        for (auto const& s : iSolids)
                            if (s.intersects(probe))
                                top = std::max(top, s.max.y);
                        stepped.y = top;
                        if (top - position.y <= aStepHeight + Epsilon && clear(body(stepped, aRadius, aHeight)))
                            position = stepped;
                    }
                }
            }
        }
        // standing on something?
        if (!aGrounded)
        {
            auto probe = position;
            probe.y -= 0.02;
            aGrounded = !clear(body(probe, aRadius, aHeight));
        }
        return position;
    }
}
