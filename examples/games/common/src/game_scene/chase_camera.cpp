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

#include <game_scene/chase_camera.hpp>

#include <algorithm>
#include <cmath>

namespace neogames::scene
{
    void follow(level const& aLevel, chase_camera& aCamera, vec3 const& aHead, scalar aYaw, scalar aPitch, scalar aDelta,
        chase_traits const& aTraits)
    {
        auto const facing = [](scalar aYaw, scalar aPitch)
        {
            return vec3{ -std::sin(aYaw) * std::cos(aPitch), std::sin(aPitch), -std::cos(aYaw) * std::cos(aPitch) };
        };
        auto const forward = facing(aYaw, 0.0);
        vec3 const right{ -forward.z, 0.0, forward.x };
        auto wanted = aHead + vec3{ 0.0, aTraits.above, 0.0 } - forward * aTraits.behind + right * aTraits.aside;
        auto const toCamera = wanted - aHead;
        auto const reach = toCamera.magnitude();
        if (auto const blocked = aLevel.raycast(aHead, toCamera, reach))
            wanted = aHead + toCamera * (std::max(blocked->distance - aTraits.wallGap, aTraits.nearest) / reach);
        auto const look = aHead + facing(aYaw, aPitch * aTraits.pitchShare) * aTraits.lookAhead;
        if (aCamera.cut)
        {
            aCamera.eye = wanted;
            aCamera.look = look;
            aCamera.cut = false;
        }
        else
        {
            aCamera.eye += (wanted - aCamera.eye) * std::min(aTraits.eyeRate * aDelta, 1.0);
            aCamera.look += (look - aCamera.look) * std::min(aTraits.lookRate * aDelta, 1.0);
        }
    }
}
