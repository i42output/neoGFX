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

#include <condition_variable>
#include <exception>
#include <functional>
#include <future>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

#include <btBulletDynamicsCommon.h>
#include <BulletCollision/CollisionDispatch/btCollisionDispatcherMt.h>
#include <BulletCollision/CollisionShapes/btShapeHull.h>
#include <BulletDynamics/ConstraintSolver/btSequentialImpulseConstraintSolverMt.h>
#include <BulletDynamics/Dynamics/btDiscreteDynamicsWorldMt.h>
#include <LinearMath/btThreads.h>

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
        constexpr btScalar MinimumMargin = 0.001f;
        // (a hull of more points than this simplified (to 42 at most): Bullet looks through all of them, many times a pair)
        constexpr std::size_t MostHullPoints = 44u;
        // (Bullet keeps bodies' contacts this far apart, and grows their boxes by it: its own, 2 cm, is more than a small thing's size)
        constexpr btScalar ContactDistance = 0.005f;
        // (a body sleeps once it's been slower than these for this long; Bullet's own: 0.8 m/s, 1 radian per second, 2 s)
        constexpr btScalar SleepSpeed = 0.1f;   // metres per second
        constexpr btScalar SleepSpin = 0.5f;    // radians per second
        constexpr btScalar SleepTime = 0.5f;    // seconds

        // (Bullet spreads a step over threads only if it's built with BT_THREADSAFE (CMake: BULLET2_MULTITHREADING), and only from
        // its first thread (thread index 0), which must set its task scheduler and step its worlds: this one, of its own, made when
        // first needed, steps every world, if Bullet makes a scheduler with more than one thread (it doesn't if it isn't built so);
        // it's never ended (the process ends it))
        class stepper
        {
        public:
            static stepper& instance()
            {
                static stepper* const sInstance = new stepper{};
                return *sInstance;
            }
        public:
            bool threaded() const
            {
                return iThreaded;
            }
            void run(std::function<void()> const& aWork)
            {
                std::scoped_lock run{ iRunMutex };
                std::unique_lock lock{ iMutex };
                iWork = &aWork;
                iReady.notify_one();
                iDone.wait(lock, [&]() { return iWork == nullptr; });
                if (iError)
                    std::rethrow_exception(std::exchange(iError, nullptr));
            }
        private:
            stepper()
            {
                std::promise<bool> started;
                auto threaded = started.get_future();
                std::thread{ [this, &started]()
                {
                    btITaskScheduler* scheduler = nullptr;
                    if (btGetCurrentThreadIndex() == 0u)
                        scheduler = btCreateDefaultTaskScheduler();
                    if (scheduler != nullptr && scheduler->getNumThreads() > 1)
                        btSetTaskScheduler(scheduler);
                    else
                    {
                        delete scheduler;
                        scheduler = nullptr;
                    }
                    started.set_value(scheduler != nullptr);
                    if (scheduler == nullptr)
                        return;
                    std::unique_lock lock{ iMutex };
                    for (;;)
                    {
                        iReady.wait(lock, [&]() { return iWork != nullptr; });
                        try
                        {
                            (*iWork)();
                        }
                        catch (...)
                        {
                            iError = std::current_exception();
                        }
                        iWork = nullptr;
                        iDone.notify_one();
                    }
                } }.detach();
                iThreaded = threaded.get();
            }
        private:
            bool iThreaded = false;
            std::mutex iRunMutex;
            std::mutex iMutex;
            std::condition_variable iReady;
            std::condition_variable iDone;
            std::function<void()> const* iWork = nullptr;
            std::exception_ptr iError;
        };

        // (Bullet's islands sleep whole, and it makes one of all whose boxes overlap, touching or not, so a few moving bodies keep
        // every body strewn about them awake: these are of bodies that touch)
        class touching_islands : public btSimulationIslandManagerMt
        {
        public:
            void updateActivationState(btCollisionWorld* aWorld, btDispatcher* aDispatcher) override
            {
                // (as Bullet's own, but for what it unites)
                int count = 0;
                auto& objects = aWorld->getCollisionObjectArray();
                for (int i = 0; i < objects.size(); ++i)
                {
                    if (!objects[i]->isStaticOrKinematicObject())
                        objects[i]->setIslandTag(count++);
                    objects[i]->setCompanionId(-1);
                    objects[i]->setHitFraction(1.0f);
                }
                initUnionFind(count);
                for (int m = 0; m < aDispatcher->getNumManifolds(); ++m)
                {
                    auto const* manifold = aDispatcher->getManifoldByIndexInternal(m);
                    if (manifold->getNumContacts() != 0 && manifold->getBody0()->mergesSimulationIslands() && manifold->getBody1()->mergesSimulationIslands())
                        getUnionFind().unite(manifold->getBody0()->getIslandTag(), manifold->getBody1()->getIslandTag());
                }
            }
        protected:
            void addManifoldsToIslands(btDispatcher* aDispatcher) override
            {
                // (as Bullet's own, but only those touching: the others' bodies can be in different islands, solved at once)
                for (int m = 0; m < aDispatcher->getNumManifolds(); ++m)
                {
                    auto* const manifold = aDispatcher->getManifoldByIndexInternal(m);
                    auto const* const first = manifold->getBody0();
                    auto const* const second = manifold->getBody1();
                    if (manifold->getNumContacts() == 0 || (first->getActivationState() == ISLAND_SLEEPING && second->getActivationState() == ISLAND_SLEEPING))
                        continue;
                    // (what a kinematic body touches is woken)
                    if (first->isKinematicObject() && first->getActivationState() != ISLAND_SLEEPING && first->hasContactResponse())
                        second->activate();
                    if (second->isKinematicObject() && second->getActivationState() != ISLAND_SLEEPING && second->hasContactResponse())
                        first->activate();
                    if (!aDispatcher->needsResponse(first, second))
                        continue;
                    if (auto* const island = getIsland(first->getIslandTag() >= 0 ? first->getIslandTag() : second->getIslandTag()))
                        island->manifoldArray.push_back(manifold);
                }
            }
        };

        class threaded_world : public btDiscreteDynamicsWorldMt
        {
        public:
            threaded_world(btDispatcher* aDispatcher, btBroadphaseInterface* aBroadphase, btConstraintSolverPoolMt* aSolverPool, btConstraintSolver* aSolver, btCollisionConfiguration* aConfiguration) :
                btDiscreteDynamicsWorldMt{ aDispatcher, aBroadphase, aSolverPool, aSolver, aConfiguration }
            {
                // (its island manager replaced, as it replaces its base's: it frees it)
                auto const batchSize = static_cast<btSimulationIslandManagerMt*>(m_islandManager)->getMinimumSolverBatchSize();
                m_islandManager->~btSimulationIslandManager();
                btAlignedFree(m_islandManager);
                auto* const islands = new (btAlignedAlloc(sizeof(touching_islands), 16)) touching_islands;
                islands->setMinimumSolverBatchSize(batchSize);
                m_islandManager = islands;
            }
        };
    }

    struct bullet_physics_3d::engine : btOverlapFilterCallback
    {
        struct body
        {
            entity_id entity;
            std::uint64_t mask;
            bool reportContacts;
            engine_body_type type;
            vec3f velocity;
            vec3f angularVelocity;
            std::unique_ptr<btTriangleMesh> mesh;
            std::unique_ptr<btCollisionShape> innerShape;
            std::unique_ptr<btCollisionShape> shape;
            std::unique_ptr<btRigidBody> rigidBody;
        };
        bool const threaded = stepper::instance().threaded();
        btDefaultCollisionConfiguration configuration;
        btDbvtBroadphase broadphase;
        // (its parts made for threads, if Bullet can use them)
        std::unique_ptr<btCollisionDispatcher> dispatcher;
        std::unique_ptr<btConstraintSolverPoolMt> solverPool;
        std::unique_ptr<btConstraintSolver> solver;
        std::unique_ptr<btDiscreteDynamicsWorld> world;
        std::unordered_map<entity_id, std::unique_ptr<body>> bodies;
        std::unordered_map<entity_id, std::unique_ptr<btGeneric6DofSpring2Constraint>> joints;

        engine()
        {
            gContactBreakingThreshold = ContactDistance;
            gDeactivationTime = SleepTime;
            if (threaded)
            {
                dispatcher = std::make_unique<btCollisionDispatcherMt>(&configuration);
                solverPool = std::make_unique<btConstraintSolverPoolMt>(btGetTaskScheduler()->getNumThreads());
                solver = std::make_unique<btSequentialImpulseConstraintSolverMt>();
                world = std::make_unique<threaded_world>(dispatcher.get(), &broadphase, solverPool.get(), solver.get(), &configuration);
            }
            else
            {
                dispatcher = std::make_unique<btCollisionDispatcher>(&configuration);
                solver = std::make_unique<btSequentialImpulseConstraintSolver>();
                world = std::make_unique<btDiscreteDynamicsWorld>(dispatcher.get(), &broadphase, solver.get(), &configuration);
            }
            world->getPairCache()->setOverlapFilterCallback(this);
        }
        ~engine()
        {
            for (auto const& [entity, j] : joints)
                world->removeConstraint(j.get());
            joints.clear();
            for (auto const& [entity, b] : bodies)
                world->removeRigidBody(b->rigidBody.get());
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
        b->reportContacts = aBody.reportContacts;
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
                if (s.points.size() > MostHullPoints)
                {
                    btShapeHull simple{ hull.get() };
                    if (simple.buildHull(hull->getMargin()) && simple.numVertices() >= 4)
                    {
                        auto fewer = std::make_unique<btConvexHullShape>(&simple.getVertexPointer()->getX(), simple.numVertices());
                        fewer->setMargin(hull->getMargin());
                        hull = std::move(fewer);
                    }
                }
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
        b->rigidBody->setSleepingThresholds(SleepSpeed, SleepSpin);
        iEngine->world->addRigidBody(b->rigidBody.get());
        iEngine->bodies[aBody.entity] = std::move(b);
    }

    void bullet_physics_3d::destroy_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b == iEngine->bodies.end())
            return;
        iEngine->world->removeRigidBody(b->second->rigidBody.get());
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
        iEngine->world->updateSingleAabb(body.rigidBody.get());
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
        iEngine->world->setGravity(to_bullet(aGravity));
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
        if (iEngine->threaded)
            stepper::instance().run([&]() { iEngine->world->stepSimulation(aTimeStep, 0); });
        else
            iEngine->world->stepSimulation(aTimeStep, 0);
        // the pairs touching (each manifold's deepest point)
        std::set<std::pair<entity_id, entity_id>> touching;
        auto& dispatcher = *iEngine->dispatcher;
        for (int m = 0; m < dispatcher.getNumManifolds(); ++m)
        {
            auto const* manifold = dispatcher.getManifoldByIndexInternal(m);
            auto const* first = static_cast<engine::body const*>(manifold->getBody0()->getUserPointer());
            auto const* second = static_cast<engine::body const*>(manifold->getBody1()->getUserPointer());
            // (neither reporting its contacts: not wanted (see contact_reported))
            if (first == nullptr || second == nullptr || (!first->reportContacts && !second->reportContacts))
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

    bool bullet_physics_3d::body_asleep(entity_id aEntity) const
    {
        auto const b = iEngine->bodies.find(aEntity);
        return b != iEngine->bodies.end() && b->second->rigidBody->getActivationState() == ISLAND_SLEEPING;
    }

    void bullet_physics_3d::sleep_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b == iEngine->bodies.end() || b->second->type != engine_body_type::Dynamic)
            return;
        // (still, until something moving touches it: Bullet wakes the islands that do)
        auto& rigidBody = *b->second->rigidBody;
        rigidBody.setLinearVelocity(btVector3{ 0.0f, 0.0f, 0.0f });
        rigidBody.setAngularVelocity(btVector3{ 0.0f, 0.0f, 0.0f });
        rigidBody.setActivationState(ISLAND_SLEEPING);
    }

    namespace
    {
        // a joint's spring (on each axis it turns about: a stiffness and damping its bodies' inertia gives the spring's hertz
        // and damping ratio, its rest at its target, as Bullet turns it: about x, then y, then z) and friction (a motor holding it
        // still, as strong as its friction)
        void drive(btGeneric6DofSpring2Constraint& aConstraint, engine_joint const& aJoint)
        {
            auto const& a = aConstraint.getRigidBodyA();
            auto const& b = aConstraint.getRigidBodyB();
            auto const average = [](btVector3 const& aV) { return (aV.x() + aV.y() + aV.z()) / 3.0f; };
            auto const inverse = average(a.getInvInertiaDiagLocal()) + average(b.getInvInertiaDiagLocal());
            btScalar const inertia = inverse > 0.0f ? 1.0f / inverse : 0.0f;
            btVector3 target;
            btGeneric6DofSpring2Constraint::matrixToEulerXYZ(btMatrix3x3{ to_bullet(aJoint.target) }, target);
            btScalar const omega = 2.0f * SIMD_PI * aJoint.hertz;
            btScalar const stiffness = inertia * omega * omega;
            btScalar const damping = 2.0f * aJoint.dampingRatio * std::sqrt(stiffness * inertia);
            for (int axis = 0; axis < 3; ++axis)
            {
                int const index = 3 + axis;
                bool const turns = aJoint.type == joint_type::Ball || axis == 2;
                bool const spring = turns && aJoint.hertz > 0.0f && inertia > 0.0f;
                aConstraint.enableSpring(index, spring);
                if (spring)
                {
                    aConstraint.setStiffness(index, stiffness);
                    aConstraint.setDamping(index, damping);
                    aConstraint.setEquilibriumPoint(index, target[axis]);
                }
                bool const friction = turns && aJoint.friction > 0.0f;
                aConstraint.enableMotor(index, friction);
                if (friction)
                {
                    aConstraint.setTargetVelocity(index, 0.0f);
                    aConstraint.setMaxMotorForce(index, aJoint.friction);
                }
            }
        }
    }

    void bullet_physics_3d::create_joint(engine_joint const& aJoint)
    {
        auto const first = iEngine->bodies.find(aJoint.first);
        auto const second = iEngine->bodies.find(aJoint.second);
        if (first == iEngine->bodies.end() || second == iEngine->bodies.end())
            return;
        // (Bullet's frames are in its bodies' spaces, from their positions, as neoGFX's are; turning about x, then y (no further
        // than a right angle), then z: a ball's swing about x and y (a cone's square), its twist about z; a hinge's about z)
        btTransform const frameA{ to_bullet(aJoint.firstAxes), to_bullet(aJoint.firstPoint) };
        btTransform const frameB{ to_bullet(aJoint.secondAxes), to_bullet(aJoint.secondPoint) };
        auto constraint = std::make_unique<btGeneric6DofSpring2Constraint>(*first->second->rigidBody, *second->second->rigidBody, frameA, frameB, RO_XYZ);
        constraint->setLinearLowerLimit(btVector3{ 0.0f, 0.0f, 0.0f });
        constraint->setLinearUpperLimit(btVector3{ 0.0f, 0.0f, 0.0f });
        btScalar const greatestSwing = SIMD_HALF_PI * 0.98f;
        // (an axis with its lower limit above its upper turns freely; Bullet's angles (its decomposition of the second frame's
        // rotation from the first) turn the other way about each axis: a twist's limits mirrored)
        btScalar const twistLower = aJoint.twist_limited() ? -aJoint.upperTwist : 1.0f;
        btScalar const twistUpper = aJoint.twist_limited() ? -aJoint.lowerTwist : -1.0f;
        if (aJoint.type == joint_type::Ball)
        {
            btScalar const swing = aJoint.swing_limited() ? std::min<btScalar>(aJoint.swing, greatestSwing) : greatestSwing;
            constraint->setAngularLowerLimit(btVector3{ aJoint.swing_limited() ? -swing : 1.0f, -swing, twistLower });
            constraint->setAngularUpperLimit(btVector3{ aJoint.swing_limited() ? swing : -1.0f, swing, twistUpper });
        }
        else
        {
            constraint->setAngularLowerLimit(btVector3{ 0.0f, 0.0f, twistLower });
            constraint->setAngularUpperLimit(btVector3{ 0.0f, 0.0f, twistUpper });
        }
        drive(*constraint, aJoint);
        iEngine->world->addConstraint(constraint.get(), false);
        first->second->rigidBody->activate(true);
        second->second->rigidBody->activate(true);
        iEngine->joints[aJoint.entity] = std::move(constraint);
    }

    void bullet_physics_3d::destroy_joint(entity_id aJoint)
    {
        auto const j = iEngine->joints.find(aJoint);
        if (j == iEngine->joints.end())
            return;
        iEngine->world->removeConstraint(j->second.get());
        iEngine->joints.erase(j);
    }

    void bullet_physics_3d::update_joint(engine_joint const& aJoint)
    {
        auto const j = iEngine->joints.find(aJoint.entity);
        if (j == iEngine->joints.end())
            return;
        drive(*j->second, aJoint);
        j->second->getRigidBodyA().activate(true);
        j->second->getRigidBodyB().activate(true);
    }
}
