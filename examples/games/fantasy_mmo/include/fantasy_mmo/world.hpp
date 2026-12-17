/*
neogfx C++ App/Game Engine - Examples - Games - Fantasy MMO
Copyright(C) 2026 Leigh Johnston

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

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <neogfx/core/numerical.hpp>

#include <game_scene/level.hpp>
#include <game_scene/navigation.hpp>
#include <fantasy_mmo/rules.hpp>

namespace fantasy_mmo
{
    using neogfx::vec3;
    using neogfx::scalar;

    // The world (a level, as edited in Design Studio: its colliders, its players' spawn points, its monster_spawn and safe_zone
    // components) and what is in it: the hero and the monsters. The world is made of zones, side by side, each a root node of the
    // level's scene with a zone component (its name, its PvP rule and its extents: a box centred on the node); a hero walks from
    // one into another. A hero starts at a spawn point in the first zone and, when it dies, comes back at one in the zone it died
    // in, if that has any. The simulation, without drawing (the view draws it; a server will run it, with a hero for each player).
    class world
    {
    public:
        static constexpr scalar HeroRadius = 0.35;
        static constexpr scalar HeroHeight = 1.8;
        static constexpr scalar RespawnDelay = 5.0;
    public:
        struct input
        {
            vec3 wish;                              // the direction to move in (world, horizontal; zero to stand)
            std::optional<vec3> moveTo;             // a point to walk to (cancelled by moving with wish)
            std::optional<std::optional<std::size_t>> select;  // a new target (a monster), or none
            std::optional<std::size_t> ability;     // an ability to use (0 to 3)
            std::optional<vec3> cursor;             // where the cursor is on the ground (Point and Direction abilities)
        };
        struct hero
        {
            hero_class cls = hero_class::Warrior;
            int level = 1;
            int xp = 0;
            int hp = 0;
            int mp = 0;
            vec3 feet;
            scalar yaw = 0.0;
            bool grounded = false;
            vec3 velocity;
            std::optional<vec3> moveTo;
            std::optional<std::size_t> target;
            bool approach = false;                  // walking into range of its target (it was just chosen)
            std::array<scalar, 4> cooldowns{};
            scalar globalCooldown = 0.0;
            scalar attackIn = 0.0;
            scalar combatFor = 0.0;                 // in combat while positive
            scalar regenAccumulator = 0.0;
            scalar respawnIn = 0.0;                 // dead while positive
            bool alive() const { return respawnIn <= 0.0; }
        };
        enum class monster_state { Idle, Wander, Chase, Return };
        struct monster
        {
            monster_def const* def = nullptr;
            int level = 1;
            vec3 home;
            scalar homeRadius = 4.0;
            scalar respawnDelay = 30.0;
            vec3 feet;
            scalar yaw = 0.0;
            bool grounded = false;
            scalar fall = 0.0;
            int hp = 0;
            int maxHp = 0;
            monster_state state = monster_state::Idle;
            std::optional<vec3> wanderTo;
            scalar idleFor = 0.0;
            scalar attackIn = 0.0;
            scalar stunFor = 0.0;
            scalar slowFor = 0.0;
            scalar slowFactor = 1.0;
            std::vector<vec3> path;                 // (the way round what is between it and the hero, when chasing it out of sight)
            scalar repathIn = 0.0;
            scalar respawnIn = 0.0;                 // dead while positive
            bool alive() const { return respawnIn <= 0.0; }
        };
        struct zone
        {
            std::string name;
            std::string pvp;                        // e.g. "outside_safe_zones"
            std::optional<std::pair<vec3, vec3>> bounds;    // (none: everywhere)
            bool contains(vec3 const& aPoint) const
            {
                return !bounds || (aPoint.x >= bounds->first.x && aPoint.x <= bounds->second.x && aPoint.z >= bounds->first.z && 
                    aPoint.z <= bounds->second.z && aPoint.y >= bounds->first.y && aPoint.y <= bounds->second.y);
            }
        };
        struct safe_zone
        {
            vec3 min;
            vec3 max;
            bool contains(vec3 const& aPoint) const
            {
                return aPoint.x >= min.x && aPoint.x <= max.x && aPoint.z >= min.z && aPoint.z <= max.z && aPoint.y >= min.y && aPoint.y <= max.y;
            }
        };
        // what happened (for the view to draw): damage and healing numbers, attacks and abilities
        struct event
        {
            enum class kind { Damage, Heal, Miss, Effect, Message };
            kind what;
            vec3 from;
            vec3 to;
            int amount = 0;
            visual effect = visual::Slash;
            bool toHero = false;
            std::string text;
            scalar age = 0.0;
        };
    public:
        world(neogames::scene::level const& aLevel, hero_class aClass, std::uint32_t aSeed = 7u);
    public:
        void step(scalar aDelta);
        void step(scalar aDelta, input const& aInput);
        // play another class (from level 1, in the town)
        void change_class(hero_class aClass);
    public:
        hero const& player() const { return iHero; }
        std::vector<monster> const& monsters() const { return iMonsters; }
        std::deque<event> const& events() const { return iEvents; }
        std::vector<zone> const& zones() const { return iZones; }
        std::optional<std::size_t> zone_at(vec3 const& aPoint) const; // (the first zone containing it)
        std::optional<std::size_t> hero_zone() const { return iHeroZone; }
        // the hero's zone's name and PvP rule
        std::string const& zone_name() const;
        std::string const& pvp_rule() const;
        bool in_safe_zone(vec3 const& aPoint) const;
        // the reason an ability can't be used now (empty if it can)
        std::string cannot_use(std::size_t aAbility, std::optional<vec3> const& aCursor = {}) const;
        int kills() const { return iKills; }
    private:
        void spawn_hero();
        void spawn(monster& aMonster);
        void move_hero(scalar aDelta, input const& aInput);
        void hero_combat(scalar aDelta, input const& aInput);
        void use(std::size_t aAbility, std::optional<vec3> const& aCursor);
        void think(monster& aMonster, scalar aDelta);
        // the direction to walk in to get to aGoal (round walls), along its path (found again when the goal moves)
        vec3 hero_way_to(vec3 const& aGoal, scalar aDelta);
        // the direction for a monster to walk in to get to aGoal: straight there if aDirect, else round walls along its path
        vec3 monster_way_to(monster& aMonster, vec3 const& aGoal, bool aDirect, scalar aDelta);
        // is nothing in the level between two points (so that an attack from one can reach the other)?
        bool line_of_sight(vec3 const& aFrom, vec3 const& aTo) const;
        void walk(vec3& aFeet, bool& aGrounded, scalar& aFall, vec3 aWish, scalar aSpeed, scalar aRadius, scalar aHeight, scalar aDelta, bool aAvoidSafeZones);
        void damage_monster(std::size_t aMonster, int aAmount, visual aEffect, vec3 const& aFrom);
        void damage_hero(int aAmount, monster const& aFrom);
        void heal_hero(int aAmount);
        void add_event(event aEvent);
        int roll(int aMin, int aMax, float aScale);
        std::vector<std::size_t> monsters_within(vec3 const& aCentre, scalar aRadius) const;
        static scalar flat_distance(vec3 const& aA, vec3 const& aB);
    private:
        neogames::scene::level const& iLevel;
        std::optional<neogames::scene::navigation> iNavigation;
        hero iHero;
        std::vector<vec3> iHeroPath;            // (the way to where it's walking to)
        std::optional<vec3> iPathGoal;
        scalar iRepathIn = 0.0;
        scalar iHeroFall = 0.0;
        std::vector<monster> iMonsters;
        std::vector<zone> iZones;
        std::optional<std::size_t> iHeroZone;
        std::vector<safe_zone> iSafeZones;
        std::deque<event> iEvents;
        int iKills = 0;
        std::mt19937 iRandom;
    };
}
