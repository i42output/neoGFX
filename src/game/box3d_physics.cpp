    // box3d_physics.cpp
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

#include <algorithm>
#include <set>
#include <thread>
#include <unordered_map>
#include <vector>

#include <box3d/box3d.h>

#include <neogfx/game/box3d_physics.hpp>

namespace neogfx::game
{
    namespace
    {
        b3Vec3 to_box3d(vec3f const& aVector)
        {
            return b3Vec3{ aVector.x, aVector.y, aVector.z };
        }

        b3Quat to_box3d(vec4f const& aQuaternion)
        {
            auto const q = engine_physics_detail::normalized_quaternion(aQuaternion);
            return b3Quat{ b3Vec3{ q.x, q.y, q.z }, q.w };
        }

        vec3f from_box3d(b3Vec3 const& aVector)
        {
            return vec3f{ aVector.x, aVector.y, aVector.z };
        }

        b3Transform to_box3d_transform(vec3f const& aCentre, vec4f const& aRotation)
        {
            return b3Transform{ to_box3d(aCentre), to_box3d(aRotation) };
        }
    }

    struct box3d_physics_3d::engine
    {
        struct body
        {
            entity_id entity;
            engine_body_type type;
            std::uint64_t mask;
            b3BodyId id;
            b3MeshData* mesh = nullptr;     ///< (a mesh shape's: Box3D refers to it, doesn't copy it)
        };
        b3WorldId world;
        std::unordered_map<entity_id, std::unique_ptr<body>> bodies;
        std::unordered_map<entity_id, b3JointId> joints;    ///< (Box3D's world destroys them, with it)
        std::vector<b3ContactData> contactData;
        // (convex hulls made (simplified, slowly), by their points' bytes: bodies with the same hull (a paper clip's, of one size)
        // made from one, each shape copying it; all dropped once there are many)
        struct convex
        {
            std::vector<vec3f> points;
            b3HullData* hull;
        };
        std::unordered_map<std::uint64_t, std::vector<convex>> convexHulls;
        std::size_t convexCount = 0u;

        engine()
        {
            auto def = b3DefaultWorldDef();
            def.gravity = b3Vec3{ 0.0f, 0.0f, 0.0f };
            // (a step spread over threads, by Box3D's own scheduler (it makes them): one for each of the processor's cores, as
            // nearly as can be told (half its hardware threads: Box3D gains little from a core's second))
            def.workerCount = std::clamp(std::thread::hardware_concurrency() / 2u, 1u, static_cast<unsigned int>(B3_MAX_WORKERS));
            world = b3CreateWorld(&def);
            b3World_SetCustomFilterCallback(world, &engine::filter, this);
        }
        ~engine()
        {
            b3DestroyWorld(world);
            for (auto const& [entity, b] : bodies)
                if (b->mesh != nullptr)
                    b3DestroyMesh(b->mesh);
            drop_hulls();
        }
        void drop_hulls()
        {
            for (auto const& [hash, list] : convexHulls)
                for (auto const& c : list)
                    b3DestroyHull(c.hull);
            convexHulls.clear();
            convexCount = 0u;
        }
        // (a hull of these points: made, or as made before; null if it can't be)
        b3HullData* hull_of(std::vector<vec3f> const& aPoints)
        {
            // (FNV-1a, of its points' bytes)
            std::uint64_t hash = 14695981039346656037ull;
            auto const* const bytes = reinterpret_cast<unsigned char const*>(aPoints.data());
            for (std::size_t i = 0u; i < aPoints.size() * sizeof(vec3f); ++i)
                hash = (hash ^ bytes[i]) * 1099511628211ull;
            if (auto existing = convexHulls.find(hash); existing != convexHulls.end())
                for (auto const& c : existing->second)
                    if (c.points.size() == aPoints.size() && std::memcmp(c.points.data(), aPoints.data(), aPoints.size() * sizeof(vec3f)) == 0)
                        return c.hull;
            std::vector<b3Vec3> points;
            for (auto const& p : aPoints)
                points.push_back(to_box3d(p));
            // (simplified by Box3D, if need be, to fit its limits (128 vertices, faces and edges): to begin with, to 44 vertices
            // (a hull of v vertices has as many as 3v - 6 edges), then halved until it does)
            b3HullData* hull = nullptr;
            if (points.size() >= 4u)
                for (int vertices = std::min(static_cast<int>(points.size()), 44); hull == nullptr && vertices >= 4; vertices /= 2)
                    hull = b3CreateHull(points.data(), static_cast<int>(points.size()), vertices);
            if (hull == nullptr)
                return nullptr;
            if (convexCount >= 256u)
                drop_hulls();
            convexHulls[hash].push_back(convex{ aPoints, hull });
            ++convexCount;
            return hull;
        }

        static bool filter(b3ShapeId aFirst, b3ShapeId aSecond, void*)
        {
            // (colliders whose masks share a bit don't collide)
            auto const* first = static_cast<body const*>(b3Body_GetUserData(b3Shape_GetBody(aFirst)));
            auto const* second = static_cast<body const*>(b3Body_GetUserData(b3Shape_GetBody(aSecond)));
            return first == nullptr || second == nullptr || (first->mask & second->mask) == 0u;
        }

        // a body's shape (true if made)
        bool create_shape(body& aBody, engine_shape const& aShape, b3ShapeDef const& aDef)
        {
            auto const placed = !aShape.points.empty() ? b3Transform_identity : to_box3d_transform(aShape.centre, aShape.rotation);
            switch (aShape.type)
            {
            case engine_shape::kind::Box:
                {
                    auto const box = b3MakeTransformedBoxHull(aShape.halfExtents.x, aShape.halfExtents.y, aShape.halfExtents.z, placed);
                    return b3Shape_IsValid(b3CreateHullShape(aBody.id, &aDef, &box.base));
                }
            case engine_shape::kind::Sphere:
                {
                    b3Sphere const sphere{ to_box3d(aShape.centre), aShape.radius };
                    return b3Shape_IsValid(b3CreateSphereShape(aBody.id, &aDef, &sphere));
                }
            case engine_shape::kind::Capsule:
                {
                    // (its axis: y, turned and placed)
                    auto const end = engine_physics_detail::rotate(aShape.rotation, vec3f{ 0.0f, aShape.halfHeight, 0.0f });
                    b3Capsule const capsule{ to_box3d(aShape.centre - end), to_box3d(aShape.centre + end), aShape.radius };
                    return b3Shape_IsValid(b3CreateCapsuleShape(aBody.id, &aDef, &capsule));
                }
            case engine_shape::kind::Cylinder:
                {
                    // (a tessellated hull, its axis y)
                    auto* const cylinder = b3CreateCylinder(2.0f * aShape.halfHeight, aShape.radius, -aShape.halfHeight, 24);
                    if (cylinder == nullptr)
                        return false;
                    auto const made = b3Shape_IsValid(b3CreateTransformedHullShape(aBody.id, &aDef, cylinder, placed, b3Vec3{ 1.0f, 1.0f, 1.0f }));
                    b3DestroyHull(cylinder);
                    return made;
                }
            case engine_shape::kind::Convex:
                {
                    auto* const hull = hull_of(aShape.points);
                    if (hull == nullptr)
                    {
                        // (too few points, or flat: a small sphere at their middle)
                        vec3f middle;
                        for (auto const& p : aShape.points)
                            middle = middle + p / static_cast<float>(aShape.points.size());
                        b3Sphere const sphere{ to_box3d(middle), std::max(aShape.radius, 0.0005f) };
                        return b3Shape_IsValid(b3CreateSphereShape(aBody.id, &aDef, &sphere));
                    }
                    // (the hull's copied)
                    return b3Shape_IsValid(b3CreateHullShape(aBody.id, &aDef, hull));
                }
            case engine_shape::kind::Mesh:
                {
                    std::vector<b3Vec3> vertices;
                    std::vector<std::int32_t> indices;
                    for (auto const& p : aShape.points)
                    {
                        indices.push_back(static_cast<std::int32_t>(vertices.size()));
                        vertices.push_back(to_box3d(p));
                    }
                    std::vector<std::uint8_t> materials(indices.size() / 3u, 0u);
                    if (materials.empty())
                        return false;
                    b3MeshDef def{};
                    def.vertices = vertices.data();
                    def.indices = indices.data();
                    def.materialIndices = materials.data();
                    def.vertexCount = static_cast<int>(vertices.size());
                    def.triangleCount = static_cast<int>(materials.size());
                    def.weldVertices = true;
                    def.weldTolerance = 0.0001f;
                    aBody.mesh = b3CreateMesh(&def, nullptr, 0);
                    if (aBody.mesh == nullptr)
                        return false;
                    return b3Shape_IsValid(b3CreateMeshShape(aBody.id, &aDef, aBody.mesh, b3Vec3{ 1.0f, 1.0f, 1.0f }));
                }
            }
            return false;
        }
    };

    box3d_physics_3d::box3d_physics_3d(i_ecs& aEcs) :
        engine_physics<box_collider_3d>{ aEcs },
        iEngine{ std::make_unique<engine>() }
    {
        this->start_thread_if();
    }

    box3d_physics_3d::~box3d_physics_3d()
    {
        this->terminate();
        iEngine.reset();
        forget_bodies();
    }

    const system_id& box3d_physics_3d::id() const
    {
        return meta::id();
    }

    const i_string& box3d_physics_3d::name() const
    {
        return meta::name();
    }

    void box3d_physics_3d::create_body(engine_body const& aBody)
    {
        auto b = std::make_unique<engine::body>();
        b->entity = aBody.entity;
        b->type = aBody.type;
        b->mask = aBody.mask;
        auto def = b3DefaultBodyDef();
        def.type = aBody.type == engine_body_type::Dynamic ? b3_dynamicBody : aBody.type == engine_body_type::Kinematic ? b3_kinematicBody : b3_staticBody;
        def.position = b3ToPos(to_box3d(aBody.position));
        def.rotation = to_box3d(aBody.orientation);
        def.linearVelocity = to_box3d(aBody.velocity);
        def.angularVelocity = to_box3d(aBody.angularVelocity);
        def.linearDamping = 0.0f;
        def.angularDamping = 0.0f;
        def.userData = b.get();
        b->id = b3CreateBody(iEngine->world, &def);
        auto shapeDef = b3DefaultShapeDef();
        shapeDef.density = 1.0f;
        shapeDef.enableCustomFiltering = true;
        if (!iEngine->create_shape(*b, aBody.shape, shapeDef))
        {
            b3DestroyBody(b->id);
            if (b->mesh != nullptr)
                b3DestroyMesh(b->mesh);
            return;
        }
        // its mass (spread over its shape)
        if (aBody.type == engine_body_type::Dynamic)
        {
            auto massData = b3Body_GetMassData(b->id);
            if (massData.mass > 0.0f)
            {
                auto const scale = aBody.mass / massData.mass;
                massData.mass = aBody.mass;
                massData.inertia.cx = b3MulSV(scale, massData.inertia.cx);
                massData.inertia.cy = b3MulSV(scale, massData.inertia.cy);
                massData.inertia.cz = b3MulSV(scale, massData.inertia.cz);
                b3Body_SetMassData(b->id, massData);
            }
        }
        iEngine->bodies[aBody.entity] = std::move(b);
    }

    void box3d_physics_3d::destroy_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b == iEngine->bodies.end())
            return;
        b3DestroyBody(b->second->id);
        if (b->second->mesh != nullptr)
            b3DestroyMesh(b->second->mesh);
        iEngine->bodies.erase(b);
    }

    void box3d_physics_3d::set_body_state(engine_body const& aBody)
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto const id = b->second->id;
        b3Body_SetTransform(id, b3ToPos(to_box3d(aBody.position)), to_box3d(aBody.orientation));
        if (aBody.type != engine_body_type::Static)
        {
            b3Body_SetLinearVelocity(id, to_box3d(aBody.velocity));
            b3Body_SetAngularVelocity(id, to_box3d(aBody.angularVelocity));
            b3Body_SetAwake(id, true);
        }
    }

    void box3d_physics_3d::add_force(entity_id aEntity, vec3f const& aForce)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b != iEngine->bodies.end())
            b3Body_ApplyForceToCenter(b->second->id, to_box3d(aForce), true);
    }

    void box3d_physics_3d::set_gravity(vec3f const& aGravity)
    {
        b3World_SetGravity(iEngine->world, to_box3d(aGravity));
    }

    void box3d_physics_3d::simulate(float aTimeStep, std::vector<engine_contact>& aContacts)
    {
        b3World_Step(iEngine->world, aTimeStep, 4);
        // the pairs touching (their manifolds' deepest point)
        std::set<std::pair<entity_id, entity_id>> touching;
        auto& data = iEngine->contactData;
        for (auto const& [entity, b] : iEngine->bodies)
        {
            if (b->type == engine_body_type::Static)
                continue;
            data.resize(static_cast<std::size_t>(std::max(b3Body_GetContactCapacity(b->id), 0)));
            auto const count = data.empty() ? 0 : b3Body_GetContactData(b->id, data.data(), static_cast<int>(data.size()));
            for (int c = 0; c < count; ++c)
            {
                auto const& contact = data[static_cast<std::size_t>(c)];
                b3Manifold const* deepest = nullptr;
                float separation = 0.0f;
                for (int m = 0; m < contact.manifoldCount; ++m)
                {
                    auto const& manifold = contact.manifolds[m];
                    for (int p = 0; p < manifold.pointCount; ++p)
                        if (deepest == nullptr || manifold.points[p].separation < separation)
                        {
                            deepest = &manifold;
                            separation = manifold.points[p].separation;
                        }
                }
                if (deepest == nullptr || separation > 0.0f)
                    continue;
                auto const* first = static_cast<engine::body const*>(b3Body_GetUserData(b3Shape_GetBody(contact.shapeIdA)));
                auto const* second = static_cast<engine::body const*>(b3Body_GetUserData(b3Shape_GetBody(contact.shapeIdB)));
                if (first == nullptr || second == nullptr || !touching.emplace(std::min(first->entity, second->entity), std::max(first->entity, second->entity)).second)
                    continue;
                // (Box3D's normal: from the first towards the second)
                aContacts.push_back(engine_contact{ first->entity, second->entity, -from_box3d(deepest->normal), -separation });
            }
        }
    }

    void box3d_physics_3d::get_body_state(engine_body& aBody) const
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto const id = b->second->id;
        auto const rotation = b3Body_GetRotation(id);
        aBody.position = from_box3d(b3ToVec3(b3Body_GetPosition(id)));
        aBody.orientation = vec4f{ rotation.v.x, rotation.v.y, rotation.v.z, rotation.s };
        aBody.velocity = from_box3d(b3Body_GetLinearVelocity(id));
        aBody.angularVelocity = from_box3d(b3Body_GetAngularVelocity(id));
    }

    bool box3d_physics_3d::body_asleep(entity_id aEntity) const
    {
        auto const b = iEngine->bodies.find(aEntity);
        return b != iEngine->bodies.end() && !b3Body_IsAwake(b->second->id);
    }

    void box3d_physics_3d::sleep_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b != iEngine->bodies.end() && b->second->type == engine_body_type::Dynamic)
            b3Body_SetAwake(b->second->id, false);
    }

    namespace
    {
        // a joint's spring (to its target) and friction (a motor holding it still, as strong as its friction)
        void drive(b3JointId aJoint, engine_joint const& aEngineJoint)
        {
            auto const& t = aEngineJoint.target;
            bool const spring = aEngineJoint.hertz > 0.0f;
            bool const friction = aEngineJoint.friction > 0.0f;
            if (aEngineJoint.type == joint_type::Ball)
            {
                b3SphericalJoint_EnableSpring(aJoint, spring);
                b3SphericalJoint_SetSpringHertz(aJoint, aEngineJoint.hertz);
                b3SphericalJoint_SetSpringDampingRatio(aJoint, aEngineJoint.dampingRatio);
                b3SphericalJoint_SetTargetRotation(aJoint, to_box3d(t));
                b3SphericalJoint_EnableMotor(aJoint, friction);
                b3SphericalJoint_SetMotorVelocity(aJoint, b3Vec3{ 0.0f, 0.0f, 0.0f });
                b3SphericalJoint_SetMaxMotorTorque(aJoint, aEngineJoint.friction);
            }
            else
            {
                b3RevoluteJoint_EnableSpring(aJoint, spring);
                b3RevoluteJoint_SetSpringHertz(aJoint, aEngineJoint.hertz);
                b3RevoluteJoint_SetSpringDampingRatio(aJoint, aEngineJoint.dampingRatio);
                // (its angle about z, within a half turn either way: the quaternion's w made positive)
                b3RevoluteJoint_SetTargetAngle(aJoint, 2.0f * std::atan2(t.w < 0.0f ? -t.z : t.z, std::abs(t.w)));
                b3RevoluteJoint_EnableMotor(aJoint, friction);
                b3RevoluteJoint_SetMotorSpeed(aJoint, 0.0f);
                b3RevoluteJoint_SetMaxMotorTorque(aJoint, aEngineJoint.friction);
            }
        }
    }

    void box3d_physics_3d::create_joint(engine_joint const& aJoint)
    {
        auto const first = iEngine->bodies.find(aJoint.first);
        auto const second = iEngine->bodies.find(aJoint.second);
        if (first == iEngine->bodies.end() || second == iEngine->bodies.end())
            return;
        // (Box3D's frames are in its bodies' spaces, from their positions, as neoGFX's are; its cone is about the first frame's z,
        // its twist about the second's, a hinge about their z: as neoGFX's; its bodies collide, as any do, unless their masks
        // share a bit)
        float const greatest = 0.99f * B3_PI;
        b3JointId id;
        if (aJoint.type == joint_type::Ball)
        {
            auto def = b3DefaultSphericalJointDef();
            def.base.bodyIdA = first->second->id;
            def.base.bodyIdB = second->second->id;
            def.base.localFrameA = to_box3d_transform(aJoint.firstPoint, aJoint.firstAxes);
            def.base.localFrameB = to_box3d_transform(aJoint.secondPoint, aJoint.secondAxes);
            def.base.collideConnected = true;
            def.enableConeLimit = aJoint.swing_limited();
            def.coneAngle = std::clamp(aJoint.swing, 0.0f, B3_PI);
            def.enableTwistLimit = aJoint.twist_limited();
            def.lowerTwistAngle = aJoint.twist_limited() ? std::max(aJoint.lowerTwist, -greatest) : -greatest;
            def.upperTwistAngle = aJoint.twist_limited() ? std::min(aJoint.upperTwist, greatest) : greatest;
            id = b3CreateSphericalJoint(iEngine->world, &def);
        }
        else
        {
            auto def = b3DefaultRevoluteJointDef();
            def.base.bodyIdA = first->second->id;
            def.base.bodyIdB = second->second->id;
            def.base.localFrameA = to_box3d_transform(aJoint.firstPoint, aJoint.firstAxes);
            def.base.localFrameB = to_box3d_transform(aJoint.secondPoint, aJoint.secondAxes);
            def.base.collideConnected = true;
            def.enableLimit = aJoint.twist_limited();
            def.lowerAngle = aJoint.twist_limited() ? std::max(aJoint.lowerTwist, -greatest) : -greatest;
            def.upperAngle = aJoint.twist_limited() ? std::min(aJoint.upperTwist, greatest) : greatest;
            id = b3CreateRevoluteJoint(iEngine->world, &def);
        }
        if (!b3Joint_IsValid(id))
            return;
        drive(id, aJoint);
        b3Joint_WakeBodies(id);
        iEngine->joints[aJoint.entity] = id;
    }

    void box3d_physics_3d::destroy_joint(entity_id aJoint)
    {
        auto const j = iEngine->joints.find(aJoint);
        if (j == iEngine->joints.end())
            return;
        if (b3Joint_IsValid(j->second))
            b3DestroyJoint(j->second, true);
        iEngine->joints.erase(j);
    }

    void box3d_physics_3d::update_joint(engine_joint const& aJoint)
    {
        auto const j = iEngine->joints.find(aJoint.entity);
        if (j == iEngine->joints.end() || !b3Joint_IsValid(j->second))
            return;
        drive(j->second, aJoint);
        b3Joint_WakeBodies(j->second);
    }
}
