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

#include <game_scene/locomotion.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace neogames::scene
{
    void turn_legs(leg_turn& aTurn, scalar aSpeed, scalar aForward, scalar aSideways, bool aOnItsFeet, scalar aDelta)
    {
        scalar constexpr MaxHipTurn = std::numbers::pi * 45.0 / 180.0;
        scalar constexpr MaxStepTurn = std::numbers::pi * 60.0 / 180.0;
        scalar constexpr Backwards = std::numbers::pi * 100.0 / 180.0;
        scalar constexpr Forwards = std::numbers::pi * 80.0 / 180.0;
        scalar way = 0.0;
        if (aOnItsFeet && aSpeed > 0.3)
        {
            auto const heading = std::atan2(aSideways, aForward);
            if (!aTurn.backwards && std::abs(heading) > Backwards)
                aTurn.backwards = true;
            else if (aTurn.backwards && std::abs(heading) < Forwards)
                aTurn.backwards = false;
            way = aTurn.backwards ? heading - std::copysign(std::numbers::pi, heading) : heading;
        }
        auto const hips = std::clamp(way, -MaxHipTurn, MaxHipTurn);
        aTurn.hips += (hips - aTurn.hips) * std::min(8.0 * aDelta, 1.0);
        auto const steps = std::clamp(way - aTurn.hips, -MaxStepTurn, MaxStepTurn);
        aTurn.steps += (steps - aTurn.steps) * std::min(12.0 * aDelta, 1.0);
    }

    scalar step_cadence(scalar aSpeed, scalar aCrouch, step_traits const& aTraits)
    {
        auto const speed = std::max(aSpeed, 1.0);
        return speed / (std::min(aTraits.shortest + aTraits.lengthening * speed, aTraits.longest) * (1.0 - aTraits.crouched * std::clamp(aCrouch, 0.0, 1.0)));
    }

    scalar step_length(scalar aSpeed, scalar aCrouch, step_traits const& aTraits)
    {
        return std::max(aSpeed, 0.0) / step_cadence(aSpeed, aCrouch, aTraits);
    }

    scalar stride_rate(scalar aSpeed, scalar aCrouch, step_traits const& aTraits)
    {
        return step_cadence(aSpeed, aCrouch, aTraits) * std::numbers::pi * std::clamp(aSpeed / 0.15, 0.0, 1.0);
    }

    scalar stride_swing(scalar aPhase)
    {
        auto const u = aPhase / (2.0 * std::numbers::pi) - std::floor(aPhase / (2.0 * std::numbers::pi));
        return u < 0.5 ? -std::cos(2.0 * std::numbers::pi * u) : 1.0 - 4.0 * (u - 0.5);
    }
}
