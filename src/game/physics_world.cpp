// physics_world.cpp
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

#include <neogfx/neogfx.hpp>

#include <algorithm>
#include <type_traits>

#include <neogfx/game/i_ecs.hpp>
#include <neogfx/game/component.hpp>
#include <neogfx/game/clock.hpp>
#include <neogfx/game/game_world.hpp>
#include <neogfx/game/physics.hpp>
#include <neogfx/game/collision_detector.hpp>
#include <neogfx/game/simple_physics.hpp>
#include <neogfx/game/engine_physics.hpp>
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
#include <neogfx/game/physics_world.hpp>

namespace neogfx::game
{
    physics& standard_physics(i_ecs& aEcs);

    physics_world_3d::physics_world_3d(i_ecs& aEcs, physics_engine aEngine, scalar aTimeStep) :
        iEcs{ aEcs },
        iEngine{ std::find(available_physics_engines().begin(), available_physics_engines().end(), aEngine) != available_physics_engines().end() ?
            aEngine : physics_engine::NeoGfx },
        iTimeStep{ aTimeStep }
    {
        switch (iEngine)
        {
#ifdef NEOGFX_PHYSICS_JOLT
        case physics_engine::Jolt:
            use<jolt_physics_3d, jolt_physics_3d>();
            break;
#endif
#ifdef NEOGFX_PHYSICS_BULLET
        case physics_engine::Bullet:
            use<bullet_physics_3d, bullet_physics_3d>();
            break;
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
        case physics_engine::PhysX:
        case physics_engine::PhysXGpu:
            physx_physics_3d::use_gpu(iEngine == physics_engine::PhysXGpu);
            use<physx_physics_3d, physx_physics_3d>();
            iGpu = iEcs.system<physx_physics_3d>().gpu();
            iStatistics = [this]() { return iEcs.system<physx_physics_3d>().statistics(); };
            break;
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
        case physics_engine::Box3D:
            use<box3d_physics_3d, box3d_physics_3d>();
            break;
#endif
        default:
            use<simple_physics_3d, collision_detector_3d>();
            break;
        }
        // (stepped in fixed steps)
        auto& gameWorld = iEcs.system<game_world>();
        gameWorld.set_physics_pump(physics_pump::Step);
        gameWorld.set_time_step(aTimeStep);
        auto& worldClock = iEcs.shared_component<game::clock>()[0];
        worldClock.timestepGrowth = 1.0;
        worldClock.maximumTimestep = worldClock.timestep;
    }

    physics_world_3d::~physics_world_3d()
    {
        // (its engine, then (neoGFX's own) its collision detector)
        for (auto const& system : iSystems)
            iEcs.destroy_system(system);
    }

    template <typename Physics, typename Detector>
    void physics_world_3d::use()
    {
        auto& physics = iEcs.system<Physics>();
        iSystems.push_back(Physics::meta::id());
        if constexpr (!std::is_same_v<Physics, Detector>)
            iSystems.push_back(Detector::meta::id());
        iStep = [&physics](std::uint32_t aSteps) { physics.step(aSteps); };
        iPutToSleep = [&physics](entity_id aEntity) { physics.put_to_sleep(aEntity); };
        iCollision = &iEcs.system<Detector>().collision();
        iContact = &iEcs.system<Detector>().contact();
    }

    physics_engine physics_world_3d::engine() const
    {
        return iEngine;
    }

    bool physics_world_3d::gpu() const
    {
        return iGpu;
    }

    void physics_world_3d::put_to_sleep(entity_id aEntity)
    {
        if (iPutToSleep)
            iPutToSleep(aEntity);
    }

    std::uint32_t physics_world_3d::steps() const
    {
        return iSteps;
    }

    std::optional<physics_statistics> physics_world_3d::statistics() const
    {
        if (iStatistics)
            return iStatistics();
        return {};
    }

    i_ecs& physics_world_3d::ecs() const
    {
        return iEcs;
    }

    scalar physics_world_3d::time_step() const
    {
        return iTimeStep;
    }

    void physics_world_3d::set_gravity(vec3f const& aGravity)
    {
        standard_physics(iEcs).uniformGravity = aGravity;
    }

    void physics_world_3d::enable_collision_response(float aRestitution, float aFriction)
    {
        if (iEngine == physics_engine::NeoGfx)
            iEcs.system<simple_physics_3d>().enable_collision_response(aRestitution, aFriction);
    }

    void physics_world_3d::step(std::uint32_t aSteps)
    {
        if (aSteps > 0u)
            iStep(aSteps);
    }

    void physics_world_3d::advance(scalar aSeconds, scalar aMaximum)
    {
        iOwed += std::clamp(aSeconds, 0.0, aMaximum);
        auto const steps = static_cast<std::uint32_t>(iOwed / iTimeStep);
        iOwed -= steps * iTimeStep;
        iSteps = steps;
        step(steps);
    }

    neolib::i_event<entity_id, entity_id>& physics_world_3d::collision()
    {
        return *iCollision;
    }

    neolib::i_event<entity_id, entity_id, vec3 const&, scalar>& physics_world_3d::contact()
    {
        return *iContact;
    }
}
