// jolt_physics.cpp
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

#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <vector>

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>

#include <neogfx/game/jolt_physics.hpp>

namespace neogfx::game
{
    namespace
    {
        namespace layers
        {
            constexpr JPH::ObjectLayer NonMoving = 0;
            constexpr JPH::ObjectLayer Moving = 1;
        }

        class broad_phase_layers : public JPH::BroadPhaseLayerInterface
        {
        public:
            JPH::uint GetNumBroadPhaseLayers() const override
            {
                return 2u;
            }
            JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer aLayer) const override
            {
                return JPH::BroadPhaseLayer{ static_cast<JPH::BroadPhaseLayer::Type>(aLayer) };
            }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
            const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer aLayer) const override
            {
                return aLayer == JPH::BroadPhaseLayer{ layers::Moving } ? "Moving" : "NonMoving";
            }
#endif
        };

        class object_vs_broad_phase : public JPH::ObjectVsBroadPhaseLayerFilter
        {
        public:
            bool ShouldCollide(JPH::ObjectLayer aLayer, JPH::BroadPhaseLayer aBroadPhaseLayer) const override
            {
                return aLayer == layers::Moving || aBroadPhaseLayer == JPH::BroadPhaseLayer{ layers::Moving };
            }
        };

        class object_pairs : public JPH::ObjectLayerPairFilter
        {
        public:
            bool ShouldCollide(JPH::ObjectLayer aFirst, JPH::ObjectLayer aSecond) const override
            {
                return aFirst == layers::Moving || aSecond == layers::Moving;
            }
        };

        // (Jolt's allocator, factory and types: set up once, for all)
        std::mutex sJoltMutex;
        std::size_t sJoltUsers;

        JPH::Vec3 to_jolt(vec3f const& aVector)
        {
            return JPH::Vec3{ aVector.x, aVector.y, aVector.z };
        }

        JPH::Quat to_jolt(vec4f const& aQuaternion)
        {
            return JPH::Quat{ aQuaternion.x, aQuaternion.y, aQuaternion.z, aQuaternion.w }.Normalized();
        }

        vec3f from_jolt(JPH::Vec3 const& aVector)
        {
            return vec3f{ aVector.GetX(), aVector.GetY(), aVector.GetZ() };
        }

        JPH::RefConst<JPH::Shape> to_jolt(engine_shape const& aShape)
        {
            JPH::RefConst<JPH::Shape> shape;
            switch (aShape.type)
            {
            case engine_shape::kind::Box:
                {
                    auto const halfExtents = JPH::Vec3::sMax(to_jolt(aShape.halfExtents), JPH::Vec3::sReplicate(0.0005f));
                    shape = new JPH::BoxShape{ halfExtents, std::min(aShape.radius > 0.0f ? aShape.radius : JPH::cDefaultConvexRadius, halfExtents.ReduceMin()) };
                }
                break;
            case engine_shape::kind::Sphere:
                shape = new JPH::SphereShape{ aShape.radius };
                break;
            case engine_shape::kind::Capsule:
                shape = new JPH::CapsuleShape{ aShape.halfHeight, aShape.radius };
                break;
            case engine_shape::kind::Cylinder:
                shape = new JPH::CylinderShape{ aShape.halfHeight, aShape.radius, std::min({ JPH::cDefaultConvexRadius, aShape.radius, aShape.halfHeight }) };
                break;
            case engine_shape::kind::Convex:
                {
                    JPH::Array<JPH::Vec3> points;
                    for (auto const& p : aShape.points)
                        points.push_back(to_jolt(p));
                    auto result = JPH::ConvexHullShapeSettings{ points, std::min(aShape.radius, JPH::cDefaultConvexRadius) }.Create();
                    if (result.IsValid())
                        return result.Get();
                    // (too few points, or flat: a small sphere at their middle)
                    JPH::Vec3 middle = JPH::Vec3::sZero();
                    for (auto const& p : points)
                        middle += p / static_cast<float>(points.size());
                    return JPH::RotatedTranslatedShapeSettings{ middle, JPH::Quat::sIdentity(), new JPH::SphereShape{ std::max(aShape.radius, 0.0005f) } }.Create().Get();
                }
            case engine_shape::kind::Mesh:
                {
                    JPH::TriangleList triangles;
                    for (std::size_t i = 0u; i + 2u < aShape.points.size(); i += 3u)
                        triangles.push_back(JPH::Triangle{ JPH::Float3{ aShape.points[i].x, aShape.points[i].y, aShape.points[i].z },
                            JPH::Float3{ aShape.points[i + 1u].x, aShape.points[i + 1u].y, aShape.points[i + 1u].z },
                            JPH::Float3{ aShape.points[i + 2u].x, aShape.points[i + 2u].y, aShape.points[i + 2u].z } });
                    auto result = JPH::MeshShapeSettings{ triangles }.Create();
                    return result.IsValid() ? result.Get() : nullptr;
                }
            }
            if (aShape.centre != vec3f{} || aShape.rotation != vec4f{ 0.0f, 0.0f, 0.0f, 1.0f })
                return JPH::RotatedTranslatedShapeSettings{ to_jolt(aShape.centre), to_jolt(aShape.rotation), shape }.Create().Get();
            return shape;
        }
    }

    struct jolt_physics_3d::engine : JPH::ContactListener
    {
        std::unique_ptr<JPH::TempAllocatorImpl> tempAllocator;
        std::unique_ptr<JPH::JobSystemThreadPool> jobSystem;
        broad_phase_layers broadPhaseLayers;
        object_vs_broad_phase objectVsBroadPhase;
        object_pairs objectPairs;
        JPH::PhysicsSystem system;
        struct body
        {
            JPH::BodyID id;
            std::uint64_t mask;
            engine_body_type type;
        };
        std::unordered_map<entity_id, body> bodies;
        // (convex shapes made, by their points' bytes: bodies with the same hull (a paper clip's, of one size) share one, not made
        // (a hull built, slowly) for each; those no body uses dropped once there are many)
        struct convex
        {
            std::vector<vec3f> points;
            float radius;
            JPH::RefConst<JPH::Shape> shape;
        };
        std::unordered_map<std::uint64_t, std::vector<convex>> convexShapes;
        std::size_t convexCount = 0u;
        std::unordered_map<entity_id, JPH::Ref<JPH::TwoBodyConstraint>> joints;
        std::mutex contactsMutex;
        std::vector<engine_contact>* contacts = nullptr;
        std::set<std::pair<entity_id, entity_id>> touching;

        engine()
        {
            {
                std::scoped_lock lock{ sJoltMutex };
                if (sJoltUsers++ == 0u)
                {
                    JPH::RegisterDefaultAllocator();
                    JPH::Factory::sInstance = new JPH::Factory{};
                    JPH::RegisterTypes();
                }
            }
            // (room for many bodies at rest touching one another (10,000 paper clips): over Jolt's limits, contacts are dropped, and
            // what they held up falls through; its contact constraints are made in its temporary memory each step)
            tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(64u * 1024u * 1024u);
            jobSystem = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers,
                std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1));
            system.Init(65536u, 0u, 262144u, 65536u, broadPhaseLayers, objectVsBroadPhase, objectPairs);
            // (how far bodies may sink into each other uncorrected: Jolt's 2 cm (a little of what's thin, like a wire, left in
            // the floor, at rest) made 2 mm)
            auto settings = system.GetPhysicsSettings();
            settings.mPenetrationSlop = 0.002f;
            system.SetPhysicsSettings(settings);
            system.SetContactListener(this);
        }
        ~engine()
        {
            for (auto const& [entity, j] : joints)
                system.RemoveConstraint(j.GetPtr());
            joints.clear();
            auto& bodyInterface = system.GetBodyInterface();
            for (auto const& [entity, b] : bodies)
            {
                bodyInterface.RemoveBody(b.id);
                bodyInterface.DestroyBody(b.id);
            }
            bodies.clear();
            convexShapes.clear();
            jobSystem.reset();
            tempAllocator.reset();
            std::scoped_lock lock{ sJoltMutex };
            if (--sJoltUsers == 0u)
            {
                JPH::UnregisterTypes();
                delete JPH::Factory::sInstance;
                JPH::Factory::sInstance = nullptr;
            }
        }

        std::uint64_t mask(JPH::Body const& aBody) const
        {
            auto const b = bodies.find(static_cast<entity_id>(aBody.GetUserData()));
            return b != bodies.end() ? b->second.mask : 0u;
        }
        JPH::ValidateResult OnContactValidate(JPH::Body const& aFirst, JPH::Body const& aSecond, JPH::RVec3Arg, JPH::CollideShapeResult const&) override
        {
            // (colliders whose masks share a bit don't collide)
            return (mask(aFirst) & mask(aSecond)) != 0u ? JPH::ValidateResult::RejectAllContactsForThisBodyPair : JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
        }
        void contact(JPH::Body const& aFirst, JPH::Body const& aSecond, JPH::ContactManifold const& aManifold)
        {
            if (aManifold.mPenetrationDepth < 0.0f || contacts == nullptr)
                return;
            auto const first = static_cast<entity_id>(aFirst.GetUserData());
            auto const second = static_cast<entity_id>(aSecond.GetUserData());
            std::scoped_lock lock{ contactsMutex };
            if (!touching.emplace(std::min(first, second), std::max(first, second)).second)
                return;
            // (Jolt's normal moves the second out: the first moves the other way)
            contacts->push_back(engine_contact{ first, second, -from_jolt(aManifold.mWorldSpaceNormal), aManifold.mPenetrationDepth });
        }
        void OnContactAdded(JPH::Body const& aFirst, JPH::Body const& aSecond, JPH::ContactManifold const& aManifold, JPH::ContactSettings&) override
        {
            contact(aFirst, aSecond, aManifold);
        }
        void OnContactPersisted(JPH::Body const& aFirst, JPH::Body const& aSecond, JPH::ContactManifold const& aManifold, JPH::ContactSettings&) override
        {
            contact(aFirst, aSecond, aManifold);
        }
    };

    jolt_physics_3d::jolt_physics_3d(i_ecs& aEcs) :
        engine_physics<box_collider_3d>{ aEcs },
        iEngine{ std::make_unique<engine>() }
    {
        this->start_thread_if();
    }

    jolt_physics_3d::~jolt_physics_3d()
    {
        this->terminate();
        iEngine.reset();
        forget_bodies();
    }

    const system_id& jolt_physics_3d::id() const
    {
        return meta::id();
    }

    const i_string& jolt_physics_3d::name() const
    {
        return meta::name();
    }

    void jolt_physics_3d::create_body(engine_body const& aBody)
    {
        JPH::RefConst<JPH::Shape> shape;
        if (aBody.shape.type == engine_shape::kind::Convex)
        {
            // (FNV-1a, of its points' bytes)
            std::uint64_t hash = 14695981039346656037ull;
            auto const* const bytes = reinterpret_cast<unsigned char const*>(aBody.shape.points.data());
            for (std::size_t i = 0u; i < aBody.shape.points.size() * sizeof(vec3f); ++i)
                hash = (hash ^ bytes[i]) * 1099511628211ull;
            auto& same = iEngine->convexShapes[hash];
            for (auto const& c : same)
                if (c.radius == aBody.shape.radius && c.points.size() == aBody.shape.points.size() &&
                    std::memcmp(c.points.data(), aBody.shape.points.data(), c.points.size() * sizeof(vec3f)) == 0)
                {
                    shape = c.shape;
                    break;
                }
            if (shape == nullptr)
            {
                shape = to_jolt(aBody.shape);
                if (shape == nullptr)
                    return;
                if (iEngine->convexCount >= 256u)
                {
                    for (auto& [h, list] : iEngine->convexShapes)
                        std::erase_if(list, [](engine::convex const& c) { return c.shape->GetRefCount() == 1u; });
                    std::erase_if(iEngine->convexShapes, [](auto const& entry) { return entry.second.empty(); });
                    iEngine->convexCount = 0u;
                    for (auto const& [h, list] : iEngine->convexShapes)
                        iEngine->convexCount += list.size();
                }
                iEngine->convexShapes[hash].push_back(engine::convex{ aBody.shape.points, aBody.shape.radius, shape });
                ++iEngine->convexCount;
            }
        }
        else
            shape = to_jolt(aBody.shape);
        if (shape == nullptr)
            return;
        auto const motion = aBody.type == engine_body_type::Dynamic ? JPH::EMotionType::Dynamic :
            aBody.type == engine_body_type::Kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Static;
        JPH::BodyCreationSettings settings{ shape, JPH::RVec3{ aBody.position.x, aBody.position.y, aBody.position.z }, to_jolt(aBody.orientation),
            motion, aBody.type == engine_body_type::Static ? layers::NonMoving : layers::Moving };
        settings.mUserData = static_cast<JPH::uint64>(aBody.entity);
        settings.mLinearVelocity = to_jolt(aBody.velocity);
        settings.mAngularVelocity = to_jolt(aBody.angularVelocity);
        settings.mLinearDamping = 0.0f;
        settings.mAngularDamping = 0.0f;
        if (aBody.type == engine_body_type::Dynamic)
        {
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = aBody.mass;
        }
        auto const id = iEngine->system.GetBodyInterface().CreateAndAddBody(settings,
            aBody.type == engine_body_type::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
        if (!id.IsInvalid())
            iEngine->bodies[aBody.entity] = engine::body{ id, aBody.mask, aBody.type };
    }

    void jolt_physics_3d::destroy_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b == iEngine->bodies.end())
            return;
        auto& bodyInterface = iEngine->system.GetBodyInterface();
        bodyInterface.RemoveBody(b->second.id);
        bodyInterface.DestroyBody(b->second.id);
        iEngine->bodies.erase(b);
    }

    void jolt_physics_3d::set_body_state(engine_body const& aBody)
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto& bodyInterface = iEngine->system.GetBodyInterface();
        auto const activation = aBody.type == engine_body_type::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate;
        bodyInterface.SetPositionAndRotation(b->second.id, JPH::RVec3{ aBody.position.x, aBody.position.y, aBody.position.z }, to_jolt(aBody.orientation), activation);
        if (aBody.type != engine_body_type::Static)
            bodyInterface.SetLinearAndAngularVelocity(b->second.id, to_jolt(aBody.velocity), to_jolt(aBody.angularVelocity));
    }

    void jolt_physics_3d::add_force(entity_id aEntity, vec3f const& aForce)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b != iEngine->bodies.end())
            iEngine->system.GetBodyInterface().AddForce(b->second.id, to_jolt(aForce));
    }

    void jolt_physics_3d::set_gravity(vec3f const& aGravity)
    {
        iEngine->system.SetGravity(to_jolt(aGravity));
    }

    void jolt_physics_3d::simulate(float aTimeStep, std::vector<engine_contact>& aContacts)
    {
        iEngine->contacts = &aContacts;
        iEngine->touching.clear();
        iEngine->system.Update(aTimeStep, 1, iEngine->tempAllocator.get(), iEngine->jobSystem.get());
        iEngine->contacts = nullptr;
    }

    void jolt_physics_3d::get_body_state(engine_body& aBody) const
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        // (between steps, from the one thread that steps it: no locking; one lock for all four, not one each)
        JPH::BodyLockRead lock{ iEngine->system.GetBodyLockInterfaceNoLock(), b->second.id };
        if (!lock.Succeeded())
            return;
        auto const& body = lock.GetBody();
        auto const position = body.GetPosition();
        auto const rotation = body.GetRotation();
        aBody.position = vec3f{ static_cast<float>(position.GetX()), static_cast<float>(position.GetY()), static_cast<float>(position.GetZ()) };
        aBody.orientation = vec4f{ rotation.GetX(), rotation.GetY(), rotation.GetZ(), rotation.GetW() };
        aBody.velocity = from_jolt(body.GetLinearVelocity());
        aBody.angularVelocity = from_jolt(body.GetAngularVelocity());
    }

    bool jolt_physics_3d::body_asleep(entity_id aEntity) const
    {
        auto const b = iEngine->bodies.find(aEntity);
        return b != iEngine->bodies.end() && !iEngine->system.GetBodyInterfaceNoLock().IsActive(b->second.id);
    }

    void jolt_physics_3d::sleep_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b != iEngine->bodies.end() && b->second.type == engine_body_type::Dynamic)
            iEngine->system.GetBodyInterface().DeactivateBody(b->second.id);
    }

    namespace
    {
        // a joint's spring (a motor driving it to its target, if it has one) and friction; (Jolt's swing twist constraint's space: its
        // x its twist axis, its y its plane axis crossed with it, its z its plane axis: a joint's z, -y and x)
        void drive(JPH::TwoBodyConstraint& aConstraint, engine_joint const& aJoint)
        {
            JPH::SpringSettings const spring{ JPH::ESpringMode::FrequencyAndDamping, aJoint.hertz, aJoint.dampingRatio };
            auto const motor = aJoint.hertz > 0.0f ? JPH::EMotorState::Position : JPH::EMotorState::Off;
            auto const& t = aJoint.target;
            if (aJoint.type == joint_type::Ball)
            {
                auto& constraint = static_cast<JPH::SwingTwistConstraint&>(aConstraint);
                constraint.SetMaxFrictionTorque(aJoint.friction);
                constraint.GetSwingMotorSettings().mSpringSettings = spring;
                constraint.GetTwistMotorSettings().mSpringSettings = spring;
                constraint.SetSwingMotorState(motor);
                constraint.SetTwistMotorState(motor);
                constraint.SetTargetOrientationCS(JPH::Quat{ t.z, -t.y, t.x, t.w }.Normalized());
            }
            else
            {
                auto& constraint = static_cast<JPH::HingeConstraint&>(aConstraint);
                constraint.SetMaxFrictionTorque(aJoint.friction);
                constraint.GetMotorSettings().mSpringSettings = spring;
                constraint.SetMotorState(motor);
                // (its angle about z, within a half turn either way: the quaternion's w made positive)
                constraint.SetTargetAngle(2.0f * std::atan2(t.w < 0.0f ? -t.z : t.z, std::abs(t.w)));
            }
        }
    }

    void jolt_physics_3d::create_joint(engine_joint const& aJoint)
    {
        auto const first = iEngine->bodies.find(aJoint.first);
        auto const second = iEngine->bodies.find(aJoint.second);
        if (first == iEngine->bodies.end() || second == iEngine->bodies.end())
            return;
        auto const point = [](vec3f const& aPoint) { return JPH::RVec3{ aPoint.x, aPoint.y, aPoint.z }; };
        auto const axis = [](vec4f const& aAxes, vec3f const& aAxis) { return to_jolt(engine_physics_detail::rotate(aAxes, aAxis)).Normalized(); };
        vec3f const x{ 1.0f, 0.0f, 0.0f };
        vec3f const z{ 0.0f, 0.0f, 1.0f };
        float const lower = aJoint.twist_limited() ? std::max(aJoint.lowerTwist, -JPH::JPH_PI) : -JPH::JPH_PI;
        float const upper = aJoint.twist_limited() ? std::min(aJoint.upperTwist, JPH::JPH_PI) : JPH::JPH_PI;
        JPH::Ref<JPH::TwoBodyConstraintSettings> settings;
        if (aJoint.type == joint_type::Ball)
        {
            auto ball = new JPH::SwingTwistConstraintSettings{};
            ball->mSpace = JPH::EConstraintSpace::WorldSpace;
            ball->mPosition1 = point(aJoint.firstWorldPoint);
            ball->mTwistAxis1 = axis(aJoint.firstWorldAxes, z);
            ball->mPlaneAxis1 = axis(aJoint.firstWorldAxes, x);
            ball->mPosition2 = point(aJoint.secondWorldPoint);
            ball->mTwistAxis2 = axis(aJoint.secondWorldAxes, z);
            ball->mPlaneAxis2 = axis(aJoint.secondWorldAxes, x);
            ball->mNormalHalfConeAngle = ball->mPlaneHalfConeAngle = aJoint.swing_limited() ? std::min(aJoint.swing, JPH::JPH_PI) : JPH::JPH_PI;
            ball->mTwistMinAngle = lower;
            ball->mTwistMaxAngle = upper;
            ball->mMaxFrictionTorque = aJoint.friction;
            settings = ball;
        }
        else
        {
            auto hinge = new JPH::HingeConstraintSettings{};
            hinge->mSpace = JPH::EConstraintSpace::WorldSpace;
            hinge->mPoint1 = point(aJoint.firstWorldPoint);
            hinge->mHingeAxis1 = axis(aJoint.firstWorldAxes, z);
            hinge->mNormalAxis1 = axis(aJoint.firstWorldAxes, x);
            hinge->mPoint2 = point(aJoint.secondWorldPoint);
            hinge->mHingeAxis2 = axis(aJoint.secondWorldAxes, z);
            hinge->mNormalAxis2 = axis(aJoint.secondWorldAxes, x);
            hinge->mLimitsMin = lower;
            hinge->mLimitsMax = upper;
            hinge->mMaxFrictionTorque = aJoint.friction;
            settings = hinge;
        }
        auto* const constraint = iEngine->system.GetBodyInterface().CreateConstraint(settings.GetPtr(), first->second.id, second->second.id);
        if (constraint == nullptr)
            return;
        drive(*constraint, aJoint);
        iEngine->system.AddConstraint(constraint);
        iEngine->joints[aJoint.entity] = constraint;
        iEngine->system.GetBodyInterface().ActivateConstraint(constraint);
    }

    void jolt_physics_3d::destroy_joint(entity_id aJoint)
    {
        auto const j = iEngine->joints.find(aJoint);
        if (j == iEngine->joints.end())
            return;
        iEngine->system.RemoveConstraint(j->second.GetPtr());
        iEngine->joints.erase(j);
    }

    void jolt_physics_3d::update_joint(engine_joint const& aJoint)
    {
        auto const j = iEngine->joints.find(aJoint.entity);
        if (j == iEngine->joints.end())
            return;
        drive(*j->second, aJoint);
        iEngine->system.GetBodyInterface().ActivateConstraint(j->second.GetPtr());
    }
}
