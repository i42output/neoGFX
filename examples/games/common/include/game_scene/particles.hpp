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

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <vector>

#include <neogfx/core/numerical.hpp>

namespace neogames::scene
{
    using neogfx::vec3;
    using neogfx::scalar;

    // Particles (e.g. sparks): thrown from a point, falling (with gravity), each living a while, as many as a pool holds; the
    // game draws them (e.g. as streaks, along their velocity, fading as they cool: see particle::heat).
    struct particle
    {
        vec3 position;
        vec3 velocity;
        scalar ttl;     // seconds left
        scalar life;    // seconds it lives
        // (1 as it's thrown .. 0 as it's gone)
        scalar heat() const { return std::clamp(life > 0.0 ? ttl / life : 0.0, 0.0, 1.0); }
    };

    class particles
    {
    public:
        explicit particles(std::size_t aMaximum = 400u, vec3 const& aGravity = vec3{ 0.0, -9.81, 0.0 }) :
            iMaximum{ aMaximum }, iGravity{ aGravity }
        {
        }
    public:
        // aCount thrown from aPoint (as many as there's room for), out more or less aDirection (unit length; each turned from it at
        // random by as much as aSpread), at aSlowest .. aFastest (m/s), living aShortest .. aLongest (seconds)
        template <typename Random>
        void emit(Random& aRandom, vec3 const& aPoint, vec3 const& aDirection, int aCount, scalar aSpread, scalar aSlowest, scalar aFastest,
            scalar aShortest, scalar aLongest)
        {
            std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
            std::normal_distribution<scalar> spread{ 0.0, 1.0 };
            for (int i = 0; i < aCount && iParticles.size() < iMaximum; ++i)
            {
                auto way = aDirection + vec3{ spread(aRandom), spread(aRandom), spread(aRandom) } * aSpread;
                way = way.magnitude() > 1e-6 ? way.normalized() : vec3{ 0.0, 1.0, 0.0 };
                auto const life = aShortest + (aLongest - aShortest) * unit(aRandom);
                iParticles.push_back(particle{ aPoint, way * (aSlowest + (aFastest - aSlowest) * unit(aRandom)), life, life });
            }
        }
        // them a moment on (those gone, gone)
        void advance(scalar aDelta)
        {
            for (auto& p : iParticles)
            {
                p.velocity = p.velocity + iGravity * aDelta;
                p.position = p.position + p.velocity * aDelta;
                p.ttl -= aDelta;
            }
            std::erase_if(iParticles, [](particle const& p) { return p.ttl <= 0.0; });
        }
        void clear()
        {
            iParticles.clear();
        }
        std::vector<particle> const& all() const
        {
            return iParticles;
        }
    private:
        std::size_t iMaximum;
        vec3 iGravity;
        std::vector<particle> iParticles;
    };
}
