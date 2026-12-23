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

#include <game_scene/walker.hpp>

#include <algorithm>
#include <cmath>

namespace neogames::scene
{
    scalar walker_height(walker_traits const& aTraits, walker const& aWalker)
    {
        return aTraits.height - std::clamp(aWalker.crouch, 0.0, 1.0) * (aTraits.height - aTraits.crouchHeight);
    }

    std::optional<scalar> walk(level const& aLevel, walker_traits const& aTraits, walker& aWalker, vec3 const& aWish, bool aJump,
        scalar aSpeed, scalar aDelta)
    {
        auto& v = aWalker.velocity;
        vec3 const target{ aWish.x * aSpeed, 0.0, aWish.z * aSpeed };
        bool const wasGrounded = aWalker.grounded;
        if (aWalker.grounded)
        {
            // (getting up to speed, and stopping, take a moment)
            auto const traction = std::min(aTraits.groundTraction * aDelta, 1.0);
            v.x += (target.x - v.x) * traction;
            v.z += (target.z - v.z) * traction;
            if (aJump)
                v.y = aTraits.jumpSpeed;
        }
        else
        {
            // (a little control in the air)
            auto const control = std::min(aTraits.airControl * aDelta, 1.0);
            v.x += (target.x - v.x) * control;
            v.z += (target.z - v.z) * control;
        }
        v.y -= aTraits.gravity * aDelta;
        auto const impact = -v.y;
        bool grounded = false;
        auto const from = aWalker.feet;
        aWalker.feet = aLevel.move(aWalker.feet, v * aDelta, aTraits.radius, walker_height(aTraits, aWalker), aTraits.stepHeight, grounded);
        aWalker.grounded = grounded;
        if (grounded && v.y < 0.0)
            v.y = 0.0;
        if (v.y > 0.0 && aWalker.feet.y - from.y < v.y * aDelta * 0.5)
            v.y = 0.0; // (a ceiling)
        if (grounded && !wasGrounded)
            return impact;
        return std::nullopt;
    }

    void crouch(level const& aLevel, walker_traits const& aTraits, walker& aWalker, bool aCrouch, scalar aDelta)
    {
        auto target = aCrouch ? 1.0 : 0.0;
        // (standing up only where there's room overhead)
        if (!aCrouch && aWalker.crouch > 0.0)
        {
            auto const& feet = aWalker.feet;
            box const standing{ vec3{ feet.x - aTraits.radius, feet.y + 0.05, feet.z - aTraits.radius },
                vec3{ feet.x + aTraits.radius, feet.y + aTraits.height, feet.z + aTraits.radius }, {} };
            if (!aLevel.clear(standing))
                target = aWalker.crouch;
        }
        aWalker.crouch += std::clamp(target - aWalker.crouch, -aTraits.crouchRate * aDelta, aTraits.crouchRate * aDelta);
    }

    void push_apart(level const& aLevel, walker_traits const& aTraits, walker& aWalker, walker const& aOther, vec3 const& aSideways)
    {
        if (&aOther == &aWalker || std::abs(aOther.feet.y - aWalker.feet.y) >= aTraits.height)
            return;
        vec3 apart{ aWalker.feet.x - aOther.feet.x, 0.0, aWalker.feet.z - aOther.feet.z };
        auto const distance = apart.magnitude();
        if (distance >= 2.0 * aTraits.radius)
            return;
        apart = distance < 1e-6 ? aSideways : apart / distance;
        bool grounded = false;
        aWalker.feet = aLevel.move(aWalker.feet, apart * (2.0 * aTraits.radius - distance), aTraits.radius, walker_height(aTraits, aWalker),
            aTraits.stepHeight, grounded);
    }
}
