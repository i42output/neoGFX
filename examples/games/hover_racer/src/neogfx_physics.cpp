/*
neogfx C++ App/Game Engine - Examples - Games - Hover Racer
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

#include <hover_racer/neogfx_physics.hpp>

#include <algorithm>
#include <cmath>

#include <neogfx/game/clock.hpp>
#include <neogfx/game/time.hpp>
#include <neogfx/game/game_world.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/box_collider.hpp>
#include <neogfx/game/collision_detector.hpp>
#include <neogfx/game/simple_physics.hpp>
#ifdef NEOGFX_PHYSICS_JOLT
#include <neogfx/game/jolt_physics.hpp>
#endif
#ifdef NEOGFX_PHYSICS_BULLET
#include <neogfx/game/bullet_physics.hpp>
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
#include <neogfx/game/physx_physics.hpp>
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
#include <neogfx/game/box3d_physics.hpp>
#endif

namespace hover_racer
{
    namespace
    {
        std::shared_ptr<ng::game::ecs> make_physics_ecs(neogfx_physics::engine aEngine)
        {
            auto constexpr flags = ng::game::ecs_flags::Default | ng::game::ecs_flags::NoThreads;
            switch (aEngine)
            {
#ifdef NEOGFX_PHYSICS_JOLT
            case neogfx_physics::engine::Jolt:
                return ng::game::make_ecs<ng::game::jolt_physics_3d>(flags);
#endif
#ifdef NEOGFX_PHYSICS_BULLET
            case neogfx_physics::engine::Bullet:
                return ng::game::make_ecs<ng::game::bullet_physics_3d>(flags);
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
            case neogfx_physics::engine::PhysX:
                return ng::game::make_ecs<ng::game::physx_physics_3d>(flags);
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
            case neogfx_physics::engine::Box3D:
                return ng::game::make_ecs<ng::game::box3d_physics_3d>(flags);
#endif
            default:
                return ng::game::make_ecs<ng::game::simple_physics_3d>(flags);
            }
        }
    }

    std::vector<neogfx_physics::engine> const& neogfx_physics::available()
    {
        static std::vector<engine> const sAvailable
        {
            engine::NeoGfx,
#ifdef NEOGFX_PHYSICS_JOLT
            engine::Jolt,
#endif
#ifdef NEOGFX_PHYSICS_BULLET
            engine::Bullet,
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
            engine::PhysX,
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
            engine::Box3D,
#endif
        };
        return sAvailable;
    }

    neogfx_physics::neogfx_physics(engine aEngine) :
        iEngine{ std::find(available().begin(), available().end(), aEngine) != available().end() ? aEngine : engine::NeoGfx },
        iEcs{ make_physics_ecs(iEngine) },
        iArchetype{ "Hover Craft", { ng::game::rigid_body::meta::id(), ng::game::box_collider_3d::meta::id() } }
    {
        // stepped by advance() each frame, not by the ECS's timer (whose steps can arrive in bursts, as and when the
        // event loop services it)
        iEcs->system<ng::game::game_world>().set_physics_pump(ng::game::physics_pump::Step);
        // fixed steps of the race's time step (the world clock's step doesn't grow when catching up)
        iEcs->system<ng::game::game_world>().set_time_step(race::TimeStep);
        auto& worldClock = iEcs->shared_component<ng::game::clock>()[0];
        worldClock.timestepGrowth = 1.0;
        worldClock.maximumTimestep = worldClock.timestep;

        iSink += ~~~~iEcs->system<ng::game::game_world>().ApplyingPhysics([this](ng::game::step_time) { applying_physics(); });
        iSink += ~~~~iEcs->system<ng::game::game_world>().PhysicsApplied([this](ng::game::step_time) { physics_applied(); });
        switch (iEngine)
        {
#ifdef NEOGFX_PHYSICS_JOLT
        case engine::Jolt:
            use<ng::game::jolt_physics_3d, ng::game::jolt_physics_3d>();
            break;
#endif
#ifdef NEOGFX_PHYSICS_BULLET
        case engine::Bullet:
            use<ng::game::bullet_physics_3d, ng::game::bullet_physics_3d>();
            break;
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
        case engine::PhysX:
            use<ng::game::physx_physics_3d, ng::game::physx_physics_3d>();
            break;
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
        case engine::Box3D:
            use<ng::game::box3d_physics_3d, ng::game::box3d_physics_3d>();
            break;
#endif
        default:
            use<ng::game::simple_physics_3d, ng::game::collision_detector_3d>();
            break;
        }
    }

    // stepped by Physics; the crafts touching reported by Detector's Collision
    template <typename Physics, typename Detector>
    void neogfx_physics::use()
    {
        iStep = [this](std::uint32_t aSteps) { iEcs->system<Physics>().step(aSteps); };
        iSink += ~~~~iEcs->system<Detector>().Collision([this](ng::game::entity_id aFirst, ng::game::entity_id aSecond)
        {
            collision(aFirst, aSecond);
        });
    }

    neogfx_physics::engine neogfx_physics::which() const
    {
        return iEngine;
    }

    neogfx_physics::~neogfx_physics()
    {
        iSink.clear();
    }

    void neogfx_physics::restart(race& aRace)
    {
        iRace = &aRace;
        if (iEntities.size() != aRace.crafts().size())
            create_bodies(aRace);
        auto& bodies = iEcs->component<ng::game::rigid_body>();
        ng::game::scoped_component_lock lock{ bodies };
        for (std::size_t i = 0; i < iEntities.size(); ++i)
        {
            auto& body = bodies.entity_record_no_lock(iEntities[i]);
            body.position = aRace.world_position(i).as<float>();
            body.velocity = aRace.world_velocity(i).as<float>();
            body.acceleration = ng::vec3f{};
        }
        set_headings();
        iCandidates.clear();
        iAccumulator = 0.0;
    }

    void neogfx_physics::advance(race& aRace, scalar aDelta_s)
    {
        iRace = &aRace;
        if (iEntities.size() != aRace.crafts().size())
            restart(aRace);
        if (aDelta_s <= 0.0)
            return; // paused
        // the fixed steps owed to this frame, as the race's own integration takes them
        iAccumulator += std::clamp(aDelta_s, 0.0, 0.25);
        auto const owed = static_cast<std::uint32_t>(iAccumulator / race::TimeStep);
        iStep(owed);
        iAccumulator -= static_cast<scalar>(owed) * race::TimeStep;
        aRace.set_interpolation(iAccumulator / race::TimeStep);
    }

    bool neogfx_physics::integrating() const
    {
        return iRace != nullptr && iRace->integrator() == this;
    }

    void neogfx_physics::create_bodies(race& aRace)
    {
        for (auto entity : iEntities)
            iEcs->destroy_entity(entity);
        iEntities.clear();
        // the broadphase box: axis aligned (the rigid body's heading isn't used), so big enough for any heading (the race's
        // contact test, see race::collide, is up to 5.2m along the track and 2.8m across it: at most 5.9m on either world axis)
        ng::game::vertices hull;
        for (float x : { -3.0f, 3.0f })
            for (float y : { -1.0f, 1.0f })
                for (float z : { -3.0f, 3.0f })
                    hull.push_back(ng::vec3f{ x, y, z });
        ng::game::box_collider_3d collider{ 0x0ull, hull };
        // an engine resolves the crafts' collisions itself: each craft is a capsule along its heading (see set_headings), 5.2m 
        // long and 2.8m across (as the race's contact test)
        if (iEngine != engine::NeoGfx)
        {
            collider.hull = { ng::vec3f{ 0.0f, 0.0f, -1.2f }, ng::vec3f{ 0.0f, 0.0f, 1.2f } };
            collider.shape = ng::game::collider_shape::Hull;
            collider.radius = 1.4f;
        }
        // n.b. the collider's mask excludes: colliders sharing a bit of it don't collide (see aabb_octree::collisions), so
        // none (every craft collides with every other)
        for (std::size_t i = 0; i < aRace.crafts().size(); ++i)
            iEntities.push_back(iEcs->create_entity(iArchetype,
                ng::game::rigid_body{ aRace.world_position(i).as<float>(), 1.0f },
                collider));
    }

    void neogfx_physics::set_headings()
    {
        if (iEngine == engine::NeoGfx || iRace == nullptr)
            return;
        auto& bodies = iEcs->component<ng::game::rigid_body>();
        for (std::size_t i = 0; i < iEntities.size(); ++i)
        {
            auto& body = bodies.entity_record_no_lock(iEntities[i]);
            // (y up: the yaw turning z to the craft's heading)
            auto const forward = iRace->pose(i).forward;
            body.angle = ng::vec3f{ 0.0f, static_cast<float>(std::atan2(forward.x, forward.z)), 0.0f };
            body.spin = ng::vec3f{};
        }
    }

    void neogfx_physics::applying_physics()
    {
        // n.b. simple_physics holds the rigid body and collider locks while it steps
        iCandidates.clear();
        iStepping = false;
        if (!integrating())
            return;
        iStepping = iRace->begin_step();
        auto& bodies = iEcs->component<ng::game::rigid_body>();
        for (std::size_t i = 0; i < iEntities.size(); ++i)
        {
            auto& body = bodies.entity_record_no_lock(iEntities[i]);
            // (an engine turns a body's acceleration by its angle (its heading: see set_headings): so given in the body's frame)
            if (iStepping)
                body.acceleration = rotation_matrix(-body.angle) * iRace->world_acceleration(i).as<float>();
            else
            {
                body.acceleration = ng::vec3f{};
                body.velocity = ng::vec3f{};
            }
        }
    }

    void neogfx_physics::physics_applied()
    {
        if (!integrating())
            return;
        auto& bodies = iEcs->component<ng::game::rigid_body>();
        if (iStepping)
        {
            for (std::size_t i = 0; i < iEntities.size(); ++i)
            {
                auto const& body = bodies.entity_record_no_lock(iEntities[i]);
                iRace->set_world_state(i, body.position.as<scalar>(), body.velocity.as<scalar>());
            }
            iRace->end_step(&iCandidates);
        }
        // back on the circuit
        for (std::size_t i = 0; i < iEntities.size(); ++i)
        {
            auto& body = bodies.entity_record_no_lock(iEntities[i]);
            body.position = iRace->world_position(i).as<float>();
            body.velocity = iRace->world_velocity(i).as<float>();
        }
        set_headings();
    }

    void neogfx_physics::collision(ng::game::entity_id aFirst, ng::game::entity_id aSecond)
    {
        auto const first = craft_of(aFirst);
        auto const second = craft_of(aSecond);
        if (first && second)
            iCandidates.emplace_back(*first, *second);
    }

    std::optional<std::size_t> neogfx_physics::craft_of(ng::game::entity_id aEntity) const
    {
        auto const existing = std::find(iEntities.begin(), iEntities.end(), aEntity);
        if (existing == iEntities.end())
            return {};
        return static_cast<std::size_t>(std::distance(iEntities.begin(), existing));
    }
}
