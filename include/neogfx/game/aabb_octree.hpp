// aabb_octree.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2015, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <vector>
#include <boost/pool/pool_alloc.hpp>

#include <neolib/core/vecarray.hpp>

#include <neogfx/core/numerical.hpp>
#include <neogfx/game/i_ecs.hpp>
#include <neogfx/game/entity_info.hpp>

namespace neogfx::game
{
    // A loose aabb_octree of the colliders' bounds (currentAabb), for finding which overlap (see collisions) and what is at a point
    // (see pick):
    //   - each collider is in one node: that whose cell holds its bounds' centre, the smallest whose cell is as big as them (a
    //     node's bounds, which its colliders' are within, being its cell's twice the size: "loose");
    //   - the root's cell is fitted to the colliders (see full_update), the tree remade bigger if one goes outside it;
    //   - between updates (dynamic_update) a collider stays where it is while its bounds stay within its "fat" bounds (its
    //     bounds as last placed, grown by a tenth of their size and twice how far it last moved), only moved in the tree when
    //     they don't (so the tree is changed only for colliders that move far, and not at all for those that don't);
    //   - its nodes are the tree's own (kept in a vector, reused when freed).
    // (BucketSize: how many of a node's colliders are kept in the node itself; Allocator: not used (kept for compatibility))
    template <typename Collider, std::size_t BucketSize = 16, typename Allocator = boost::fast_pool_allocator<Collider>>
    class aabb_octree
    {
    public:
        typedef Collider collider_type;
        typedef Allocator allocator_type;
        typedef typename allocator_type::pointer pointer;
        typedef typename allocator_type::const_pointer const_pointer;
        typedef typename allocator_type::reference reference;
        typedef typename allocator_type::const_reference const_reference;
    private:
        static constexpr std::uint32_t Dimensions = 3u;
        static constexpr std::uint32_t Children = 1u << Dimensions;
        static constexpr std::uint32_t MaximumDepth = 16u;
        static constexpr std::uint32_t None = ~0u;
        static constexpr float FatSize = 0.1f;          // (fat bounds: grown by this much of their size, ...)
        static constexpr float FatMovement = 2.0f;      // (... and this many times how far it last moved)
        static constexpr float RootGrowth = 1.25f;      // (the root's cell: this much bigger than the colliders' bounds)
        typedef vec3f vector_type;
        typedef neogfx::aabbf aabb_type;
        typedef neolib::vecarray<std::uint32_t, BucketSize, static_cast<std::size_t>(-1)> item_list;
        struct item
        {
            entity_id entity = null_entity;
            aabb_type current;      // (the collider's bounds, as last updated)
            aabb_type fat;
            std::uint32_t node = None;
            std::uint32_t slot = 0u;    // (where it is in its node's items)
            std::uint32_t seen = 0u;    // (the update it was last seen by)
        };
        struct node
        {
            vector_type centre;
            float half = 0.0f;      // (its cell's half size; its bounds' twice that)
            std::uint32_t depth = 1u;
            std::uint32_t parent = None;
            std::array<std::uint32_t, Children> children;
            item_list items;
            bool alive = false;
        };
    public:
        // (aRootAabb: the root's cell while there are no colliders; aMinimumOctantSize: no cell smaller than it (0: as small as the
        // colliders))
        aabb_octree(i_ecs& aEcs, const aabb_type& aRootAabb = aabb_type{ vec3f{ -4096.0f, -4096.0f, -4096.0f }, vec3f{ 4096.0f, 4096.0f, 4096.0f } }, float aMinimumOctantSize = 0.0f, const allocator_type& = allocator_type{}) :
            iEcs{ aEcs },
            iInfos{ aEcs.component<entity_info>() },
            iColliders{ aEcs.component<collider_type>() },
            iRootAabb{ aRootAabb },
            iMinimumOctantSize{ aMinimumOctantSize }
        {
            reset(aRootAabb);
        }
    public:
        float minimum_octant_size() const
        {
            return iMinimumOctantSize;
        }
        // the tree made again, its root's cell fitted to the colliders
        void full_update()
        {
            std::optional<aabb_type> bounds;
            for (auto entity : iColliders.entities())
            {
                if (iInfos.entity_record_no_lock(entity).destroyed)
                    continue;
                auto const& collider = iColliders.entity_record_no_lock(entity);
                if (!collider.currentAabb)
                    continue;
                bounds = bounds ? aabb_union(*bounds, *collider.currentAabb) : *collider.currentAabb;
            }
            if (bounds)
            {
                auto const centre = (bounds->min + bounds->max) / 2.0f;
                float half = 0.0f;
                for (std::uint32_t a = 0u; a < Dimensions; ++a)
                    half = std::max(half, (bounds->max[a] - bounds->min[a]) / 2.0f);
                half = std::max(half * RootGrowth, std::max(iMinimumOctantSize / 2.0f, 1e-3f));
                vector_type offset;
                for (std::uint32_t a = 0u; a < Dimensions; ++a)
                    offset[a] = half;
                reset(aabb_type{ centre - offset, centre + offset });
            }
            else
                reset(iRootAabb);
            if (++iUpdate == 0u)
                iUpdate = 1u;
            for (auto entity : iColliders.entities())
            {
                if (iInfos.entity_record_no_lock(entity).destroyed)
                    continue;
                auto const& collider = iColliders.entity_record_no_lock(entity);
                if (!collider.currentAabb)
                    continue;
                auto const i = new_item(entity);
                iItems[i].current = *collider.currentAabb;
                iItems[i].fat = fatten(*collider.currentAabb, vector_type{});
                iItems[i].seen = iUpdate;
                place(i);
            }
        }
        // the tree brought up to date: those colliders gone, or whose bounds have gone outside their fat bounds, taken out, and
        // the latter (and any new ones) put back in (n.b. made again (see full_update) if one has gone outside the root's cell)
        void dynamic_update()
        {
            // (the first: made, fitted to the colliders)
            if (iIndex.empty())
            {
                full_update();
                return;
            }
            if (++iUpdate == 0u)
                iUpdate = 1u;
            bool outside = false;
            for (auto entity : iColliders.entities())
            {
                if (iInfos.entity_record_no_lock(entity).destroyed)
                    continue;
                auto const& collider = iColliders.entity_record_no_lock(entity);
                if (!collider.currentAabb)
                    continue;
                auto const& now = *collider.currentAabb;
                auto existing = iIndex.find(entity);
                if (existing == iIndex.end())
                {
                    auto const i = new_item(entity);
                    iItems[i].current = now;
                    iItems[i].fat = fatten(now, vector_type{});
                    iItems[i].seen = iUpdate;
                    outside = !place(i) || outside;
                    continue;
                }
                auto& it = iItems[existing->second];
                it.seen = iUpdate;
                if (same(it.current, now))
                    continue;
                auto const moved = (now.min + now.max) / 2.0f - (it.current.min + it.current.max) / 2.0f;
                it.current = now;
                if (within(it.fat, now))
                    continue;
                it.fat = fatten(now, moved);
                take_out(existing->second);
                outside = !place(existing->second) || outside;
            }
            for (std::uint32_t i = 0u; i < iItems.size(); ++i)
                if (iItems[i].entity != null_entity && iItems[i].seen != iUpdate)
                    remove_item(i);
            if (outside)
                full_update();
        }
        // each pair of colliders whose bounds overlap and whose masks share no bit, once (each collider's in the order of their
        // entity ids)
        template <typename CollisionAction>
        void collisions(CollisionAction aCollisionAction) const
        {
            collisions(aCollisionAction, [](entity_id) { return false; });
        }
        // (as above, aPassive's entities not looked for pairs themselves: their pairs are found from the other entity's side (not
        // if it's passive too))
        template <typename CollisionAction, typename Passive>
        void collisions(CollisionAction aCollisionAction, Passive const& aPassive) const
        {
            for (auto candidate : iColliders.entities())
            {
                auto const& candidateInfo = iInfos.entity_record_no_lock(candidate);
                if (candidateInfo.destroyed || aPassive(candidate))
                    continue;
                auto const existing = iIndex.find(candidate);
                if (existing == iIndex.end())
                    continue;
                auto const& candidateItem = iItems[existing->second];
                auto const& candidateCollider = iColliders.entity_record_no_lock(candidate);
                iHits.clear();
                visit(0u, [&](aabb_type const& aBounds) { return aabb_intersects(aBounds, candidateItem.current); }, [&](std::uint32_t aItem)
                {
                    auto const& hit = iItems[aItem];
                    if (hit.entity != candidate && (candidate < hit.entity || aPassive(hit.entity)) && aabb_intersects(hit.current, candidateItem.current))
                        iHits.push_back(hit.entity);
                });
                std::sort(iHits.begin(), iHits.end());
                for (auto hit : iHits)
                {
                    if (candidateInfo.destroyed)
                        break;
                    if (iInfos.entity_record_no_lock(hit).destroyed)
                        continue;
                    auto const& hitCollider = iColliders.entity_record_no_lock(hit);
                    if ((candidateCollider.mask & hitCollider.mask) == 0)
                        aCollisionAction(candidate, hit);
                }
            }
        }
        // (as above, each collider's pairs found on threads: aParallel(aParts, work) does work(part) for each part, at once; the
        // tree only read meanwhile; then aCollisionAction called for each pair, in the same order, on this thread)
        template <typename CollisionAction, typename Passive, typename Parallel>
        void collisions(CollisionAction aCollisionAction, Passive const& aPassive, Parallel const& aParallel, std::size_t aParts) const
        {
            auto const& entities = iColliders.entities();
            aParts = std::max<std::size_t>(std::min(aParts, (entities.size() + 255u) / 256u), 1u);
            thread_local std::vector<std::vector<std::pair<entity_id, entity_id>>> pairsHere;
            auto& pairs = pairsHere;    // (named: the threads see this thread's)
            // (never fewer: those over keep their capacity)
            if (pairs.size() < aParts)
                pairs.resize(aParts);
            aParallel(aParts, [&](std::size_t aPart)
            {
                auto& found = pairs[aPart];
                found.clear();
                thread_local std::vector<entity_id> hits;   // (each thread's own)
                for (auto index = entities.size() * aPart / aParts; index < entities.size() * (aPart + 1u) / aParts; ++index)
                {
                    auto const candidate = entities[index];
                    if (iInfos.entity_record_no_lock(candidate).destroyed || aPassive(candidate))
                        continue;
                    auto const existing = iIndex.find(candidate);
                    if (existing == iIndex.end())
                        continue;
                    auto const& candidateItem = iItems[existing->second];
                    auto const& candidateCollider = iColliders.entity_record_no_lock(candidate);
                    hits.clear();
                    visit(0u, [&](aabb_type const& aBounds) { return aabb_intersects(aBounds, candidateItem.current); }, [&](std::uint32_t aItem)
                    {
                        auto const& hit = iItems[aItem];
                        if (hit.entity != candidate && (candidate < hit.entity || aPassive(hit.entity)) && aabb_intersects(hit.current, candidateItem.current))
                            hits.push_back(hit.entity);
                    });
                    std::sort(hits.begin(), hits.end());
                    for (auto hit : hits)
                        if ((candidateCollider.mask & iColliders.entity_record_no_lock(hit).mask) == 0)
                            found.emplace_back(candidate, hit);
                }
            });
            for (std::size_t part = 0u; part < aParts; ++part)
                for (auto const& [candidate, hit] : pairs[part])
                    if (!iInfos.entity_record_no_lock(candidate).destroyed && !iInfos.entity_record_no_lock(hit).destroyed)
                        aCollisionAction(candidate, hit);
        }
        // the colliders whose bounds hold a point (in the order of their entity ids)
        template <typename ResultContainer>
        void pick(const vector_type& aPoint, ResultContainer& aResult, std::function<bool(entity_id aMatch, const vec3& aPoint)> aColliderPredicate = [](entity_id, const vec3&) { return true; }) const
        {
            aabb_type const point{ aPoint, aPoint };
            pick_where([&](aabb_type const& aBounds) { return aabb_intersects(aBounds, point); }, aResult, [&](entity_id aMatch)
            {
                return aColliderPredicate(aMatch, aPoint.as<double>());
            });
        }
        // (looking down: the colliders whose bounds, seen from above (their x and y), hold a point)
        template <typename ResultContainer>
        void pick(const vec2f& aPoint, ResultContainer& aResult, std::function<bool(entity_id aMatch, const vec2& aPoint)> aColliderPredicate = [](entity_id, const vec2f&) { return true; }) const
        {
            aabb_2df const point{ aPoint, aPoint };
            pick_where([&](aabb_type const& aBounds) { return aabb_intersects(aabb_2df{ aBounds.min.xy, aBounds.max.xy }, point); }, aResult, [&](entity_id aMatch)
            {
                return aColliderPredicate(aMatch, aPoint.as<double>());
            });
        }
        // each node's cell
        template <typename Visitor>
        void visit_aabbs(const Visitor& aVisitor) const
        {
            visit_cells(0u, aVisitor);
        }
    public:
        // how many nodes
        std::uint32_t count() const
        {
            return static_cast<std::uint32_t>(iNodes.size() - iFreeNodes.size());
        }
        // how deep (the root: 1)
        std::uint32_t depth() const
        {
            std::uint32_t result = 0u;
            for (auto const& n : iNodes)
                if (n.alive)
                    result = std::max(result, n.depth);
            return result;
        }
    private:
        static bool same(aabb_type const& aLeft, aabb_type const& aRight)
        {
            return aLeft.min == aRight.min && aLeft.max == aRight.max;
        }
        // (is aInner within aOuter, on every axis?)
        static bool within(aabb_type const& aOuter, aabb_type const& aInner)
        {
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                if (aInner.min[a] < aOuter.min[a] || aInner.max[a] > aOuter.max[a])
                    return false;
            return true;
        }
        static aabb_type fatten(aabb_type const& aAabb, vector_type const& aMoved)
        {
            float size = 0.0f;
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                size = std::max(size, aAabb.max[a] - aAabb.min[a]);
            auto const margin = FatSize * size + FatMovement * aMoved.magnitude();
            vector_type offset;
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                offset[a] = margin;
            return aabb_type{ aAabb.min - offset, aAabb.max + offset };
        }
        // (a node's bounds: its cell, twice the size)
        static aabb_type loose_bounds(node const& aNode)
        {
            vector_type offset;
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                offset[a] = aNode.half * 2.0f;
            return aabb_type{ aNode.centre - offset, aNode.centre + offset };
        }
        static aabb_type cell(node const& aNode)
        {
            vector_type offset;
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                offset[a] = aNode.half;
            return aabb_type{ aNode.centre - offset, aNode.centre + offset };
        }
        void reset(aabb_type const& aRoot)
        {
            iNodes.clear();
            iFreeNodes.clear();
            iItems.clear();
            iFreeItems.clear();
            iIndex.clear();
            node root;
            root.centre = (aRoot.min + aRoot.max) / 2.0f;
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                root.half = std::max(root.half, (aRoot.max[a] - aRoot.min[a]) / 2.0f);
            root.children.fill(None);
            root.alive = true;
            iNodes.push_back(std::move(root));
        }
        std::uint32_t new_node(std::uint32_t aParent, std::uint32_t aChild)
        {
            std::uint32_t result;
            if (!iFreeNodes.empty())
            {
                result = iFreeNodes.back();
                iFreeNodes.pop_back();
            }
            else
            {
                result = static_cast<std::uint32_t>(iNodes.size());
                iNodes.emplace_back();
            }
            auto const& parent = iNodes[aParent];
            node n;
            n.half = parent.half / 2.0f;
            n.depth = parent.depth + 1u;
            n.parent = aParent;
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                n.centre[a] = parent.centre[a] + ((aChild >> a) & 1u ? n.half : -n.half);
            n.children.fill(None);
            n.alive = true;
            iNodes[result] = std::move(n);
            iNodes[aParent].children[aChild] = result;
            return result;
        }
        void free_node(std::uint32_t aNode)
        {
            auto& n = iNodes[aNode];
            auto& parent = iNodes[n.parent];
            for (auto& c : parent.children)
                if (c == aNode)
                    c = None;
            n.alive = false;
            n.items.clear();
            iFreeNodes.push_back(aNode);
        }
        std::uint32_t new_item(entity_id aEntity)
        {
            std::uint32_t result;
            if (!iFreeItems.empty())
            {
                result = iFreeItems.back();
                iFreeItems.pop_back();
            }
            else
            {
                result = static_cast<std::uint32_t>(iItems.size());
                iItems.emplace_back();
            }
            iItems[result] = item{};
            iItems[result].entity = aEntity;
            iIndex[aEntity] = result;
            return result;
        }
        void remove_item(std::uint32_t aItem)
        {
            take_out(aItem);
            iIndex.erase(iItems[aItem].entity);
            iItems[aItem] = item{};
            iFreeItems.push_back(aItem);
        }
        // (in the node whose cell holds its fat bounds' centre, the smallest as big as them; false if the root's cell doesn't hold
        // it (it's put in the root))
        bool place(std::uint32_t aItem)
        {
            auto& it = iItems[aItem];
            auto const centre = (it.fat.min + it.fat.max) / 2.0f;
            float half = 0.0f;
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                half = std::max(half, (it.fat.max[a] - it.fat.min[a]) / 2.0f);
            bool inside = true;
            for (std::uint32_t a = 0u; a < Dimensions; ++a)
                inside = inside && std::abs(centre[a] - iNodes[0].centre[a]) <= iNodes[0].half;
            std::uint32_t n = 0u;
            if (inside)
                while (iNodes[n].depth < MaximumDepth && iNodes[n].half / 2.0f >= half && iNodes[n].half >= iMinimumOctantSize)
                {
                    std::uint32_t child = 0u;
                    for (std::uint32_t a = 0u; a < Dimensions; ++a)
                        if (centre[a] >= iNodes[n].centre[a])
                            child |= 1u << a;
                    auto next = iNodes[n].children[child];
                    if (next == None)
                        next = new_node(n, child);
                    n = next;
                }
            it.node = n;
            it.slot = static_cast<std::uint32_t>(iNodes[n].items.size());
            iNodes[n].items.push_back(aItem);
            return inside;
        }
        // (and nodes left empty freed)
        void take_out(std::uint32_t aItem)
        {
            auto& it = iItems[aItem];
            if (it.node == None)
                return;
            auto& items = iNodes[it.node].items;
            auto const last = items.back();
            items[it.slot] = last;
            iItems[last].slot = it.slot;
            items.pop_back();
            auto n = it.node;
            it.node = None;
            while (n != 0u && iNodes[n].items.empty() &&
                std::all_of(iNodes[n].children.begin(), iNodes[n].children.end(), [](std::uint32_t c) { return c == None; }))
            {
                auto const parent = iNodes[n].parent;
                free_node(n);
                n = parent;
            }
        }
        template <typename NodeTest, typename ItemVisitor>
        void visit(std::uint32_t aNode, NodeTest const& aNodeTest, ItemVisitor const& aVisitor) const
        {
            auto const& n = iNodes[aNode];
            if (!aNodeTest(loose_bounds(n)))
                return;
            for (auto i : n.items)
                aVisitor(i);
            for (auto c : n.children)
                if (c != None)
                    visit(c, aNodeTest, aVisitor);
        }
        template <typename NodeTest, typename ResultContainer, typename Predicate>
        void pick_where(NodeTest const& aNodeTest, ResultContainer& aResult, Predicate const& aPredicate) const
        {
            iHits.clear();
            visit(0u, aNodeTest, [&](std::uint32_t aItem)
            {
                if (aNodeTest(iItems[aItem].current))
                    iHits.push_back(iItems[aItem].entity);
            });
            std::sort(iHits.begin(), iHits.end());
            for (auto hit : iHits)
                if (!iInfos.entity_record(hit).destroyed && aPredicate(hit))
                    aResult.insert(aResult.end(), hit);
        }
        template <typename Visitor>
        void visit_cells(std::uint32_t aNode, const Visitor& aVisitor) const
        {
            auto const& n = iNodes[aNode];
            aVisitor(cell(n));
            for (auto c : n.children)
                if (c != None)
                    visit_cells(c, aVisitor);
        }
    private:
        i_ecs& iEcs;
        component<entity_info>& iInfos;
        component<collider_type>& iColliders;
        aabb_type iRootAabb;
        float iMinimumOctantSize;
        std::vector<node> iNodes;   // (the root first)
        std::vector<std::uint32_t> iFreeNodes;
        std::vector<item> iItems;
        std::vector<std::uint32_t> iFreeItems;
        std::unordered_map<entity_id, std::uint32_t> iIndex;
        std::uint32_t iUpdate = 0u;
        mutable std::vector<entity_id> iHits;
    };
}
