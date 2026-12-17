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

#include <fantasy_mmo/world.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/game/scene_components.hpp>

namespace fantasy_mmo
{
    namespace sg = neogfx::scene_graph;

    namespace
    {
        constexpr scalar Gravity = 20.0;
        constexpr scalar StepHeight = 0.5;
        constexpr scalar CombatTime = 6.0;
        constexpr scalar EventLife = 1.5;
        constexpr scalar HearingFactor = 0.5;   // (a monster hears the hero, unseen, within this much of its aggro radius...)
        constexpr scalar QuietSpeed = 0.5;      // (...when it's moving faster than this (metres a second), or fighting)
    }

    world::world(neogames::scene::level const& aLevel, hero_class aClass, std::uint32_t aSeed) :
        iLevel{ aLevel }, iRandom{ aSeed }
    {
        auto const& model = iLevel.model();
        auto const scene = model.active_scene();
        auto const worldTransforms = scene != sg::invalid_index ? sg::world_transformations(model, scene) : std::vector<std::optional<neogfx::mat44>>{};
        auto position_of = [&](sg::index aNode) -> std::optional<vec3>
        {
            if (aNode >= worldTransforms.size() || !worldTransforms[aNode])
                return {};
            auto const& m = *worldTransforms[aNode];
            return vec3{ m[3][0], m[3][1], m[3][2] };
        };
        // (the zones in the order of the scene's root nodes, then any others)
        std::vector<sg::index> order;
        if (scene != sg::invalid_index)
            for (auto root : model.scene(scene).nodes())
                if (root < model.node_count())
                    order.push_back(root);
        for (sg::index n = 0u; n < model.node_count(); ++n)
            if (std::find(order.begin(), order.end(), n) == order.end())
                order.push_back(n);
        for (sg::index n : order)
        {
            auto const position = position_of(n);
            if (!position)
                continue;
            for (auto const& component : neogfx::game::scene_components(model.node(n)))
            {
                if (component.name() == "zone")
                {
                    zone z{ component.text("name", "Zone " + std::to_string(iZones.size() + 1u)), component.text("pvp") };
                    auto const extents = component.numbers("extents");
                    if (extents.size() == 3u)
                    {
                        vec3 const half{ extents[0] / 2.0, extents[1] / 2.0, extents[2] / 2.0 };
                        z.bounds.emplace(*position - half, *position + half);
                    }
                    iZones.push_back(z);
                }
                else if (component.name() == "safe_zone")
                {
                    auto const extents = component.numbers("extents");
                    if (extents.size() == 3u)
                    {
                        vec3 const half{ extents[0] / 2.0, extents[1] / 2.0, extents[2] / 2.0 };
                        iSafeZones.push_back(safe_zone{ *position - half, *position + half });
                    }
                }
                else if (component.name() == "monster_spawn")
                {
                    auto const& def = monster_info(component.text("monster"));
                    auto const count = std::max(1, static_cast<int>(component.number("count", 1.0)));
                    for (int i = 0; i < count; ++i)
                    {
                        monster m;
                        m.def = &def;
                        m.level = std::clamp(static_cast<int>(component.number("level", 1.0)), 1, MaxLevel);
                        m.home = *position;
                        m.homeRadius = component.number("radius", 4.0);
                        m.respawnDelay = component.number("respawn", 30.0);
                        m.maxHp = static_cast<int>(std::round(def.baseHp * level_scale(m.level)));
                        iMonsters.push_back(m);
                    }
                }
            }
        }
        for (auto& m : iMonsters)
            spawn(m);
        // (the ways across the zone's floor: at its players' spawn points)
        auto const spawns = iLevel.spawn_points();
        iNavigation.emplace(iLevel, spawns.empty() ? 0.0 : spawns[0].position.y, HeroRadius, HeroHeight, StepHeight);
        iHero.cls = aClass;
        spawn_hero();
    }

    void world::change_class(hero_class aClass)
    {
        iHero = hero{};
        iHero.cls = aClass;
        iHeroZone = std::nullopt; // (back to the first zone)
        spawn_hero();
        for (auto& m : iMonsters)
            if (m.state == monster_state::Chase)
                m.state = monster_state::Return;
    }

    std::optional<std::size_t> world::zone_at(vec3 const& aPoint) const
    {
        for (std::size_t z = 0u; z < iZones.size(); ++z)
            if (iZones[z].contains(aPoint + vec3{ 0.0, 0.1, 0.0 }))
                return z;
        return {};
    }

    std::string const& world::zone_name() const
    {
        static std::string const sWilds = "The Wilds";
        return iHeroZone ? iZones[*iHeroZone].name : sWilds;
    }

    std::string const& world::pvp_rule() const
    {
        static std::string const sNone;
        return iHeroZone ? iZones[*iHeroZone].pvp : sNone;
    }

    bool world::in_safe_zone(vec3 const& aPoint) const
    {
        return std::any_of(iSafeZones.begin(), iSafeZones.end(), [&](safe_zone const& z) { return z.contains(aPoint + vec3{ 0.0, 0.1, 0.0 }); });
    }

    scalar world::flat_distance(vec3 const& aA, vec3 const& aB)
    {
        return std::hypot(aA.x - aB.x, aA.z - aB.z);
    }

    bool world::line_of_sight(vec3 const& aFrom, vec3 const& aTo) const
    {
        auto const toTarget = aTo - aFrom;
        auto const distance = toTarget.magnitude();
        return distance < 1e-6 || !iLevel.raycast(aFrom, toTarget, distance).has_value();
    }

    int world::roll(int aMin, int aMax, float aScale)
    {
        auto const value = std::uniform_int_distribution<int>{ aMin, std::max(aMin, aMax) }(iRandom);
        return std::max(1, static_cast<int>(std::round(value * aScale)));
    }

    void world::add_event(event aEvent)
    {
        iEvents.push_back(std::move(aEvent));
        if (iEvents.size() > 64u)
            iEvents.pop_front();
    }

    void world::spawn_hero()
    {
        auto& h = iHero;
        // (at a spawn point in the zone it is in (it died there), if that has any, else in the first zone (where heroes start), 
        // else anywhere)
        auto const all = iLevel.spawn_points();
        auto in_zone = [&](std::optional<std::size_t> aZone)
        {
            std::vector<neogames::scene::spawn_point> result;
            for (auto const& p : all)
                if (aZone && zone_at(p.position) == aZone)
                    result.push_back(p);
            return result;
        };
        auto points = in_zone(iHeroZone);
        if (points.empty())
            points = in_zone(iZones.empty() ? std::optional<std::size_t>{} : std::optional<std::size_t>{ 0u });
        if (points.empty())
            points = all;
        if (!points.empty())
        {
            auto const& p = points[std::uniform_int_distribution<std::size_t>{ 0u, points.size() - 1u }(iRandom)];
            h.feet = p.position;
            h.yaw = p.yaw;
        }
        iHeroZone = zone_at(h.feet);
        h.hp = max_hp(h.cls, h.level);
        h.mp = max_mp(h.cls, h.level);
        h.velocity = vec3{};
        h.moveTo = std::nullopt;
        h.target = std::nullopt;
        h.approach = false;
        iHeroPath.clear();
        iPathGoal = std::nullopt;
        h.cooldowns = {};
        h.globalCooldown = 0.0;
        h.attackIn = 0.0;
        h.combatFor = 0.0;
        h.respawnIn = 0.0;
        iHeroFall = 0.0;
    }

    void world::spawn(monster& aMonster)
    {
        std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
        auto& m = aMonster;
        m.feet = m.home;
        // (somewhere clear in its home)
        for (int attempt = 0; attempt < 12; ++attempt)
        {
            auto const angle = unit(iRandom) * 2.0 * std::numbers::pi;
            auto const distance = std::sqrt(unit(iRandom)) * m.homeRadius;
            vec3 const at = m.home + vec3{ std::cos(angle) * distance, 0.0, std::sin(angle) * distance };
            neogames::scene::box const body{ at - vec3{ m.def->radius, 0.0, m.def->radius }, at + vec3{ m.def->radius, m.def->height, m.def->radius }, {} };
            // (and not in another living monster)
            bool const taken = std::any_of(iMonsters.begin(), iMonsters.end(), [&](monster const& aOther)
            {
                return &aOther != &m && aOther.alive() && flat_distance(aOther.feet, at) < aOther.def->radius + m.def->radius;
            });
            if (iLevel.clear(body) && !in_safe_zone(at) && !taken)
            {
                m.feet = at;
                break;
            }
        }
        m.yaw = unit(iRandom) * 2.0 * std::numbers::pi;
        m.hp = m.maxHp;
        m.state = monster_state::Idle;
        m.path.clear();
        m.repathIn = 0.0;
        m.idleFor = 1.0 + unit(iRandom) * 4.0;
        m.wanderTo = std::nullopt;
        m.attackIn = 0.0;
        m.stunFor = 0.0;
        m.slowFor = 0.0;
        m.slowFactor = 1.0;
        m.fall = 0.0;
        m.respawnIn = 0.0;
    }

    void world::step(scalar aDelta)
    {
        step(aDelta, input{});
    }

    void world::step(scalar aDelta, input const& aInput)
    {
        for (auto& e : iEvents)
            e.age += aDelta;
        while (!iEvents.empty() && iEvents.front().age > EventLife)
            iEvents.pop_front();

        auto& h = iHero;
        for (auto& c : h.cooldowns)
            c = std::max(c - aDelta, 0.0);
        h.globalCooldown = std::max(h.globalCooldown - aDelta, 0.0);
        h.attackIn = std::max(h.attackIn - aDelta, 0.0);
        h.combatFor = std::max(h.combatFor - aDelta, 0.0);
        if (h.target && (*h.target >= iMonsters.size() || !iMonsters[*h.target].alive()))
            h.target = std::nullopt;

        if (!h.alive())
        {
            h.respawnIn -= aDelta;
            if (h.respawnIn <= 0.0)
                spawn_hero();
        }
        else
        {
            if (aInput.select)
            {
                auto const& wanted = *aInput.select;
                h.target = (wanted && *wanted < iMonsters.size() && iMonsters[*wanted].alive()) ? wanted : std::nullopt;
                h.approach = h.target.has_value();
                if (h.approach)
                    h.moveTo = std::nullopt;
            }
            if (aInput.ability)
            {
                auto const reason = cannot_use(*aInput.ability, aInput.cursor);
                if (reason.empty())
                    use(*aInput.ability, aInput.cursor);
                else
                    add_event(event{ event::kind::Message, h.feet, h.feet, 0, visual::Slash, true, reason });
            }
            move_hero(aDelta, aInput);
            hero_combat(aDelta, aInput);
            // (regeneration: quicker out of combat)
            h.regenAccumulator += aDelta;
            if (h.regenAccumulator >= 1.0)
            {
                h.regenAccumulator -= 1.0;
                bool const resting = h.combatFor <= 0.0;
                h.hp = std::min(max_hp(h.cls, h.level), h.hp + (resting ? std::max(1, max_hp(h.cls, h.level) * 3 / 100) : 0));
                h.mp = std::min(max_mp(h.cls, h.level), h.mp + (resting ? 4 : 1));
            }
        }

        for (auto& m : iMonsters)
            think(m, aDelta);

        // walking into another zone
        if (h.alive())
            if (auto const now = zone_at(h.feet); now != iHeroZone)
            {
                iHeroZone = now;
                if (now)
                    add_event(event{ event::kind::Message, h.feet, h.feet, 0, visual::Slash, true, "Entering " + iZones[*now].name });
            }
    }

    void world::walk(vec3& aFeet, bool& aGrounded, scalar& aFall, vec3 aWish, scalar aSpeed, scalar aRadius, scalar aHeight, scalar aDelta, bool aAvoidSafeZones)
    {
        aFall += Gravity * aDelta;
        vec3 delta{ aWish.x * aSpeed * aDelta, -aFall * aDelta, aWish.z * aSpeed * aDelta };
        bool grounded = false;
        auto const from = aFeet;
        auto to = iLevel.move(aFeet, delta, aRadius, aHeight, StepHeight, grounded);
        if (aAvoidSafeZones && in_safe_zone(to) && !in_safe_zone(from))
        {
            // (monsters stay out)
            to = iLevel.move(aFeet, vec3{ 0.0, delta.y, 0.0 }, aRadius, aHeight, StepHeight, grounded);
        }
        // (bodies don't overlap: pushed out of the hero, or a living monster, it's in (side by side and their heights 
        // overlapping), through the level, which still blocks it)
        auto const separate = [&](vec3 const& aOther, scalar aOtherRadius, scalar aOtherHeight)
        {
            if (aOther.y >= to.y + aHeight || to.y >= aOther.y + aOtherHeight)
                return;
            vec3 apart{ to.x - aOther.x, 0.0, to.z - aOther.z };
            auto const distance = apart.magnitude();
            auto const minimum = aRadius + aOtherRadius;
            if (distance >= minimum)
                return;
            apart = distance < 1e-6 ? vec3{ 1.0, 0.0, 0.0 } : apart / distance;
            bool pushedGrounded = false;
            auto const pushed = iLevel.move(to, apart * (minimum - distance), aRadius, aHeight, StepHeight, pushedGrounded);
            if (!aAvoidSafeZones || !in_safe_zone(pushed) || in_safe_zone(from))
                to = pushed;
        };
        if (&aFeet != &iHero.feet && iHero.alive())
            separate(iHero.feet, HeroRadius, HeroHeight);
        for (auto const& other : iMonsters)
            if (&aFeet != &other.feet && other.alive())
                separate(other.feet, other.def->radius, other.def->height);
        aFeet = to;
        aGrounded = grounded;
        if (grounded)
            aFall = 0.0;
    }

    void world::move_hero(scalar aDelta, input const& aInput)
    {
        auto& h = iHero;
        auto const& cls = class_info(h.cls);
        vec3 wish{ aInput.wish.x, 0.0, aInput.wish.z };
        if (wish.magnitude() > 0.0)
        {
            wish = wish.normalized();
            h.moveTo = std::nullopt;
            h.approach = false;
        }
        else if (aInput.moveTo)
        {
            h.moveTo = aInput.moveTo;
            h.approach = false;
        }
        if (wish.magnitude() == 0.0 && h.approach && h.target)
        {
            // (into range of its target)
            auto const& t = iMonsters[*h.target];
            if (flat_distance(h.feet, t.feet) > cls.attackRange + t.def->radius + HeroRadius - 0.1 ||
                !line_of_sight(h.feet + vec3{ 0.0, 1.2, 0.0 }, t.feet + vec3{ 0.0, t.def->height * 0.6, 0.0 }))
                wish = hero_way_to(t.feet, aDelta);
            else
                h.approach = false;
        }
        else if (wish.magnitude() == 0.0 && h.moveTo)
        {
            if (flat_distance(h.feet, *h.moveTo) < 0.15)
                h.moveTo = std::nullopt;
            else
            {
                wish = hero_way_to(*h.moveTo, aDelta);
                wish = wish * std::min(1.0, flat_distance(h.feet, iHeroPath.empty() ? *h.moveTo : iHeroPath.front()) / (cls.speed * aDelta));
            }
        }
        if (!h.moveTo && !h.approach)
        {
            iHeroPath.clear();
            iPathGoal = std::nullopt;
        }
        if (wish.magnitude() > 0.0)
            h.yaw = std::atan2(-wish.x, -wish.z);
        auto const before = h.feet;
        walk(h.feet, h.grounded, iHeroFall, wish, cls.speed, HeroRadius, HeroHeight, aDelta, false);
        if (aDelta > 0.0)
            h.velocity = (h.feet - before) / aDelta;
        // (walking into something: give up walking to a point)
        if (h.moveTo && iHeroPath.empty() && wish.magnitude() > 0.0 && flat_distance(before, h.feet) < cls.speed * aDelta * 0.1)
            h.moveTo = std::nullopt;
        if (h.feet.y < iLevel.bounds().min.y - 20.0)
            spawn_hero();
    }

    vec3 world::hero_way_to(vec3 const& aGoal, scalar aDelta)
    {
        auto& h = iHero;
        iRepathIn -= aDelta;
        bool const goalMoved = !iPathGoal || flat_distance(*iPathGoal, aGoal) > 0.5;
        if (iNavigation && (goalMoved || iRepathIn <= 0.0 || iHeroPath.empty()))
        {
            iRepathIn = 0.5;
            iPathGoal = aGoal;
            iHeroPath.clear();
            if (auto path = iNavigation->path(h.feet, aGoal))
                iHeroPath = std::move(*path);
        }
        while (iHeroPath.size() > 1u && flat_distance(h.feet, iHeroPath.front()) < 0.3)
            iHeroPath.erase(iHeroPath.begin());
        auto const next = iHeroPath.empty() ? aGoal : iHeroPath.front();
        vec3 const toward{ next.x - h.feet.x, 0.0, next.z - h.feet.z };
        return toward.magnitude() > 1e-6 ? toward.normalized() : vec3{};
    }

    vec3 world::monster_way_to(monster& aMonster, vec3 const& aGoal, bool aDirect, scalar aDelta)
    {
        auto& m = aMonster;
        if (aDirect || !iNavigation)
        {
            // (a way is found as soon as it's needed again)
            m.path.clear();
            m.repathIn = 0.0;
        }
        else
        {
            m.repathIn -= aDelta;
            if (m.repathIn <= 0.0)
            {
                m.repathIn = 0.5;
                m.path.clear();
                if (auto path = iNavigation->path(m.feet, aGoal))
                    m.path = std::move(*path);
            }
            while (m.path.size() > 1u && flat_distance(m.feet, m.path.front()) < 0.3)
                m.path.erase(m.path.begin());
        }
        auto const next = m.path.empty() ? aGoal : m.path.front();
        vec3 const toward{ next.x - m.feet.x, 0.0, next.z - m.feet.z };
        return toward.magnitude() > 1e-6 ? toward.normalized() : vec3{};
    }

    void world::hero_combat(scalar, input const&)
    {
        auto& h = iHero;
        if (!h.target)
            return;
        auto const& cls = class_info(h.cls);
        auto& t = iMonsters[*h.target];
        auto const distance = flat_distance(h.feet, t.feet);
        if (distance > cls.attackRange + t.def->radius + HeroRadius)
            return;
        // (facing it, unless walking somewhere)
        if (!h.moveTo)
            h.yaw = std::atan2(-(t.feet.x - h.feet.x), -(t.feet.z - h.feet.z));
        if (h.attackIn > 0.0 || in_safe_zone(h.feet))
            return;
        // (not through walls)
        if (!line_of_sight(h.feet + vec3{ 0.0, 1.2, 0.0 }, t.feet + vec3{ 0.0, t.def->height * 0.6, 0.0 }))
            return;
        h.attackIn = cls.attackInterval;
        h.combatFor = CombatTime;
        add_event(event{ event::kind::Effect, h.feet + vec3{ 0.0, 1.2, 0.0 }, t.feet + vec3{ 0.0, t.def->height * 0.6, 0.0 }, 0, cls.attack });
        damage_monster(*h.target, roll(cls.attackMin, cls.attackMax, level_scale(h.level)), cls.attack, h.feet);
    }

    std::string world::cannot_use(std::size_t aAbility, std::optional<vec3> const& aCursor) const
    {
        auto const& h = iHero;
        if (aAbility >= 4u)
            return "No such ability";
        if (!h.alive())
            return "You are dead";
        auto const& a = class_info(h.cls).abilities[aAbility];
        if (h.cooldowns[aAbility] > 0.0 || h.globalCooldown > 0.0)
            return "Not ready yet";
        if (h.mp < a.manaCost)
            return "Not enough mana";
        bool const offensive = a.minDamage > 0 || a.stun > 0.0 || a.slow > 0.0;
        if (offensive && in_safe_zone(h.feet))
            return "Not here";
        switch (a.target)
        {
        case ability_target::Enemy:
            if (!h.target)
                return "No target";
            if (flat_distance(h.feet, iMonsters[*h.target].feet) > a.range + iMonsters[*h.target].def->radius + HeroRadius)
                return "Out of range";
            if (!line_of_sight(h.feet + vec3{ 0.0, 1.2, 0.0 }, iMonsters[*h.target].feet + vec3{ 0.0, iMonsters[*h.target].def->height * 0.6, 0.0 }))
                return "Not in line of sight";
            break;
        case ability_target::Point:
            if (!aCursor)
                return "Point at the ground";
            if (flat_distance(h.feet, *aCursor) > a.range)
                return "Out of range";
            break;
        case ability_target::Direction:
            if (!aCursor)
                return "Point at the ground";
            break;
        default:
            break;
        }
        return {};
    }

    std::vector<std::size_t> world::monsters_within(vec3 const& aCentre, scalar aRadius) const
    {
        std::vector<std::size_t> result;
        for (std::size_t i = 0u; i < iMonsters.size(); ++i)
            if (iMonsters[i].alive() && flat_distance(iMonsters[i].feet, aCentre) <= aRadius + iMonsters[i].def->radius)
                result.push_back(i);
        return result;
    }

    void world::use(std::size_t aAbility, std::optional<vec3> const& aCursor)
    {
        auto& h = iHero;
        auto const& a = class_info(h.cls).abilities[aAbility];
        auto const scale = level_scale(h.level);
        h.mp -= a.manaCost;
        h.cooldowns[aAbility] = a.cooldown;
        h.globalCooldown = GlobalCooldown;
        auto hit = [&](std::size_t aMonster, vec3 const& aFrom)
        {
            auto& m = iMonsters[aMonster];
            if (a.stun > 0.0)
                m.stunFor = std::max(m.stunFor, static_cast<scalar>(a.stun));
            if (a.slow > 0.0)
            {
                m.slowFor = std::max(m.slowFor, static_cast<scalar>(a.slow));
                m.slowFactor = a.slowFactor;
            }
            if (a.maxDamage > 0)
                damage_monster(aMonster, roll(a.minDamage, a.maxDamage, scale), a.effect, aFrom);
            else if (m.state != monster_state::Chase)
                m.state = monster_state::Chase;
        };
        bool const offensive = a.minDamage > 0 || a.stun > 0.0 || a.slow > 0.0;
        if (offensive)
            h.combatFor = CombatTime;
        auto const chest = h.feet + vec3{ 0.0, 1.2, 0.0 };
        switch (a.target)
        {
        case ability_target::Enemy:
            {
                auto const target = *h.target;
                auto const& t = iMonsters[target];
                if (a.dashToTarget)
                {
                    // (to beside it)
                    vec3 const toward{ t.feet.x - h.feet.x, 0.0, t.feet.z - h.feet.z };
                    auto const gap = std::max(toward.magnitude() - (t.def->radius + HeroRadius + 0.2), 0.0);
                    if (toward.magnitude() > 0.0)
                    {
                        bool grounded = false;
                        auto const from = h.feet;
                        h.feet = iLevel.move(h.feet, toward.normalized() * gap, HeroRadius, HeroHeight, StepHeight, grounded);
                        add_event(event{ event::kind::Effect, from + vec3{ 0.0, 1.0, 0.0 }, h.feet + vec3{ 0.0, 1.0, 0.0 }, 0, a.effect });
                    }
                }
                auto const tip = t.feet + vec3{ 0.0, t.def->height * 0.6, 0.0 };
                add_event(event{ event::kind::Effect, chest, tip, 0, a.effect });
                hit(target, h.feet);
                if (a.radius > 0.0)
                    for (auto other : monsters_within(iMonsters[target].feet, a.radius))
                        if (other != target)
                            hit(other, h.feet);
                h.yaw = std::atan2(-(t.feet.x - h.feet.x), -(t.feet.z - h.feet.z));
            }
            break;
        case ability_target::Self:
        case ability_target::FriendlyOrSelf:
            add_event(event{ event::kind::Effect, h.feet, h.feet, 0, a.effect, true });
            if (a.heal > 0)
                heal_hero(static_cast<int>(std::round(a.heal * scale)));
            if (a.radius > 0.0)
                for (auto m : monsters_within(h.feet, a.radius))
                    hit(m, h.feet);
            break;
        case ability_target::Point:
            add_event(event{ event::kind::Effect, chest, *aCursor, 0, a.effect });
            for (auto m : monsters_within(*aCursor, a.radius))
                hit(m, *aCursor);
            break;
        case ability_target::Direction:
            {
                vec3 toward{ aCursor->x - h.feet.x, 0.0, aCursor->z - h.feet.z };
                auto const distance = std::min(toward.magnitude(), static_cast<scalar>(a.range));
                if (distance > 0.0)
                {
                    bool grounded = false;
                    auto const from = h.feet;
                    h.feet = iLevel.move(h.feet, toward.normalized() * distance, HeroRadius, HeroHeight, StepHeight, grounded);
                    h.moveTo = std::nullopt;
                    h.yaw = std::atan2(-toward.x, -toward.z);
                    add_event(event{ event::kind::Effect, from + vec3{ 0.0, 1.0, 0.0 }, h.feet + vec3{ 0.0, 1.0, 0.0 }, 0, a.effect });
                }
            }
            break;
        }
    }

    void world::damage_monster(std::size_t aMonster, int aAmount, visual, vec3 const&)
    {
        auto& m = iMonsters[aMonster];
        if (!m.alive())
            return;
        m.hp -= aAmount;
        add_event(event{ event::kind::Damage, m.feet + vec3{ 0.0, m.def->height + 0.3, 0.0 }, m.feet, aAmount });
        if (m.hp > 0)
        {
            if (m.state != monster_state::Return)
                m.state = monster_state::Chase;
            return;
        }
        // killed: experience (less for monsters well below the hero's level)
        m.hp = 0;
        m.respawnIn = m.respawnDelay;
        ++iKills;
        auto& h = iHero;
        if (h.target == aMonster)
            h.target = std::nullopt;
        auto const difference = h.level - m.level;
        auto const xp = static_cast<int>(std::round(m.def->xp * level_scale(m.level) * std::clamp(1.0 - 0.2 * std::max(difference - 1, 0), 0.1, 1.0)));
        h.xp += xp;
        add_event(event{ event::kind::Message, m.feet, m.feet, xp, visual::Slash, false, "+" + std::to_string(xp) + " xp" });
        while (xp_to_next(h.level) > 0 && h.xp >= xp_to_next(h.level))
        {
            h.xp -= xp_to_next(h.level);
            ++h.level;
            h.hp = max_hp(h.cls, h.level);
            h.mp = max_mp(h.cls, h.level);
            add_event(event{ event::kind::Message, h.feet, h.feet, h.level, visual::Heal, true, "Level " + std::to_string(h.level) + "!" });
        }
        if (h.level >= MaxLevel)
            h.xp = 0;
    }

    void world::damage_hero(int aAmount, monster const& aFrom)
    {
        auto& h = iHero;
        if (!h.alive() || in_safe_zone(h.feet))
            return;
        h.hp -= aAmount;
        h.combatFor = CombatTime;
        add_event(event{ event::kind::Damage, h.feet + vec3{ 0.0, HeroHeight + 0.3, 0.0 }, aFrom.feet, aAmount, aFrom.def->attack, true });
        if (h.hp > 0)
            return;
        h.hp = 0;
        h.respawnIn = RespawnDelay;
        h.target = std::nullopt;
        h.moveTo = std::nullopt;
        add_event(event{ event::kind::Message, h.feet, h.feet, 0, visual::Slash, true, "You have died" });
        for (auto& m : iMonsters)
            if (m.state == monster_state::Chase)
                m.state = monster_state::Return;
    }

    void world::heal_hero(int aAmount)
    {
        auto& h = iHero;
        auto const before = h.hp;
        h.hp = std::min(max_hp(h.cls, h.level), h.hp + aAmount);
        add_event(event{ event::kind::Heal, h.feet + vec3{ 0.0, HeroHeight + 0.3, 0.0 }, h.feet, h.hp - before, visual::Heal, true });
    }

    void world::think(monster& aMonster, scalar aDelta)
    {
        auto& m = aMonster;
        if (!m.alive())
        {
            m.respawnIn -= aDelta;
            if (m.respawnIn <= 0.0)
                spawn(m);
            return;
        }
        m.attackIn = std::max(m.attackIn - aDelta, 0.0);
        m.slowFor = std::max(m.slowFor - aDelta, 0.0);
        auto const speedFactor = m.slowFor > 0.0 ? m.slowFactor : 1.0;
        if (m.stunFor > 0.0)
        {
            m.stunFor -= aDelta;
            walk(m.feet, m.grounded, m.fall, vec3{}, 0.0, m.def->radius, m.def->height, aDelta, true);
            return;
        }
        std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
        auto const& h = iHero;
        bool const heroFair = h.alive() && !in_safe_zone(h.feet);
        auto const fromHome = flat_distance(m.feet, m.home);
        auto const toHero = flat_distance(m.feet, h.feet);
        vec3 wish{};
        scalar speed = m.def->speed * speedFactor;
        switch (m.state)
        {
        case monster_state::Idle:
        case monster_state::Wander:
            // (it notices the hero if it can see it, or hear it (nearer, through walls: a hero standing still, out of combat, is
            // silent))
            if (heroFair && toHero < m.def->aggroRadius && ((toHero < m.def->aggroRadius * HearingFactor &&
                (std::hypot(h.velocity.x, h.velocity.z) > QuietSpeed || h.combatFor > 0.0)) ||
                line_of_sight(m.feet + vec3{ 0.0, m.def->height * 0.6, 0.0 }, h.feet + vec3{ 0.0, 1.2, 0.0 })))
            {
                m.state = monster_state::Chase;
                break;
            }
            if (m.state == monster_state::Idle)
            {
                m.idleFor -= aDelta;
                if (m.idleFor <= 0.0)
                {
                    auto const angle = unit(iRandom) * 2.0 * std::numbers::pi;
                    auto const distance = std::sqrt(unit(iRandom)) * m.homeRadius;
                    m.wanderTo = m.home + vec3{ std::cos(angle) * distance, 0.0, std::sin(angle) * distance };
                    m.state = monster_state::Wander;
                }
            }
            else if (m.wanderTo)
            {
                vec3 const toward{ m.wanderTo->x - m.feet.x, 0.0, m.wanderTo->z - m.feet.z };
                if (toward.magnitude() < 0.3)
                {
                    m.state = monster_state::Idle;
                    m.idleFor = 3.0 + unit(iRandom) * 5.0;
                }
                else
                {
                    wish = toward.normalized();
                    speed *= 0.4;
                }
            }
            break;
        case monster_state::Chase:
            if (!heroFair || fromHome > m.def->leashRadius + m.homeRadius)
            {
                m.state = monster_state::Return;
                break;
            }
            {
                auto const reach = m.def->attackRange + m.def->radius + HeroRadius;
                // (it attacks only what it can see: out of sight, it goes round what is in the way)
                auto const from = m.feet + vec3{ 0.0, m.def->height * 0.6, 0.0 };
                auto const at = h.feet + vec3{ 0.0, 1.2, 0.0 };
                bool const sees = line_of_sight(from, at);
                if (toHero > reach * 0.9 || !sees)
                    wish = monster_way_to(m, h.feet, sees, aDelta);
                else if (m.attackIn <= 0.0)
                {
                    m.attackIn = m.def->attackInterval;
                    add_event(event{ event::kind::Effect, from, at, 0, m.def->attack, true });
                    damage_hero(roll(m.def->minDamage, m.def->maxDamage, level_scale(m.level)), m);
                }
                if (sees || wish.magnitude() == 0.0)
                    m.yaw = std::atan2(-(h.feet.x - m.feet.x), -(h.feet.z - m.feet.z));
                else
                    m.yaw = std::atan2(-wish.x, -wish.z);
            }
            break;
        case monster_state::Return:
            {
                // (evading: back home, healed)
                vec3 const toward{ m.home.x - m.feet.x, 0.0, m.home.z - m.feet.z };
                m.hp = std::min(m.maxHp, m.hp + std::max(1, static_cast<int>(m.maxHp * aDelta)));
                if (toward.magnitude() < 1.0)
                {
                    m.state = monster_state::Idle;
                    m.idleFor = 2.0;
                    m.hp = m.maxHp;
                }
                else
                {
                    wish = toward.normalized();
                    speed *= 1.3;
                }
            }
            break;
        }
        if (wish.magnitude() > 0.0 && m.state != monster_state::Chase)
            m.yaw = std::atan2(-wish.x, -wish.z);
        auto const before = m.feet;
        walk(m.feet, m.grounded, m.fall, wish, speed, m.def->radius, m.def->height, aDelta, true);
        // (wandering into something: stop)
        if (m.state == monster_state::Wander && wish.magnitude() > 0.0 && flat_distance(before, m.feet) < speed * aDelta * 0.1)
        {
            m.state = monster_state::Idle;
            m.idleFor = 1.0 + unit(iRandom) * 2.0;
        }
        // (pushed somewhere it can't get back from: home)
        if (m.feet.y < iLevel.bounds().min.y - 20.0)
            spawn(m);
    }
}
