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
#include <cstdint>
#include <optional>
#include <vector>

#include <neogfx/core/numerical.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/game/ecs_ids.hpp>
#include <neogfx/game/i_ecs.hpp>
#include <neogfx/game/entity_archetype.hpp>

namespace shooter
{
    using neogfx::scalar;
    using neogfx::vec3;
    using neogfx::vec4;

    // A dead soldier's body as physics has it (a ragdoll): its bones (capsules: rigid bodies) joined by joints (see
    // neogfx::game::joint_3d: limited as a body's are), its muscles (the joints' springs, holding it as it stood, and their friction)
    // giving out as it dies. A human crumples, its legs going first; a cyborg (heavier, its joints servos, stiff with friction)
    // dies as its machinery fails, one of a few ways (see death).
    enum ragdoll_bone : std::size_t
    {
        Pelvis, Torso, Skull,
        UpperArmLeft, ForearmLeft, UpperArmRight, ForearmRight,
        ThighLeft, ShinLeft, FootLeft, ThighRight, ShinRight, FootRight,
        BoneCount
    };

    // a bone as a skeleton has it: the node whose transformation (in the world) the bone's is (where it starts, and how it's
    // turned), and in the bind pose (a soldier's space: its feet at the origin, facing -z) where that node is, how it's turned, the
    // capsule's ends and how thick it is, and how heavy (kg)
    struct ragdoll_bone_spec
    {
        neogfx::scene_graph::index node;
        vec3 bindStart;
        vec4 bindRotation;
        vec3 bindFrom;      // (the capsule's ends)
        vec3 bindTo;
        vec3 bindAim;       // (the way the bone points, from its start: what its joint swings and twists about)
        scalar radius;
        scalar mass;
    };

    struct ragdoll_skeleton
    {
        std::array<ragdoll_bone_spec, BoneCount> bones;
        bool metal = false; // (a cyborg's)
    };

    // how it dies (a human crumples; a cyborg's servos seize (and it topples, stiff), its knees fail (and it pitches forward), it
    // short-circuits (spasms, then goes still) or its power fails (and it sags))
    enum class death
    {
        Crumple,
        Seize,
        Buckle,
        Spasm,
        PowerDown
    };

    // a bone where it is (in the world)
    struct bone_pose
    {
        vec3 position;
        vec4 rotation;
    };

    struct ragdoll
    {
        death how = death::Crumple;
        std::array<neogfx::game::entity_id, BoneCount> bodies;
        std::array<neogfx::game::entity_id, BoneCount> joints;  // (each bone's to its parent's: none for its pelvis)
        std::array<vec4, BoneCount> stance;                     // (each joint's rotation as it died: what its muscles hold)
        std::array<vec4, BoneCount> twitch;                     // (a spasm's: where each joint is being jerked to)
        std::array<scalar, BoneCount> twitchIn;
        std::array<scalar, BoneCount> giveOut;                  // (seconds: a muscle's, before it's gone)
        scalar spasm = 0.0;                                     // (seconds a spasm lasts)
        vec3 forwards;                                          // (the way it faced as it died: on the ground)
        scalar time = 0.0;                                      // (since it died)
        std::uint32_t random = 0u;
    };

    // where sparks fly from (a cyborg's failing servos): a point, and how many
    struct spark_burst
    {
        vec3 point;
        int count;
    };

    // the physics world's archetypes: a ragdoll's bones (rigid bodies with colliders) and its joints
    neogfx::game::entity_archetype const& ragdoll_body_archetype();
    neogfx::game::entity_archetype const& ragdoll_joint_archetype();
    // a ragdoll, in a physics world (its ECS), made of a skeleton as it is (aWorld: its graph's nodes' world transformations),
    // moving at aVelocity, pushed away from the round that killed it (aPush: at its head (aHeadshot), else its chest); its bodies'
    // colliders' mask aMask (they don't collide with each other); a cyborg's death chosen (a human's: it crumples) by chance
    // (aSeed) and by where it was hit
    ragdoll make_ragdoll(neogfx::game::i_ecs& aPhysics, ragdoll_skeleton const& aSkeleton, std::vector<std::optional<neogfx::mat44>> const& aWorld,
        vec3 const& aVelocity, vec3 const& aPush, bool aHeadshot, std::uint64_t aMask, std::uint32_t aSeed);
    // its muscles a moment on (as it dies); sparks flying from it, if it's a cyborg's, in aSparks
    void animate_ragdoll(neogfx::game::i_ecs& aPhysics, ragdoll& aRagdoll, bool aMetal, scalar aDelta, std::vector<spark_burst>& aSparks);
    // its bones where they are
    std::array<bone_pose, BoneCount> ragdoll_bones(neogfx::game::i_ecs& aPhysics, ragdoll const& aRagdoll);
    void destroy_ragdoll(neogfx::game::i_ecs& aPhysics, ragdoll const& aRagdoll);
}
