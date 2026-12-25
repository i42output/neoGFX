// collision_detector.hpp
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
#pragma once

#include <neogfx/neogfx.hpp>

#include <array>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include <neogfx/core/event.hpp>
#include <neogfx/game/system.hpp>
#include <neogfx/game/aabb_quadtree.hpp>
#include <neogfx/game/aabb_octree.hpp>
#include <neogfx/game/entity_info.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/box_collider.hpp>

namespace neolib
{
    class thread_pool;
}

namespace neogfx::game
{
    // physics' worker threads (one each for the machine's cores: see neolib::thread_pool), and work split among them: aWork(i)
    // for each i up to aCount, at once (the calling thread doing one), returning when all are done
    neolib::thread_pool& physics_thread_pool();
    void physics_parallel(std::size_t aCount, std::function<void(std::size_t)> const& aWork);
    // (how many parts to split work into: the machine's cores)
    std::size_t physics_parallelism();

    enum class collision_detection_cycle : std::uint32_t
    {
        None                = 0x00000000,

        UpdateColliders     = 0x00000001,
        UpdateTrees         = 0x00000002,
        DetectCollisions    = 0x00000004,

        Default             = UpdateColliders | UpdateTrees | DetectCollisions,
        Detect              = UpdateTrees | DetectCollisions,
        Test                = UpdateColliders | UpdateTrees
    };

    inline constexpr collision_detection_cycle operator|(collision_detection_cycle aLhs, collision_detection_cycle aRhs)
    {
        return static_cast<collision_detection_cycle>(static_cast<std::uint32_t>(aLhs) | static_cast<std::uint32_t>(aRhs));
    }

    inline constexpr collision_detection_cycle operator&(collision_detection_cycle aLhs, collision_detection_cycle aRhs)
    {
        return static_cast<collision_detection_cycle>(static_cast<std::uint32_t>(aLhs) & static_cast<std::uint32_t>(aRhs));
    }

    template<typename ColliderType, typename BroadphaseTreeType>
    class collision_detector : public game::system<ColliderType>
    {
    private:
        using base_type = game::system<ColliderType>;
    public:
        define_event(Collision, collision, entity_id, entity_id)
        // (3D) after each Collision: how far (depth) and which way (normal: a unit vector) the first entity would have to move
        // to touch the second without overlapping it (see colliders_penetration)
        define_event(Contact, contact, entity_id, entity_id, vec3 const&, scalar)
    public:
        using typename base_type::cannot_apply;
        using box_collider_type = ColliderType;
    public:
        using broadphase_tree_type = BroadphaseTreeType;
    public:
        collision_detector(i_ecs& aEcs);
        ~collision_detector();
    public:
        std::optional<entity_id> entity_at(const vec3& aPoint) const;
        // (3D) resting entities (see simple_physics: bodies asleep): their pairs with each other, and with what isn't moving (what
        // has no rigid body, or a massless one, and hasn't moved since the update before), aren't tested (there being nothing new
        // to find: no Collision or Contact for them)
        void set_resting(entity_id aEntity, bool aResting);
        void clear_resting();
    public:
        bool apply() override;
    public:
        void run_cycle(collision_detection_cycle aCycle = collision_detection_cycle::Default);
        template <typename Visitor>
        void visit_aabbs(const Visitor& aVisitor) const
        {
            iBroadphaseTree.visit_aabbs(aVisitor);
        }
    public:
        const broadphase_tree_type& broadphase_tree() const;
    private:
        void update();
        void update_broadphase();
        void detect_collisions();
        struct cached_pair;
        // (a pair's last result, if it holds (see cached_pair): none, if it must be worked out again)
        std::optional<std::optional<shape_penetration>> reused_penetration(cached_pair& aCached,
            box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation,
            box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation) const;
        // (worked out, and kept: thread safe, for different pairs)
        static std::optional<shape_penetration> new_penetration(cached_pair& aCached,
            box_collider_3d const& aFirst, std::optional<mat44> const& aFirstTransformation, aabb const& aFirstBounds,
            box_collider_3d const& aSecond, std::optional<mat44> const& aSecondTransformation, aabb const& aSecondBounds);
    private:
        neolib::ecs::component<neolib::ecs::entity_info>& iInfos;
        neolib::ecs::component<rigid_body>& iRigidBodies;
        neolib::ecs::component<box_collider_type>& iBoxColliders;
        broadphase_tree_type iBroadphaseTree;
        std::atomic<bool> iUpdated;
        std::mutex iRestingMutex;
        std::unordered_set<entity_id> iResting;
        std::unordered_set<entity_id> iMoved;   // (3D: those whose colliders moved in the last update)
        std::unordered_map<entity_id, aabb> iBounds;    // (3D: as found in a detection, each collider's once)
        // (3D) A pair's last result (touching, and how much, or not), kept while they keep testing: reused, not worked out again,
        // while neither has moved more than a millimetre against the other where their boxes overlap (bodies resting on each
        // other, barely moving: their shapes and so their results are as they were)
        struct pair_key
        {
            entity_id first;
            entity_id second;
            bool operator==(pair_key const&) const = default;
        };
        struct pair_key_hash
        {
            std::size_t operator()(pair_key const& aKey) const
            {
                return std::hash<entity_id>{}(aKey.first) * 0x9e3779b97f4a7c15ull ^ std::hash<entity_id>{}(aKey.second);
            }
        };
        struct cached_pair
        {
            std::uint64_t detection = 0u;                   // (when last tested)
            std::array<void const*, 2u> shapes = {};        // (each collider's points, to see that they're the same colliders)
            std::array<std::size_t, 2u> sizes = {};
            std::array<vec3, 4u> firstPoints;               // (where their boxes overlapped: its centre, and three points across it,
            std::array<vec3, 4u> secondPoints;              // in each one's own space)
            std::optional<shape_penetration> result;
        };
        std::unordered_map<pair_key, cached_pair, pair_key_hash> iPairs;
        std::uint64_t iDetection = 0u;
    };

    class collision_detector_3d : public collision_detector<box_collider_3d, aabb_octree<box_collider_3d>>
    {
    private:
        using base_type = collision_detector<box_collider_3d, aabb_octree<box_collider_3d>>;
    public:
        collision_detector_3d(i_ecs& aEcs) :
            base_type{ aEcs }
        {
            start_thread_if();
        }
    public:
        const system_id& id() const final
        {
            return meta::id();
        }
        const i_string& name() const final
        {
            return meta::name();
        }
    public:
        struct meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0xdb9c2033, 0xae26, 0x463e, 0x9100,{ 0xd5, 0x41, 0xfe, 0x4a, 0xd, 0xae } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Collision Detector (3D)";
                return sName;
            }
        };
    };

    class collision_detector_2d : public collision_detector<box_collider_2d, aabb_quadtree<box_collider_2d>>
    {
    private:
        using base_type = collision_detector<box_collider_2d, aabb_quadtree<box_collider_2d>>;
    public:
        collision_detector_2d(i_ecs& aEcs) :
            base_type{ aEcs }
        {
            start_thread_if();
        }
    public:
        const system_id& id() const final
        {
            return meta::id();
        }
        const i_string& name() const final
        {
            return meta::name();
        }
    public:
        struct meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0xdb9c2033, 0xae26, 0x463e, 0x9100,{ 0xd5, 0x41, 0xfe, 0x4a, 0xd, 0xae } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Collision Detector (3D)";
                return sName;
            }
        };
    };
}