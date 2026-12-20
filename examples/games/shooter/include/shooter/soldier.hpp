/*
neogfx C++ App/Game Engine - Examples - Games - Shooter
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

#include <array>
#include <string>

#include <neogfx/core/numerical.hpp>
#include <neogfx/gfx/scene_graph.hpp>

namespace shooter
{
    using neogfx::vec3;
    using neogfx::scalar;

    // A soldier: a skinned (glTF skin) body on a skeleton of joint nodes, posed procedurally each frame (see pose_soldier), holding
    // a rifle (on its chest joint, between its hands) with a muzzle flash. Metres, y up, facing -z (+x its right), its feet at its
    // root node's origin; 1.8 m tall standing. A cyborg, metal throughout: polished anodised armour plates (dark red or dark navy, by
    // team) over a dark steel frame, mirror chrome servos at its joints, hydraulic pistons on its legs, mechanical hands, a brushed
    // steel faceplate behind a visor; its visor, crest, chest core, arm rings, forearm strips and power pack glow in its team's colour.
    struct soldier_assets
    {
        neogfx::scene_graph::index body[2];             // the body meshes (skinned): red, blue
        neogfx::scene_graph::index rifle;               // the rifle (its butt at the origin, its muzzle at MuzzleY, MuzzleZ)
        neogfx::scene_graph::index flash;               // a muzzle flash (emissive), pointing along -z from the origin
        neogfx::scene_graph::index viewArms;            // the player's forearms and gloves, in the rifle's space (first person)
        neogfx::scene_graph::index bulletHole;          // a bullet hole, in the xy plane (facing +z)
        neogfx::scene_graph::index inverseBindMatrices; // (the skeleton's, shared by every soldier's skin)
        static constexpr scalar MuzzleY = 0.005;        // the muzzle (in the rifle's space: x 0)
        static constexpr scalar MuzzleZ = -1.08;
        // where the rifle's sights line up (in its space): the tops of the front sight post and the rear sight's ears
        static constexpr scalar SightHeight = 0.083;
    };

    struct soldier_rig
    {
        enum joint : std::size_t
        {
            Hips, Spine, Chest, Neck, Head,
            UpperArmL, ForearmL, HandL,
            UpperArmR, ForearmR, HandR,
            ThighL, ShinL, FootL,
            ThighR, ShinR, FootR,
            JointCount
        };
        neogfx::scene_graph::index root;
        std::array<neogfx::scene_graph::index, JointCount> joints;
        neogfx::scene_graph::index body;
        neogfx::scene_graph::index rifle;
        neogfx::scene_graph::index flash;
    };

    // how a soldier stands, moves and aims (see pose_soldier)
    struct soldier_pose
    {
        vec3 feet;
        scalar yaw = 0.0;       // radians about +y; 0 faces -z
        scalar aim = 0.0;       // radians up
        scalar crouch = 0.0;    // 0 standing .. 1 kneeling (on its right knee)
        scalar stride = 0.0;    // radians: where it is in its walk cycle (a cycle is two steps)
        scalar gait = 0.0;      // 0 still, 1 walking, about 1.5 sprinting: the size of its steps
        scalar forward = 0.0;   // the direction it's moving in, relative to its facing: -1 .. 1 forwards
        scalar sideways = 0.0;  //  and -1 .. 1 to its right
        scalar sprint = 0.0;    // 0 .. 1: rifle lowered, leaning into it
        scalar airborne = 0.0;  // 0 .. 1: legs tucked
        scalar fallen = 0.0;    // 0 alive .. 1 lying dead (fallen backwards)
    };

    // the meshes (and their materials) of soldiers, added to a graph once
    soldier_assets add_soldier_assets(neogfx::scene_graph::scene_graph_3d& aGraph);
    // a soldier of the red or the blue team: its nodes (a root and, under it, its skeleton, body, rifle and flash) and its skin
    soldier_rig add_soldier(neogfx::scene_graph::scene_graph_3d& aGraph, soldier_assets const& aAssets, std::string const& aName, bool aRed);
    // pose a soldier: its root's and joints' transformations
    void pose_soldier(neogfx::scene_graph::scene_graph_3d& aGraph, soldier_rig const& aRig, soldier_pose const& aPose);
}
