// simple_physics.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2018, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neogfx/core/async_thread.hpp>
#include <neogfx/game/ecs.hpp>
#include <neogfx/game/mesh_render_cache.hpp>
#include <neogfx/game/simple_physics.hpp>

namespace neogfx::game
{
    physics& standard_physics(i_ecs& aEcs)
    {
        if (!aEcs.shared_component_registered<physics>())
            aEcs.register_shared_component<physics>();
        if (aEcs.shared_component<physics>().component_data().empty())
            aEcs.populate_shared<physics>("Standard Universe", physics{ 6.67408e-11f });
        return aEcs.shared_component<physics>()[0];
    }

    template <typename ColliderType>
    simple_physics<ColliderType>::simple_physics(i_ecs& aEcs) :
        system<rigid_body, ColliderType>{ aEcs },
        iTime{ aEcs.system<game::time>() },
        iWorldClock{ aEcs.shared_component<game::clock>()[0] },
        iGameWorld{ aEcs.system<game_world>() },
        iCollisionDetector{ aEcs.system<collision_detector_t<ColliderType>>() },
        iPhysicalConstants{ standard_physics(aEcs) },
        iInfos{ aEcs.component<entity_info>() },
        iRigidBodies{ aEcs.component<rigid_body>() },
        iColliders{ aEcs.component<collider_type>() }
    {
        iSink += iCollisionDetector.Contact([this](entity_id aFirst, entity_id aSecond, vec3 const& aNormal, scalar aDepth)
        {
            if (!iResponse)
                return;
            std::scoped_lock lock{ iContactsMutex };
            iContacts.push_back(contact{ aFirst, aSecond, aNormal.as<float>(), static_cast<float>(aDepth) });
        });
        this->start_thread_if();
    }

    template <typename ColliderType>
    simple_physics<ColliderType>::~simple_physics()
    {
    }

    template <typename ColliderType>
    const system_id& simple_physics<ColliderType>::id() const
    {
        return meta::id();
    }

    template <typename ColliderType>
    const i_string& simple_physics<ColliderType>::name() const
    {
        return meta::name();
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::apply()
    {
        if (!this->can_apply())
            throw cannot_apply();
        if (this->paused())
            return false;
        if (iGameWorld.physics_pump() != physics_pump::Event)
            return false;

        return step_until(iTime.system_time());
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::step(std::uint32_t aSteps)
    {
        if (!this->can_apply())
            throw cannot_apply();
        if (this->paused())
            return false;
        if (iGameWorld.physics_pump() != physics_pump::Step || aSteps == 0u)
            return false;

        return step_until(iWorldClock.time.load() + iWorldClock.timestep * static_cast<step_time>(aSteps) - 1);
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::step_until(step_time aTime)
    {
        this->start_update();

        std::optional<scoped_component_lock<decltype(iRigidBodies), decltype(iColliders)>> lock;
        lock.emplace(iRigidBodies, iColliders);

        auto const now = aTime;
        auto const uniformGravity = iPhysicalConstants.uniformGravity != std::nullopt ?
            *iPhysicalConstants.uniformGravity : vec3f{};
        bool didWork = false;
        auto currentTimestep = iWorldClock.timestep;
        auto previousTime = iWorldClock.time.load();
        auto nextTime = previousTime + currentTimestep;
        while ((previousTime = iWorldClock.time.load()) <= now)
        {
            auto elapsedTime = static_cast<float>(from_step_time(nextTime - previousTime).count());
            this->start_update(1);
            iGameWorld.ApplyingPhysics(previousTime);
            this->start_update(2);
            bool useUniversalGravitation = (universal_gravitation_enabled() && iPhysicalConstants.gravitationalConstant != 0.0);
            if (useUniversalGravitation)
                iRigidBodies.sort([](const rigid_body& lhs, const rigid_body& rhs) { return lhs.mass > rhs.mass; });
            auto firstMassless = useUniversalGravitation ?
                std::find_if(iRigidBodies.component_data().begin(), iRigidBodies.component_data().end(), [](const rigid_body& body) { return body.mass == 0.0; }) :
                iRigidBodies.component_data().begin();
            for (auto& rigidBody1 : iRigidBodies.component_data())
            {
                auto entity1 = iRigidBodies.entity(rigidBody1);
                auto const& entity1Info = iInfos.entity_record_no_lock(entity1);
                if (entity1Info.destroyed)
                    continue; // todo: add support for skip iterators
                didWork = true;
                vec3f totalForce = rigidBody1.mass * uniformGravity;
                if (useUniversalGravitation)
                {
                    for (auto iterRigidBody2 = iRigidBodies.component_data().begin(); iterRigidBody2 != firstMassless; ++iterRigidBody2)
                    {
                        auto& rigidBody2 = *iterRigidBody2;
                        auto entity2 = iRigidBodies.entity(rigidBody2);
                        auto const& entity2Info = iInfos.entity_record(entity2);
                        if (entity2Info.destroyed)
                            continue; // todo: add support for skip iterators
                        vec3f distance = rigidBody1.position - rigidBody2.position;
                        if (distance.magnitude() > 0.0f) // avoid division by zero or rigidBody1 == rigidBody2
                            totalForce += -iPhysicalConstants.gravitationalConstant * rigidBody2.mass * rigidBody1.mass * distance / std::pow(distance.magnitude(), 3.0f);
                    }
                }
                // GCSE-level physics (Newtonian) going on here... :)
                // v = u + at
                // F = ma; a = F/m
                auto v0 = rigidBody1.velocity;
                auto p0 = rigidBody1.position;
                auto a0 = rigidBody1.angle;
                rigidBody1.velocity = v0 + ((rigidBody1.mass == 0.0f ? vec3f{} : totalForce / rigidBody1.mass) + 
                    (rotation_matrix(rigidBody1.angle) * rigidBody1.acceleration)).scale(vec3f{ elapsedTime, elapsedTime, elapsedTime });
                rigidBody1.position = rigidBody1.position + vec3f{ 1.0f, 1.0f, 1.0f }.scale(elapsedTime * (v0 + rigidBody1.velocity) / 2.0f);
                rigidBody1.angle = (rigidBody1.angle + rigidBody1.spin * elapsedTime) % (2.0f * boost::math::constants::pi<float>());
                if (p0 != rigidBody1.position || a0 != rigidBody1.angle)
                    set_render_cache_dirty_no_lock(this->ecs(), entity1);
            }
            this->end_update(2);
            {
                iCollisionDetector.apply();
                if (iResponse)
                {
                    std::vector<contact> contacts;
                    {
                        std::scoped_lock lock2{ iContactsMutex };
                        contacts.swap(iContacts);
                    }
                    respond(contacts);
                }
                iTime.apply();
            }
            if (didWork)
                iGameWorld.PhysicsApplied(previousTime);
            iWorldClock.time.store(nextTime);
            currentTimestep = std::min(static_cast<i64>(currentTimestep * iWorldClock.timestepGrowth), 
                std::max(iWorldClock.timestep, iWorldClock.maximumTimestep));
            nextTime += currentTimestep;
            this->end_update(1);
        }

        lock.reset();

        this->end_update();

        return didWork;
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::universal_gravitation_enabled() const
    {
        return this->ecs().template system<game_world>().universal_gravitation_enabled();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::enable_universal_gravitation()
    {
        return this->ecs().template system<game_world>().enable_universal_gravitation();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::disable_universal_gravitation()
    {
        return this->ecs().template system<game_world>().disable_universal_gravitation();
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::collision_response_enabled() const
    {
        return iResponse.has_value();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::enable_collision_response(float aRestitution, float aFriction)
    {
        iResponse = response{ aRestitution, aFriction };
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::disable_collision_response()
    {
        iResponse = std::nullopt;
        std::scoped_lock lock{ iContactsMutex };
        iContacts.clear();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::respond(std::vector<contact> const& aContacts)
    {
        // (overlaps this small are left: resting bodies don't jitter)
        constexpr float Slop = 0.0005f;
        for (auto const& c : aContacts)
        {
            auto const body = [&](entity_id aEntity) -> rigid_body*
            {
                if (!iRigidBodies.has_entity_record_no_lock(aEntity) || iInfos.entity_record_no_lock(aEntity).destroyed)
                    return nullptr;
                return &iRigidBodies.entity_record_no_lock(aEntity);
            };
            auto* const first = body(c.first);
            auto* const second = body(c.second);
            // (inverse masses: an immovable body's zero)
            float const w1 = first && first->mass > 0.0f ? 1.0f / first->mass : 0.0f;
            float const w2 = second && second->mass > 0.0f ? 1.0f / second->mass : 0.0f;
            if (w1 + w2 <= 0.0f)
                continue;
            // apart
            auto const correction = std::max(c.depth - Slop, 0.0f) / (w1 + w2);
            if (first && w1 > 0.0f && correction > 0.0f)
            {
                first->position = first->position + c.normal * (correction * w1);
                set_render_cache_dirty_no_lock(this->ecs(), c.first);
            }
            if (second && w2 > 0.0f && correction > 0.0f)
            {
                second->position = second->position - c.normal * (correction * w2);
                set_render_cache_dirty_no_lock(this->ecs(), c.second);
            }
            // their speed into each other: stopped (bounced back by the restitution); along each other: slowed (friction)
            auto const v1 = first ? first->velocity : vec3f{};
            auto const v2 = second ? second->velocity : vec3f{};
            auto const relative = v1 - v2;
            auto const into = relative.dot(c.normal);
            if (into >= 0.0f)
                continue;
            auto const j = -(1.0f + iResponse->restitution) * into / (w1 + w2);
            auto impulse = c.normal * j;
            auto const along = relative - c.normal * into;
            auto const alongSpeed = along.magnitude();
            if (alongSpeed > 1e-6f)
                impulse = impulse - along * (std::min(iResponse->friction * j, alongSpeed / (w1 + w2)) / alongSpeed);
            if (first && w1 > 0.0f)
                first->velocity = first->velocity + impulse * w1;
            if (second && w2 > 0.0f)
                second->velocity = second->velocity - impulse * w2;
        }
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::yield_after(std::chrono::duration<double, std::milli> aTime)
    {
        iYieldTime = aTime;
    }

    template class simple_physics<box_collider_2d>;
    template class simple_physics<box_collider_3d>;
}