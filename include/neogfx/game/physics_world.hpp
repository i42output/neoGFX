// physics_world.hpp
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
#include <functional>
#include <optional>
#include <vector>

#include <neogfx/core/numerical.hpp>
#include <neogfx/core/event.hpp>
#include <neogfx/game/i_ecs.hpp>

namespace neogfx::game
{
    // the 3D physics engines: neoGFX's own (simple_physics_3d) and those neoGFX was built with (NEOGFX_PHYSICS_JOLT etc.: see
    // engine_physics)
    enum class physics_engine : std::int32_t
    {
        NeoGfx  = 0x00000000,
        Jolt    = 0x00000001,
        Bullet  = 0x00000002,
        PhysX   = 0x00000003,
        Box3D   = 0x00000004,
        PhysXGpu = 0x00000005   // (PhysX, on an NVIDIA GPU, if there is one: see physx_physics_3d::use_gpu)
    };

    inline std::vector<physics_engine> const& available_physics_engines()
    {
        static std::vector<physics_engine> const sAvailable
        {
            physics_engine::NeoGfx,
#ifdef NEOGFX_PHYSICS_JOLT
            physics_engine::Jolt,
#endif
#ifdef NEOGFX_PHYSICS_BULLET
            physics_engine::Bullet,
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
            physics_engine::PhysX,
#ifdef NEOGFX_PHYSICS_PHYSX_GPU
            physics_engine::PhysXGpu,
#endif
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
            physics_engine::Box3D,
#endif
        };
        return sAvailable;
    }

    // what an engine did in its last step, if it says (PhysX: see physics_world_3d::statistics)
    struct physics_statistics
    {
        std::uint32_t activeBodies = 0u;    // (awake)
        std::uint32_t pairs = 0u;           // (pairs near enough to be tested)
        std::uint32_t cpuPairs = 0u;        // (those tested on the CPU and touching: none, simulating on the GPU, unless it can't do them)
        std::uint32_t gpuContacts = 0u;     // (contacts made on the GPU)
        scalar waitMs = 0.0;                // (milliseconds the stepping thread waited for it, smoothed)
    };

    // A 3D physics world on an ECS (e.g. a scene_graph_canvas's, whose scene's colliders are then its static bodies), whichever
    // engine has it: the engine's system, made on the ECS (one world to an ECS, at a time: it takes its engine off the ECS as it
    // goes, the bodies staying, for the next), stepped
    // in fixed time steps (see game_world::set_physics_pump: the ECS's world clock's). Its bodies are the ECS's entities with
    // rigid_body and box_collider_3d components, taken as engine_physics says (a collider without a rigid body is static; with
    // one, dynamic if its mass is positive, else kinematic; colliders whose masks share a bit don't collide). The engines resolve
    // collisions; neoGFX's own only reports them unless asked to (see enable_collision_response), and turns bodies by their
    // spin alone: collisions don't turn them (but for bodies joined by joints). Joints (entities with joint_3d components: see
    // joint.hpp) join its bodies, under every engine (e.g. a ragdoll's: limited as a body's joints are, with springs and friction).
    class physics_world_3d
    {
    public:
        // (an engine that wasn't built: neoGFX's own)
        physics_world_3d(i_ecs& aEcs, physics_engine aEngine, scalar aTimeStep);
        ~physics_world_3d();
        physics_world_3d(physics_world_3d const&) = delete;
        physics_world_3d& operator=(physics_world_3d const&) = delete;
    public:
        physics_engine engine() const;
        // is the engine simulating on the GPU? (PhysX's can: see physx_physics_3d::gpu)
        bool gpu() const;
        // (a body put to sleep (e.g. one placed at rest, among many: none moving until disturbed): see engine_physics::put_to_sleep
        // (Jolt, Bullet, PhysX, Box3D) and simple_physics::put_to_sleep (neoGFX's own))
        void put_to_sleep(entity_id aEntity);
        // how many time steps the last advance took
        std::uint32_t steps() const;
        // (of the last step; none, if the engine doesn't say)
        std::optional<physics_statistics> statistics() const;
        i_ecs& ecs() const;
        scalar time_step() const;
        void set_gravity(vec3f const& aGravity);
        // neoGFX's own engine: collisions resolved too (see simple_physics_3d::enable_collision_response; the engines always resolve them)
        void enable_collision_response(float aRestitution = 0.0f, float aFriction = 0.5f);
        // aSteps time steps
        void step(std::uint32_t aSteps = 1u);
        // aSeconds (at most aMaximum of them): as many time steps as fit, the rest carried to the next call
        void advance(scalar aSeconds, scalar aMaximum = 0.1);
    public:
        // after each step: the pairs touching, and after each, which way and how far they overlap (as engine_physics's)
        neolib::i_event<entity_id, entity_id>& collision();
        neolib::i_event<entity_id, entity_id, vec3 const&, scalar>& contact();
    private:
        template <typename Physics, typename Detector>
        void use();
    private:
        i_ecs& iEcs;
        std::vector<system_id> iSystems;    // (the engine's, made on the ECS)
        physics_engine iEngine;
        bool iGpu = false;
        scalar iTimeStep;
        std::function<void(std::uint32_t)> iStep;
        std::function<void(entity_id)> iPutToSleep;
        std::function<physics_statistics()> iStatistics;
        std::uint32_t iSteps = 0u;
        neolib::i_event<entity_id, entity_id>* iCollision = nullptr;
        neolib::i_event<entity_id, entity_id, vec3 const&, scalar>* iContact = nullptr;
        scalar iOwed = 0.0;
    };
}
