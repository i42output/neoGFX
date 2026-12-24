// collision_detector.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2020 Leigh Johnston.  All Rights Reserved.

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
#include <neogfx/game/ecs_helpers.hpp>
#include <neogfx/game/simple_physics.hpp>
#include <neogfx/game/collision_detector.hpp>

namespace neogfx::game
{
    template<typename ColliderType, typename BroadphaseTreeType>
    collision_detector< ColliderType, BroadphaseTreeType>::collision_detector(i_ecs& aEcs) :
        system<ColliderType>{ aEcs },
        iInfos{ aEcs.component<entity_info>() },
        iRigidBodies{ aEcs.component<rigid_body>() },
        iBoxColliders{ aEcs.component<box_collider_type>() },
        iBroadphaseTree{ aEcs },
        iUpdated{ false }
    {
        Collision.set_trigger_type(neolib::trigger_type::SynchronousDontQueue);
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    collision_detector<ColliderType, BroadphaseTreeType>::~collision_detector()
    {
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    std::optional<entity_id> collision_detector<ColliderType, BroadphaseTreeType>::entity_at(const vec3& aPoint) const
    {
        if (!this->components_available())
            return {};

        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
        {
            scoped_component_data_lock<box_collider_3d> lock{ this->ecs() };
            thread_local std::vector<entity_id> hits;
            hits.clear();
            // (in its box, then in its shape)
            iBroadphaseTree.pick(aPoint, hits, [&](entity_id aMatch, vec3 const& aPoint)
            {
                auto const& collider = iBoxColliders.entity_record_no_lock(aMatch);
                return collider_contains(collider, current_transformation(collider), aPoint);
            });
            if (!hits.empty())
                return hits[0];
        }
        else if constexpr (std::is_same_v<ColliderType, box_collider_2d>)
        {
            scoped_component_data_lock<box_collider_2d> lock{ this->ecs() };
            thread_local std::vector<entity_id> hits;
            hits.clear();
            iBroadphaseTree.pick(aPoint.xy, hits);
            if (!hits.empty())
                return hits[0];
        }

        return {};
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    bool collision_detector<ColliderType, BroadphaseTreeType>::apply()
    {
        if (!this->can_apply())
            throw cannot_apply();
        if (!this->components_available())
            return false;
        if (this->paused())
            return false;

        this->start_update();
        run_cycle(collision_detection_cycle::UpdateColliders);
        run_cycle(collision_detection_cycle::Detect);
        this->end_update();

        return true;
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    void collision_detector<ColliderType, BroadphaseTreeType>::run_cycle(collision_detection_cycle aCycle)
    {
        if (this->paused())
            return;
        if constexpr (std::is_same_v<ColliderType, box_collider_2d>)
        {
            if ((aCycle & collision_detection_cycle::UpdateColliders) == collision_detection_cycle::UpdateColliders ||
                ((aCycle & collision_detection_cycle::DetectCollisions) == collision_detection_cycle::DetectCollisions &&
                    !this->ecs().template system_instantiated<simple_physics_2d>()))
                update();
        }
        else if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
        {
            if ((aCycle & collision_detection_cycle::UpdateColliders) == collision_detection_cycle::UpdateColliders ||
                ((aCycle & collision_detection_cycle::DetectCollisions) == collision_detection_cycle::DetectCollisions &&
                    !this->ecs().template system_instantiated<simple_physics_3d>()))
                update();
        }
        if (!iUpdated)
            return;
        scoped_component_lock lock{ iBoxColliders, iInfos };
        if ((aCycle & collision_detection_cycle::UpdateTrees) == collision_detection_cycle::UpdateTrees)
            update_broadphase();
        if ((aCycle & collision_detection_cycle::DetectCollisions) == collision_detection_cycle::DetectCollisions)
            detect_collisions();
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    void collision_detector<ColliderType, BroadphaseTreeType>::update()
    {
        if (!this->components_available())
            return;

        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
        {
            scoped_component_lock lock{ iBoxColliders, iRigidBodies };
            iMoved.clear();
            for (auto entity : iBoxColliders.entities())
            {
                auto const& info = iInfos.entity_record_no_lock(entity);
                if (info.destroyed)
                    continue;
                auto& collider = iBoxColliders.entity_record_no_lock(entity);
                collider.previousAabb = collider.currentAabb;
                // (its bounds are worked out again if its hull (n.b. reset untransformedAabb when changing it) or where it is
                // has changed)
                bool changed = !collider.untransformedAabb || !collider.currentAabb;
                auto const previousTransformation = collider.currentTransformation;
                if (!collider.untransformedAabb)
                    collider.untransformedAabb = to_aabb(collider.hull);
                if (iRigidBodies.has_entity_record_no_lock(entity))
                {
                    auto const& rigidBody = iRigidBodies.entity_record_no_lock(entity);
                    if (collider.transformation.has_value())
                        collider.currentTransformation = *collider.transformation * to_transformation_matrix(rigidBody);
                    else
                        collider.currentTransformation = to_transformation_matrix(rigidBody);
                }
                else
                    collider.currentTransformation = collider.transformation;
                // (its shape's bounds, where it is: see collider_aabb)
                changed = changed || collider.currentTransformation != previousTransformation;
                if (changed)
                {
                    iMoved.insert(entity);
                    auto const bounds = collider_aabb(collider, current_transformation(collider));
                    collider.currentAabb = aabbf{ bounds.min.template as<float>(), bounds.max.template as<float>() };
                }
                if (!collider.previousAabb)
                    collider.previousAabb = collider.currentAabb;
            }
        }
        else if constexpr (std::is_same_v<ColliderType, box_collider_2d>)
        {
            scoped_component_lock lock{ iBoxColliders, iRigidBodies };
            for (auto entity : iBoxColliders.entities())
            {
                auto const& info = iInfos.entity_record_no_lock(entity);
                if (info.destroyed)
                    continue;
                auto& collider = iBoxColliders.entity_record_no_lock(entity);
                collider.previousAabb = collider.currentAabb;
                if (!collider.untransformedAabb)
                    collider.untransformedAabb = to_aabb_2d(collider.hull);
                if (iRigidBodies.has_entity_record_no_lock(entity))
                {
                    auto const& rigidBody = iRigidBodies.entity_record_no_lock(entity);
                    if (collider.transformation.has_value())
                        collider.currentAabb = aabb_transform(*collider.untransformedAabb, *collider.transformation * to_transformation_matrix(rigidBody));
                    else
                        collider.currentAabb = aabb_transform(*collider.untransformedAabb, to_transformation_matrix(rigidBody));
                }
                else
                {
                    if (collider.transformation.has_value())
                        collider.currentAabb = aabb_transform(*collider.untransformedAabb, *collider.transformation);
                    else
                        collider.currentAabb = collider.untransformedAabb;
                }
                if (!collider.previousAabb)
                    collider.previousAabb = collider.currentAabb;
            }
        }

        iUpdated = true;
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    void collision_detector<ColliderType, BroadphaseTreeType>::update_broadphase()
    {
        scoped_component_lock lock{ iBoxColliders };
        // (changed only where colliders have moved far: see aabb_octree/aabb_quadtree)
        iBroadphaseTree.dynamic_update();
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    void collision_detector<ColliderType, BroadphaseTreeType>::detect_collisions()
    {
        if (!this->components_available())
            return;

        scoped_component_lock lock{ iBoxColliders, iInfos };
        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
        {
            std::scoped_lock restingLock{ iRestingMutex };
            // (not moving: resting, or without a rigid body or massless, and not moved)
            auto const still = [&](entity_id aEntity)
            {
                if (iResting.contains(aEntity))
                    return true;
                if (iMoved.contains(aEntity))
                    return false;
                return !iRigidBodies.has_entity_record_no_lock(aEntity) || iRigidBodies.entity_record_no_lock(aEntity).mass <= 0.0f;
            };
            // (each collider's bounds worked out once)
            iBounds.clear();
            auto const bounds = [&](entity_id aEntity, box_collider_3d const& aCollider) -> aabb const&
            {
                auto existing = iBounds.find(aEntity);
                if (existing == iBounds.end())
                    existing = iBounds.emplace(aEntity, collider_aabb(aCollider, current_transformation(aCollider))).first;
                return existing->second;
            };
            // (their boxes overlap: do their shapes, and by how much? (resting entities' pairs looked for from the other side))
            auto const resting = [&](entity_id aEntity) { return !iResting.empty() && iResting.contains(aEntity); };
            iBroadphaseTree.collisions([&](entity_id e1, entity_id e2)
            {
                if (!iResting.empty() && (iResting.contains(e1) || iResting.contains(e2)) && still(e1) && still(e2))
                    return;
                auto const& first = iBoxColliders.entity_record_no_lock(e1);
                auto const& second = iBoxColliders.entity_record_no_lock(e2);
                if (auto const penetration = colliders_penetration(first, current_transformation(first), second, current_transformation(second),
                    bounds(e1, first), bounds(e2, second)))
                {
                    Collision(e1, e2);
                    Contact(e1, e2, penetration->normal, penetration->depth);
                }
            }, resting);
        }
        else
            iBroadphaseTree.collisions([this](entity_id e1, entity_id e2)
            {
                Collision(e1, e2);
            });

        iUpdated = false;
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    void collision_detector<ColliderType, BroadphaseTreeType>::set_resting(entity_id aEntity, bool aResting)
    {
        std::scoped_lock lock{ iRestingMutex };
        if (aResting)
            iResting.insert(aEntity);
        else
            iResting.erase(aEntity);
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    void collision_detector<ColliderType, BroadphaseTreeType>::clear_resting()
    {
        std::scoped_lock lock{ iRestingMutex };
        iResting.clear();
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    const BroadphaseTreeType& collision_detector<ColliderType, BroadphaseTreeType>::broadphase_tree() const
    {
        return iBroadphaseTree;
    }

    template class collision_detector<box_collider_3d, aabb_octree<box_collider_3d>>;
    template class collision_detector<box_collider_2d, aabb_quadtree<box_collider_2d>>;
}