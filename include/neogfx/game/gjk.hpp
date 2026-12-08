// gjk.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
  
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
#include <cstddef>
#include <optional>
#include <vector>

#include <neogfx/core/numerical.hpp>

namespace neogfx::game
{
    namespace gjk_detail
    {
        inline scalar dot3(vec3 const& aLeft, vec3 const& aRight)
        {
            return aLeft.x * aRight.x + aLeft.y * aRight.y + aLeft.z * aRight.z;
        }

        inline vec3 cross3(vec3 const& aLeft, vec3 const& aRight)
        {
            return vec3{ aLeft.y * aRight.z - aLeft.z * aRight.y, aLeft.z * aRight.x - aLeft.x * aRight.z, aLeft.x * aRight.y - aLeft.y * aRight.x };
        }

        // GJK: the next simplex nearer the origin (aSimplex[0] its newest point) and the direction to search, else true if
        // the simplex contains the origin
        inline bool next_simplex(std::array<vec3, 4>& aSimplex, std::size_t& aCount, vec3& aDirection)
        {
            auto const same_direction = [](vec3 const& aLeft, vec3 const& aRight) { return dot3(aLeft, aRight) > 0.0; };
            auto line = [&](vec3 a, vec3 b)
            {
                auto const ab = b - a;
                auto const ao = -a;
                if (same_direction(ab, ao))
                {
                    aSimplex = { a, b, vec3{}, vec3{} };
                    aCount = 2u;
                    aDirection = cross3(cross3(ab, ao), ab);
                }
                else
                {
                    aSimplex = { a, vec3{}, vec3{}, vec3{} };
                    aCount = 1u;
                    aDirection = ao;
                }
                return false;
            };
            auto triangle = [&](vec3 a, vec3 b, vec3 c)
            {
                auto const ab = b - a;
                auto const ac = c - a;
                auto const ao = -a;
                auto const abc = cross3(ab, ac);
                if (same_direction(cross3(abc, ac), ao))
                {
                    if (same_direction(ac, ao))
                    {
                        aSimplex = { a, c, vec3{}, vec3{} };
                        aCount = 2u;
                        aDirection = cross3(cross3(ac, ao), ac);
                        return false;
                    }
                    return line(a, b);
                }
                if (same_direction(cross3(ab, abc), ao))
                    return line(a, b);
                if (same_direction(abc, ao))
                {
                    aSimplex = { a, b, c, vec3{} };
                    aDirection = abc;
                }
                else
                {
                    aSimplex = { a, c, b, vec3{} };
                    aDirection = -abc;
                }
                aCount = 3u;
                return false;
            };
            switch (aCount)
            {
            case 2u:
                return line(aSimplex[0], aSimplex[1]);
            case 3u:
                return triangle(aSimplex[0], aSimplex[1], aSimplex[2]);
            default:
                {
                    auto const a = aSimplex[0], b = aSimplex[1], c = aSimplex[2], d = aSimplex[3];
                    auto const ao = -a;
                    if (same_direction(cross3(b - a, c - a), ao))
                        return triangle(a, b, c);
                    if (same_direction(cross3(c - a, d - a), ao))
                        return triangle(a, c, d);
                    if (same_direction(cross3(d - a, b - a), ao))
                        return triangle(a, d, b);
                    return true;
                }
            }
        }
    }

    // How far (depth) and which way (normal: a unit vector) the first of two overlapping shapes would have to move to touch the
    // second without overlapping it
    struct shape_penetration
    {
        vec3 normal;
        scalar depth;
    };

    namespace gjk_detail
    {
        // GJK: does the Minkowski difference contain the origin? (aSimplex, aCount: the simplex that does)
        template <typename Minkowski>
        inline bool gjk(Minkowski const& aMinkowski, vec3 aDirection, std::array<vec3, 4>& aSimplex, std::size_t& aCount)
        {
            if (dot3(aDirection, aDirection) < 1e-20)
                aDirection = vec3{ 1.0, 0.0, 0.0 };
            aSimplex = { aMinkowski(aDirection), vec3{}, vec3{}, vec3{} };
            aCount = 1u;
            auto direction = -aSimplex[0];
            for (int iteration = 0; iteration < 64; ++iteration)
            {
                // (the origin on the simplex: touching)
                if (dot3(direction, direction) < 1e-20)
                    return true;
                auto const a = aMinkowski(direction);
                if (dot3(a, direction) < 0.0)
                    return false;
                for (auto i = aCount; i > 0u; --i)
                    aSimplex[i] = aSimplex[i - 1u];
                aSimplex[0] = a;
                ++aCount;
                if (next_simplex(aSimplex, aCount, direction))
                    return true;
            }
            return false;
        }
    }

    // Do two convex shapes overlap (touching counts)? GJK: each is given by its support function (its furthest point in a
    // direction: vec3(vec3 const&)); aDirection, where to start searching, is best from the second's centre towards the first's.
    // (64 iterations without a result: taken as not overlapping.)
    template <typename SupportA, typename SupportB>
    inline bool gjk_overlap(SupportA const& aA, SupportB const& aB, vec3 aDirection)
    {
        std::array<vec3, 4> simplex;
        std::size_t count = 0u;
        return gjk_detail::gjk([&](vec3 const& aD) { return aA(aD) - aB(-aD); }, aDirection, simplex, count);
    }

    // If two convex shapes (as gjk_overlap) overlap, how much? (GJK, then EPA: the Minkowski difference's surface nearest the
    // origin; shapes only touching, or flat together: a depth of zero)
    template <typename SupportA, typename SupportB>
    inline std::optional<shape_penetration> gjk_penetration(SupportA const& aA, SupportB const& aB, vec3 aDirection)
    {
        using gjk_detail::dot3;
        using gjk_detail::cross3;
        auto const minkowski = [&](vec3 const& aD) { return aA(aD) - aB(-aD); };
        std::array<vec3, 4> simplex;
        std::size_t count = 0u;
        if (!gjk_detail::gjk(minkowski, aDirection, simplex, count))
            return {};
        auto const unit = [](vec3 const& aVector)
        {
            auto const length = aVector.magnitude();
            return length > 0.0 ? aVector / length : vec3{};
        };
        auto const touching = [&]() 
        { 
            auto const normal = unit(aDirection);
            return shape_penetration{ dot3(normal, normal) > 0.0 ? normal : vec3{ 0.0, 1.0, 0.0 }, 0.0 };
        };
        // (a point, line or triangle (the origin on it): made a tetrahedron, searching away from it)
        auto const scale = std::max({ 1.0, simplex[0].magnitude() });
        auto const epsilon = 1e-9 * scale;
        auto const extend = [&](std::initializer_list<vec3> aDirections, auto const& aNew)
        {
            for (auto const& d : aDirections)
            {
                auto const p = minkowski(d);
                if (aNew(p))
                {
                    simplex[count++] = p;
                    return true;
                }
            }
            return false;
        };
        if (count == 1u && !extend({ vec3{ 1.0, 0.0, 0.0 }, vec3{ -1.0, 0.0, 0.0 }, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, -1.0, 0.0 }, vec3{ 0.0, 0.0, 1.0 }, vec3{ 0.0, 0.0, -1.0 } },
            [&](vec3 const& aPoint) { return (aPoint - simplex[0]).magnitude() > epsilon; }))
            return touching();
        if (count == 2u)
        {
            auto const ab = simplex[1] - simplex[0];
            auto const axis = std::abs(ab.x) < std::abs(ab.y) ? (std::abs(ab.x) < std::abs(ab.z) ? vec3{ 1.0, 0.0, 0.0 } : vec3{ 0.0, 0.0, 1.0 }) :
                (std::abs(ab.y) < std::abs(ab.z) ? vec3{ 0.0, 1.0, 0.0 } : vec3{ 0.0, 0.0, 1.0 });
            auto const across = cross3(ab, axis);
            auto const across2 = cross3(ab, across);
            if (!extend({ across, -across, across2, -across2 }, [&](vec3 const& aPoint) { return cross3(aPoint - simplex[0], unit(ab)).magnitude() > epsilon; }))
                return touching();
        }
        if (count == 3u)
        {
            auto const normal = unit(cross3(simplex[1] - simplex[0], simplex[2] - simplex[0]));
            if (!extend({ normal, -normal }, [&](vec3 const& aPoint) { return std::abs(dot3(aPoint - simplex[0], normal)) > epsilon; }))
                return touching();
        }
        // EPA: the polytope's face nearest the origin, expanded until it is the Minkowski difference's surface
        std::vector<vec3> points{ simplex.begin(), simplex.end() };
        auto const centre = (points[0] + points[1] + points[2] + points[3]) / 4.0;
        struct face
        {
            std::size_t a, b, c;
            vec3 normal;
            scalar distance;
        };
        std::vector<face> faces;
        auto const add_face = [&](std::size_t aA, std::size_t aB, std::size_t aC)
        {
            auto normal = cross3(points[aB] - points[aA], points[aC] - points[aA]);
            auto const length = normal.magnitude();
            if (length < 1e-30)
                return;
            normal = normal / length;
            // (outwards: away from the polytope's inside)
            if (dot3(normal, points[aA] - centre) < 0.0)
            {
                normal = -normal;
                std::swap(aB, aC);
            }
            faces.push_back(face{ aA, aB, aC, normal, dot3(normal, points[aA]) });
        };
        add_face(0u, 1u, 2u);
        add_face(0u, 3u, 1u);
        add_face(0u, 2u, 3u);
        add_face(1u, 3u, 2u);
        if (faces.size() < 4u)
            return touching();
        std::optional<shape_penetration> best;
        for (int iteration = 0; iteration < 64 && !faces.empty(); ++iteration)
        {
            auto const nearest = std::min_element(faces.begin(), faces.end(), [](face const& aLeft, face const& aRight) { return aLeft.distance < aRight.distance; });
            auto const normal = nearest->normal;
            auto const distance = std::max(nearest->distance, 0.0);
            // (moving the first shape against the normal by the distance separates them)
            best = shape_penetration{ -normal, distance };
            auto const p = minkowski(normal);
            if (dot3(p, normal) - distance < 1e-9 + 1e-6 * distance)
                return best;
            // the faces the new point sees go; the edges round them (the horizon) are joined to it
            std::vector<std::pair<std::size_t, std::size_t>> horizon;
            auto const edge = [&](std::size_t aFrom, std::size_t aTo)
            {
                auto const reverse = std::find(horizon.begin(), horizon.end(), std::make_pair(aTo, aFrom));
                if (reverse != horizon.end())
                    horizon.erase(reverse);
                else
                    horizon.emplace_back(aFrom, aTo);
            };
            std::size_t removed = 0u;
            for (auto f = faces.begin(); f != faces.end();)
                if (dot3(f->normal, p - points[f->a]) > 1e-12)
                {
                    edge(f->a, f->b);
                    edge(f->b, f->c);
                    edge(f->c, f->a);
                    f = faces.erase(f);
                    ++removed;
                }
                else
                    ++f;
            if (removed == 0u)
                return best;
            points.push_back(p);
            for (auto const& [from, to] : horizon)
                add_face(from, to, points.size() - 1u);
        }
        return best;
    }
}
