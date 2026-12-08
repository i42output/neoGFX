// bullet_physics.cpp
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

#include <set>
#include <unordered_map>

#include <btBulletDynamicsCommon.h>

#include <neogfx/game/bullet_physics.hpp>

namespace neogfx::game
{
    namespace
    {
        btVector3 to_bullet(vec3f const& aVector)
        {
            return btVector3{ aVector.x, aVector.y, aVector.z };
        }

        btQuaternion to_bullet(vec4f const& aQuaternion)
        {
            return btQuaternion{ aQuaternion.x, aQuaternion.y, aQuaternion.z, aQuaternion.w }.normalized();
        }

        vec3f from_bullet(btVector3 const& aVector)
        {
            return vec3f{ static_cast<float>(aVector.x()), static_cast<float>(aVector.y()), static_cast<float>(aVector.z()) };
        }

        // (the margin Bullet puts round a convex hull: its rounding, or a little)
        constexpr btScalar MinimumMargin = 0.005f;
    }

    struct bullet_physics_3d::engine : btOverlapFilterCallback
    {
        struct body
        {
            entity_id entity;
            std::uint64_t mask;
            engine_body_type type;
            vec3f velocity;
            vec3f angularVelocity;
            std::unique_ptr<btTriangleMesh> mesh;
            std::unique_ptr<btCollisionShape> innerShape;
            std::unique_ptr<btCollisionShape> shape;
            std::unique_ptr<btRigidBody> rigidBody;
        };
        btDefaultCollisionConfiguration configuration;
        btCollisionDispatcher dispatcher{ &configuration };
        btDbvtBroadphase broadphase;
        btSequentialImpulseConstraintSolver solver;
        btDiscreteDynamicsWorld world{ &dispatcher, &broadphase, &solver, &configuration };
        std::unordered_map<entity_id, std::unique_ptr<body>> bodies;

        engine()
        {
            world.getPairCache()->setOverlapFilterCallback(this);
        }
        ~engine()
        {
            for (auto const& [entity, b] : bodies)
                world.removeRigidBody(b->rigidBody.get());
            bodies.clear();
        }

        bool needBroadphaseCollision(btBroadphaseProxy* aFirst, btBroadphaseProxy* aSecond) const override
        {
            // (Bullet's groups, then: colliders whose masks share a bit don't collide)
            bool const collides = (aFirst->m_collisionFilterGroup & aSecond->m_collisionFilterMask) != 0 &&
                (aSecond->m_collisionFilterGroup & aFirst->m_collisionFilterMask) != 0;
            if (!collides)
                return false;
            auto const* first = static_cast<btCollisionObject const*>(aFirst->m_clientObject);
            auto const* second = static_cast<btCollisionObject const*>(aSecond->m_clientObject);
            if (first == nullptr || second == nullptr || first->getUserPointer() == nullptr || second->getUserPointer() == nullptr)
                return true;
            return (static_cast<body const*>(first->getUserPointer())->mask & static_cast<body const*>(second->getUserPointer())->mask) == 0u;
        }
    };

    bullet_physics_3d::bullet_physics_3d(i_ecs& aEcs) :
        engine_physics<box_collider_3d>{ aEcs },
        iEngine{ std::make_unique<engine>() }
    {
        this->start_thread_if();
    }

    bullet_physics_3d::~bullet_physics_3d()
    {
        this->terminate();
        iEngine.reset();
        forget_bodies();
    }

    const system_id& bullet_physics_3d::id() const
    {
        return meta::id();
    }

    const i_string& bullet_physics_3d::name() const
    {
        return meta::name();
    }

    void bullet_physics_3d::create_body(engine_body const& aBody)
    {
        auto b = std::make_unique<engine::body>();
        b->entity = aBody.entity;
        b->mask = aBody.mask;
        b->type = aBody.type;
        b->velocity = aBody.velocity;
        b->angularVelocity = aBody.angularVelocity;
        auto const& s = aBody.shape;
        std::unique_ptr<btCollisionShape> shape;
        switch (s.type)
        {
        case engine_shape::kind::Box:
            shape = std::make_unique<btBoxShape>(to_bullet(s.halfExtents));
            break;
        case engine_shape::kind::Sphere:
            shape = std::make_unique<btSphereShape>(s.radius);
            break;
        case engine_shape::kind::Capsule:
            shape = std::make_unique<btCapsuleShape>(s.radius, s.halfHeight * 2.0f);
            break;
        case engine_shape::kind::Cylinder:
            shape = std::make_unique<btCylinderShape>(btVector3{ s.radius, s.halfHeight, s.radius });
            break;
        case engine_shape::kind::Convex:
            {
                auto hull = std::make_unique<btConvexHullShape>();
                for (auto const& p : s.points)
                    hull->addPoint(to_bullet(p), false);
                hull->recalcLocalAabb();
                hull->setMargin(std::max(static_cast<btScalar>(s.radius), MinimumMargin));
                shape = std::move(hull);
            }
            break;
        case engine_shape::kind::Mesh:
            {
                if (s.points.size() < 3u)
                    return;
                b->mesh = std::make_unique<btTriangleMesh>();
                for (std::size_t i = 0u; i + 2u < s.points.size(); i += 3u)
                    b->mesh->addTriangle(to_bullet(s.points[i]), to_bullet(s.points[i + 1u]), to_bullet(s.points[i + 2u]));
                shape = std::make_unique<btBvhTriangleMeshShape>(b->mesh.get(), true);
            }
            break;
        }
        // (placed in its body: in a compound)
        if (s.type != engine_shape::kind::Convex && s.type != engine_shape::kind::Mesh &&
            (s.centre != vec3f{} || s.rotation != vec4f{ 0.0f, 0.0f, 0.0f, 1.0f }))
        {
            auto compound = std::make_unique<btCompoundShape>();
            compound->addChildShape(btTransform{ to_bullet(s.rotation), to_bullet(s.centre) }, shape.get());
            b->innerShape = std::move(shape);
            shape = std::move(compound);
        }
        float const mass = aBody.type == engine_body_type::Dynamic ? aBody.mass : 0.0f;
        btVector3 inertia{ 0.0f, 0.0f, 0.0f };
        if (mass > 0.0f)
            shape->calculateLocalInertia(mass, inertia);
        btRigidBody::btRigidBodyConstructionInfo info{ mass, nullptr, shape.get(), inertia };
        info.m_startWorldTransform = btTransform{ to_bullet(aBody.orientation), to_bullet(aBody.position) };
        b->rigidBody = std::make_unique<btRigidBody>(info);
        b->shape = std::move(shape);
        b->rigidBody->setUserPointer(b.get());
        if (aBody.type == engine_body_type::Kinematic)
        {
            b->rigidBody->setCollisionFlags(b->rigidBody->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
            b->rigidBody->setActivationState(DISABLE_DEACTIVATION);
        }
        if (aBody.type != engine_body_type::Static)
        {
            b->rigidBody->setLinearVelocity(to_bullet(aBody.velocity));
            b->rigidBody->setAngularVelocity(to_bullet(aBody.angularVelocity));
        }
        iEngine->world.addRigidBody(b->rigidBody.get());
        iEngine->bodies[aBody.entity] = std::move(b);
    }

    void bullet_physics_3d::destroy_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b == iEngine->bodies.end())
            return;
        iEngine->world.removeRigidBody(b->second->rigidBody.get());
        iEngine->bodies.erase(b);
    }

    void bullet_physics_3d::set_body_state(engine_body const& aBody)
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto& body = *b->second;
        btTransform const transform{ to_bullet(aBody.orientation), to_bullet(aBody.position) };
        body.rigidBody->setWorldTransform(transform);
        body.rigidBody->setInterpolationWorldTransform(transform);
        body.velocity = aBody.velocity;
        body.angularVelocity = aBody.angularVelocity;
        if (aBody.type != engine_body_type::Static)
        {
            body.rigidBody->setLinearVelocity(to_bullet(aBody.velocity));
            body.rigidBody->setAngularVelocity(to_bullet(aBody.angularVelocity));
            body.rigidBody->activate(true);
        }
        iEngine->world.updateSingleAabb(body.rigidBody.get());
    }

    void bullet_physics_3d::add_force(entity_id aEntity, vec3f const& aForce)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b == iEngine->bodies.end())
            return;
        b->second->rigidBody->applyCentralForce(to_bullet(aForce));
        b->second->rigidBody->activate(true);
    }

    void bullet_physics_3d::set_gravity(vec3f const& aGravity)
    {
        iEngine->world.setGravity(to_bullet(aGravity));
        for (auto const& [entity, b] : iEngine->bodies)
            if (b->type == engine_body_type::Dynamic)
            {
                b->rigidBody->setGravity(to_bullet(aGravity));
                b->rigidBody->activate(true);
            }
    }

    void bullet_physics_3d::simulate(float aTimeStep, std::vector<engine_contact>& aContacts)
    {
        // kinematic bodies: moved by their velocities (Bullet only moves them by their motion states)
        for (auto const& [entity, b] : iEngine->bodies)
            if (b->type == engine_body_type::Kinematic)
            {
                auto transform = b->rigidBody->getWorldTransform();
                btTransform next;
                btTransformUtil::integrateTransform(transform, to_bullet(b->velocity), to_bullet(b->angularVelocity), aTimeStep, next);
                b->rigidBody->setInterpolationWorldTransform(transform);
                b->rigidBody->setWorldTransform(next);
                b->rigidBody->setLinearVelocity(to_bullet(b->velocity));
                b->rigidBody->setAngularVelocity(to_bullet(b->angularVelocity));
            }
        iEngine->world.stepSimulation(aTimeStep, 0);
        // the pairs touching (each manifold's deepest point)
        std::set<std::pair<entity_id, entity_id>> touching;
        auto& dispatcher = iEngine->dispatcher;
        for (int m = 0; m < dispatcher.getNumManifolds(); ++m)
        {
            auto const* manifold = dispatcher.getManifoldByIndexInternal(m);
            auto const* first = static_cast<engine::body const*>(manifold->getBody0()->getUserPointer());
            auto const* second = static_cast<engine::body const*>(manifold->getBody1()->getUserPointer());
            if (first == nullptr || second == nullptr)
                continue;
            btManifoldPoint const* deepest = nullptr;
            for (int p = 0; p < manifold->getNumContacts(); ++p)
            {
                auto const& point = manifold->getContactPoint(p);
                if (point.getDistance() <= 0.0f && (deepest == nullptr || point.getDistance() < deepest->getDistance()))
                    deepest = &point;
            }
            if (deepest == nullptr || !touching.emplace(std::min(first->entity, second->entity), std::max(first->entity, second->entity)).second)
                continue;
            // (Bullet's normal: on the second, towards the first)
            aContacts.push_back(engine_contact{ first->entity, second->entity, from_bullet(deepest->m_normalWorldOnB), static_cast<float>(-deepest->getDistance()) });
        }
    }

    void bullet_physics_3d::get_body_state(engine_body& aBody) const
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto const& body = *b->second->rigidBody;
        auto const& transform = body.getWorldTransform();
        aBody.position = from_bullet(transform.getOrigin());
        auto const rotation = transform.getRotation();
        aBody.orientation = vec4f{ static_cast<float>(rotation.x()), static_cast<float>(rotation.y()), static_cast<float>(rotation.z()), static_cast<float>(rotation.w()) };
        if (b->second->type == engine_body_type::Kinematic)
        {
            aBody.velocity = b->second->velocity;
            aBody.angularVelocity = b->second->angularVelocity;
        }
        else
        {
            aBody.velocity = from_bullet(body.getLinearVelocity());
            aBody.angularVelocity = from_bullet(body.getAngularVelocity());
        }
    }
}
