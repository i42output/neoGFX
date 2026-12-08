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

#include <array>
#include <cstddef>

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

    // Do two convex shapes overlap (touching counts)? GJK: each is given by its support function (its furthest point in a
    // direction: vec3(vec3 const&)); aDirection, where to start searching, is best from the second's centre towards the first's.
    // (64 iterations without a result: taken as not overlapping.)
    template <typename SupportA, typename SupportB>
    inline bool gjk_overlap(SupportA const& aA, SupportB const& aB, vec3 aDirection)
    {
        auto const minkowski = [&](vec3 const& aD) { return aA(aD) - aB(-aD); };
        if (gjk_detail::dot3(aDirection, aDirection) < 1e-20)
            aDirection = vec3{ 1.0, 0.0, 0.0 };
        std::array<vec3, 4> simplex{ minkowski(aDirection), vec3{}, vec3{}, vec3{} };
        std::size_t count = 1u;
        auto direction = -simplex[0];
        for (int iteration = 0; iteration < 64; ++iteration)
        {
            // (the origin on the simplex: touching)
            if (gjk_detail::dot3(direction, direction) < 1e-20)
                return true;
            auto const a = minkowski(direction);
            if (gjk_detail::dot3(a, direction) < 0.0)
                return false;
            for (auto i = count; i > 0u; --i)
                simplex[i] = simplex[i - 1u];
            simplex[0] = a;
            ++count;
            if (gjk_detail::next_simplex(simplex, count, direction))
                return true;
        }
        return false;
    }
}
