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

#include <neogfx/core/numerical.hpp>

namespace neogames::scene
{
    using neogfx::scalar;

    // How a biped's legs go (e.g. a soldier's, walking or running, posed procedurally or by its animations), relative to how it
    // faces (its upper body, say, facing its aim):
    //
    // Its legs turn towards the way it's going: its hips as far as hips (radians, to its right) and its steps, about its hips,
    // the rest of the way (going sideways, its feet crossing over); going backwards (more backwards than forwards), facing away from
    // it, its steps going backwards (see turn_legs).
    struct leg_turn
    {
        scalar hips = 0.0;      // radians: its hips turned to its right (towards the way it's going, or, backwards, opposite it)
        scalar steps = 0.0;     // radians: its steps turned further to its right, about its hips (the rest of the way)
        bool backwards = false; // its steps going backwards
    };
    // its legs a moment on: on its feet and moving (at aSpeed, m/s, the way aForward (-1 .. 1 forwards) and aSideways (-1 .. 1 to
    // its right) of how it faces), its hips turning towards the way it's going, as far as 45 degrees (its waist twisting no further),
    // and its steps the rest of the way (as far as 60 degrees more), and going backwards or not (switching only once it's well past
    // going sideways, so that it doesn't keep turning round); else turning back to how it faces
    void turn_legs(leg_turn& aTurn, scalar aSpeed, scalar aForward, scalar aSideways, bool aOnItsFeet, scalar aDelta);

    // Its steps: how many it takes a second at a speed (m/s; crouched (0 .. 1), shorter steps), how long each is (as far as it goes
    // in that time: its feet on the ground keeping pace with it), and how fast its walk cycle (two steps, 2 pi radians) turns. Its
    // steps lengthen with speed (from shortest, by lengthening per m/s, to longest); crouched, they're shorter by crouched.
    struct step_traits
    {
        scalar shortest = 0.42;         // m (at 1 m/s, and slower: slower, its steps come as often, shorter)
        scalar lengthening = 0.19;      // m per m/s
        scalar longest = 1.3;           // m
        scalar crouched = 0.3;          // (a share of its length)
    };
    scalar step_cadence(scalar aSpeed, scalar aCrouch, step_traits const& aTraits = {});
    scalar step_length(scalar aSpeed, scalar aCrouch, step_traits const& aTraits = {});
    scalar stride_rate(scalar aSpeed, scalar aCrouch, step_traits const& aTraits = {});

    // a leg's swing (-1 behind .. 1 in front) at a point in its cycle (radians, from where it's furthest behind): on the ground (half
    // its cycle), going back steadily (as the ground goes by: its foot keeping pace with it); in the air, swinging forwards again
    // (a biped's left leg's from its stride's -pi/2, its right's half a cycle on)
    scalar stride_swing(scalar aPhase);
}
