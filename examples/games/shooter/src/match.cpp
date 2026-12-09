/*
neogfx C++ App/Game Engine - Examples - Games - Shooter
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

#include <shooter/match.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include <neogfx/game/scene_components.hpp>

namespace shooter
{
    namespace
    {
        constexpr scalar StepHeight = 0.4;
        constexpr scalar Gravity = 20.0;
        constexpr scalar JumpSpeed = 6.5;
        constexpr scalar WalkSpeed = 5.0;
        constexpr scalar RunSpeed = 7.5;
        constexpr scalar BotSpeed = 4.8;
        constexpr scalar WeaponRange = 200.0;
        constexpr scalar SightRange = 50.0;
        constexpr int BodyDamage = 20;
        constexpr int HeadDamage = 50;

        scalar wrap_angle(scalar aAngle)
        {
            aAngle = std::fmod(aAngle + std::numbers::pi, 2.0 * std::numbers::pi);
            if (aAngle < 0.0)
                aAngle += 2.0 * std::numbers::pi;
            return aAngle - std::numbers::pi;
        }

        scalar turn_towards(scalar aFrom, scalar aTo, scalar aMaximum)
        {
            return aFrom + std::clamp(wrap_angle(aTo - aFrom), -aMaximum, aMaximum);
        }
    }

    match::match(neogames::scene::level const& aLevel, bool aPlayer, int aRedBots, int aBlueBots, std::uint32_t aSeed) :
        iLevel{ aLevel }, iHasPlayer{ aPlayer }, iRandom{ aSeed }
    {
        // the rules: the level's game_mode (on a root node)
        auto const& model = iLevel.model();
        if (model.active_scene() != neogfx::scene_graph::invalid_index)
            for (auto root : model.scene(model.active_scene()).nodes())
                if (auto mode = neogfx::game::find_scene_component(model.node(root), "game_mode"))
                {
                    iScoreLimit = static_cast<int>(mode->number("score_limit", iScoreLimit));
                    iTimeLimit = mode->number("time_limit", iTimeLimit);
                }
        auto add = [&](std::string const& aName, std::string const& aTeam, bool aBot)
        {
            fighter f;
            f.name = aName;
            f.team = aTeam;
            f.bot = aBot;
            iFighters.push_back(f);
        };
        if (iHasPlayer)
            add("You", "red", false);
        for (int i = 1; i <= aRedBots; ++i)
            add("Red " + std::to_string(i), "red", true);
        for (int i = 1; i <= aBlueBots; ++i)
            add("Blue " + std::to_string(i), "blue", true);
        new_match();
    }

    void match::new_match()
    {
        iRedScore = 0;
        iBlueScore = 0;
        iMatchTime = 0.0;
        iMatchOverFor = 0.0;
        iWinner.clear();
        iKillFeed.clear();
        iTracers.clear();
        for (auto& f : iFighters)
        {
            f.kills = 0;
            f.deaths = 0;
            f.respawnIn = 0.0;
        }
        for (auto& f : iFighters)
            spawn(f);
    }

    vec3 match::facing(scalar aYaw, scalar aPitch)
    {
        return vec3{ -std::sin(aYaw) * std::cos(aPitch), std::sin(aPitch), -std::cos(aYaw) * std::cos(aPitch) };
    }

    void match::step(scalar aDelta)
    {
        step(aDelta, input{});
    }

    void match::step(scalar aDelta, input const& aPlayer)
    {
        iPlayerHits = 0;
        iPlayerHurt = 0;
        for (auto& t : iTracers)
            t.ttl -= aDelta;
        while (!iTracers.empty() && iTracers.front().ttl <= 0.0)
            iTracers.pop_front();
        for (auto& k : iKillFeed)
            k.second -= aDelta;
        while (!iKillFeed.empty() && iKillFeed.front().second <= 0.0)
            iKillFeed.pop_front();
        if (iMatchOverFor > 0.0)
        {
            iMatchOverFor -= aDelta;
            if (iMatchOverFor <= 0.0)
                new_match();
            return;
        }
        iMatchTime += aDelta;
        if (iMatchTime >= iTimeLimit)
        {
            end(iRedScore > iBlueScore ? "RED WINS" : iBlueScore > iRedScore ? "BLUE WINS" : "DRAW");
            return;
        }
        for (auto& f : iFighters)
            f.fireCooldown = std::max(f.fireCooldown - aDelta, 0.0);
        for (std::size_t i = 0u; i < iFighters.size(); ++i)
        {
            auto& f = iFighters[i];
            if (f.bot)
            {
                think(i, aDelta);
                continue;
            }
            if (!f.alive())
            {
                f.respawnIn -= aDelta;
                if (f.respawnIn <= 0.0)
                    spawn(f);
                continue;
            }
            f.yaw = aPlayer.yaw;
            f.pitch = std::clamp(aPlayer.pitch, -1.45, 1.45);
            auto wish = vec3{ aPlayer.wish.x, 0.0, aPlayer.wish.z };
            if (wish.magnitude() > 1.0)
                wish = wish.normalized();
            move(f, wish, aPlayer.jump, aPlayer.run ? RunSpeed : WalkSpeed, aDelta);
            if (aPlayer.fire && f.fireCooldown <= 0.0)
                fire(i, facing(f.yaw, f.pitch));
        }
    }

    void match::spawn(fighter& aFighter)
    {
        // the team's spawn point furthest from the nearest living enemy (give or take a little, so that it isn't always the same one),
        // and not one someone is standing on
        std::optional<neogames::scene::spawn_point> best;
        scalar bestDistance = -1e9;
        for (auto const& p : iLevel.spawn_points(aFighter.team))
        {
            scalar nearest = 1e6;
            bool occupied = false;
            for (auto const& other : iFighters)
                if (&other != &aFighter && other.alive())
                {
                    if (other.team != aFighter.team)
                        nearest = std::min(nearest, (other.feet - p.position).magnitude());
                    if (std::hypot(other.feet.x - p.position.x, other.feet.z - p.position.z) < 2.0 * Radius + 0.25 && std::abs(other.feet.y - p.position.y) < Height)
                        occupied = true;
                }
            nearest += std::uniform_real_distribution<scalar>{ 0.0, 3.0 }(iRandom);
            if (occupied)
                nearest -= 1e7;
            if (nearest > bestDistance)
            {
                bestDistance = nearest;
                best = p;
            }
        }
        aFighter.feet = best ? best->position : vec3{ 0.0, 1.0, 0.0 };
        aFighter.yaw = best ? best->yaw : 0.0;
        aFighter.pitch = 0.0;
        aFighter.velocity = vec3{};
        aFighter.grounded = false;
        aFighter.health = 100;
        aFighter.respawnIn = 0.0;
        aFighter.fireCooldown = 0.5;
        aFighter.goal = std::nullopt;
        aFighter.enemy = std::nullopt;
        aFighter.lastProgressAt = aFighter.feet;
        aFighter.stuckFor = 0.0;
    }

    void match::move(fighter& aFighter, vec3 const& aWish, bool aJump, scalar aSpeed, scalar aDelta)
    {
        auto& v = aFighter.velocity;
        vec3 const target{ aWish.x * aSpeed, 0.0, aWish.z * aSpeed };
        if (aFighter.grounded)
        {
            v.x = target.x;
            v.z = target.z;
            if (aJump)
                v.y = JumpSpeed;
        }
        else
        {
            // (some control in the air)
            auto const control = std::min(2.0 * aDelta, 1.0);
            v.x += (target.x - v.x) * control;
            v.z += (target.z - v.z) * control;
        }
        v.y -= Gravity * aDelta;
        bool grounded = false;
        auto const from = aFighter.feet;
        aFighter.feet = iLevel.move(aFighter.feet, v * aDelta, Radius, Height, StepHeight, grounded);
        aFighter.grounded = grounded;
        // (fighters don't overlap: pushed out of any living one it's in (its feet and head within the other's), through the level,
        // which still blocks it)
        for (auto const& other : iFighters)
        {
            if (&other == &aFighter || !other.alive() || std::abs(other.feet.y - aFighter.feet.y) >= Height)
                continue;
            vec3 apart{ aFighter.feet.x - other.feet.x, 0.0, aFighter.feet.z - other.feet.z };
            auto const distance = apart.magnitude();
            if (distance >= 2.0 * Radius)
                continue;
            // (on top of each other: out to its right)
            if (distance < 1e-6)
                apart = vec3{ std::cos(aFighter.yaw), 0.0, -std::sin(aFighter.yaw) };
            else
                apart = apart / distance;
            bool pushedGrounded = false;
            aFighter.feet = iLevel.move(aFighter.feet, apart * (2.0 * Radius - distance), Radius, Height, StepHeight, pushedGrounded);
        }
        if (grounded && v.y < 0.0)
            v.y = 0.0;
        if (v.y > 0.0 && aFighter.feet.y - from.y < v.y * aDelta * 0.5)
            v.y = 0.0; // (a ceiling)
        // (out of the level: back to a spawn point)
        if (aFighter.feet.y < iLevel.bounds().min.y - 20.0)
            spawn(aFighter);
    }

    void match::think(std::size_t aBot, scalar aDelta)
    {
        auto& bot = iFighters[aBot];
        if (!bot.alive())
        {
            bot.respawnIn -= aDelta;
            if (bot.respawnIn <= 0.0)
                spawn(bot);
            return;
        }
        std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
        // (what it sees: the nearest enemy in sight, looked for a few times a second)
        bot.thinkIn -= aDelta;
        if (bot.thinkIn <= 0.0)
        {
            bot.thinkIn = 0.2 + unit(iRandom) * 0.15;
            std::optional<std::size_t> nearest;
            scalar nearestDistance = SightRange;
            for (std::size_t i = 0u; i < iFighters.size(); ++i)
            {
                auto const& other = iFighters[i];
                if (i == aBot || !other.alive() || other.team == bot.team)
                    continue;
                auto const distance = (other.feet - bot.feet).magnitude();
                if (distance < nearestDistance && can_see(bot, other))
                {
                    nearest = i;
                    nearestDistance = distance;
                }
            }
            if (nearest != bot.enemy)
                bot.reaction = 0.35 + unit(iRandom) * 0.35;
            bot.enemy = nearest;
            if (unit(iRandom) < 0.15)
                bot.strafe = -bot.strafe;
        }
        bot.reaction = std::max(bot.reaction - aDelta, 0.0);
        if (bot.enemy && !iFighters[*bot.enemy].alive())
            bot.enemy = std::nullopt;
        vec3 wish{};
        bool jump = false;
        if (bot.enemy)
        {
            // fight: face the enemy, strafe, close in (or back off), fire when on target
            auto const& enemy = iFighters[*bot.enemy];
            auto const toTarget = (enemy.eye() - vec3{ 0.0, 0.35, 0.0 }) - bot.eye();
            auto const flat = std::hypot(toTarget.x, toTarget.z);
            auto const wantedYaw = std::atan2(-toTarget.x, -toTarget.z);
            auto const wantedPitch = std::atan2(toTarget.y, flat);
            bot.yaw = turn_towards(bot.yaw, wantedYaw, 4.0 * aDelta);
            bot.pitch = turn_towards(bot.pitch, wantedPitch, 3.0 * aDelta);
            auto const forward = facing(bot.yaw);
            vec3 const right{ -forward.z, 0.0, forward.x };
            wish = right * bot.strafe;
            if (flat > 18.0)
                wish += forward;
            else if (flat < 6.0)
                wish -= forward;
            auto const error = std::abs(wrap_angle(wantedYaw - bot.yaw)) + std::abs(wantedPitch - bot.pitch);
            if (bot.reaction <= 0.0 && error < 0.12 && bot.fireCooldown <= 0.0)
            {
                // (less accurate further away)
                std::normal_distribution<scalar> jitter{ 0.0, 0.02 + flat * 0.0012 };
                auto const direction = facing(bot.yaw, bot.pitch) + vec3{ jitter(iRandom), jitter(iRandom), jitter(iRandom) };
                fire(aBot, direction.normalized());
                bot.fireCooldown += 0.1;
            }
        }
        else
        {
            // roam: towards a goal (an enemy spawn point, or somewhere near any spawn point); another when it's reached
            if (!bot.goal || std::hypot(bot.goal->x - bot.feet.x, bot.goal->z - bot.feet.z) < 2.5)
            {
                auto const all = iLevel.spawn_points();
                auto const enemySpawns = iLevel.spawn_points(bot.team == "red" ? "blue" : "red");
                if (unit(iRandom) < 0.5 && !enemySpawns.empty())
                    bot.goal = enemySpawns[std::uniform_int_distribution<std::size_t>{ 0u, enemySpawns.size() - 1u }(iRandom)].position;
                else if (!all.empty())
                {
                    auto const& base = all[std::uniform_int_distribution<std::size_t>{ 0u, all.size() - 1u }(iRandom)].position;
                    std::uniform_real_distribution<scalar> offset{ -14.0, 14.0 };
                    bot.goal = base + vec3{ offset(iRandom), 0.0, offset(iRandom) };
                }
            }
            if (bot.goal)
            {
                auto const toGoal = *bot.goal - bot.feet;
                bot.yaw = turn_towards(bot.yaw, std::atan2(-toGoal.x, -toGoal.z), 3.0 * aDelta);
                bot.pitch = turn_towards(bot.pitch, 0.0, 2.0 * aDelta);
                wish = facing(bot.yaw);
            }
        }
        // (stuck: jump, and another goal)
        bot.stuckFor += aDelta;
        if ((bot.feet - bot.lastProgressAt).magnitude() > 0.75)
        {
            bot.lastProgressAt = bot.feet;
            bot.stuckFor = 0.0;
        }
        else if (bot.stuckFor > 1.5 && wish.magnitude() > 0.0)
        {
            jump = true;
            bot.goal = std::nullopt;
            bot.strafe = -bot.strafe;
            bot.stuckFor = 0.0;
        }
        if (wish.magnitude() > 0.0)
            wish = wish.normalized();
        move(bot, wish, jump, BotSpeed, aDelta);
    }

    void match::fire(std::size_t aShooter, vec3 const& aDirection)
    {
        auto& shooter = iFighters[aShooter];
        shooter.fireCooldown = shooter.bot ? 0.16 : 0.11;
        auto const origin = shooter.eye();
        auto const levelHit = iLevel.raycast(origin, aDirection, WeaponRange);
        auto const maxDistance = levelHit ? levelHit->distance : WeaponRange;
        bool head = false;
        auto const fighterHit = hit_fighter(origin, aDirection, maxDistance, aShooter, head);
        auto const distance = fighterHit ? fighterHit->first : maxDistance;
        // (drawn from the gun)
        auto const forward = facing(shooter.yaw);
        vec3 const right{ -forward.z, 0.0, forward.x };
        iTracers.push_back(tracer{ origin + right * 0.18 - vec3{ 0.0, 0.25, 0.0 } + aDirection * 0.5, origin + aDirection * distance, shooter.team, 0.07 });
        if (!fighterHit)
            return;
        auto& victim = iFighters[fighterHit->second];
        victim.health -= head ? HeadDamage : BodyDamage;
        if (iHasPlayer && fighterHit->second == 0u)
            ++iPlayerHurt;
        if (iHasPlayer && aShooter == 0u)
            ++iPlayerHits;
        if (victim.bot && !victim.enemy)
        {
            // (it turns to face who shot it)
            victim.enemy = aShooter;
            victim.reaction = 0.4;
        }
        if (victim.health <= 0)
            killed(fighterHit->second, aShooter);
    }

    bool match::can_see(fighter const& aFrom, fighter const& aTo) const
    {
        auto const toTarget = (aTo.eye() - vec3{ 0.0, 0.3, 0.0 }) - aFrom.eye();
        auto const distance = toTarget.magnitude();
        return distance < 1e-6 || !iLevel.raycast(aFrom.eye(), toTarget, distance).has_value();
    }

    std::optional<std::pair<scalar, std::size_t>> match::hit_fighter(vec3 const& aOrigin, vec3 const& aDirection, scalar aMaxDistance, std::size_t aExcept, bool& aHead) const
    {
        std::optional<std::pair<scalar, std::size_t>> nearest;
        auto const& shooter = iFighters[aExcept];
        for (std::size_t i = 0u; i < iFighters.size(); ++i)
        {
            auto const& f = iFighters[i];
            // (no friendly fire)
            if (i == aExcept || !f.alive() || f.team == shooter.team)
                continue;
            vec3 const min{ f.feet.x - Radius, f.feet.y, f.feet.z - Radius };
            vec3 const max{ f.feet.x + Radius, f.feet.y + Height, f.feet.z + Radius };
            scalar tNear = 0.0;
            scalar tFar = aMaxDistance;
            bool missed = false;
            for (std::uint32_t a = 0u; a < 3u && !missed; ++a)
            {
                if (std::abs(aDirection[a]) < 1e-12)
                {
                    missed = aOrigin[a] < min[a] || aOrigin[a] > max[a];
                    continue;
                }
                auto t1 = (min[a] - aOrigin[a]) / aDirection[a];
                auto t2 = (max[a] - aOrigin[a]) / aDirection[a];
                if (t1 > t2)
                    std::swap(t1, t2);
                tNear = std::max(tNear, t1);
                tFar = std::min(tFar, t2);
                missed = tNear > tFar;
            }
            if (missed || (nearest && tNear >= nearest->first))
                continue;
            nearest.emplace(tNear, i);
            aHead = (aOrigin + aDirection * tNear).y > f.feet.y + 1.38;
        }
        return nearest;
    }

    void match::killed(std::size_t aVictim, std::size_t aKiller)
    {
        auto& victim = iFighters[aVictim];
        auto& killer = iFighters[aKiller];
        victim.respawnIn = RespawnDelay;
        victim.health = 0;
        ++victim.deaths;
        ++killer.kills;
        (killer.team == "red" ? iRedScore : iBlueScore) += 1;
        iKillFeed.emplace_back(killer.name + "  >  " + victim.name, 6.0);
        if (iKillFeed.size() > 5u)
            iKillFeed.pop_front();
        if (iRedScore >= iScoreLimit || iBlueScore >= iScoreLimit)
            end(iRedScore > iBlueScore ? "RED WINS" : "BLUE WINS");
    }

    void match::end(std::string const& aWinner)
    {
        iWinner = aWinner;
        iMatchOverFor = 6.0;
        ++iMatchesPlayed;
    }
}
