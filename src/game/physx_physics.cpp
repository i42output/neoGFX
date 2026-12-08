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

        physx::PxFilterFlags filter_shader(physx::PxFilterObjectAttributes, physx::PxFilterData aFirst, physx::PxFilterObjectAttributes, physx::PxFilterData aSecond,
            physx::PxPairFlags& aPairFlags, const void*, physx::PxU32)
        {
            // (colliders whose masks (word0: low half, word1: high) share a bit don't collide)
            if ((aFirst.word0 & aSecond.word0) != 0u || (aFirst.word1 & aSecond.word1) != 0u)
                return physx::PxFilterFlag::eSUPPRESS;
            aPairFlags = physx::PxPairFlag::eCONTACT_DEFAULT | physx::PxPairFlag::eNOTIFY_TOUCH_FOUND | physx::PxPairFlag::eNOTIFY_TOUCH_PERSISTS |
                physx::PxPairFlag::eNOTIFY_CONTACT_POINTS;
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
        bool gpu = false;
        std::unordered_map<entity_id, std::unique_ptr<body>> bodies;
        std::vector<engine_contact>* contacts = nullptr;
        std::set<std::pair<entity_id, entity_id>> touching;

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
            dispatcher = physx::PxDefaultCpuDispatcherCreate(static_cast<physx::PxU32>(std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1)));
            sceneDesc.cpuDispatcher = dispatcher;
            sceneDesc.filterShader = filter_shader;
            sceneDesc.simulationEventCallback = this;
#if defined(NEOGFX_PHYSICS_PHYSX_GPU)
            // (on an NVIDIA GPU, if there is one)
            physx::PxCudaContextManagerDesc cudaDesc;
            cudaContextManager = PxCreateCudaContextManager(*sPhysX->foundation, cudaDesc, PxGetProfilerCallback());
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
            material = physics->createMaterial(0.5f, 0.5f, 0.0f);
        }
        ~engine()
        {
            for (auto const& [entity, b] : bodies)
                b->actor->release();
            bodies.clear();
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

        physx::PxConvexMesh* convex(std::vector<vec3f> const& aPoints) const
        {
            std::vector<physx::PxVec3> points;
            for (auto const& p : aPoints)
                points.push_back(to_physx(p));
            physx::PxConvexMeshDesc desc;
            desc.points.count = static_cast<physx::PxU32>(points.size());
            desc.points.stride = sizeof(physx::PxVec3);
            desc.points.data = points.data();
            desc.flags = physx::PxConvexFlag::eCOMPUTE_CONVEX;
            physx::PxCookingParams const params{ physics->getTolerancesScale() };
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

    bool physx_physics_3d::gpu() const
    {
        return iEngine->gpu;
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
                physx::PxCookingParams const params{ physics.getTolerancesScale() };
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
        shape->setSimulationFilterData(physx::PxFilterData{ static_cast<physx::PxU32>(aBody.mask), static_cast<physx::PxU32>(aBody.mask >> 32u), 0u, 0u });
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
        iEngine->scene->fetchResults(true);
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
}
