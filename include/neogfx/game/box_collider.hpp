// box_collider.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2018, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <neolib/core/uuid.hpp>
#include <neolib/core/string.hpp>

#include <neogfx/game/i_component_data.hpp>
#include <neogfx/game/gjk.hpp>

namespace neogfx::game
{
    using vertices = neolib::small_vector<vec3f, 6u>;
    using vertices_2d = neolib::small_vector<vec2f, 6u>;

    // a 3D collider's shape (made of its hull)
    enum class collider_shape : std::uint32_t
    {
        Box,        // the box bounding the hull (or untransformedAabb, if set)
        Hull,       // the convex hull of the hull's points (one point and a radius: a sphere; two and a radius: a capsule)
        Cylinder,   // the hull's first two points: its ends' centres (radius: its radius)
        Triangles   // the hull's points, three at a time: a mesh's triangles (its surface)
    };

    // Colliders collide (see collision_detector_3d) when their shapes (transformed by transformation, and by their rigid bodies)
    // overlap (and their masks share no bit). Each shape is made round by radius (except a cylinder): every point within
    // radius of it.
    struct box_collider_3d
    {
        std::uint64_t mask;
        vertices hull;
        std::optional<mat44f> transformation;
        std::optional<aabbf> untransformedAabb;
        std::optional<aabbf> previousAabb;
        std::optional<aabbf> currentAabb;
        std::uint32_t collisionEventId;
        collider_shape shape = collider_shape::Box;
        float radius = 0.0f;
        std::optional<mat44f> currentTransformation;    // (its transformation and its rigid body's, as last updated)
        // (false: under an engine (engine_physics: Jolt, Bullet, PhysX, Box3D), its contacts reported only with a moving body whose
        // contacts are (e.g. paper clips': not with each other, or the ground; with a dropped rifle); fewer to report (PhysX on the
        // GPU: fewer brought back from the GPU, each step); neoGFX's own collision detector reports them all (its physics responds
        // to them))
        bool reportContacts = true;

        struct meta : i_component_data::meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0x55468971, 0xb33e, 0x4e54, 0xa563, { 0xb8, 0x98, 0x3f, 0x22, 0xa, 0xfc } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Box Collider (3D)";
                return sName;
            }
            static std::uint32_t field_count()
            {
                return 11;
            }
            static component_data_field_type field_type(std::uint32_t aFieldIndex)
            {
                switch (aFieldIndex)
                {
                case 0:
                    return component_data_field_type::Uint64;
                case 1:
                    return component_data_field_type::Vec3f | component_data_field_type::Array;
                case 2:
                    return component_data_field_type::Mat44f | component_data_field_type::Optional;
                case 3:
                case 4:
                case 5:
                    return component_data_field_type::Aabbf | component_data_field_type::Optional | component_data_field_type::Internal;
                case 6:
                    return component_data_field_type::Uint32 | component_data_field_type::Internal;
                case 7:
                    return component_data_field_type::Uint32;
                case 8:
                    return component_data_field_type::Float32;
                case 9:
                    return component_data_field_type::Mat44f | component_data_field_type::Optional | component_data_field_type::Internal;
                case 10:
                    return component_data_field_type::Bool;
                default:
                    throw invalid_field_index();
                }
            }
            static const i_string& field_name(std::uint32_t aFieldIndex)
            {
                static const string sFieldNames[] =
                {
                    "Mask",
                    "Hull",
                    "Transformation",
                    "AABB (Untransformed)",
                    "AABB (Previous)",
                    "AABB (Current)",
                    "Collision Event Id",
                    "Shape",
                    "Radius",
                    "Transformation (Current)",
                    "Report Contacts"
                };
                return sFieldNames[aFieldIndex];
            }
        };
    };

    struct box_collider_2d
    {
        std::uint64_t mask;
        vertices_2d hull;
        std::optional<mat44f> transformation;
        std::optional<aabb_2df> untransformedAabb;
        std::optional<aabb_2df> previousAabb;
        std::optional<aabb_2df> currentAabb;
        std::uint32_t collisionEventId;

        struct meta : i_component_data::meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0xc3dcb106, 0xc862, 0x42a7, 0xa07b, { 0x90, 0x7f, 0x7e, 0x47, 0x17, 0x2a } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Box Collider (2D)";
                return sName;
            }
            static std::uint32_t field_count()
            {
                return 7;
            }
            static component_data_field_type field_type(std::uint32_t aFieldIndex)
            {
                switch (aFieldIndex)
                {
                case 0:
                    return component_data_field_type::Uint64;
                case 1:
                    return component_data_field_type::Vec2f | component_data_field_type::Array;
                case 2:
                    return component_data_field_type::Mat44f | component_data_field_type::Optional;
                case 3:
                case 4:
                case 5:
                    return component_data_field_type::Aabb2df | component_data_field_type::Optional | component_data_field_type::Internal;
                case 6:
                    return component_data_field_type::Uint32 | component_data_field_type::Internal;
                default:
                    throw invalid_field_index();
                }
            }
            static const i_string& field_name(std::uint32_t aFieldIndex)
            {
                static const string sFieldNames[] =
                {
                    "Mask",
                    "Hull",
                    "Transformation",
                    "AABB (Untransformed)",
                    "AABB (Previous)",
                    "AABB (Current)",
                    "Collision Event Id"
                };
                return sFieldNames[aFieldIndex];
            }
        };
    };

    // 3D colliders' geometry (in world space, double precision; aTransformation: the collider's current transformation, if any)
    namespace collider_detail
    {
        inline vec3 transform_point(mat44 const& aMatrix, vec3 const& aPoint)
        {
            // column major: aMatrix[column][row]
            return vec3{
                aMatrix[0][0] * aPoint.x + aMatrix[1][0] * aPoint.y + aMatrix[2][0] * aPoint.z + aMatrix[3][0],
                aMatrix[0][1] * aPoint.x + aMatrix[1][1] * aPoint.y + aMatrix[2][1] * aPoint.z + aMatrix[3][1],
                aMatrix[0][2] * aPoint.x + aMatrix[1][2] * aPoint.y + aMatrix[2][2] * aPoint.z + aMatrix[3][2] };
        }

        // a world direction in the collider's space (its transformation's linear part, transposed: support functions transform so)
        inline vec3 to_local_direction(mat44 const& aMatrix, vec3 const& aDirection)
        {
            return vec3{
                aMatrix[0][0] * aDirection.x + aMatrix[0][1] * aDirection.y + aMatrix[0][2] * aDirection.z,
                aMatrix[1][0] * aDirection.x + aMatrix[1][1] * aDirection.y + aMatrix[1][2] * aDirection.z,
                aMatrix[2][0] * aDirection.x + aMatrix[2][1] * aDirection.y + aMatrix[2][2] * aDirection.z };
        }

        inline vec3 unit(vec3 const& aVector)
        {
            auto const length = aVector.magnitude();
            return length > 0.0 ? aVector / length : vec3{};
        }

        // A hull's points' neighbours (the edges of their convex hull, found once), for finding the furthest point each way by
        // climbing (from one point to a neighbour further that way, until none is: on a convex hull, the furthest), not by
        // looking at every point; shared by every collider with the same points (see graph_of).
        struct hull_graph
        {
            std::vector<vec3f> points;                  // (the hull's points, as when found)
            std::vector<std::uint32_t> offsets;         // (point i's neighbours: neighbours[offsets[i]] to neighbours[offsets[i + 1]])
            std::vector<std::uint32_t> neighbours;
            std::uint32_t start = 0u;                   // (a corner of the hull, to climb from)
        };

        // (the hull's faces' corners (outward, anticlockwise), incrementally; none if they are flat (all in a plane), or fewer than 4)
        inline std::vector<std::array<std::uint32_t, 3u>> convex_faces(std::span<vec3f const> aPoints)
        {
            using face = std::array<std::uint32_t, 3u>;
            std::vector<face> result;
            auto const n = static_cast<std::uint32_t>(aPoints.size());
            if (n < 4u)
                return result;
            auto const p = [&](std::uint32_t i) { return aPoints[i].as<scalar>(); };
            vec3 low = p(0u), high = p(0u);
            for (std::uint32_t i = 1u; i < n; ++i)
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    low[a] = std::min(low[a], p(i)[a]);
                    high[a] = std::max(high[a], p(i)[a]);
                }
            auto const size = std::max({ high.x - low.x, high.y - low.y, high.z - low.z });
            if (size <= 0.0)
                return result;
            auto const epsilon = size * 1e-6;
            // (a first tetrahedron: the points furthest apart, and furthest from their line, and from their plane)
            std::uint32_t i0 = 0u;
            for (std::uint32_t i = 1u; i < n; ++i)
                if (p(i).x < p(i0).x)
                    i0 = i;
            std::uint32_t i1 = i0;
            for (std::uint32_t i = 0u; i < n; ++i)
                if ((p(i) - p(i0)).magnitude() > (p(i1) - p(i0)).magnitude())
                    i1 = i;
            auto const line = p(i1) - p(i0);
            if (line.magnitude() <= epsilon)
                return result;
            std::uint32_t i2 = i0;
            double furthest = 0.0;
            for (std::uint32_t i = 0u; i < n; ++i)
                if (auto const d = line.cross(p(i) - p(i0)).magnitude() / line.magnitude(); d > furthest)
                {
                    furthest = d;
                    i2 = i;
                }
            if (furthest <= epsilon)
                return result;
            auto const planeNormal = line.cross(p(i2) - p(i0)).normalized();
            std::uint32_t i3 = i0;
            furthest = 0.0;
            for (std::uint32_t i = 0u; i < n; ++i)
                if (auto const d = std::abs(planeNormal.dot(p(i) - p(i0))); d > furthest)
                {
                    furthest = d;
                    i3 = i;
                }
            if (furthest <= epsilon)
                return result;
            struct facet
            {
                face corners;
                vec3 normal;
                double offset;
                bool alive;
            };
            std::vector<facet> facets;
            auto const inside = (p(i0) + p(i1) + p(i2) + p(i3)) / 4.0;
            auto const add = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c)
            {
                auto normal = (p(b) - p(a)).cross(p(c) - p(a)).normalized();
                face corners{ a, b, c };
                if (normal.dot(inside - p(a)) > 0.0)
                {
                    normal = -normal;
                    std::swap(corners[1], corners[2]);
                }
                facets.push_back(facet{ corners, normal, normal.dot(p(corners[0])), true });
            };
            add(i0, i1, i2);
            add(i0, i1, i3);
            add(i0, i2, i3);
            add(i1, i2, i3);
            std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
            std::vector<std::pair<std::uint32_t, std::uint32_t>> horizon;
            for (std::uint32_t i = 0u; i < n; ++i)
            {
                if (i == i0 || i == i1 || i == i2 || i == i3)
                    continue;
                // (the faces it is outside of; their edges not shared with another of them: the horizon, joined to it)
                edges.clear();
                auto const count = facets.size();
                for (std::size_t f = 0u; f < count; ++f)
                    if (facets[f].alive && facets[f].normal.dot(p(i)) - facets[f].offset > epsilon)
                    {
                        facets[f].alive = false;
                        auto const& c = facets[f].corners;
                        edges.emplace_back(c[0], c[1]);
                        edges.emplace_back(c[1], c[2]);
                        edges.emplace_back(c[2], c[0]);
                    }
                if (edges.empty())
                    continue;
                horizon.clear();
                for (auto const& e : edges)
                    if (std::find(edges.begin(), edges.end(), std::make_pair(e.second, e.first)) == edges.end())
                        horizon.push_back(e);
                for (auto const& e : horizon)
                {
                    auto const normal = (p(e.second) - p(e.first)).cross(p(i) - p(e.first)).normalized();
                    facets.push_back(facet{ face{ e.first, e.second, i }, normal, normal.dot(p(e.first)), true });
                }
            }
            for (auto const& f : facets)
                if (f.alive)
                    result.push_back(f.corners);
            return result;
        }

        // (a graph of a hull's points; none (nullptr) if they are flat, too few to need one, or not a hull (see local_support))
        inline std::shared_ptr<hull_graph const> make_hull_graph(std::span<vec3f const> aPoints)
        {
            constexpr std::size_t Fewest = 16u;     // (fewer: looked at one by one, as quickly)
            if (aPoints.size() < Fewest || aPoints.size() > 0xffffffffull)
                return {};
            auto const faces = convex_faces(aPoints);
            if (faces.empty())
                return {};
            auto const n = aPoints.size();
            std::vector<std::vector<std::uint32_t>> adjacent(n);
            for (auto const& f : faces)
                for (std::uint32_t k = 0u; k < 3u; ++k)
                {
                    adjacent[f[k]].push_back(f[(k + 1u) % 3u]);
                    adjacent[f[(k + 1u) % 3u]].push_back(f[k]);
                }
            auto result = std::make_shared<hull_graph>();
            result->points.assign(aPoints.begin(), aPoints.end());
            result->offsets.reserve(n + 1u);
            for (auto& a : adjacent)
            {
                std::sort(a.begin(), a.end());
                a.erase(std::unique(a.begin(), a.end()), a.end());
                result->offsets.push_back(static_cast<std::uint32_t>(result->neighbours.size()));
                result->neighbours.insert(result->neighbours.end(), a.begin(), a.end());
            }
            result->offsets.push_back(static_cast<std::uint32_t>(result->neighbours.size()));
            result->start = faces[0][0];
            return result;
        }

        // A Hull collider's points' graph (none if they don't need one: see make_hull_graph): made once for the same points (e.g.
        // 10,000 paper clips' six sizes: six), on each thread (no locking); found by where the points are, checked (they're the
        // same points), else by the points.
        inline hull_graph const* graph_of(box_collider_3d const& aCollider)
        {
            if (aCollider.shape != collider_shape::Hull || aCollider.hull.size() < 16u)
                return nullptr;
            struct by_points
            {
                std::size_t hash;
                std::shared_ptr<hull_graph const> graph;
            };
            struct by_place
            {
                std::shared_ptr<hull_graph const> graph;
            };
            thread_local std::vector<by_points> graphs;
            thread_local std::unordered_map<vec3f const*, by_place> places;
            auto const* const data = aCollider.hull.data();
            auto const size = aCollider.hull.size();
            auto const same = [&](hull_graph const* aGraph)
            {
                return aGraph != nullptr ? aGraph->points.size() == size && std::memcmp(aGraph->points.data(), data, size * sizeof(vec3f)) == 0 :
                    false;
            };
            if (auto existing = places.find(data); existing != places.end() && same(existing->second.graph.get()))
                return existing->second.graph.get();
            // (by the points: their bytes hashed (FNV-1a))
            std::size_t hash = 14695981039346656037ull;
            auto const* const bytes = reinterpret_cast<unsigned char const*>(data);
            for (std::size_t i = 0u; i < size * sizeof(vec3f); ++i)
                hash = (hash ^ bytes[i]) * 1099511628211ull;
            std::shared_ptr<hull_graph const> graph;
            for (auto const& g : graphs)
                if (g.hash == hash && same(g.graph.get()))
                {
                    graph = g.graph;
                    break;
                }
            if (graph == nullptr)
            {
                graph = make_hull_graph(std::span<vec3f const>{ data, size });
                if (graph == nullptr)
                    return nullptr;
                // (at most so many different hulls kept: then begun again)
                if (graphs.size() >= 256u)
                {
                    graphs.clear();
                    places.clear();
                }
                graphs.push_back(by_points{ hash, graph });
            }
            if (places.size() >= 65536u)
                places.clear();
            places[data] = by_place{ graph };
            return graph.get();
        }

        // (the furthest of a graph's points one way, climbing from aFrom (left at it, for the next time: e.g. GJK's directions
        // change little from one to the next))
        inline std::uint32_t climb(hull_graph const& aGraph, vec3f const& aDirection, std::uint32_t& aFrom)
        {
            auto const& points = aGraph.points;
            auto current = aFrom < points.size() && aGraph.offsets[aFrom] != aGraph.offsets[aFrom + 1u] ? aFrom : aGraph.start;
            auto best = points[current].dot(aDirection);
            for (;;)
            {
                auto next = current;
                for (auto j = aGraph.offsets[current]; j != aGraph.offsets[current + 1u]; ++j)
                {
                    auto const neighbour = aGraph.neighbours[j];
                    if (auto const d = points[neighbour].dot(aDirection); d > best)
                    {
                        best = d;
                        next = neighbour;
                    }
                }
                if (next == current)
                    break;
                current = next;
            }
            aFrom = current;
            return current;
        }

        // the furthest (local) point in a (local) direction of aCount of the hull's points from aFirst (Box: the hull's box;
        // Triangles: a triangle's points), made round by the radius (aGraph: the hull's graph (see graph_of), if it has one, and
        // aFrom where to climb from)
        inline vec3 local_support(box_collider_3d const& aCollider, std::size_t aFirst, std::size_t aCount, vec3 const& aDirection,
            hull_graph const* aGraph = nullptr, std::uint32_t* aFrom = nullptr)
        {
            vec3 result;
            auto const& hull = aCollider.hull;
            switch (aCollider.shape)
            {
            case collider_shape::Box:
                {
                    auto const box = aCollider.untransformedAabb ? *aCollider.untransformedAabb : to_aabb(hull);
                    result = vec3{ aDirection.x >= 0.0 ? box.max.x : box.min.x, aDirection.y >= 0.0 ? box.max.y : box.min.y, aDirection.z >= 0.0 ? box.max.z : box.min.z };
                }
                break;
            case collider_shape::Cylinder:
                {
                    if (hull.empty())
                        return vec3{};
                    vec3 const a = hull[0].as<scalar>();
                    vec3 const b = hull.size() > 1u ? hull[1].as<scalar>() : a;
                    auto const axis = unit(b - a);
                    auto const along = aDirection.x * (b - a).x + aDirection.y * (b - a).y + aDirection.z * (b - a).z;
                    auto const across = aDirection - axis * (aDirection.x * axis.x + aDirection.y * axis.y + aDirection.z * axis.z);
                    return (along >= 0.0 ? b : a) + unit(across) * static_cast<scalar>(aCollider.radius);
                }
            default:
                {
                    if (aFirst >= hull.size())
                        return vec3{};
                    if (aGraph != nullptr && aFrom != nullptr && aFirst == 0u && aCount >= hull.size())
                    {
                        result = hull[climb(*aGraph, aDirection.as<float>(), *aFrom)].as<scalar>();
                        break;
                    }
                    // (compared in float, as the points are: only the furthest made double)
                    auto const last = std::min(hull.size(), aFirst + aCount);
                    float const dx = static_cast<float>(aDirection.x), dy = static_cast<float>(aDirection.y), dz = static_cast<float>(aDirection.z);
                    auto bestIndex = aFirst;
                    auto best = hull[aFirst].x * dx + hull[aFirst].y * dy + hull[aFirst].z * dz;
                    for (auto i = aFirst + 1u; i < last; ++i)
                        if (auto const d = hull[i].x * dx + hull[i].y * dy + hull[i].z * dz; d > best)
                        {
                            best = d;
                            bestIndex = i;
                        }
                    result = hull[bestIndex].as<scalar>();
                }
                break;
            }
            if (aCollider.radius > 0.0f)
                result = result + unit(aDirection) * static_cast<scalar>(aCollider.radius);
            return result;
        }

        // the furthest world point in a world direction (see local_support)
        inline vec3 support(box_collider_3d const& aCollider, std::optional<mat44> const& aTransformation, std::size_t aFirst, std::size_t aCount, vec3 const& aDirection,
            hull_graph const* aGraph = nullptr, std::uint32_t* aFrom = nullptr)
        {
            if (!aTransformation)
                return local_support(aCollider, aFirst, aCount, aDirection, aGraph, aFrom);
            return transform_point(*aTransformation, local_support(aCollider, aFirst, aCount, to_local_direction(*aTransformation, aDirection), aGraph, aFrom));
        }

        // (a collider's support, climbing its graph if it has one: from where the last one ended)
        struct climber
        {
            box_collider_3d const& collider;
            std::optional<mat44> const& transformation;
            std::size_t first;
            std::size_t count;
            hull_graph const* graph;
            std::uint32_t from;
            climber(box_collider_3d const& aCollider, std::optional<mat44> const& aTransformation, std::size_t aFirst, std::size_t aCount) :
                collider{ aCollider }, transformation{ aTransformation }, first{ aFirst }, count{ aCount },
                graph{ aFirst == 0u && aCount >= aCollider.hull.size() ? graph_of(aCollider) : nullptr }, from{ graph ? graph->start : 0u } {}
            vec3 operator()(vec3 const& aDirection)
            {
                return support(collider, transformation, first, count, aDirection, graph, &from);
            }
        };

        inline aabb support_aabb(box_collider_3d const& aCollider, std::optional<mat44> const& aTransformation, std::size_t aFirst, std::size_t aCount)
        {
            aabb result;
            climber along{ aCollider, aTransformation, aFirst, aCount };
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                vec3 direction{};
                direction[a] = 1.0;
                result.max[a] = along(direction)[a];
                result.min[a] = along(-direction)[a];
            }
            return result;
        }

        inline bool intersects(aabb const& aLeft, aabb const& aRight)
        {
            for (std::uint32_t a = 0u; a < 3u; ++a)
                if (aLeft.min[a] > aRight.max[a] || aLeft.max[a] < aRight.min[a])
                    return false;
            return true;
        }

        // each of a collider's convex parts (a triangle each, for Triangles, else the whole), as (first, count) of its hull
        template <typename Visitor>
        inline bool any_part(box_collider_3d const& aCollider, Visitor const& aVisitor)
        {
            if (aCollider.shape != collider_shape::Triangles)
                return aVisitor(std::size_t{ 0u }, aCollider.hull.size());
            for (std::size_t first = 0u; first + 2u < aCollider.hull.size(); first += 3u)
                if (aVisitor(first, std::size_t{ 3u }))
                    return true;
            return false;
        }
    }

    // a Hull collider's points for a shape given as points (e.g. a mesh's vertices: see scene_graph::mesh_positions), simplified:
    // its farthest point each of 26 ways (along the axes, and between them), about aCentre (e.g. its rigid body's centre)
    inline vertices hull_of(std::span<vec3 const> aPoints, vec3 const& aCentre = vec3{})
    {
        vertices hull;
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                for (int z = -1; z <= 1; ++z)
                {
                    if (x == 0 && y == 0 && z == 0)
                        continue;
                    vec3 const direction{ static_cast<scalar>(x), static_cast<scalar>(y), static_cast<scalar>(z) };
                    std::optional<vec3> farthest;
                    for (auto const& point : aPoints)
                        if (!farthest || point.dot(direction) > farthest->dot(direction))
                            farthest = point;
                    if (!farthest)
                        continue;
                    auto const point = (*farthest - aCentre).as<float>();
                    if (std::find(hull.begin(), hull.end(), point) == hull.end())
                        hull.push_back(point);
                }
        return hull;
    }

    // (as above, its farthest point each of aDirections ways, spread evenly (a Fibonacci sphere): more of them, for a shape whose
    // outline curves or reaches out between the 26 (a loop, a ring, a hook), so that it rests as it looks whichever way up)
    inline vertices hull_of(std::span<vec3 const> aPoints, vec3 const& aCentre, std::uint32_t aDirections)
    {
        vertices hull;
        auto const golden = std::numbers::pi * (3.0 - std::sqrt(5.0));
        for (std::uint32_t i = 0u; i < aDirections; ++i)
        {
            auto const y = aDirections > 1u ? 1.0 - 2.0 * (i + 0.5) / aDirections : 0.0;
            auto const r = std::sqrt(std::max(0.0, 1.0 - y * y));
            vec3 const direction{ std::cos(golden * i) * r, y, std::sin(golden * i) * r };
            std::optional<vec3> farthest;
            for (auto const& point : aPoints)
                if (!farthest || point.dot(direction) > farthest->dot(direction))
                    farthest = point;
            if (!farthest)
                continue;
            auto const point = (*farthest - aCentre).as<float>();
            if (std::find(hull.begin(), hull.end(), point) == hull.end())
                hull.push_back(point);
        }
        return hull;
    }

    // a 3D collider's current transformation (none: identity) in double precision
    inline std::optional<mat44> current_transformation(box_collider_3d const& aCollider)
    {
        return aCollider.currentTransformation ? std::optional<mat44>{ aCollider.currentTransformation->as<scalar>() } : std::nullopt;
    }

    // a 3D collider's (world) bounds: exactly its shape's
    inline aabb collider_aabb(box_collider_3d const& aCollider, std::optional<mat44> const& aTransformation)
    {
        return collider_detail::support_aabb(aCollider, aTransformation, 0u, aCollider.hull.size());
    }

    // do two 3D colliders' shapes overlap (touching counts)? (their masks aren't considered)
    inline bool colliders_overlap(box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation,
        box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation)
    {
        using namespace collider_detail;
        auto const secondBounds = support_aabb(aSecond, aSecondTransformation, 0u, aSecond.hull.size());
        return any_part(aFirst, [&](std::size_t aFirstStart, std::size_t aFirstCount)
        {
            auto const firstBounds = support_aabb(aFirst, aFirstTransformation, aFirstStart, aFirstCount);
            if (!intersects(firstBounds, secondBounds))
                return false;
            return any_part(aSecond, [&](std::size_t aSecondStart, std::size_t aSecondCount)
            {
                auto const partBounds = aSecond.shape == collider_shape::Triangles ? 
                    support_aabb(aSecond, aSecondTransformation, aSecondStart, aSecondCount) : secondBounds;
                if (!intersects(firstBounds, partBounds))
                    return false;
                climber first{ aFirst, aFirstTransformation, aFirstStart, aFirstCount };
                climber second{ aSecond, aSecondTransformation, aSecondStart, aSecondCount };
                return gjk_overlap(
                    [&](vec3 const& aDirection) { return first(aDirection); },
                    [&](vec3 const& aDirection) { return second(aDirection); },
                    (firstBounds.min + firstBounds.max) / 2.0 - (partBounds.min + partBounds.max) / 2.0);
            });
        });
    }

    namespace collider_detail
    {
        // (see colliders_penetration; the colliders' bounds (as collider_aabb) known, or not)
        inline std::optional<shape_penetration> penetration(box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation,
            box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation, aabb const* aFirstBounds, aabb const* aSecondBounds);
    }

    // If two 3D colliders' shapes overlap, how much (see shape_penetration: the first moved along normal by depth separates
    // them)? (a Triangles collider: its triangle most overlapping)
    inline std::optional<shape_penetration> colliders_penetration(box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation,
        box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation)
    {
        return collider_detail::penetration(aFirst, aFirstTransformation, aSecond, aSecondTransformation, nullptr, nullptr);
    }

    // (as above, their bounds (as collider_aabb gives them) known: they aren't worked out again)
    inline std::optional<shape_penetration> colliders_penetration(box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation,
        box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation, aabb const& aFirstBounds, aabb const& aSecondBounds)
    {
        return collider_detail::penetration(aFirst, aFirstTransformation, aSecond, aSecondTransformation, &aFirstBounds, &aSecondBounds);
    }

    inline std::optional<shape_penetration> collider_detail::penetration(box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation,
        box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation, aabb const* aFirstBounds, aabb const* aSecondBounds)
    {
        std::optional<shape_penetration> result;
        auto const secondBounds = aSecondBounds ? *aSecondBounds : support_aabb(aSecond, aSecondTransformation, 0u, aSecond.hull.size());
        any_part(aFirst, [&](std::size_t aFirstStart, std::size_t aFirstCount)
        {
            // (a Triangles collider's part: a triangle, its bounds its own)
            auto const firstBounds = aFirstBounds && aFirst.shape != collider_shape::Triangles ? *aFirstBounds :
                support_aabb(aFirst, aFirstTransformation, aFirstStart, aFirstCount);
            if (!intersects(firstBounds, secondBounds))
                return false;
            any_part(aSecond, [&](std::size_t aSecondStart, std::size_t aSecondCount)
            {
                auto const partBounds = aSecond.shape == collider_shape::Triangles ? 
                    support_aabb(aSecond, aSecondTransformation, aSecondStart, aSecondCount) : secondBounds;
                if (!intersects(firstBounds, partBounds))
                    return false;
                climber first{ aFirst, aFirstTransformation, aFirstStart, aFirstCount };
                climber second{ aSecond, aSecondTransformation, aSecondStart, aSecondCount };
                auto const penetration = gjk_penetration(
                    [&](vec3 const& aDirection) { return first(aDirection); },
                    [&](vec3 const& aDirection) { return second(aDirection); },
                    (firstBounds.min + firstBounds.max) / 2.0 - (partBounds.min + partBounds.max) / 2.0);
                if (penetration && (!result || penetration->depth > result->depth))
                    result = penetration;
                return false;
            });
            return false;
        });
        return result;
    }

    // is a (world) point in (or on) a 3D collider's shape? (a Triangles collider's surface is thin: made round by its radius)
    inline bool collider_contains(box_collider_3d const& aCollider, std::optional<mat44> const& aTransformation, vec3 const& aPoint)
    {
        using namespace collider_detail;
        return any_part(aCollider, [&](std::size_t aStart, std::size_t aCount)
        {
            auto const bounds = support_aabb(aCollider, aTransformation, aStart, aCount);
            if (!intersects(bounds, aabb{ aPoint, aPoint }))
                return false;
            return gjk_overlap(
                [&](vec3 const& aDirection) { return support(aCollider, aTransformation, aStart, aCount, aDirection); },
                [&](vec3 const&) { return aPoint; },
                (bounds.min + bounds.max) / 2.0 - aPoint);
        });
    }
}
