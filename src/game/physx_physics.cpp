// physx_physics.cpp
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

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

#include <PxPhysicsAPI.h>

#include <neogfx/game/physx_physics.hpp>

namespace neogfx::game
{
    namespace
    {
        physx::PxVec3 to_physx(vec3f const& aVector)
        {
            return physx::PxVec3{ aVector.x, aVector.y, aVector.z };
        }

        physx::PxQuat to_physx(vec4f const& aQuaternion)
        {
            return physx::PxQuat{ aQuaternion.x, aQuaternion.y, aQuaternion.z, aQuaternion.w }.getNormalized();
        }

        vec3f from_physx(physx::PxVec3 const& aVector)
        {
            return vec3f{ aVector.x, aVector.y, aVector.z };
        }

        // (PhysX's foundation and physics: one each, for all)
        struct physx_sdk
        {
            physx::PxDefaultAllocator allocator;
            physx::PxDefaultErrorCallback errorCallback;
            physx::PxFoundation* foundation = nullptr;
            physx::PxPhysics* physics = nullptr;
        };
        std::mutex sPhysXMutex;
        std::size_t sPhysXUsers;
        physx_sdk* sPhysX;

        // (a shape's simulation filter data's word2)
        constexpr physx::PxU32 FilterReportsContacts = 0x1u;
        constexpr physx::PxU32 FilterStatic = 0x2u;

        // (contacts made this far apart: PhysX's own, 2 cm, is more than a small thing's size)
        constexpr float ContactDistance = 0.005f;   // metres
        // (for the GPU, where a step costs much the same however little is in it, so is best long (e.g. 1/60 s): the bodies that aren't
        // hulls (e.g. a ragdoll's) made contacts further apart, as they go further in a step, and joined ones solved with more
        // iterations (every one, while any of those is awake))
        constexpr float GpuContactDistance = 0.06f; // metres
        constexpr physx::PxU32 GpuJointIterations = 8u;
        // (and those overlapping parted no faster than this: small ones, squeezed together, would be thrown through the floor)
        constexpr float GpuPartingSpeed = 1.0f;     // metres a second
        // (a hull's vertices at most: simplified, if need be)
        constexpr physx::PxU16 MostHullVertices = 44u;

        std::atomic<bool> sUseGpu = false;  // (see physx_physics_3d::use_gpu)

        physx::PxFilterFlags filter_shader(physx::PxFilterObjectAttributes, physx::PxFilterData aFirst, physx::PxFilterObjectAttributes, physx::PxFilterData aSecond,
            physx::PxPairFlags& aPairFlags, const void*, physx::PxU32)
        {
            // (colliders whose masks (word0: low half, word1: high) share a bit don't collide)
            if ((aFirst.word0 & aSecond.word0) != 0u || (aFirst.word1 & aSecond.word1) != 0u)
                return physx::PxFilterFlag::eSUPPRESS;
            aPairFlags = physx::PxPairFlag::eCONTACT_DEFAULT;
            // (reported (word2: FilterReportsContacts, FilterStatic), as contact_reported says: those not reported not brought back from the GPU)
            bool const firstReports = (aFirst.word2 & FilterReportsContacts) != 0u;
            bool const secondReports = (aSecond.word2 & FilterReportsContacts) != 0u;
            if ((firstReports && secondReports) || (firstReports && (aFirst.word2 & FilterStatic) == 0u) || (secondReports && (aSecond.word2 & FilterStatic) == 0u))
                aPairFlags |= physx::PxPairFlag::eNOTIFY_TOUCH_FOUND | physx::PxPairFlag::eNOTIFY_TOUCH_PERSISTS | physx::PxPairFlag::eNOTIFY_CONTACT_POINTS;
            return physx::PxFilterFlag::eDEFAULT;
        }
    }

    struct physx_physics_3d::engine : physx::PxSimulationEventCallback
    {
        struct body
        {
            entity_id entity;
            engine_body_type type;
            vec3f velocity;
            vec3f angularVelocity;
            physx::PxRigidActor* actor = nullptr;
        };
        physx::PxPhysics* physics = nullptr;
        physx::PxDefaultCpuDispatcher* dispatcher = nullptr;
#if defined(NEOGFX_PHYSICS_PHYSX_GPU)
        physx::PxCudaContextManager* cudaContextManager = nullptr;
#endif
        physx::PxScene* scene = nullptr;
        physx::PxMaterial* material = nullptr;
        bool const forGpu = sUseGpu;    // (asked to simulate on the GPU, whether or not there is one)
        bool gpu = false;
        physics_statistics statistics;
        std::unordered_map<entity_id, std::unique_ptr<body>> bodies;
        std::unordered_map<entity_id, physx::PxD6Joint*> joints;
        std::vector<engine_contact>* contacts = nullptr;
        std::set<std::pair<entity_id, entity_id>> touching;
        // (cooked hulls, by their points' bytes: bodies with the same hull (a paper clip's, of one size) share one, not cooked for
        // each; those no body uses released once there are many)
        std::unordered_map<std::uint64_t, std::vector<std::pair<std::vector<vec3f>, physx::PxConvexMesh*>>> convexMeshes;
        std::size_t convexCount = 0u;

        engine()
        {
            {
                std::scoped_lock lock{ sPhysXMutex };
                if (sPhysXUsers++ == 0u)
                {
                    sPhysX = new physx_sdk{};
                    sPhysX->foundation = PxCreateFoundation(PX_PHYSICS_VERSION, sPhysX->allocator, sPhysX->errorCallback);
                    sPhysX->physics = PxCreatePhysics(PX_PHYSICS_VERSION, *sPhysX->foundation, physx::PxTolerancesScale{}, false, nullptr);
                }
                physics = sPhysX->physics;
            }
            physx::PxSceneDesc sceneDesc{ physics->getTolerancesScale() };
            sceneDesc.gravity = physx::PxVec3{ 0.0f, 0.0f, 0.0f };
            // (at least two: the thread stepping it only waits for them)
            dispatcher = physx::PxDefaultCpuDispatcherCreate(static_cast<physx::PxU32>(std::max(2, static_cast<int>(std::thread::hardware_concurrency()) - 1)));
            sceneDesc.cpuDispatcher = dispatcher;
            sceneDesc.filterShader = filter_shader;
            sceneDesc.simulationEventCallback = this;
            // (keeps joints together over longer steps than PhysX's usual solver)
            if (forGpu)
                sceneDesc.solverType = physx::PxSolverType::eTGS;
#if defined(NEOGFX_PHYSICS_PHYSX_GPU)
            // (on an NVIDIA GPU, if asked to (see use_gpu) and there is one)
            if (forGpu)
            {
                physx::PxCudaContextManagerDesc cudaDesc;
                cudaContextManager = PxCreateCudaContextManager(*sPhysX->foundation, cudaDesc, PxGetProfilerCallback());
            }
            if (cudaContextManager != nullptr && !cudaContextManager->contextIsValid())
            {
                cudaContextManager->release();
                cudaContextManager = nullptr;
            }
            if (cudaContextManager != nullptr)
            {
                sceneDesc.cudaContextManager = cudaContextManager;
                sceneDesc.flags |= physx::PxSceneFlag::eENABLE_GPU_DYNAMICS;
                sceneDesc.broadPhaseType = physx::PxBroadPhaseType::eGPU;
                gpu = true;
            }
#endif
            scene = physics->createScene(sceneDesc);
#if defined(NEOGFX_PHYSICS_PHYSX_GPU)
            // (PhysX falls back to the CPU, leaving the flag set, if it can't start GPU dynamics (e.g. PhysXGpu_64.dll not found); it
            // has the GPU broadphase only if it could: the same conditions)
            gpu = gpu && scene != nullptr && scene->getBroadPhaseType() == physx::PxBroadPhaseType::eGPU;
#endif
            material = physics->createMaterial(0.5f, 0.5f, 0.0f);
        }
        ~engine()
        {
            for (auto const& [entity, j] : joints)
                j->release();
            joints.clear();
            for (auto const& [entity, b] : bodies)
                b->actor->release();
            bodies.clear();
            for (auto const& [hash, meshes] : convexMeshes)
                for (auto const& [points, mesh] : meshes)
                    mesh->release();
            convexMeshes.clear();
            if (material)
                material->release();
            if (scene)
                scene->release();
            if (dispatcher)
                dispatcher->release();
#if defined(NEOGFX_PHYSICS_PHYSX_GPU)
            if (cudaContextManager)
                cudaContextManager->release();
#endif
            std::scoped_lock lock{ sPhysXMutex };
            if (--sPhysXUsers == 0u)
            {
                sPhysX->physics->release();
                sPhysX->foundation->release();
                delete sPhysX;
                sPhysX = nullptr;
            }
        }

        void onConstraintBreak(physx::PxConstraintInfo*, physx::PxU32) override {}
        void onWake(physx::PxActor**, physx::PxU32) override {}
        void onSleep(physx::PxActor**, physx::PxU32) override {}
        void onTrigger(physx::PxTriggerPair*, physx::PxU32) override {}
        void onAdvance(const physx::PxRigidBody* const*, const physx::PxTransform*, const physx::PxU32) override {}
        void onContact(const physx::PxContactPairHeader& aHeader, const physx::PxContactPair* aPairs, physx::PxU32 aCount) override
        {
            if (contacts == nullptr || aHeader.actors[0] == nullptr || aHeader.actors[1] == nullptr ||
                aHeader.actors[0]->userData == nullptr || aHeader.actors[1]->userData == nullptr)
                return;
            auto const first = static_cast<body const*>(aHeader.actors[0]->userData)->entity;
            auto const second = static_cast<body const*>(aHeader.actors[1]->userData)->entity;
            std::optional<physx::PxContactPairPoint> deepest;
            physx::PxContactPairPoint points[16];
            for (physx::PxU32 p = 0; p < aCount; ++p)
            {
                auto const count = aPairs[p].extractContacts(points, 16u);
                for (physx::PxU32 i = 0; i < count; ++i)
                    if (points[i].separation <= 0.0f && (!deepest || points[i].separation < deepest->separation))
                        deepest = points[i];
            }
            if (!deepest || !touching.emplace(std::min(first, second), std::max(first, second)).second)
                return;
            // (PhysX's normal: from the second towards the first)
            contacts->push_back(engine_contact{ first, second, from_physx(deepest->normal), -deepest->separation });
        }

        // a hull of the points (one already cooked, shared, if the same points were given before), with a reference for the caller to release
        physx::PxConvexMesh* convex(std::vector<vec3f> const& aPoints)
        {
            // (FNV-1a, of its points' bytes)
            std::uint64_t hash = 14695981039346656037ull;
            auto const* const bytes = reinterpret_cast<unsigned char const*>(aPoints.data());
            for (std::size_t i = 0u; i < aPoints.size() * sizeof(vec3f); ++i)
                hash = (hash ^ bytes[i]) * 1099511628211ull;
            for (auto const& [points, mesh] : convexMeshes[hash])
                if (points.size() == aPoints.size() && std::memcmp(points.data(), aPoints.data(), points.size() * sizeof(vec3f)) == 0)
                {
                    mesh->acquireReference();
                    return mesh;
                }
            auto* const mesh = cook_convex(aPoints);
            if (mesh == nullptr)
                return nullptr;
            if (convexCount >= 256u)
            {
                for (auto& [h, meshes] : convexMeshes)
                    std::erase_if(meshes, [](auto const& m) { if (m.second->getReferenceCount() != 1u) return false; m.second->release(); return true; });
                std::erase_if(convexMeshes, [](auto const& entry) { return entry.second.empty(); });
                convexCount = 0u;
                for (auto const& [h, meshes] : convexMeshes)
                    convexCount += meshes.size();
            }
            convexMeshes[hash].emplace_back(aPoints, mesh);
            ++convexCount;
            mesh->acquireReference();
            return mesh;
        }

        physx::PxConvexMesh* cook_convex(std::vector<vec3f> const& aPoints) const
        {
            std::vector<physx::PxVec3> points;
            for (auto const& p : aPoints)
                points.push_back(to_physx(p));
            physx::PxConvexMeshDesc desc;
            desc.points.count = static_cast<physx::PxU32>(points.size());
            desc.points.stride = sizeof(physx::PxVec3);
            desc.points.data = points.data();
            desc.flags = physx::PxConvexFlag::eCOMPUTE_CONVEX;
            desc.vertexLimit = MostHullVertices;
            physx::PxCookingParams params{ physics->getTolerancesScale() };
            if (gpu)
            {
                // (simulated on the GPU: its collisions too, which needs GPU data and at most 64 vertices and faces; else pairs
                // with it are tested on the CPU)
                params.buildGPUData = true;
                desc.polygonLimit = 64u;
            }
            return PxCreateConvexMesh(params, desc, physics->getPhysicsInsertionCallback());
        }
    };

    physx_physics_3d::physx_physics_3d(i_ecs& aEcs) :
        engine_physics<box_collider_3d>{ aEcs },
        iEngine{ std::make_unique<engine>() }
    {
        this->start_thread_if();
    }

    physx_physics_3d::~physx_physics_3d()
    {
        this->terminate();
        iEngine.reset();
        forget_bodies();
    }

    void physx_physics_3d::use_gpu(bool aUseGpu)
    {
        sUseGpu = aUseGpu;
    }

    bool physx_physics_3d::gpu() const
    {
        return iEngine->gpu;
    }

    physics_statistics const& physx_physics_3d::statistics() const
    {
        return iEngine->statistics;
    }

    const system_id& physx_physics_3d::id() const
    {
        return meta::id();
    }

    const i_string& physx_physics_3d::name() const
    {
        return meta::name();
    }

    void physx_physics_3d::create_body(engine_body const& aBody)
    {
        auto& physics = *iEngine->physics;
        auto const& s = aBody.shape;
        auto b = std::make_unique<engine::body>();
        b->entity = aBody.entity;
        b->type = aBody.type;
        b->velocity = aBody.velocity;
        b->angularVelocity = aBody.angularVelocity;
        physx::PxTransform const pose{ to_physx(aBody.position), to_physx(aBody.orientation) };
        physx::PxRigidActor* actor = nullptr;
        if (aBody.type == engine_body_type::Static)
            actor = physics.createRigidStatic(pose);
        else
        {
            auto* dynamic = physics.createRigidDynamic(pose);
            if (aBody.type == engine_body_type::Kinematic)
                dynamic->setRigidBodyFlag(physx::PxRigidBodyFlag::eKINEMATIC, true);
            dynamic->setLinearDamping(0.0f);
            dynamic->setAngularDamping(0.0f);
            if (iEngine->forGpu)
                dynamic->setMaxDepenetrationVelocity(GpuPartingSpeed);
            actor = dynamic;
        }
        // its shape
        physx::PxShape* shape = nullptr;
        physx::PxTransform localPose{ to_physx(s.centre), to_physx(s.rotation) };
        auto& material = *iEngine->material;
        switch (s.type)
        {
        case engine_shape::kind::Box:
            shape = physx::PxRigidActorExt::createExclusiveShape(*actor, physx::PxBoxGeometry{ to_physx(s.halfExtents) }, material);
            break;
        case engine_shape::kind::Sphere:
            shape = physx::PxRigidActorExt::createExclusiveShape(*actor, physx::PxSphereGeometry{ s.radius }, material);
            break;
        case engine_shape::kind::Capsule:
            // (PhysX's capsules lie along x: turned to y)
            shape = physx::PxRigidActorExt::createExclusiveShape(*actor, physx::PxCapsuleGeometry{ s.radius, s.halfHeight }, material);
            localPose.q = localPose.q * physx::PxQuat{ physx::PxHalfPi, physx::PxVec3{ 0.0f, 0.0f, 1.0f } };
            break;
        case engine_shape::kind::Cylinder:
            {
                // (no cylinder: a 16-sided prism)
                std::vector<vec3f> points;
                for (int i = 0; i < 16; ++i)
                {
                    float const a = static_cast<float>(i) * 2.0f * physx::PxPi / 16.0f;
                    points.push_back(vec3f{ s.radius * std::cos(a), -s.halfHeight, s.radius * std::sin(a) });
                    points.push_back(vec3f{ s.radius * std::cos(a), s.halfHeight, s.radius * std::sin(a) });
                }
                if (auto* mesh = iEngine->convex(points))
                {
                    shape = physx::PxRigidActorExt::createExclusiveShape(*actor, physx::PxConvexMeshGeometry{ mesh }, material);
                    mesh->release();
                }
            }
            break;
        case engine_shape::kind::Convex:
            if (auto* mesh = iEngine->convex(s.points))
            {
                shape = physx::PxRigidActorExt::createExclusiveShape(*actor, physx::PxConvexMeshGeometry{ mesh }, material);
                mesh->release();
            }
            localPose = physx::PxTransform{ physx::PxIdentity };
            break;
        case engine_shape::kind::Mesh:
            {
                std::vector<physx::PxVec3> points;
                std::vector<physx::PxU32> indices;
                for (auto const& p : s.points)
                {
                    indices.push_back(static_cast<physx::PxU32>(points.size()));
                    points.push_back(to_physx(p));
                }
                physx::PxTriangleMeshDesc desc;
                desc.points.count = static_cast<physx::PxU32>(points.size());
                desc.points.stride = sizeof(physx::PxVec3);
                desc.points.data = points.data();
                desc.triangles.count = static_cast<physx::PxU32>(indices.size() / 3u);
                desc.triangles.stride = 3u * sizeof(physx::PxU32);
                desc.triangles.data = indices.data();
                physx::PxCookingParams params{ physics.getTolerancesScale() };
                params.buildGPUData = iEngine->gpu; // (on the GPU: its collisions too)
                if (auto* mesh = PxCreateTriangleMesh(params, desc, physics.getPhysicsInsertionCallback()))
                {
                    shape = physx::PxRigidActorExt::createExclusiveShape(*actor, physx::PxTriangleMeshGeometry{ mesh }, material);
                    mesh->release();
                }
                localPose = physx::PxTransform{ physx::PxIdentity };
            }
            break;
        }
        if (shape == nullptr)
        {
            actor->release();
            return;
        }
        shape->setLocalPose(localPose);
        shape->setContactOffset(iEngine->forGpu && aBody.type == engine_body_type::Dynamic && s.type != engine_shape::kind::Convex ? GpuContactDistance : ContactDistance);
        shape->setSimulationFilterData(physx::PxFilterData{ static_cast<physx::PxU32>(aBody.mask), static_cast<physx::PxU32>(aBody.mask >> 32u),
            (aBody.reportContacts ? FilterReportsContacts : 0u) | (aBody.type == engine_body_type::Static ? FilterStatic : 0u), 0u });
        if (aBody.type != engine_body_type::Static)
        {
            auto* dynamic = static_cast<physx::PxRigidDynamic*>(actor);
            if (aBody.type == engine_body_type::Dynamic)
            {
                physx::PxRigidBodyExt::setMassAndUpdateInertia(*dynamic, aBody.mass);
                dynamic->setLinearVelocity(to_physx(aBody.velocity));
                dynamic->setAngularVelocity(to_physx(aBody.angularVelocity));
            }
        }
        b->actor = actor;
        actor->userData = b.get();
        iEngine->scene->addActor(*actor);
        iEngine->bodies[aBody.entity] = std::move(b);
    }

    void physx_physics_3d::destroy_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b == iEngine->bodies.end())
            return;
        b->second->actor->release();
        iEngine->bodies.erase(b);
    }

    void physx_physics_3d::set_body_state(engine_body const& aBody)
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto& body = *b->second;
        body.velocity = aBody.velocity;
        body.angularVelocity = aBody.angularVelocity;
        physx::PxTransform const pose{ to_physx(aBody.position), to_physx(aBody.orientation) };
        body.actor->setGlobalPose(pose);
        if (aBody.type == engine_body_type::Dynamic)
        {
            auto* dynamic = static_cast<physx::PxRigidDynamic*>(body.actor);
            dynamic->setLinearVelocity(to_physx(aBody.velocity));
            dynamic->setAngularVelocity(to_physx(aBody.angularVelocity));
        }
    }

    bool physx_physics_3d::body_asleep(entity_id aEntity) const
    {
        auto const b = iEngine->bodies.find(aEntity);
        return b != iEngine->bodies.end() && b->second->type == engine_body_type::Dynamic &&
            static_cast<physx::PxRigidDynamic const*>(b->second->actor)->isSleeping();
    }

    void physx_physics_3d::sleep_body(entity_id aEntity)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b != iEngine->bodies.end() && b->second->type == engine_body_type::Dynamic && b->second->actor->getScene() != nullptr)
            static_cast<physx::PxRigidDynamic*>(b->second->actor)->putToSleep();
    }

    void physx_physics_3d::add_force(entity_id aEntity, vec3f const& aForce)
    {
        auto const b = iEngine->bodies.find(aEntity);
        if (b != iEngine->bodies.end() && b->second->type == engine_body_type::Dynamic)
            static_cast<physx::PxRigidDynamic*>(b->second->actor)->addForce(to_physx(aForce), physx::PxForceMode::eFORCE);
    }

    void physx_physics_3d::set_gravity(vec3f const& aGravity)
    {
        iEngine->scene->setGravity(to_physx(aGravity));
    }

    void physx_physics_3d::simulate(float aTimeStep, std::vector<engine_contact>& aContacts)
    {
        // kinematic bodies: moved by their velocities
        for (auto const& [entity, b] : iEngine->bodies)
            if (b->type == engine_body_type::Kinematic)
            {
                auto pose = b->actor->getGlobalPose();
                pose.p += to_physx(b->velocity) * aTimeStep;
                auto const spin = to_physx(b->angularVelocity);
                auto const angle = spin.magnitude() * aTimeStep;
                if (angle > 0.0f)
                    pose.q = (physx::PxQuat{ angle, spin.getNormalized() } * pose.q).getNormalized();
                static_cast<physx::PxRigidDynamic*>(b->actor)->setKinematicTarget(pose);
            }
        iEngine->contacts = &aContacts;
        iEngine->touching.clear();
        iEngine->scene->simulate(aTimeStep);
        auto const waiting = std::chrono::steady_clock::now();
        iEngine->scene->fetchResults(true);
        // (what it did, for whoever asks (see statistics): PhysX's pairs are those tested on the GPU and the CPU, its pairs with
        // contacts only those tested on the CPU)
        auto& statistics = iEngine->statistics;
        statistics.waitMs += (std::chrono::duration<scalar, std::milli>{ std::chrono::steady_clock::now() - waiting }.count() - statistics.waitMs) * 0.05;
        physx::PxSimulationStatistics did;
        iEngine->scene->getSimulationStatistics(did);
        statistics.activeBodies = did.nbActiveDynamicBodies;
        statistics.pairs = did.nbDiscreteContactPairsTotal;
        statistics.cpuPairs = did.nbDiscreteContactPairsWithContacts;
        statistics.gpuContacts = static_cast<std::uint32_t>(did.gpuDynamicsMemoryConfigStatistics.rigidContactCount);
        iEngine->contacts = nullptr;
    }

    void physx_physics_3d::get_body_state(engine_body& aBody) const
    {
        auto const b = iEngine->bodies.find(aBody.entity);
        if (b == iEngine->bodies.end())
            return;
        auto const& body = *b->second;
        auto const pose = body.actor->getGlobalPose();
        aBody.position = from_physx(pose.p);
        aBody.orientation = vec4f{ pose.q.x, pose.q.y, pose.q.z, pose.q.w };
        if (body.type == engine_body_type::Dynamic)
        {
            auto const* dynamic = static_cast<physx::PxRigidDynamic const*>(body.actor);
            aBody.velocity = from_physx(dynamic->getLinearVelocity());
            aBody.angularVelocity = from_physx(dynamic->getAngularVelocity());
        }
        else
        {
            aBody.velocity = body.velocity;
            aBody.angularVelocity = body.angularVelocity;
        }
    }

    namespace
    {
        // (PhysX's D6 joint twists about its frames' x and swings about their y and z: a joint's frames are turned so that its z,
        // x and y are theirs)
        physx::PxQuat const sToPhysX = [] { auto const q = engine_physics_detail::to_quaternion(mat33f{ { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } }); return physx::PxQuat{ q.x, q.y, q.z, q.w }; }();

        physx::PxTransform joint_frame(vec3f const& aPoint, vec4f const& aAxes)
        {
            return physx::PxTransform{ physx::PxVec3{ aPoint.x, aPoint.y, aPoint.z }, (physx::PxQuat{ aAxes.x, aAxes.y, aAxes.z, aAxes.w }.getNormalized() * sToPhysX).getNormalized() };
        }

        // a joint's spring (a slerp drive to its target, as stiff and damped as its hertz and damping ratio make it, whatever its
        // bodies' inertia) or, without one, its friction (a drive holding it still, as strong as its friction)
        void drive(physx::PxD6Joint& aJoint, engine_joint const& aEngineJoint)
        {
            auto const& t = aEngineJoint.target;
            physx::PxReal const omega = 2.0f * physx::PxPi * aEngineJoint.hertz;
            if (aEngineJoint.hertz > 0.0f)
                aJoint.setDrive(physx::PxD6Drive::eSLERP, physx::PxD6JointDrive{ omega * omega, 2.0f * aEngineJoint.dampingRatio * omega, PX_MAX_F32, true });
            else if (aEngineJoint.friction > 0.0f)
                aJoint.setDrive(physx::PxD6Drive::eSLERP, physx::PxD6JointDrive{ 0.0f, 1.0e6f, aEngineJoint.friction, false });
            else
                aJoint.setDrive(physx::PxD6Drive::eSLERP, physx::PxD6JointDrive{});
            aJoint.setDrivePosition(physx::PxTransform{ physx::PxVec3{ 0.0f, 0.0f, 0.0f }, physx::PxQuat{ t.z, t.x, t.y, t.w }.getNormalized() });
            aJoint.setDriveVelocity(physx::PxVec3{ 0.0f, 0.0f, 0.0f }, physx::PxVec3{ 0.0f, 0.0f, 0.0f });
        }
    }

    void physx_physics_3d::create_joint(engine_joint const& aJoint)
    {
        auto const first = iEngine->bodies.find(aJoint.first);
        auto const second = iEngine->bodies.find(aJoint.second);
        if (first == iEngine->bodies.end() || second == iEngine->bodies.end())
            return;
        // (PhysX's frames are in its actors' spaces, from their positions, as neoGFX's are)
        auto* const joint = physx::PxD6JointCreate(*iEngine->physics, first->second->actor, joint_frame(aJoint.firstPoint, aJoint.firstAxes),
            second->second->actor, joint_frame(aJoint.secondPoint, aJoint.secondAxes));
        if (joint == nullptr)
            return;
        if (iEngine->forGpu)
            for (auto* actor : { first->second->actor, second->second->actor })
                if (auto* dynamic = actor->is<physx::PxRigidDynamic>())
                    dynamic->setSolverIterationCounts(GpuJointIterations, 1u);
        // (its bodies collide, as any do, unless their masks share a bit)
        joint->setConstraintFlag(physx::PxConstraintFlag::eCOLLISION_ENABLED, true);
        physx::PxReal const greatest = physx::PxPi * 0.99f;
        if (aJoint.twist_limited())
        {
            joint->setMotion(physx::PxD6Axis::eTWIST, physx::PxD6Motion::eLIMITED);
            joint->setTwistLimit(physx::PxJointAngularLimitPair{ std::max(aJoint.lowerTwist, -greatest), std::min(aJoint.upperTwist, greatest) });
        }
        else
            joint->setMotion(physx::PxD6Axis::eTWIST, physx::PxD6Motion::eFREE);
        if (aJoint.type == joint_type::Hinge)
        {
            joint->setMotion(physx::PxD6Axis::eSWING1, physx::PxD6Motion::eLOCKED);
            joint->setMotion(physx::PxD6Axis::eSWING2, physx::PxD6Motion::eLOCKED);
        }
        else if (aJoint.swing_limited())
        {
            auto const swing = std::clamp(aJoint.swing, 0.001f, greatest);
            joint->setMotion(physx::PxD6Axis::eSWING1, physx::PxD6Motion::eLIMITED);
            joint->setMotion(physx::PxD6Axis::eSWING2, physx::PxD6Motion::eLIMITED);
            joint->setSwingLimit(physx::PxJointLimitCone{ swing, swing });
        }
        else
        {
            joint->setMotion(physx::PxD6Axis::eSWING1, physx::PxD6Motion::eFREE);
            joint->setMotion(physx::PxD6Axis::eSWING2, physx::PxD6Motion::eFREE);
        }
#if PX_PHYSICS_VERSION >= ((5 << 24) + (6 << 16))
        joint->setAngularDriveConfig(physx::PxD6AngularDriveConfig::eSLERP);
#endif
        drive(*joint, aJoint);
        iEngine->joints[aJoint.entity] = joint;
    }

    void physx_physics_3d::destroy_joint(entity_id aJoint)
    {
        auto const j = iEngine->joints.find(aJoint);
        if (j == iEngine->joints.end())
            return;
        j->second->release();
        iEngine->joints.erase(j);
    }

    void physx_physics_3d::update_joint(engine_joint const& aJoint)
    {
        auto const j = iEngine->joints.find(aJoint.entity);
        if (j == iEngine->joints.end())
            return;
        drive(*j->second, aJoint);
        physx::PxRigidActor* actors[2] = {};
        j->second->getActors(actors[0], actors[1]);
        for (auto* actor : actors)
            if (actor != nullptr && actor->is<physx::PxRigidDynamic>() != nullptr && actor->getScene() != nullptr &&
                !(actor->is<physx::PxRigidDynamic>()->getRigidBodyFlags() & physx::PxRigidBodyFlag::eKINEMATIC))
                actor->is<physx::PxRigidDynamic>()->wakeUp();
    }
}
