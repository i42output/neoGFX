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
#include <neogfx/game/gjk.hpp>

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

        std::string node_name(sg::i_node const& aNode)
        {
            return aNode.name().has_value() ? aNode.name().value().to_std_string() : std::string{};
        }

        scalar dot3(vec3 const& aLeft, vec3 const& aRight)
        {
            return aLeft.x * aRight.x + aLeft.y * aRight.y + aLeft.z * aRight.z;
        }

        vec3 cross3(vec3 const& aLeft, vec3 const& aRight)
        {
            return vec3{ aLeft.y * aRight.z - aLeft.z * aRight.y, aLeft.z * aRight.x - aLeft.x * aRight.z, aLeft.x * aRight.y - aLeft.y * aRight.x };
        }

        vec3 unit(vec3 const& aVector)
        {
            auto const length = aVector.magnitude();
            return length > 0.0 ? aVector / length : vec3{};
        }

        // the furthest of some points in a direction
        vec3 furthest(vec3 const* aPoints, std::size_t aCount, vec3 const& aDirection)
        {
            auto result = aPoints[0];
            auto best = dot3(result, aDirection);
            for (std::size_t i = 1u; i < aCount; ++i)
                if (auto const d = dot3(aPoints[i], aDirection); d > best)
                {
                    best = d;
                    result = aPoints[i];
                }
            return result;
        }

        // a convex shape's furthest point in a direction (its support function)
        vec3 support(shape const& aShape, vec3 const& aDirection)
        {
            switch (aShape.type)
            {
            case shape::kind::Box:
                {
                    auto result = aShape.centre;
                    for (auto const& axis : aShape.axes)
                        result = dot3(aDirection, axis) >= 0.0 ? result + axis : result - axis;
                    return result;
                }
            case shape::kind::Sphere:
                return aShape.centre + unit(aDirection) * aShape.radius;
            case shape::kind::Capsule:
                {
                    auto const& half = aShape.axes[1];
                    return aShape.centre + (dot3(aDirection, half) >= 0.0 ? half : -half) + unit(aDirection) * aShape.radius;
                }
            case shape::kind::Cylinder:
                {
                    auto const& half = aShape.axes[1];
                    auto const axis = unit(half);
                    auto const radial = aDirection - axis * dot3(aDirection, axis);
                    return aShape.centre + (dot3(aDirection, half) >= 0.0 ? half : -half) + unit(radial) * aShape.radius;
                }
            default:
                return aShape.points.empty() ? aShape.centre : furthest(aShape.points.data(), aShape.points.size(), aDirection);
            }
        }

        vec3 support(box const& aBox, vec3 const& aDirection)
        {
            return vec3{ aDirection.x >= 0.0 ? aBox.max.x : aBox.min.x, aDirection.y >= 0.0 ? aBox.max.y : aBox.min.y, aDirection.z >= 0.0 ? aBox.max.z : aBox.min.z };
        }

        // does a shape overlap a box?
        bool overlaps(shape const& aShape, box const& aBox)
        {
            auto const boxSupport = [&](vec3 const& aDirection) { return support(aBox, aDirection); };
            auto const boxCentre = (aBox.min + aBox.max) / 2.0;
            switch (aShape.type)
            {
            case shape::kind::HalfSpace:
            case shape::kind::Slab:
                {
                    scalar nearest = std::numeric_limits<scalar>::max();
                    scalar furthestSide = std::numeric_limits<scalar>::lowest();
                    for (int corner = 0; corner < 8; ++corner)
                    {
                        vec3 const point{ (corner & 1) ? aBox.max.x : aBox.min.x, (corner & 2) ? aBox.max.y : aBox.min.y, (corner & 4) ? aBox.max.z : aBox.min.z };
                        auto const distance = dot3(point - aShape.centre, aShape.normal);
                        nearest = std::min(nearest, distance);
                        furthestSide = std::max(furthestSide, distance);
                    }
                    return aShape.type == shape::kind::HalfSpace ? nearest < 0.0 : nearest < 0.0 && furthestSide > 0.0;
                }
            case shape::kind::Triangles:
                for (std::size_t t = 0u; t + 2u < aShape.triangles.size(); t += 3u)
                {
                    auto const* triangle = &aShape.triangles[t];
                    bool outside = false;
                    for (std::uint32_t a = 0u; a < 3u && !outside; ++a)
                        outside = std::min({ triangle[0][a], triangle[1][a], triangle[2][a] }) >= aBox.max[a] ||
                            std::max({ triangle[0][a], triangle[1][a], triangle[2][a] }) <= aBox.min[a];
                    if (!outside && neogfx::game::gjk_overlap([&](vec3 const& aDirection) { return furthest(triangle, 3u, aDirection); }, boxSupport, triangle[0] - boxCentre))
                        return true;
                }
                return false;
            default:
                return neogfx::game::gjk_overlap([&](vec3 const& aDirection) { return support(aShape, aDirection); }, boxSupport, aShape.centre - boxCentre);
            }
        }

        struct shape_hit
        {
            scalar distance;
            vec3 normal;
        };

        // a ray (aDirection unit length) and a triangle (Moller-Trumbore); the normal faces the ray
        std::optional<shape_hit> ray_triangle(vec3 const& aOrigin, vec3 const& aDirection, vec3 const* aTriangle)
        {
            auto const e1 = aTriangle[1] - aTriangle[0];
            auto const e2 = aTriangle[2] - aTriangle[0];
            auto const p = cross3(aDirection, e2);
            auto const determinant = dot3(e1, p);
            if (std::abs(determinant) < 1e-12)
                return {};
            auto const s = aOrigin - aTriangle[0];
            auto const u = dot3(s, p) / determinant;
            if (u < 0.0 || u > 1.0)
                return {};
            auto const q = cross3(s, e1);
            auto const v = dot3(aDirection, q) / determinant;
            if (v < 0.0 || u + v > 1.0)
                return {};
            auto const t = dot3(e2, q) / determinant;
            if (t < 0.0)
                return {};
            auto normal = unit(cross3(e1, e2));
            if (dot3(normal, aDirection) > 0.0)
                normal = -normal;
            return shape_hit{ t, normal };
        }

        // the nearest point of a segment (aCentre +/- aHalf) to a point
        vec3 nearest_on_segment(vec3 const& aCentre, vec3 const& aHalf, vec3 const& aPoint)
        {
            auto const lengthSquared = dot3(aHalf, aHalf);
            if (lengthSquared < 1e-20)
                return aCentre;
            auto const t = std::clamp(dot3(aPoint - aCentre, aHalf) / lengthSquared, -1.0, 1.0);
            return aCentre + aHalf * t;
        }

        // a ray (aDirection unit length) and a shape: where it enters it (0 if it starts inside it, with no normal)
        std::optional<shape_hit> ray_shape(vec3 const& aOrigin, vec3 const& aDirection, shape const& aShape)
        {
            switch (aShape.type)
            {
            case shape::kind::Box:
                {
                    // (in the box's space, where it is the cube [-1, 1]: its axes' inverse)
                    auto const& a0 = aShape.axes[0];
                    auto const& a1 = aShape.axes[1];
                    auto const& a2 = aShape.axes[2];
                    std::array<vec3, 3> const rows{ cross3(a1, a2), cross3(a2, a0), cross3(a0, a1) };
                    auto const determinant = dot3(a0, rows[0]);
                    if (std::abs(determinant) < 1e-20)
                        return {};
                    vec3 origin, direction;
                    for (std::uint32_t r = 0u; r < 3u; ++r)
                    {
                        origin[r] = dot3(rows[r], aOrigin - aShape.centre) / determinant;
                        direction[r] = dot3(rows[r], aDirection) / determinant;
                    }
                    if (std::abs(origin.x) <= 1.0 && std::abs(origin.y) <= 1.0 && std::abs(origin.z) <= 1.0)
                        return shape_hit{ 0.0, vec3{} };
                    scalar tNear = std::numeric_limits<scalar>::lowest();
                    scalar tFar = std::numeric_limits<scalar>::max();
                    std::uint32_t nearAxis = 0u;
                    scalar nearSign = 0.0;
                    for (std::uint32_t r = 0u; r < 3u; ++r)
                    {
                        if (std::abs(direction[r]) < 1e-12)
                        {
                            if (std::abs(origin[r]) > 1.0)
                                return {};
                            continue;
                        }
                        auto t1 = (-1.0 - origin[r]) / direction[r];
                        auto t2 = (1.0 - origin[r]) / direction[r];
                        scalar sign = -1.0;
                        if (t1 > t2)
                        {
                            std::swap(t1, t2);
                            sign = 1.0;
                        }
                        if (t1 > tNear)
                        {
                            tNear = t1;
                            nearAxis = r;
                            nearSign = sign;
                        }
                        tFar = std::min(tFar, t2);
                    }
                    if (tNear > tFar || tNear < 0.0)
                        return {};
                    // (the face's normal: across its two edges, away from the centre)
                    auto normal = unit(rows[nearAxis]);
                    if (dot3(normal, aShape.axes[nearAxis]) * nearSign < 0.0)
                        normal = -normal;
                    return shape_hit{ tNear, normal };
                }
            case shape::kind::Sphere:
                {
                    auto const oc = aOrigin - aShape.centre;
                    auto const c = dot3(oc, oc) - aShape.radius * aShape.radius;
                    if (c <= 0.0)
                        return shape_hit{ 0.0, vec3{} };
                    auto const b = dot3(oc, aDirection);
                    auto const h = b * b - c;
                    if (h < 0.0 || b > 0.0)
                        return {};
                    auto const t = -b - std::sqrt(h);
                    return shape_hit{ t, unit(oc + aDirection * t) };
                }
            case shape::kind::Capsule:
                {
                    if ((aOrigin - nearest_on_segment(aShape.centre, aShape.axes[1], aOrigin)).magnitude() <= aShape.radius)
                        return shape_hit{ 0.0, vec3{} };
                    // (the side: an infinite cylinder, within the ends; else the ends' spheres)
                    auto const pa = aShape.centre - aShape.axes[1];
                    auto const ba = aShape.axes[1] * 2.0;
                    auto const oa = aOrigin - pa;
                    auto const baba = dot3(ba, ba);
                    auto const bard = dot3(ba, aDirection);
                    auto const baoa = dot3(ba, oa);
                    auto const a = baba - bard * bard;
                    std::optional<scalar> hit;
                    if (a > 1e-12)
                    {
                        auto const b = baba * dot3(aDirection, oa) - baoa * bard;
                        auto const c = baba * dot3(oa, oa) - baoa * baoa - aShape.radius * aShape.radius * baba;
                        auto const h = b * b - a * c;
                        if (h >= 0.0)
                        {
                            auto const t = (-b - std::sqrt(h)) / a;
                            auto const y = baoa + t * bard;
                            if (t >= 0.0 && y > 0.0 && y < baba)
                                hit = t;
                        }
                    }
                    if (!hit)
                        for (auto const& end : { pa, pa + ba })
                        {
                            auto const oc = aOrigin - end;
                            auto const b = dot3(oc, aDirection);
                            auto const h = b * b - (dot3(oc, oc) - aShape.radius * aShape.radius);
                            if (h >= 0.0)
                            {
                                auto const t = -b - std::sqrt(h);
                                if (t >= 0.0 && (!hit || t < *hit))
                                    hit = t;
                            }
                        }
                    if (!hit)
                        return {};
                    auto const point = aOrigin + aDirection * *hit;
                    return shape_hit{ *hit, unit(point - nearest_on_segment(aShape.centre, aShape.axes[1], point)) };
                }
            case shape::kind::Cylinder:
                {
                    auto const axis = unit(aShape.axes[1]);
                    auto const halfHeight = aShape.axes[1].magnitude();
                    auto const local = aOrigin - aShape.centre;
                    auto const along = dot3(local, axis);
                    auto const radialOrigin = local - axis * along;
                    if (std::abs(along) <= halfHeight && radialOrigin.magnitude() <= aShape.radius)
                        return shape_hit{ 0.0, vec3{} };
                    std::optional<shape_hit> hit;
                    auto const consider = [&](scalar aT, vec3 const& aNormal)
                    {
                        if (aT >= 0.0 && (!hit || aT < hit->distance))
                            hit = shape_hit{ aT, aNormal };
                    };
                    // (the side)
                    auto const directionAlong = dot3(aDirection, axis);
                    auto const radialDirection = aDirection - axis * directionAlong;
                    auto const a = dot3(radialDirection, radialDirection);
                    if (a > 1e-12)
                    {
                        auto const b = dot3(radialOrigin, radialDirection);
                        auto const c = dot3(radialOrigin, radialOrigin) - aShape.radius * aShape.radius;
                        auto const h = b * b - a * c;
                        if (h >= 0.0)
                        {
                            auto const t = (-b - std::sqrt(h)) / a;
                            if (std::abs(along + directionAlong * t) <= halfHeight)
                                consider(t, unit(radialOrigin + radialDirection * t));
                        }
                    }
                    // (the ends)
                    if (std::abs(directionAlong) > 1e-12)
                        for (scalar const side : { -1.0, 1.0 })
                        {
                            auto const t = (side * halfHeight - along) / directionAlong;
                            if ((radialOrigin + radialDirection * t).magnitude() <= aShape.radius)
                                consider(t, axis * side);
                        }
                    return hit;
                }
            case shape::kind::HalfSpace:
            case shape::kind::Slab:
                {
                    auto const distance = dot3(aOrigin - aShape.centre, aShape.normal);
                    if (aShape.type == shape::kind::HalfSpace && distance < 0.0)
                        return shape_hit{ 0.0, vec3{} };
                    auto const rate = dot3(aDirection, aShape.normal);
                    if (std::abs(rate) < 1e-12 || distance * rate >= 0.0)
                        return {};
                    return shape_hit{ -distance / rate, distance > 0.0 ? aShape.normal : -aShape.normal };
                }
            default:
                {
                    if (aShape.type == shape::kind::Convex && !aShape.points.empty() &&
                        neogfx::game::gjk_overlap([&](vec3 const& aD) { return support(aShape, aD); }, [&](vec3 const&) { return aOrigin; }, aShape.centre - aOrigin))
                        return shape_hit{ 0.0, vec3{} };
                    std::optional<shape_hit> nearest;
                    for (std::size_t t = 0u; t + 2u < aShape.triangles.size(); t += 3u)
                        if (auto const hit = ray_triangle(aOrigin, aDirection, &aShape.triangles[t]); hit && (!nearest || hit->distance < nearest->distance))
                            nearest = hit;
                    return nearest;
                }
            }
        }

        // a transformation's scale along one of its axes (the length of its column)
        scalar axis_scale(neogfx::mat44 const& aMatrix, std::uint32_t aAxis)
        {
            return vec3{ aMatrix[aAxis][0], aMatrix[aAxis][1], aMatrix[aAxis][2] }.magnitude();
        }

        // a local box, transformed (turned (and scaled) with it)
        shape box_shape(neogfx::mat44 const& aWorld, vec3 const& aMin, vec3 const& aMax)
        {
            shape result;
            result.type = shape::kind::Box;
            result.centre = transform_point(aWorld, (aMin + aMax) / 2.0);
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                vec3 half{};
                half[a] = (aMax[a] - aMin[a]) / 2.0;
                result.axes[a] = transform_direction(aWorld, half);
            }
            return result;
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
            // (its physics extensions' colliders as "collider" components: see neogfx::game::apply_physics_colliders)
            neogfx::game::apply_physics_colliders(*iModel, file.extensions());
            // (with the models it refers to (by "model" components): see neogfx::game::model_component)
            neogfx::game::resolve_model_references(*iModel, std::filesystem::path{ aUri }.parent_path(), &iWarnings);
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

    std::vector<shape> const& level::shapes() const
    {
        return iShapes;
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
        iShapes.clear();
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
                    auto const name = node_name(node);
                    for (auto const& collider : neogfx::game::scene_colliders(graph, n, world, &iWarnings))
                    {
                        if (collider.node >= world.size() || !world[collider.node])
                            continue;
                        auto const& w = *world[collider.node];
                        auto const& points = collider.points;
                        // (round shapes: their radii scaled by the most the node is scaled across them)
                        auto const radial = std::max(axis_scale(w, 0u), axis_scale(w, 2u));
                        switch (collider.type)
                        {
                        case neogfx::game::scene_collider::kind::Box:
                            add_solid(box_shape(w, points[0], points[1]), name);
                            break;
                        case neogfx::game::scene_collider::kind::Sphere:
                            {
                                shape sphere;
                                sphere.type = shape::kind::Sphere;
                                sphere.centre = transform_point(w, points[0]);
                                sphere.radius = collider.radius * std::max(radial, axis_scale(w, 1u));
                                add_solid(std::move(sphere), name);
                            }
                            break;
                        case neogfx::game::scene_collider::kind::Capsule:
                        case neogfx::game::scene_collider::kind::Cylinder:
                            {
                                shape round;
                                round.type = collider.type == neogfx::game::scene_collider::kind::Capsule ? shape::kind::Capsule : shape::kind::Cylinder;
                                round.centre = transform_point(w, (points[0] + points[1]) / 2.0);
                                round.axes[1] = transform_direction(w, (points[1] - points[0]) / 2.0);
                                round.radius = collider.radius * radial;
                                add_solid(std::move(round), name);
                            }
                            break;
                        case neogfx::game::scene_collider::kind::Plane:
                            {
                                shape plane;
                                plane.type = collider.doubleSided ? shape::kind::Slab : shape::kind::HalfSpace;
                                plane.centre = transform_point(w, points[0]);
                                plane.normal = unit(cross3(transform_direction(w, vec3{ 0.0, 0.0, 1.0 }), transform_direction(w, vec3{ 1.0, 0.0, 0.0 })));
                                add_solid(std::move(plane), name);
                            }
                            break;
                        case neogfx::game::scene_collider::kind::Convex:
                        case neogfx::game::scene_collider::kind::Triangles:
                            {
                                shape surface;
                                surface.type = collider.type == neogfx::game::scene_collider::kind::Convex ? shape::kind::Convex : shape::kind::Triangles;
                                vec3 sum{};
                                for (auto const& point : points)
                                {
                                    surface.triangles.push_back(transform_point(w, point));
                                    sum = sum + surface.triangles.back();
                                }
                                if (surface.type == shape::kind::Convex)
                                    surface.points = surface.triangles;
                                surface.centre = sum / static_cast<scalar>(surface.triangles.size());
                                add_solid(std::move(surface), name);
                            }
                            break;
                        }
                    }
                }
                else if (component.name() == "spawn_point")
                {
                    auto const& w = *world[n];
                    auto const forward = transform_direction(w, vec3{ 0.0, 0.0, -1.0 });
                    iSpawnPoints.push_back(spawn_point{ vec3{ w[3][0], w[3][1], w[3][2] }, std::atan2(-forward.x, -forward.z), component.text("team") });
                }
            }
        }
        // (of the solids that have bounds: not infinite planes)
        iBounds = box{};
        bool first = true;
        for (std::size_t i = 0; i < iSolids.size(); ++i)
        {
            if (iShapes[i].type == shape::kind::HalfSpace || iShapes[i].type == shape::kind::Slab)
                continue;
            auto const& s = iSolids[i];
            if (first)
                iBounds = box{ s.min, s.max, {} };
            first = false;
            for (std::uint32_t a = 0; a < 3; ++a)
            {
                iBounds.min[a] = std::min(iBounds.min[a], s.min[a]);
                iBounds.max[a] = std::max(iBounds.max[a], s.max[a]);
            }
        }
    }

    void level::add_solid(shape aShape, std::string const& aName)
    {
        // its bounds (an infinite plane's: far enough)
        constexpr scalar Far = 1e6;
        box bounds{ vec3{ Far, Far, Far }, vec3{ -Far, -Far, -Far }, aName };
        auto const include = [&](vec3 const& aMin, vec3 const& aMax)
        {
            for (std::uint32_t a = 0; a < 3; ++a)
            {
                bounds.min[a] = std::min(bounds.min[a], aMin[a]);
                bounds.max[a] = std::max(bounds.max[a], aMax[a]);
            }
        };
        switch (aShape.type)
        {
        case shape::kind::Box:
            {
                vec3 reach{};
                for (auto const& axis : aShape.axes)
                    for (std::uint32_t a = 0; a < 3; ++a)
                        reach[a] += std::abs(axis[a]);
                include(aShape.centre - reach, aShape.centre + reach);
            }
            break;
        case shape::kind::Sphere:
            include(aShape.centre - vec3{ aShape.radius, aShape.radius, aShape.radius }, aShape.centre + vec3{ aShape.radius, aShape.radius, aShape.radius });
            break;
        case shape::kind::Capsule:
        case shape::kind::Cylinder:
            {
                vec3 reach{ aShape.radius, aShape.radius, aShape.radius };
                for (std::uint32_t a = 0; a < 3; ++a)
                    reach[a] += std::abs(aShape.axes[1][a]);
                include(aShape.centre - reach, aShape.centre + reach);
            }
            break;
        case shape::kind::HalfSpace:
        case shape::kind::Slab:
            bounds.min = vec3{ -Far, -Far, -Far };
            bounds.max = vec3{ Far, Far, Far };
            break;
        default:
            for (auto const& point : aShape.triangles)
                include(point, point);
            break;
        }
        iSolids.push_back(bounds);
        iShapes.push_back(std::move(aShape));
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
            // its box (slabs)
            scalar tNear = 0.0;
            scalar tFar = aMaxDistance;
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
                if (t1 > t2)
                    std::swap(t1, t2);
                tNear = std::max(tNear, t1);
                tFar = std::min(tFar, t2);
                if (tNear > tFar)
                    missed = true;
            }
            if (missed || (nearest && tNear >= nearest->distance))
                continue;
            // then its shape (a ray starting inside a solid hits it at once)
            auto const hit = ray_shape(aOrigin, direction, iShapes[i]);
            if (!hit || hit->distance > aMaxDistance || (nearest && hit->distance >= nearest->distance))
                continue;
            nearest = ray_hit{ hit->distance, aOrigin + direction * hit->distance, hit->normal, i };
        }
        return nearest;
    }

    bool level::clear(box const& aBox) const
    {
        // (touching isn't intersecting: the shapes are tested against the box made a little smaller)
        box const inner{ aBox.min + vec3{ Epsilon, Epsilon, Epsilon }, aBox.max - vec3{ Epsilon, Epsilon, Epsilon }, {} };
        for (std::size_t i = 0; i < iSolids.size(); ++i)
            if (iSolids[i].intersects(aBox) && overlaps(iShapes[i], inner))
                return false;
        return true;
    }

    std::optional<scalar> level::lowest_clear(vec3 const& aFeet, scalar aRadius, scalar aHeight, scalar aLimit) const
    {
        if (clear(body(aFeet, aRadius, aHeight)))
            return aFeet.y;
        auto high = aFeet;
        high.y += aLimit;
        if (!clear(body(high, aRadius, aHeight)))
            return {};
        // (bisected: the shapes' surfaces aren't flat)
        auto low = aFeet.y;
        for (int i = 0; i < 24 && high.y - low > 1e-6; ++i)
        {
            auto middle = high;
            middle.y = (low + high.y) / 2.0;
            if (clear(body(middle, aRadius, aHeight)))
                high = middle;
            else
                low = middle.y;
        }
        return high.y;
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
                        if (auto const settled = lowest_clear(candidate, aRadius, aHeight, -step.y))
                            position.y = *settled;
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
                    // (up, across, then down onto what was stepped on)
                    auto raised = position;
                    raised.y += aStepHeight;
                    if (clear(body(raised, aRadius, aHeight)))
                        if (auto const top = lowest_clear(candidate, aRadius, aHeight, aStepHeight))
                        {
                            candidate.y = *top;
                            position = candidate;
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
