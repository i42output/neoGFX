// ragdoll.hpp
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

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/game/ecs_ids.hpp>
#include <neogfx/game/i_ecs.hpp>
#include <neogfx/game/entity_archetype.hpp>
#include <neogfx/game/joint.hpp>

namespace neogfx::game
{
    // A ragdoll: a skeleton's bones as capsules (dynamic bodies: rigid_body and box_collider_3d components) joined, each to its
    // parent's, by joints (joint_3d entities), in a physics world (its ECS: see physics_world_3d), made of the skeleton as it is
    // posed (its nodes' world transformations). Its joints' frames are found from its bind pose (whose space has +y up and faces
    // -z, as glTF's and a scene_graph_3d's do): a ball joint's z is the way its bone points (what it swings and twists about),
    // its x across that (as near the way the skeleton faces as it can be); a hinge's z is its axis. Each joint's spring's target
    // is how it was as it was made (its stance), holding the bones as they were, its spring and friction off (see joint_3d: turn
    // them up to hold it, or set its target, to move it).
    struct ragdoll_bone
    {
        std::optional<std::size_t> parent;  // (the bone it joins (an index into the skeleton's bones); none: its root)
        scene_graph::index node;            // (whose world transformation the bone's is: where it starts, and how it's turned)
        vec3 bindStart;                     // (the node, in the bind pose: where it is, and how it's turned)
        vec4 bindRotation;
        vec3 bindFrom;                      // (the capsule's ends, in the bind pose)
        vec3 bindTo;
        vec3 bindAim;                       // (the way the bone points, from its start, in the bind pose)
        scalar radius;                      // (the capsule's)
        scalar mass;                        // (kg)
        // its joint to its parent: a ball (swinging as far as swing (radians) about its cone, its cone tilted forwards by tilt;
        // twisting either way as far as twist), or a hinge about hingeAxis (in the bind pose), bending from lowerBend to upperBend
        // (positively: anticlockwise about its axis)
        joint_type joint = joint_type::Ball;
        scalar swing = 0.0;
        scalar twist = 0.0;
        scalar tilt = 0.0;
        vec3 hingeAxis = vec3{ 1.0, 0.0, 0.0 };
        scalar lowerBend = 0.0;
        scalar upperBend = 0.0;
    };

    // a bone where it is (in the world)
    struct ragdoll_bone_pose
    {
        vec3 position;
        vec4 rotation;
    };

    struct ragdoll
    {
        std::vector<entity_id> bodies;      // (by bone)
        std::vector<entity_id> joints;      // (by bone: its joint to its parent's; null_entity for its root)
        std::vector<vec4> stance;           // (by bone: its joint's rotation (its second frame from its first) as it was made)
    };

    // the archetypes of a ragdoll's bones (rigid bodies with colliders) and its joints (to register with its physics world's ECS)
    entity_archetype const& ragdoll_body_archetype();
    entity_archetype const& ragdoll_joint_archetype();
    // a ragdoll, in a physics world (its ECS), of a skeleton's bones (aBones; parents before their children) as they are (aWorld:
    // the skeleton's graph's nodes' world transformations), each moving at its velocity in aVelocities (none: still); its bodies'
    // colliders' mask aMask (so that, sharing a bit, they don't collide with each other)
    ragdoll make_ragdoll(i_ecs& aPhysics, std::span<ragdoll_bone const> aBones, std::vector<std::optional<mat44>> const& aWorld,
        std::span<vec3 const> aVelocities, std::uint64_t aMask);
    // its bones where they are
    std::vector<ragdoll_bone_pose> ragdoll_bones(i_ecs& aPhysics, ragdoll const& aRagdoll);
    void destroy_ragdoll(i_ecs& aPhysics, ragdoll const& aRagdoll);
}
