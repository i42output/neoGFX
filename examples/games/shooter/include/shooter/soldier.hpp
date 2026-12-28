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

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <neogfx/core/numerical.hpp>
#include <neogfx/gfx/scene_graph.hpp>

#include <game_scene/locomotion.hpp>

#include <shooter/ragdoll.hpp>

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
        neogfx::scene_graph::index plasmaFlash;         // a plasma rifle's (blue)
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
        scalar stride = 0.0;    // radians: where it is in its walk cycle (a cycle is two steps: see neogames::scene::stride_rate)
        scalar speed = 0.0;     // m/s, over the ground
        scalar gait = 0.0;      // 0 still, 1 walking, about 1.5 sprinting: how high it lifts its feet
        scalar forward = 0.0;   // the direction it's moving in, relative to its facing: -1 .. 1 forwards
        scalar sideways = 0.0;  //  and -1 .. 1 to its right
        scalar hips = 0.0;      // radians: its hips turned to its right (towards the way it's going: see neogames::scene::turn_legs)
        scalar steps = 0.0;     // radians: its steps turned further to its right, about its hips
        scalar sprint = 0.0;    // 0 .. 1: rifle lowered, leaning into it
        scalar airborne = 0.0;  // 0 .. 1: legs tucked
        scalar fallen = 0.0;    // 0 alive .. 1 lying dead (fallen backwards)
    };

    // A character model (a counter-terrorist (CT), or a cyborg): a model made elsewhere (e.g. Meshy), a glTF skinned mesh on a Mixamo
    // skeleton (in its own units, its feet at its origin, facing +z), holding a rifle model of its own (its barrel along x). A CT
    // (or cyborg) soldier is a soldier (see
    // add_soldier) whose body and rifle are hidden: its skeleton is posed to follow the soldier's (see pose_ct), its rifle laid
    // over the soldier's (scaled so that its butt and muzzle are the soldier's rifle's), its hands on its rifle's grips.
    struct ct_assets
    {
        struct joint
        {
            std::size_t parent;                         // (an index into joints, or none: the skeleton's root)
            neogfx::scene_graph::index node;            // the model's (its bind pose)
            neogfx::scene_graph::i_node::trs_transform bind;
            neogfx::vec4 bindRotation;                  // in a soldier's space (see soldier_rig): metres, facing -z
            vec3 bindPosition;
            // a finger's (alive, its hands on its rifle): how far it bends at this joint (radians) round a grip, on which hand (0:
            // left, 1: right), and its next joint (the way it points; itself, its last joint)
            scalar grip = 0.0;
            std::size_t hand = 0u;
            std::size_t next = ~std::size_t{};
        };
        // the joints it is posed by (Mixamo's)
        enum role : std::size_t
        {
            Hips, Spine, Spine1, Spine2, Neck, Head,
            ShoulderL, ArmL, ForeArmL, HandL,
            ShoulderR, ArmR, ForeArmR, HandR,
            UpLegL, LegL, FootL,
            UpLegR, LegR, FootR,
            RoleCount
        };
        neogfx::scene_graph::i_node::trs_transform armature;    // the skeleton's parent: its units, turned to face -z
        std::vector<joint> joints;                      // (the skin's, in its order)
        std::vector<std::size_t> order;                 // (the joints, parents first)
        std::array<std::size_t, RoleCount> role;
        // each hand's (left, right) first joints of its index, middle and little fingers (its palm's way; none if it has no fingers)
        std::array<std::array<std::size_t, 3u>, 2u> palm = { { { ~std::size_t{}, ~std::size_t{}, ~std::size_t{} }, { ~std::size_t{}, ~std::size_t{}, ~std::size_t{} } } };
        neogfx::scene_graph::index body;                // the skinned mesh
        neogfx::scene_graph::index inverseBindMatrices;
        neogfx::scene_graph::index rifle;               // the rifle mesh
        neogfx::scene_graph::i_node::trs_transform rifleTransform;  // (its space to a soldier's rifle's)
        std::vector<vec3> rifleVertices;                // (in a soldier's rifle's space)
        scalar sightHeight = 0.0;                       // (its sight line: just over its top, in a soldier's rifle's space)
        neogfx::scene_graph::index viewArms;            // the player's sleeves and gloves, in a soldier's rifle's space (first person)
        // its clips (the model's own animations, if it has them: walking and running, in place, a cycle each), sampled evenly
        struct clip
        {
            scalar duration = 0.0;                      // seconds: a cycle (two steps)
            scalar speed = 0.0;                         // m/s: how fast its feet on the ground go back (its pace)
            scalar plant = 0.0;                         // 0 .. 1: where in its cycle its left foot is furthest forward (its heel striking)
            std::vector<std::vector<neogfx::vec4>> rotations;   // (by frame, by joint: as its parent turns it)
            std::vector<vec3> hips;                     // (by frame: its hips' position, in metres, in the skeleton's parent's axes)
        };
        std::optional<clip> walking;
        std::optional<clip> running;
    };

    // how a soldier's legs are going: which way they're turned (see neogames::scene::turn_legs: running sideways or backwards,
    // its hips turn part of the way to the way it is going, its upper body facing its aim, and its steps the rest of the way)
    // and, a CT, where it is in its clips' cycle (from its left heel striking) and its speed (see advance_ct)
    struct ct_gait : neogames::scene::leg_turn
    {
        scalar cycle = 0.0;     // 0 .. 1
        scalar speed = 0.0;     // m/s, over the ground
    };

    struct ct_rig
    {
        neogfx::scene_graph::index armature;
        std::vector<neogfx::scene_graph::index> joints;
        neogfx::scene_graph::index body;
        neogfx::scene_graph::index rifle;               // (a child of the soldier's rifle)
    };

    // the meshes (and their materials) of soldiers, added to a graph once
    soldier_assets add_soldier_assets(neogfx::scene_graph::scene_graph_3d& aGraph);
    // oversized paper clips (for comic effect: litter, lying about), lying flat about their middle, their length along x, a mesh for
    // each colour (bare steel, and vinyl coated), added to a graph once; aFar: simpler (about a sixth of the triangles), to draw from afar
    std::vector<neogfx::scene_graph::index> add_paper_clips(neogfx::scene_graph::scene_graph_3d& aGraph, bool aFar = false);
    // a character model (a CT's, or a cyborg's) and its rifle model (glTF files), added to a graph once (out of its scene: their
    // nodes but a template); none if a file is missing or isn't a rigged character (Mixamo's joints) and a rifle; its rifle
    // another's (aRifleOf: the rifle model not loaded again), if given
    std::optional<ct_assets> add_ct_assets(neogfx::scene_graph::scene_graph_3d& aGraph, std::string const& aCharacterFile, std::string const& aRifleFile,
        ct_assets const* aRifleOf = nullptr);
    // a soldier's CT: its skeleton and body (under the soldier's root) and rifle (on the soldier's rifle)
    ct_rig add_ct(neogfx::scene_graph::scene_graph_3d& aGraph, ct_assets const& aAssets, soldier_rig const& aSoldier, std::string const& aName);
    // a CT's gait, a moment on (its legs turned first: see neogames::scene::turn_legs): on its feet, its cycle turning as fast as
    // its clips' feet keep pace with the ground at its speed (going forwards, or backwards)
    void advance_ct(ct_assets const& aAssets, ct_gait& aGait, scalar aSpeed, bool aOnItsFeet, scalar aDelta);
    // pose a CT as its soldier is posed (see pose_soldier): its hips, torso, head and feet turned as the soldier's are, its legs reaching
    // for the soldier's feet and, alive, its hands for its rifle's grips (dead: for the soldier's hands); on its feet and moving, its
    // hips and legs as its clips have them (walking, running, or between the two, at aGait), and the soldier's hips (so its torso and
    // rifle) moved with its own
    void pose_ct(neogfx::scene_graph::scene_graph_3d& aGraph, ct_assets const& aAssets, ct_rig const& aRig, soldier_rig const& aSoldier, bool aAlive,
        soldier_pose const& aPose, ct_gait const& aGait);
    // the skeletons ragdolls are made for (see make_ragdoll): a soldier's (a cyborg's), and a CT's (a human's)
    ragdoll_skeleton soldier_skeleton(soldier_rig const& aSoldier);
    ragdoll_skeleton ct_skeleton(ct_assets const& aAssets, ct_rig const& aRig);
    // pose a dead soldier (a cyborg) or CT as its ragdoll's bones lie (aBones), its soldier's root as it was when it died (aOrigin)
    void pose_soldier_ragdoll(neogfx::scene_graph::scene_graph_3d& aGraph, soldier_rig const& aSoldier, neogfx::scene_graph::i_node::trs_transform const& aOrigin,
        std::array<bone_pose, BoneCount> const& aBones);
    void pose_ct_ragdoll(neogfx::scene_graph::scene_graph_3d& aGraph, ct_assets const& aAssets, ct_rig const& aRig, soldier_rig const& aSoldier,
        neogfx::scene_graph::i_node::trs_transform const& aOrigin, std::array<bone_pose, BoneCount> const& aBones);
    // a soldier of the red or the blue team: its nodes (a root and, under it, its skeleton, body, rifle and flash) and its skin
    soldier_rig add_soldier(neogfx::scene_graph::scene_graph_3d& aGraph, soldier_assets const& aAssets, std::string const& aName, bool aRed);
    // pose a soldier: its root's and joints' transformations
    void pose_soldier(neogfx::scene_graph::scene_graph_3d& aGraph, soldier_rig const& aRig, soldier_pose const& aPose);
}
