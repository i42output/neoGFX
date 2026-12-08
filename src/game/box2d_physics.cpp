// box2d_physics.cpp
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

#include <box2d/box2d.h>

#include <neogfx/game/box2d_physics.hpp>

namespace neogfx::game
{
    namespace
    {
        b2Vec2 to_box2d(vec3f const& aVector)
        {
            return b2Vec2{ aVector.x, aVector.y };
        }

        // (a turn about z)
        float to_angle(vec4f const& aQuaternion)
        {
            return 2.0f * std::atan2(aQuaternion.z, aQuaternion.w);
        }

        vec4f from_angle(float aAngle)
        {
            return vec4f{ 0.0f, 0.0f, std::sin(aAngle / 2.0f), std::cos(aAngle / 2.0f) };
        }

        // (exactly: Box2D's b2MakeRot and b2Rot_GetAngle approximate, and the error would grow, going to and from it each step)
        b2Rot to_rotation(float aAngle)
        {
            return b2Rot{ std::cos(aAngle), std::sin(aAngle) };
        }

        float from_rotation(b2Rot const& aRotation)
        {
            return std::atan2(aRotation.s, aRotation.c);
        }
    }

    struct box2d_physics_2d::engine
    {
        struct body
        {
            entity_id entity;
            engine_body_type type;
            std::uint64_t mask;
            b2BodyId id;
        };
        b2WorldId world;
        std::unordered_map<entity_id, std::unique_ptr<body>> bodies;
        std::vector<b2ContactData> contactData;

        engine()
        {
            auto def = b2DefaultWorldDef();
            def.gravity = b2Vec2{ 0.0f, 0.0f };
            world = b2CreateWorld(&def);
            b2World_SetCustomFilterCallback(world, &engine::filter, this);
        }
        ~engine()
        {
            b2DestroyWorld(world);
        }

        static bool filter(b2ShapeId aFirst, b2ShapeId aSecond, void*)
        {
            // (colliders whose masks share a bit don't collide)
            auto const* first = static_cast<body const*>(b2Body_GetUserData(b2Shape_GetBody(aFirst)));
            auto const* second = static_cast<body const*>(b2Body_GetUserData(b2Shape_GetBody(aSecond)));
            return first == nullptr || second == nullptr || (first->mask & second->mask) == 0u;
        }
    };

    box2d_physics_2d::box2d_physics_2d(i_ecs& aEcs) :
        engine_physics<box_collider_2d>{ aEcs },
        iEngine{ std::make_unique<engine>() }
    {
        this->start_thread_if();
    }

    box2d_physics_2d::~box2d_physics_2d()
    {
        this->terminate();
        iEngine.reset();
        forget_bodies();
    }

    const system_id& box2d_physics_2d::id() const
    {
        return meta::id();
    }

    const i_string& box2d_physics_2d::name() const
    {
        return meta::name();
    }

    void box2d_physics_2d::create_body(engine_body const& aBody)
    {
        auto b = std::make_unique<engine::body>();
        b->entity = aBody.entity;
        b->type = aBody.type;
        b->mask = aBody.mask;
        auto def = b2DefaultBodyDef();
        def.type = aBody.type == engine_body_type::Dynamic ? b2_dynamicBody : aBody.type == engine_body_type::Kinematic ? b2_kinematicBody : b2_staticBody;
        def.position = b2ToPos(to_box2d(aBody.position));
        def.rotation = to_rotation(to_angle(aBody.orientation));
        def.linearVelocity = to_box2d(aBody.velocity);
        def.angularVelocity = aBody.angularVelocity.z;
        def.linearDamping = 0.0f;
        def.angularDamping = 0.0f;
        def.userData = b.get();
        b->id = b2CreateBody(iEngine->world, &def);
        // its box (its mass spread over it)
        auto const& s = aBody.shape;
        float const halfWidth = std::max(s.halfExtents.x, 0.0005f);
        float const halfHeight = std::max(s.halfExtents.y, 0.0005f);
        auto shapeDef = b2DefaultShapeDef();
        shapeDef.density = aBody.type == engine_body_type::Dynamic ? aBody.mass / (4.0f * halfWidth * halfHeight) : 1.0f;
        shapeDef.enableCustomFiltering = true;
        auto const box = b2MakeOffsetBox(halfWidth, halfHeight, to_box2d(s.centre), to_rotation(to_angle(s.rotation)));
        b2CreatePolygonShape(b->id, &shapeDef, &box);
        iEngine->bodies[aBody.entity] = std::move(b);
    }

    void box2d_physics_2d::destroy_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b == iEngine->bodies.end())
            return;
        b2DestroyBody(b->second->id);
        iEngine->bodies.erase(b);
    }

    void box2d_physics_2d::set_body_state(engine_body const& aBody)
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto const id = b->second->id;
        b2Body_SetTransform(id, b2ToPos(to_box2d(aBody.position)), to_rotation(to_angle(aBody.orientation)));
        if (aBody.type != engine_body_type::Static)
        {
            b2Body_SetLinearVelocity(id, to_box2d(aBody.velocity));
            b2Body_SetAngularVelocity(id, aBody.angularVelocity.z);
        }
    }

    void box2d_physics_2d::add_force(entity_id aEntity, vec3f const& aForce)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b != iEngine->bodies.end())
            b2Body_ApplyForceToCenter(b->second->id, to_box2d(aForce), true);
    }

    void box2d_physics_2d::set_gravity(vec3f const& aGravity)
    {
        b2World_SetGravity(iEngine->world, to_box2d(aGravity));
    }

    void box2d_physics_2d::simulate(float aTimeStep, std::vector<engine_contact>& aContacts)
    {
        b2World_Step(iEngine->world, aTimeStep, 4);
        // the pairs touching (each manifold's deepest point)
        std::set<std::pair<entity_id, entity_id>> touching;
        auto& data = iEngine->contactData;
        for (auto const& [entity, b] : iEngine->bodies)
        {
            if (b->type == engine_body_type::Static)
                continue;
            data.resize(static_cast<std::size_t>(std::max(b2Body_GetContactCapacity(b->id), 0)));
            auto const count = data.empty() ? 0 : b2Body_GetContactData(b->id, data.data(), static_cast<int>(data.size()));
            for (int c = 0; c < count; ++c)
            {
                auto const& contact = data[static_cast<std::size_t>(c)];
                auto const& manifold = contact.manifold;
                if (manifold.pointCount <= 0)
                    continue;
                float separation = manifold.points[0].separation;
                for (int p = 1; p < manifold.pointCount; ++p)
                    separation = std::min(separation, manifold.points[p].separation);
                if (separation > 0.0f)
                    continue;
                auto const* first = static_cast<engine::body const*>(b2Body_GetUserData(b2Shape_GetBody(contact.shapeIdA)));
                auto const* second = static_cast<engine::body const*>(b2Body_GetUserData(b2Shape_GetBody(contact.shapeIdB)));
                if (first == nullptr || second == nullptr || !touching.emplace(std::min(first->entity, second->entity), std::max(first->entity, second->entity)).second)
                    continue;
                // (Box2D's normal: from the first towards the second)
                aContacts.push_back(engine_contact{ first->entity, second->entity, vec3f{ -manifold.normal.x, -manifold.normal.y, 0.0f }, -separation });
            }
        }
    }

    void box2d_physics_2d::get_body_state(engine_body& aBody) const
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto const id = b->second->id;
        auto const position = b2ToVec2(b2Body_GetPosition(id));
        auto const velocity = b2Body_GetLinearVelocity(id);
        aBody.position = vec3f{ position.x, position.y, 0.0f };
        aBody.orientation = from_angle(from_rotation(b2Body_GetRotation(id)));
        aBody.velocity = vec3f{ velocity.x, velocity.y, 0.0f };
        aBody.angularVelocity = vec3f{ 0.0f, 0.0f, b2Body_GetAngularVelocity(id) };
    }
}
