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
#include <cmath>
#include <numbers>
#include <optional>
#include <span>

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
                return 10;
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
                    "Transformation (Current)"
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

        // the furthest (local) point in a (local) direction of aCount of the hull's points from aFirst (Box: the hull's box;
        // Triangles: a triangle's points), made round by the radius
        inline vec3 local_support(box_collider_3d const& aCollider, std::size_t aFirst, std::size_t aCount, vec3 const& aDirection)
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
        inline vec3 support(box_collider_3d const& aCollider, std::optional<mat44> const& aTransformation, std::size_t aFirst, std::size_t aCount, vec3 const& aDirection)
        {
            if (!aTransformation)
                return local_support(aCollider, aFirst, aCount, aDirection);
            return transform_point(*aTransformation, local_support(aCollider, aFirst, aCount, to_local_direction(*aTransformation, aDirection)));
        }

        inline aabb support_aabb(box_collider_3d const& aCollider, std::optional<mat44> const& aTransformation, std::size_t aFirst, std::size_t aCount)
        {
            aabb result;
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                vec3 direction{};
                direction[a] = 1.0;
                result.max[a] = support(aCollider, aTransformation, aFirst, aCount, direction)[a];
                result.min[a] = support(aCollider, aTransformation, aFirst, aCount, -direction)[a];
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
                return gjk_overlap(
                    [&](vec3 const& aDirection) { return support(aFirst, aFirstTransformation, aFirstStart, aFirstCount, aDirection); },
                    [&](vec3 const& aDirection) { return support(aSecond, aSecondTransformation, aSecondStart, aSecondCount, aDirection); },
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
                auto const penetration = gjk_penetration(
                    [&](vec3 const& aDirection) { return support(aFirst, aFirstTransformation, aFirstStart, aFirstCount, aDirection); },
                    [&](vec3 const& aDirection) { return support(aSecond, aSecondTransformation, aSecondStart, aSecondCount, aDirection); },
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
