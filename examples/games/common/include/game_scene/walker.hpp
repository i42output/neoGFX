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

#include <optional>

#include <game_scene/level.hpp>

namespace neogames::scene
{
    // Something walking across a level (e.g. a player, or a bot): a capsule on its feet (see level::move), crouching as far as
    // crouch (0 standing .. 1 crouched). On the ground it gets up to the speed it wants (and stops) with traction, and can jump; in
    // the air it has a little control; it falls (with gravity), steps up (as far as its step height) and is blocked by the level;
    // it crouches (standing up again only where there's room overhead); and it can be pushed out of another it would overlap.
    struct walker_traits
    {
        scalar radius = 0.35;
        scalar height = 1.8;            // standing
        scalar crouchHeight = 1.35;     // crouched
        scalar stepHeight = 0.4;
        scalar gravity = 9.81;          // m/s/s
        scalar jumpSpeed = 4.2;         // m/s up
        scalar groundTraction = 10.0;   // per second: how quickly feet on the ground reach the speed wanted
        scalar airControl = 1.0;        // per second, likewise in the air
        scalar crouchRate = 5.0;        // per second (down, or up)
    };

    struct walker
    {
        vec3 feet;
        vec3 velocity;
        bool grounded = false;
        scalar crouch = 0.0;
    };

    // its height, crouched as far as it is
    scalar walker_height(walker_traits const& aTraits, walker const& aWalker);
    // it a moment on, wanting to go aWish (horizontal: its length 1, or less to go slower; zero to stop) at aSpeed, jumping if
    // aJump and it's on the ground; how fast (m/s, downwards) it was falling if it landed
    std::optional<scalar> walk(level const& aLevel, walker_traits const& aTraits, walker& aWalker, vec3 const& aWish, bool aJump,
        scalar aSpeed, scalar aDelta);
    // it crouching (aCrouch), or standing up (where there's room overhead), a moment on
    void crouch(level const& aLevel, walker_traits const& aTraits, walker& aWalker, bool aCrouch, scalar aDelta);
    // it pushed out of another (if its feet are within the other's height of the other's, and it's nearer than both their radii),
    // through the level (which still blocks it); right on top of it, out aSideways (horizontal, unit length)
    void push_apart(level const& aLevel, walker_traits const& aTraits, walker& aWalker, walker const& aOther, vec3 const& aSideways);
}
