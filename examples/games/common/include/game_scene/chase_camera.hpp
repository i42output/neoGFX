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

#include <game_scene/level.hpp>

namespace neogames::scene
{
    // A camera following something over its shoulder (e.g. a demo's, or a third person view): behind it, above and to its right,
    // looking where it faces; it follows smoothly, closer where the level would come between them, and cuts straight there
    // when asked (e.g. to follow something else).
    struct chase_traits
    {
        scalar above = 0.45;        // m, over its head
        scalar behind = 3.0;        // m
        scalar aside = 0.55;        // m, to its right
        scalar lookAhead = 8.0;     // m, where it looks: ahead of its head, the way it faces
        scalar pitchShare = 0.5;    // (looking up or down as far as this share of its pitch)
        scalar wallGap = 0.25;      // m: in front of the level, where the level comes between them
        scalar nearest = 0.3;       // m: no nearer its head than this
        scalar eyeRate = 5.0;       // per second: how quickly the camera's eye follows
        scalar lookRate = 6.0;      // per second, and where it looks
    };

    struct chase_camera
    {
        vec3 eye;
        vec3 look;
        bool cut = true;            // (to be cut straight there, next)
    };

    // the camera a moment on, following something whose head is at aHead, facing aYaw (radians about +y; 0 faces -z) and aPitch
    // (radians up)
    void follow(level const& aLevel, chase_camera& aCamera, vec3 const& aHead, scalar aYaw, scalar aPitch, scalar aDelta,
        chase_traits const& aTraits = {});
}
