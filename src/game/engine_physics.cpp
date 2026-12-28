// engine_physics.cpp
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

#include <cstring>

#include <neogfx/game/ecs.hpp>
#include <neogfx/game/mesh_render_cache.hpp>
#include <neogfx/game/engine_physics.hpp>

namespace neogfx::game
{
    physics& standard_physics(i_ecs& aEcs);

    template <typename ColliderType>
    engine_physics<ColliderType>::engine_physics(i_ecs& aEcs) :
        base_type{ aEcs },
        iTime{ aEcs.system<game::time>() },
        iWorldClock{ aEcs.shared_component<game::clock>()[0] },
        iGameWorld{ aEcs.system<game_world>() },
        iPhysicalConstants{ standard_physics(aEcs) },
        iInfos{ aEcs.component<entity_info>() },
        iRigidBodies{ aEcs.component<rigid_body>() },
        iColliders{ aEcs.component<collider_type>() }
    {
        // (the derived engine starts the system's thread, if any, once it's ready)
    }

    template <typename ColliderType>
    engine_physics<ColliderType>::~engine_physics()
    {
    }

    template <typename ColliderType>
    bool engine_physics<ColliderType>::apply()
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
    bool engine_physics<ColliderType>::step(std::uint32_t aSteps)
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
    bool engine_physics<ColliderType>::universal_gravitation_enabled() const
    {
        return iGameWorld.universal_gravitation_enabled();
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::enable_universal_gravitation()
    {
        iGameWorld.enable_universal_gravitation();
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::disable_universal_gravitation()
    {
        iGameWorld.disable_universal_gravitation();
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::put_to_sleep(entity_id aEntity)
    {
        std::scoped_lock lock{ iToSleepMutex };
        iToSleep.insert(aEntity);
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::forget_bodies()
    {
        iJoints.clear();
        iBodies.clear();
        iGravity = std::nullopt;
    }

    template <typename ColliderType>
    bool engine_physics<ColliderType>::step_until(step_time aTime)
    {
        this->start_update();
        std::optional<scoped_component_lock<decltype(iRigidBodies), decltype(iColliders)>> lock;
        lock.emplace(iRigidBodies, iColliders);
        bool didWork = false;
        auto currentTimestep = iWorldClock.timestep;
        auto previousTime = iWorldClock.time.load();
        auto nextTime = previousTime + currentTimestep;
        while ((previousTime = iWorldClock.time.load()) <= aTime)
        {
            auto const elapsedTime = static_cast<float>(from_step_time(nextTime - previousTime).count());
            this->start_update(1);
            iGameWorld.ApplyingPhysics(previousTime);
            synchronize(elapsedTime);
            iContacts.clear();
            simulate(elapsedTime, iContacts);
            read_back();
            didWork = didWork || !iRigidBodies.component_data().empty();
            for (auto const& c : iContacts)
            {
                // (a pair with a body not reporting its contacts: reported only if the other moves and reports its own (see
                // box_collider_3d::reportContacts))
                if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
                {
                    auto const first = iBodies.find(c.first);
                    auto const second = iBodies.find(c.second);
                    if (first != iBodies.end() && second != iBodies.end() && !contact_reported(first->second.body, second->second.body))
                        continue;
                }
                Collision(c.first, c.second);
                Contact(c.first, c.second, c.normal.as<scalar>(), static_cast<scalar>(c.depth));
            }
            iTime.apply();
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
    engine_body engine_physics<ColliderType>::desired(entity_id aEntity, collider_type const& aCollider, rigid_body const* aRigidBody) const
    {
        using namespace engine_physics_detail;
        engine_body result;
        result.entity = aEntity;
        result.mask = aCollider.mask;
        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            result.reportContacts = aCollider.reportContacts;
        auto const placement = decompose(aCollider.transformation);
        if (aRigidBody)
        {
            result.type = aRigidBody->mass > 0.0f ? engine_body_type::Dynamic : engine_body_type::Kinematic;
            result.mass = aRigidBody->mass;
            state_of(*aRigidBody, result);
            result.shape = to_engine_shape(aCollider, placement, true);
        }
        else
        {
            // (static: placed by its transformation)
            result.type = engine_body_type::Static;
            result.position = placement.translation;
            result.orientation = placement.rotation;
            auto shapePlacement = placement;
            shapePlacement.translation = vec3f{};
            shapePlacement.rotation = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
            result.shape = to_engine_shape(aCollider, shapePlacement, false);
        }
        if constexpr (std::is_same_v<ColliderType, box_collider_2d>)
            result.position.z = 0.0f;
        return result;
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::state_of(rigid_body const& aRigidBody, engine_body& aBody)
    {
        using namespace engine_physics_detail;
        aBody.position = aRigidBody.position;
        aBody.orientation = euler_to_quaternion(aRigidBody.angle);
        aBody.velocity = aRigidBody.velocity;
        aBody.angularVelocity = aRigidBody.spin;
        if constexpr (std::is_same_v<ColliderType, box_collider_2d>)
        {
            // (2D: about z only)
            aBody.position.z = 0.0f;
            aBody.velocity.z = 0.0f;
            aBody.angularVelocity = vec3f{ 0.0f, 0.0f, aBody.angularVelocity.z };
        }
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::synchronize(float aTimeStep)
    {
        using namespace engine_physics_detail;
        // gravity
        auto const gravity = iPhysicalConstants.uniformGravity ? *iPhysicalConstants.uniformGravity : vec3f{};
        if (iGravity != gravity)
        {
            set_gravity(gravity);
            iGravity = gravity;
        }
        for (auto& [entity, body] : iBodies)
            body.present = false;
        auto const same_shape = [](engine_body const& aLeft, engine_body const& aRight)
        {
            auto const& l = aLeft.shape;
            auto const& r = aRight.shape;
            return aLeft.type == aRight.type && aLeft.mass == aRight.mass && aLeft.mask == aRight.mask && aLeft.reportContacts == aRight.reportContacts && l.type == r.type &&
                l.centre == r.centre && l.rotation == r.rotation && l.halfExtents == r.halfExtents && l.radius == r.radius &&
                l.halfHeight == r.halfHeight && l.points == r.points;
        };
        // (a collider as its body was made from: its shape the same, not made again (each step, for every body, asleep or not,
        // its hull's points turned and scaled, then compared, point by point, with those it had); its hull's points the same, byte
        // for byte (a point the same but not byte for byte (-0, +0): its shape made again, and compared))
        auto const same_collider = [](collider_type const& aLeft, collider_type const& aRight)
        {
            if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
                if (aLeft.shape != aRight.shape || aLeft.radius != aRight.radius || aLeft.reportContacts != aRight.reportContacts)
                    return false;
            return aLeft.mask == aRight.mask && aLeft.hull.size() == aRight.hull.size() &&
                (aLeft.hull.empty() || std::memcmp(aLeft.hull.data(), aRight.hull.data(), aLeft.hull.size() * sizeof(aLeft.hull[0])) == 0) &&
                aLeft.transformation == aRight.transformation && aLeft.untransformedAabb == aRight.untransformedAabb;
        };
        // bodies: new, changed (made again), moved by the game (teleported), or kinematic (moved by their velocities)
        for (auto const& collider : iColliders.component_data())
        {
            auto const entity = iColliders.entity(collider);
            if (entity == null_entity || iInfos.entity_record_no_lock(entity).destroyed)
                continue;
            rigid_body const* rigidBody = iRigidBodies.has_entity_record_no_lock(entity) ? &iRigidBodies.entity_record_no_lock(entity) : nullptr;
            auto existing = iBodies.find(entity);
            if (existing != iBodies.end() && same_collider(existing->second.collider, collider) &&
                existing->second.body.type == (rigidBody == nullptr ? engine_body_type::Static : rigidBody->mass > 0.0f ? engine_body_type::Dynamic : engine_body_type::Kinematic) &&
                existing->second.body.mass == (rigidBody == nullptr ? 0.0f : rigidBody->mass))
            {
                // (unchanged: static, where it was; otherwise, moved by the game (teleported), or kinematic)
                auto& known = existing->second;
                known.present = true;
                if (rigidBody == nullptr)
                    continue;
                // (not moved by the game since: nothing to tell the engine (its angle not turned into a quaternion to see))
                if (known.body.type != engine_body_type::Kinematic && known.angle && *known.angle == rigidBody->angle &&
                    known.body.position == rigidBody->position && known.body.velocity == rigidBody->velocity && known.body.angularVelocity == rigidBody->spin)
                    continue;
                known.angle = rigidBody->angle;
                auto const position = known.body.position;
                auto const orientation = known.body.orientation;
                auto const velocity = known.body.velocity;
                auto const angularVelocity = known.body.angularVelocity;
                state_of(*rigidBody, known.body);
                if (known.body.type == engine_body_type::Kinematic || known.body.position != position || known.body.orientation != orientation ||
                    known.body.velocity != velocity || known.body.angularVelocity != angularVelocity)
                    set_body_state(known.body);
                continue;
            }
            auto wanted = desired(entity, collider, rigidBody);
            if (existing == iBodies.end() || !same_shape(existing->second.body, wanted))
            {
                if (existing != iBodies.end())
                {
                    drop_joints(entity);
                    destroy_body(entity);
                }
                create_body(wanted);
                iBodies[entity] = tracked{ std::move(wanted), collider, true };
                continue;
            }
            auto& known = existing->second;
            known.present = true;
            known.collider = collider;
            if (wanted.type == engine_body_type::Kinematic || known.body.position != wanted.position || known.body.orientation != wanted.orientation ||
                known.body.velocity != wanted.velocity || known.body.angularVelocity != wanted.angularVelocity)
            {
                known.body = wanted;
                set_body_state(wanted);
            }
        }
        // bodies gone
        for (auto i = iBodies.begin(); i != iBodies.end();)
            if (!i->second.present)
            {
                drop_joints(i->first);
                destroy_body(i->first);
                i = iBodies.erase(i);
            }
            else
                ++i;
        // put to sleep (see put_to_sleep): made by now, if they're to be
        {
            std::scoped_lock lock{ iToSleepMutex };
            for (auto const entity : iToSleep)
                if (iBodies.contains(entity))
                    sleep_body(entity);
            iToSleep.clear();
        }
        // joints
        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            synchronize_joints();
        // forces: acceleration (turned by the body's angle) and universal gravitation; rigid bodies without colliders: moved
        // here (as simple_physics moves them)
        bool const universalGravitation = universal_gravitation_enabled() && iPhysicalConstants.gravitationalConstant != 0.0f;
        for (auto& rigidBody : iRigidBodies.component_data())
        {
            auto const entity = iRigidBodies.entity(rigidBody);
            if (entity == null_entity || iInfos.entity_record_no_lock(entity).destroyed)
                continue;
            // (no acceleration: none to turn by its angle)
            vec3f force = rigidBody.acceleration == vec3f{} ? vec3f{} : rigidBody.mass * (rotation_matrix(rigidBody.angle) * rigidBody.acceleration);
            if (universalGravitation)
                for (auto const& other : iRigidBodies.component_data())
                {
                    vec3f const distance = rigidBody.position - other.position;
                    if (other.mass > 0.0f && distance.magnitude() > 0.0f)
                        force += -iPhysicalConstants.gravitationalConstant * other.mass * rigidBody.mass * distance / std::pow(distance.magnitude(), 3.0f);
                }
            auto const known = iBodies.find(entity);
            if (known != iBodies.end())
            {
                if (known->second.body.type == engine_body_type::Dynamic && force != vec3f{})
                    add_force(entity, force);
                continue;
            }
            // (no collider)
            auto const v0 = rigidBody.velocity;
            auto const p0 = rigidBody.position;
            auto const a0 = rigidBody.angle;
            auto const totalForce = force + (rigidBody.mass > 0.0f ? rigidBody.mass * gravity : vec3f{});
            rigidBody.velocity = v0 + (rigidBody.mass > 0.0f ? totalForce / rigidBody.mass : rotation_matrix(rigidBody.angle) * rigidBody.acceleration) * aTimeStep;
            rigidBody.position = rigidBody.position + (v0 + rigidBody.velocity) * (aTimeStep / 2.0f);
            rigidBody.angle = rigidBody.angle + rigidBody.spin * aTimeStep;
            if (p0 != rigidBody.position || a0 != rigidBody.angle)
                set_render_cache_dirty_no_lock(this->ecs(), entity);
        }
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::synchronize_joints()
    {
        using namespace engine_physics_detail;
        auto& ecs = this->ecs();
        if (!ecs.component_registered(joint_3d::meta::id()))
        {
            for (auto const& [entity, joint] : iJoints)
                destroy_joint(entity);
            iJoints.clear();
            return;
        }
        auto& joints = ecs.template component<joint_3d>();
        scoped_component_lock<neolib::ecs::component<joint_3d>> lock{ joints };
        for (auto& [entity, joint] : iJoints)
            joint.present = false;
        // (made again if its bodies, frames, type or limits change; changed if its spring or friction do)
        auto const same_make = [](joint_3d const& aLeft, joint_3d const& aRight)
        {
            return aLeft.first == aRight.first && aLeft.second == aRight.second && aLeft.type == aRight.type &&
                aLeft.firstPoint == aRight.firstPoint && aLeft.firstAxes == aRight.firstAxes && aLeft.secondPoint == aRight.secondPoint &&
                aLeft.secondAxes == aRight.secondAxes && aLeft.swing == aRight.swing && aLeft.lowerTwist == aRight.lowerTwist &&
                aLeft.upperTwist == aRight.upperTwist;
        };
        auto const same_drive = [](joint_3d const& aLeft, joint_3d const& aRight)
        {
            return aLeft.target == aRight.target && aLeft.hertz == aRight.hertz && aLeft.dampingRatio == aRight.dampingRatio &&
                aLeft.friction == aRight.friction;
        };
        auto const drive = [](engine_joint& aMade, joint_3d const& aJoint)
        {
            aMade.target = normalized_quaternion(aJoint.target);
            aMade.hertz = std::max(aJoint.hertz, 0.0f);
            aMade.dampingRatio = std::max(aJoint.dampingRatio, 0.0f);
            aMade.friction = std::max(aJoint.friction, 0.0f);
        };
        for (auto const& joint : joints.component_data())
        {
            auto const entity = joints.entity(joint);
            if (entity == null_entity || iInfos.entity_record_no_lock(entity).destroyed)
                continue;
            auto existing = iJoints.find(entity);
            // (its bodies must be there (and not both fixed))
            auto const first = iBodies.find(joint.first);
            auto const second = iBodies.find(joint.second);
            if (first == iBodies.end() || second == iBodies.end() || joint.first == joint.second ||
                (first->second.body.type != engine_body_type::Dynamic && second->second.body.type != engine_body_type::Dynamic))
            {
                if (existing != iJoints.end())
                {
                    destroy_joint(entity);
                    iJoints.erase(existing);
                }
                continue;
            }
            if (existing != iJoints.end() && !same_make(existing->second.joint, joint))
            {
                destroy_joint(entity);
                iJoints.erase(existing);
                existing = iJoints.end();
            }
            if (existing == iJoints.end())
            {
                engine_joint made;
                made.entity = entity;
                made.first = joint.first;
                made.second = joint.second;
                made.type = joint.type;
                made.firstPoint = joint.firstPoint;
                made.firstAxes = normalized_quaternion(joint.firstAxes);
                made.secondPoint = joint.secondPoint;
                made.secondAxes = normalized_quaternion(joint.secondAxes);
                auto const& a = first->second.body;
                auto const& b = second->second.body;
                made.firstWorldPoint = a.position + rotate(a.orientation, made.firstPoint);
                made.firstWorldAxes = normalized_quaternion(quaternion_multiply(a.orientation, made.firstAxes));
                made.secondWorldPoint = b.position + rotate(b.orientation, made.secondPoint);
                made.secondWorldAxes = normalized_quaternion(quaternion_multiply(b.orientation, made.secondAxes));
                made.swing = joint.swing;
                made.lowerTwist = joint.lowerTwist;
                made.upperTwist = joint.upperTwist;
                drive(made, joint);
                create_joint(made);
                iJoints[entity] = tracked_joint{ joint, made, true };
                continue;
            }
            auto& known = existing->second;
            known.present = true;
            if (!same_drive(known.joint, joint))
            {
                known.joint = joint;
                drive(known.made, joint);
                update_joint(known.made);
            }
        }
        for (auto i = iJoints.begin(); i != iJoints.end();)
            if (!i->second.present)
            {
                destroy_joint(i->first);
                i = iJoints.erase(i);
            }
            else
                ++i;
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::drop_joints(entity_id aBody)
    {
        for (auto i = iJoints.begin(); i != iJoints.end();)
            if (i->second.made.first == aBody || i->second.made.second == aBody)
            {
                destroy_joint(i->first);
                i = iJoints.erase(i);
            }
            else
                ++i;
    }

    template <typename ColliderType>
    void engine_physics<ColliderType>::read_back()
    {
        using namespace engine_physics_detail;
        for (auto& [entity, known] : iBodies)
        {
            if (known.body.type == engine_body_type::Static || !iRigidBodies.has_entity_record_no_lock(entity))
                continue;
            auto& rigidBody = iRigidBodies.entity_record_no_lock(entity);
            // (asleep, and its rigid body as last read back (still, where the engine has it): nothing to read)
            if (known.angle && *known.angle == rigidBody.angle && rigidBody.position == known.body.position && rigidBody.velocity == vec3f{} &&
                rigidBody.spin == vec3f{} && body_asleep(entity))
                continue;
            auto const orientation = known.body.orientation;
            get_body_state(known.body);
            if (known.body.orientation == known.reported && known.angle && *known.angle == rigidBody.angle)
            {
                // (not turned since it was last read back (asleep, or sliding): its angle as it was, not made again from its
                // orientation, and back)
                known.body.orientation = orientation;
                if (rigidBody.position != known.body.position)
                    set_render_cache_dirty_no_lock(this->ecs(), entity);
                rigidBody.position = known.body.position;
                rigidBody.velocity = known.body.velocity;
                rigidBody.spin = known.body.angularVelocity;
                continue;
            }
            known.reported = known.body.orientation;
            auto const angle = quaternion_to_euler(known.body.orientation);
            if (rigidBody.position != known.body.position || rigidBody.angle != angle)
                set_render_cache_dirty_no_lock(this->ecs(), entity);
            rigidBody.position = known.body.position;
            rigidBody.velocity = known.body.velocity;
            rigidBody.angle = angle;
            rigidBody.spin = known.body.angularVelocity;
            // (as the game sees it: a change it makes is a teleport)
            known.body.orientation = euler_to_quaternion(angle);
            known.angle = angle;
        }
    }

    template class engine_physics<box_collider_2d>;
    template class engine_physics<box_collider_3d>;
}
