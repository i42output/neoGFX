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

#include <future>
#include <thread>
#include <neolib/task/thread_pool.hpp>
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
            // (on the physics threads (see physics_parallel), in parts of at least 256; then those moved noted, in order)
            auto const& entities = iBoxColliders.entities();
            thread_local std::vector<char> movedHere;
            auto& moved = movedHere;    // (named: threads below see this thread's)
            moved.assign(entities.size(), 0);
            auto const parts = std::min(physics_parallelism(), (entities.size() + 255u) / 256u);
            physics_parallel(parts, [&](std::size_t aPart)
            {
                for (auto index = entities.size() * aPart / parts; index < entities.size() * (aPart + 1u) / parts; ++index)
                {
                    auto const entity = entities[index];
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
                        moved[index] = 1;
                        auto const bounds = collider_aabb(collider, current_transformation(collider));
                        collider.currentAabb = aabbf{ bounds.min.template as<float>(), bounds.max.template as<float>() };
                    }
                    if (!collider.previousAabb)
                        collider.previousAabb = collider.currentAabb;
                }
            });
            for (std::size_t index = 0u; index < entities.size(); ++index)
                if (moved[index] != 0)
                    iMoved.insert(entities[index]);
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

    namespace
    {
        // an affine transformation's inverse (its linear part inverted by its adjugate)
        mat44 affine_inverse(mat44 const& aM)
        {
            // column major: aM[column][row]
            auto const a = aM[0][0], b = aM[1][0], c = aM[2][0];
            auto const d = aM[0][1], e = aM[1][1], f = aM[2][1];
            auto const g = aM[0][2], h = aM[1][2], i = aM[2][2];
            auto const determinant = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
            mat44 result = mat44::identity();
            if (determinant == 0.0)
                return result;
            auto const k = 1.0 / determinant;
            result[0][0] = (e * i - f * h) * k; result[1][0] = (c * h - b * i) * k; result[2][0] = (b * f - c * e) * k;
            result[0][1] = (f * g - d * i) * k; result[1][1] = (a * i - c * g) * k; result[2][1] = (c * d - a * f) * k;
            result[0][2] = (d * h - e * g) * k; result[1][2] = (b * g - a * h) * k; result[2][2] = (a * e - b * d) * k;
            for (int row = 0; row < 3; ++row)
                result[3][row] = -(result[0][row] * aM[3][0] + result[1][row] * aM[3][1] + result[2][row] * aM[3][2]);
            return result;
        }

        vec3 transformed(std::optional<mat44> const& aM, vec3 const& aPoint)
        {
            if (!aM)
                return aPoint;
            auto const& m = *aM;
            return vec3{ m[0][0] * aPoint.x + m[1][0] * aPoint.y + m[2][0] * aPoint.z + m[3][0],
                m[0][1] * aPoint.x + m[1][1] * aPoint.y + m[2][1] * aPoint.z + m[3][1],
                m[0][2] * aPoint.x + m[1][2] * aPoint.y + m[2][2] * aPoint.z + m[3][2] };
        }

        std::optional<mat44> inverse_of(std::optional<mat44> const& aM)
        {
            return aM ? std::optional<mat44>{ affine_inverse(*aM) } : std::nullopt;
        }
    }

    neolib::thread_pool& physics_thread_pool()
    {
        static neolib::thread_pool sPool;
        return sPool;
    }

    std::size_t physics_parallelism()
    {
        static std::size_t const sCores = std::max<std::size_t>(std::thread::hardware_concurrency(), 1u);
        return sCores;
    }

    void physics_parallel(std::size_t aCount, std::function<void(std::size_t)> const& aWork)
    {
        if (aCount <= 1u)
        {
            if (aCount == 1u)
                aWork(0u);
            return;
        }
        auto& pool = physics_thread_pool();
        // (the last's, for its capacity: taken, not used where it is, as the work may come here again, on this thread)
        thread_local std::vector<std::future<void>> spare;
        std::vector<std::future<void>> done;
        done.swap(spare);
        done.reserve(aCount - 1u);
        for (std::size_t i = 1u; i < aCount; ++i)
        {
            auto started = pool.run([&aWork, i]() { aWork(i); });
            if (started.first.valid())
                done.push_back(std::move(started.first));
            else
                aWork(i);   // (the pool stopped: here, then)
        }
        aWork(0u);
        for (auto& d : done)
            d.get();
        done.clear();
        spare.swap(done);
    }

    // (3D) A pair's last penetration (see colliders_penetration), if they're the same colliders and haven't moved against each
    // other more than Moved where their boxes overlapped (its depth changed by how much they have moved together); else none (to
    // be worked out again: see new_penetration)
    template<typename ColliderType, typename BroadphaseTreeType>
    std::optional<std::optional<shape_penetration>> collision_detector<ColliderType, BroadphaseTreeType>::reused_penetration(cached_pair& aCached,
        box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation,
        box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation) const
    {
        constexpr scalar Moved = 0.001;     // metres
        bool const same = aCached.detection == iDetection - 1u &&
            aCached.shapes[0] == aFirst.hull.data() && aCached.sizes[0] == aFirst.hull.size() &&
            aCached.shapes[1] == aSecond.hull.data() && aCached.sizes[1] == aSecond.hull.size();
        aCached.detection = iDetection;
        if (!same)
            return {};
        // (each of the four points, as each one has moved it: apart by how much?)
        vec3 centreApart;
        for (std::size_t p = 0u; p < 4u; ++p)
        {
            auto const apart = transformed(aSecondTransformation, aCached.secondPoints[p]) - transformed(aFirstTransformation, aCached.firstPoints[p]);
            if (p == 0u)
                centreApart = apart;
            if (apart.magnitude() > Moved)
                return {};
        }
        if (!aCached.result)
            return std::optional<shape_penetration>{};
        // (deeper as the second has moved along the normal (the first moved along it separates them))
        auto result = *aCached.result;
        result.depth += centreApart.x * result.normal.x + centreApart.y * result.normal.y + centreApart.z * result.normal.z;
        if (result.depth < 0.0)
            return {};
        return std::optional<shape_penetration>{ result };
    }

    // (3D) A pair's penetration worked out, and kept, with where their boxes overlap, in each one's space (see reused_penetration)
    template<typename ColliderType, typename BroadphaseTreeType>
    std::optional<shape_penetration> collision_detector<ColliderType, BroadphaseTreeType>::new_penetration(cached_pair& aCached,
        box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation, aabb const& aFirstBounds,
        box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation, aabb const& aSecondBounds)
    {
        aCached.shapes = { aFirst.hull.data(), aSecond.hull.data() };
        aCached.sizes = { aFirst.hull.size(), aSecond.hull.size() };
        aCached.result = colliders_penetration(aFirst, aFirstTransformation, aSecond, aSecondTransformation, aFirstBounds, aSecondBounds);
        // (where their boxes overlap: its centre, and three points across it (the overlap's size each way), in each one's space)
        vec3 low, high;
        for (std::uint32_t a = 0u; a < 3u; ++a)
        {
            low[a] = std::max(aFirstBounds.min[a], aSecondBounds.min[a]);
            high[a] = std::min(aFirstBounds.max[a], aSecondBounds.max[a]);
        }
        auto const centre = (low + high) / 2.0;
        auto const half = (high - low) / 2.0;
        std::array<vec3, 4u> const world = { centre, centre + vec3{ half.x, 0.0, 0.0 }, centre + vec3{ 0.0, half.y, 0.0 }, centre + vec3{ 0.0, 0.0, half.z } };
        auto const firstInverse = inverse_of(aFirstTransformation);
        auto const secondInverse = inverse_of(aSecondTransformation);
        for (std::size_t p = 0u; p < 4u; ++p)
        {
            aCached.firstPoints[p] = transformed(firstInverse, world[p]);
            aCached.secondPoints[p] = transformed(secondInverse, world[p]);
        }
        return aCached.result;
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
            // (each collider's bounds worked out once (below, on the physics threads))
            iBounds.clear();
            thread_local std::vector<std::pair<box_collider_3d const*, aabb*>> unboundedHere;
            auto& unbounded = unboundedHere;    // (named: threads below see this thread's)
            unbounded.clear();
            auto const bounds = [&](entity_id aEntity, box_collider_3d const& aCollider) -> aabb const*
            {
                auto [existing, made] = iBounds.try_emplace(aEntity);
                if (made)
                    unbounded.emplace_back(&aCollider, &existing->second);
                return &existing->second;
            };
            // (their boxes overlap: do their shapes, and by how much? (resting entities' pairs looked for from the other side))
            auto const resting = [&](entity_id aEntity) { return !iResting.empty() && iResting.contains(aEntity); };
            ++iDetection;
            // (the pairs, in order, found; then each's last result if it holds (see reused_penetration), or worked out again; both
            // on the physics threads (see physics_parallel); then reported in order)
            struct candidate
            {
                entity_id first;
                entity_id second;
                box_collider_3d const* firstCollider;
                box_collider_3d const* secondCollider;
                std::optional<mat44> firstTransformation;
                std::optional<mat44> secondTransformation;
                aabb const* firstBounds;
                aabb const* secondBounds;
                cached_pair* cached;
                std::optional<shape_penetration> result;
            };
            thread_local std::vector<candidate> candidatesHere;
            auto& candidates = candidatesHere;  // (named: threads below see this thread's)
            candidates.clear();
            iBroadphaseTree.collisions([&](entity_id e1, entity_id e2)
            {
                if (!iResting.empty() && (iResting.contains(e1) || iResting.contains(e2)) && still(e1) && still(e2))
                    return;
                auto const& first = iBoxColliders.entity_record_no_lock(e1);
                auto const& second = iBoxColliders.entity_record_no_lock(e2);
                candidates.emplace_back(candidate{ e1, e2, &first, &second, {}, {}, bounds(e1, first), bounds(e2, second),
                    &iPairs[pair_key{ e1, e2 }], {} });
            }, resting, physics_parallel, physics_parallelism());
            // (in parts of at least 64 colliders, then pairs)
            auto const boundsParts = std::min(physics_parallelism(), (unbounded.size() + 63u) / 64u);
            physics_parallel(boundsParts, [&](std::size_t aPart)
            {
                for (auto i = aPart; i < unbounded.size(); i += boundsParts)
                    *unbounded[i].second = collider_aabb(*unbounded[i].first, current_transformation(*unbounded[i].first));
            });
            auto const parts = std::min(physics_parallelism(), (candidates.size() + 63u) / 64u);
            physics_parallel(parts, [&](std::size_t aPart)
            {
                for (auto i = aPart; i < candidates.size(); i += parts)
                {
                    auto& c = candidates[i];
                    c.firstTransformation = current_transformation(*c.firstCollider);
                    c.secondTransformation = current_transformation(*c.secondCollider);
                    if (auto const reused = reused_penetration(*c.cached, *c.firstCollider, c.firstTransformation, *c.secondCollider, c.secondTransformation))
                        c.result = *reused;
                    else
                        c.result = new_penetration(*c.cached, *c.firstCollider, c.firstTransformation, *c.firstBounds,
                            *c.secondCollider, c.secondTransformation, *c.secondBounds);
                }
            });
            for (auto const& c : candidates)
                if (c.result)
                {
                    Collision(c.first, c.second);
                    Contact(c.first, c.second, c.result->normal, c.result->depth);
                }
            // (pairs not tested this time forgotten)
            std::erase_if(iPairs, [&](auto const& aPair) { return aPair.second.detection != iDetection; });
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