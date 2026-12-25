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
        constexpr scalar Gravity = 9.81;
        constexpr scalar JumpSpeed = 4.2;           // (about 0.9 m up)
        constexpr scalar GroundTraction = 10.0;     // per second: how quickly feet on the ground reach the speed wanted
        constexpr scalar AirControl = 1.0;          // per second, likewise in the air
        constexpr scalar WalkSpeed = 4.3;
        constexpr scalar SprintSpeed = 6.5;
        constexpr scalar AimSpeed = 2.6;            // moving while aiming down the sights
        constexpr scalar CrouchSpeed = 1.9;
        constexpr scalar CrouchRate = 5.0;          // per second (down or up in a fifth of a second)
        // (how fighters walk: see neogames::scene::walker)
        neogames::scene::walker_traits const Walking{ match::Radius, match::Height, match::CrouchHeight, StepHeight, Gravity, JumpSpeed,
            GroundTraction, AirControl, CrouchRate };
        constexpr scalar SafeFallSpeed = 8.0;       // m/s on landing (a drop of about 3.3 m) before it hurts
        constexpr scalar FallDamage = 14.0;         // health per m/s over that
        constexpr scalar WeaponRange = 200.0;
        constexpr scalar SightRange = 50.0;
        constexpr scalar FireInterval = 0.1;        // 600 rounds a minute
        constexpr scalar HipSpread = 0.012;         // radians, standing still
        constexpr scalar AimedSpread = 0.0015;
        constexpr scalar MovingSpread = 0.04;       // more at a sprint (less when aiming)
        constexpr scalar AirborneSpread = 0.08;
        constexpr scalar BloomPerShot = 0.005;
        constexpr scalar MaxBloom = 0.035;
        constexpr scalar BloomRecovery = 0.08;      // radians per second
        constexpr scalar ResupplyDistance = 3.0;    // from one of the team's spawn points
        constexpr int HeadDamage = 110;
        constexpr int BodyDamage = 34;
        constexpr int LegDamage = 24;
        constexpr scalar FullDamageRange = 25.0;    // then falling off to 70% at 100 m
        constexpr scalar HeadFrom = 0.77;           // of the height hit
        constexpr scalar HeadRadius = 0.14;
        constexpr scalar LegsBelow = 0.45;

        // the weapon's spread now (radians: the standard deviation of a round's deviation from the aim, each way)
        scalar weapon_spread(match::fighter const& aFighter)
        {
            auto const speed = std::hypot(aFighter.velocity.x, aFighter.velocity.z);
            scalar spread = aFighter.aiming ? AimedSpread : HipSpread;
            spread += std::min(speed / SprintSpeed, 1.0) * MovingSpread * (aFighter.aiming ? 0.4 : 1.0);
            if (!aFighter.grounded)
                spread += AirborneSpread;
            spread *= 1.0 - 0.35 * aFighter.crouch;
            return spread + aFighter.bloom;
        }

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

        scalar across(vec3 const& aVector)
        {
            return std::hypot(aVector.x, aVector.z);
        }

        // the floor of a level: its lowest spawn point's height (else the bottom of its bounds)
        scalar floor_of(neogames::scene::level const& aLevel)
        {
            auto const spawns = aLevel.spawn_points();
            if (spawns.empty())
                return aLevel.bounds().min.y;
            scalar lowest = spawns.front().position.y;
            for (auto const& p : spawns)
                lowest = std::min(lowest, p.position.y);
            return lowest;
        }
    }

    match::match(neogames::scene::level const& aLevel, bool aPlayer, int aRedBots, int aBlueBots, std::uint32_t aSeed) :
        iLevel{ aLevel },
        iFloor{ floor_of(aLevel) },
        // (wider than a fighter, so that paths keep off walls and round corners, rotated colliders' boxes' corners too)
        iNavigation{ aLevel, iFloor, Radius + 0.15, Height, StepHeight },
        iHasPlayer{ aPlayer },
        iRandom{ aSeed }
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
            f.plasma = aTeam == "blue";     // (the cyborgs: see arena_view)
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
        iBolts.clear();
        for (auto& f : iFighters)
        {
            f.kills = 0;
            f.deaths = 0;
            f.respawnIn = 0.0;
        }
        for (auto& f : iFighters)
            spawn(f);
    }

    void match::set_player(bool aPlayer)
    {
        if (iFighters.empty())
            return;
        auto& f = iFighters[0];
        iHasPlayer = aPlayer;
        f.bot = !aPlayer;
        if (aPlayer)
            f.name = "You";
        else
            f.name = "Red " + std::to_string(std::count_if(iFighters.begin(), iFighters.end(), [](fighter const& aOther) { return aOther.team == "red"; }));
        f.goal = std::nullopt;
        f.enemy = std::nullopt;
        f.burst = 0;
        f.sprinting = false;
        f.aiming = false;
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
        iPlayerKickYaw = 0.0;
        iPlayerKickPitch = 0.0;
        for (auto& t : iTracers)
            t.ttl -= aDelta;
        while (!iTracers.empty() && iTracers.front().ttl <= 0.0)
            iTracers.pop_front();
        fly(aDelta);
        for (auto& i : iImpacts)
            i.ttl -= aDelta;
        while (!iImpacts.empty() && iImpacts.front().ttl <= 0.0)
            iImpacts.pop_front();
        for (auto& k : iKillFeed)
            k.ttl -= aDelta;
        while (!iKillFeed.empty() && iKillFeed.front().ttl <= 0.0)
            iKillFeed.pop_front();
        if (iMatchOverFor > 0.0)
        {
            // (the match over, everyone comes to a stop where they are (and, in the air, lands))
            for (auto& f : iFighters)
            {
                f.sprinting = false;
                f.aiming = false;
                move(f, vec3{}, false, 0.0, aDelta);
            }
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
                // (the body falls where it is)
                move(f, vec3{}, false, 0.0, aDelta);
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
            stance(f, aPlayer.crouch, aDelta);
            auto const forward = facing(f.yaw);
            f.sprinting = aPlayer.run && !aPlayer.aim && !aPlayer.fire && f.crouch < 0.1 && wish.x * forward.x + wish.z * forward.z > 0.7;
            f.aiming = aPlayer.aim && !f.sprinting;
            weapon(f, aPlayer.reload, aDelta);
            auto const speed = f.sprinting ? SprintSpeed : f.aiming ? AimSpeed : WalkSpeed;
            move(f, wish, aPlayer.jump, speed + (CrouchSpeed - speed) * f.crouch, aDelta);
            if (f.alive() && aPlayer.fire && !f.sprinting && f.fireCooldown <= 0.0 && f.ammo > 0 && f.reloadIn <= 0.0)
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
        aFighter.crouch = 0.0;
        aFighter.sprinting = false;
        aFighter.aiming = false;
        aFighter.health = 100;
        aFighter.respawnIn = 0.0;
        aFighter.fireCooldown = 0.5;
        aFighter.ammo = Magazine;
        aFighter.reserve = MaxReserve;
        aFighter.reloadIn = 0.0;
        aFighter.bloom = 0.0;
        aFighter.spread = weapon_spread(aFighter);
        aFighter.burst = 0;
        aFighter.goal = std::nullopt;
        aFighter.enemy = std::nullopt;
        aFighter.lastSeen = std::nullopt;
        aFighter.path.clear();
        aFighter.waypoint = 0u;
        aFighter.pathTo = std::nullopt;
        aFighter.repathIn = 0.0;
        aFighter.lastProgressAt = aFighter.feet;
        aFighter.stuckFor = 0.0;
    }

    void match::stance(fighter& aFighter, bool aCrouch, scalar aDelta)
    {
        neogames::scene::crouch(iLevel, Walking, aFighter, aCrouch, aDelta);
    }

    void match::weapon(fighter& aFighter, bool aReload, scalar aDelta)
    {
        aFighter.bloom = std::max(aFighter.bloom - BloomRecovery * aDelta, 0.0);
        // (spare rounds topped up at the team's own spawn points)
        if (aFighter.reserve < MaxReserve)
            for (auto const& p : iLevel.spawn_points(aFighter.team))
                if (std::hypot(p.position.x - aFighter.feet.x, p.position.z - aFighter.feet.z) < ResupplyDistance)
                {
                    aFighter.reserve = MaxReserve;
                    break;
                }
        if (aFighter.reloadIn > 0.0)
        {
            aFighter.reloadIn -= aDelta;
            if (aFighter.reloadIn <= 0.0)
            {
                aFighter.reloadIn = 0.0;
                auto const rounds = std::min(Magazine - aFighter.ammo, aFighter.reserve);
                aFighter.ammo += rounds;
                aFighter.reserve -= rounds;
            }
        }
        // (a reload when asked for, or when the magazine is empty)
        else if ((aReload || aFighter.ammo == 0) && aFighter.ammo < Magazine && aFighter.reserve > 0)
            aFighter.reloadIn = ReloadTime;
        aFighter.spread = weapon_spread(aFighter);
    }

    void match::move(fighter& aFighter, vec3 const& aWish, bool aJump, scalar aSpeed, scalar aDelta)
    {
        auto const landed = neogames::scene::walk(iLevel, Walking, aFighter, aWish, aJump, aSpeed, aDelta);
        // (a hard landing hurts)
        if (landed && aFighter.alive() && !over() && *landed > SafeFallSpeed)
        {
            auto const index = static_cast<std::size_t>(&aFighter - iFighters.data());
            aFighter.health -= static_cast<int>(std::round((*landed - SafeFallSpeed) * FallDamage));
            if (iHasPlayer && index == 0u)
                ++iPlayerHurt;
            if (aFighter.health <= 0)
                killed(index, index);
        }
        // (fighters don't overlap: pushed out of any living one it's in (on top of each other: out to its right))
        for (auto const& other : iFighters)
            if (&other != &aFighter && other.alive())
                neogames::scene::push_apart(iLevel, Walking, aFighter, other, vec3{ std::cos(aFighter.yaw), 0.0, -std::sin(aFighter.yaw) });
        // (out of the level: back to a spawn point)
        if (aFighter.feet.y < iLevel.bounds().min.y - 20.0)
            spawn(aFighter);
    }

    vec3 match::steer(fighter& aBot, vec3 const& aDestination)
    {
        // (a way planned again when the destination moves, the way runs out, or every couple of seconds (things move); with no way
        // known (e.g. off the floor, on the tower), straight there)
        if (!aBot.pathTo || across(*aBot.pathTo - aDestination) > 1.5 || aBot.repathIn <= 0.0 || aBot.waypoint >= aBot.path.size())
        {
            aBot.pathTo = aDestination;
            aBot.repathIn = 1.5 + std::uniform_real_distribution<scalar>{ 0.0, 1.0 }(iRandom);
            aBot.path.clear();
            aBot.waypoint = 0u;
            if (auto way = iNavigation.path(aBot.feet, aDestination))
                aBot.path = std::move(*way);
            if (aBot.path.empty())
                aBot.path.push_back(aDestination);
        }
        // (on to the next point of the way once this one's reached, or the one after can be walked to straight)
        while (aBot.waypoint + 1u < aBot.path.size() &&
            (across(aBot.path[aBot.waypoint] - aBot.feet) < 0.7 || iNavigation.direct(aBot.feet, aBot.path[aBot.waypoint + 1u])))
            ++aBot.waypoint;
        auto const to = aBot.path[aBot.waypoint] - aBot.feet;
        auto const distance = across(to);
        return distance > 1e-6 ? vec3{ to.x / distance, 0.0, to.z / distance } : vec3{};
    }

    vec3 match::clear_way(fighter const& aBot, vec3 const& aDirection) const
    {
        // (on the floor (the navigation's): the way ahead (0.7 m) looked at, and if it's blocked, turned aside, either way, a little
        // then more; off the floor (e.g. on the tower), as it is)
        auto const length = across(aDirection);
        if (length < 1e-6 || aBot.feet.y > iFloor + StepHeight)
            return aDirection;
        vec3 const along{ aDirection.x / length, 0.0, aDirection.z / length };
        auto const open = [&](vec3 const& aWay) { return iNavigation.walkable(aBot.feet + aWay * 0.7); };
        if (open(along))
            return aDirection;
        for (scalar turn : { 0.6, -0.6, 1.2, -1.2, 1.8, -1.8 })
        {
            vec3 const turned{ along.x * std::cos(turn) + along.z * std::sin(turn), 0.0, -along.x * std::sin(turn) + along.z * std::cos(turn) };
            if (open(turned))
                return turned * length;
        }
        return vec3{};
    }

    void match::think(std::size_t aBot, scalar aDelta)
    {
        auto& bot = iFighters[aBot];
        if (!bot.alive())
        {
            // (the body falls where it is)
            move(bot, vec3{}, false, 0.0, aDelta);
            bot.respawnIn -= aDelta;
            if (bot.respawnIn <= 0.0)
                spawn(bot);
            return;
        }
        std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
        bot.repathIn -= aDelta;
        // (what it sees: the nearest enemy in sight, looked for a few times a second; an enemy it loses sight of, it remembers where)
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
            if (bot.enemy && !nearest && iFighters[*bot.enemy].alive())
                bot.lastSeen = iFighters[*bot.enemy].feet;
            bot.enemy = nearest;
            if (unit(iRandom) < 0.15)
                bot.strafe = -bot.strafe;
        }
        bot.reaction = std::max(bot.reaction - aDelta, 0.0);
        if (bot.enemy && !iFighters[*bot.enemy].alive())
            bot.enemy = std::nullopt;
        // (out of rounds altogether: it breaks off, back to its base for more)
        bool const resupply = bot.reserve == 0 && bot.ammo < Magazine / 3;
        if (resupply && bot.ammo == 0)
        {
            bot.enemy = std::nullopt;
            bot.lastSeen = std::nullopt;
        }
        vec3 wish{};
        bool jump = false;
        bool crouch = false;
        bot.sprinting = false;
        bot.aiming = false;
        if (bot.enemy)
        {
            // fight: face the enemy, strafe (the other way if a wall is that way), close in (round cover, if it's far) or back off,
            // fire bursts when on target (crouched and aiming down the sights further away)
            auto const& enemy = iFighters[*bot.enemy];
            bot.lastSeen = std::nullopt;
            // (at the body's centre; a bolt, flying, where it will be when the bolt gets there)
            auto toTarget = (enemy.eye() - vec3{ 0.0, 0.45, 0.0 }) - bot.eye();
            if (bot.plasma)
                toTarget += vec3{ enemy.velocity.x, 0.0, enemy.velocity.z } * (toTarget.magnitude() / BoltSpeed);
            auto const flat = std::hypot(toTarget.x, toTarget.z);
            auto const wantedYaw = std::atan2(-toTarget.x, -toTarget.z);
            auto const wantedPitch = std::atan2(toTarget.y, flat);
            bot.yaw = turn_towards(bot.yaw, wantedYaw, 4.0 * aDelta);
            bot.pitch = turn_towards(bot.pitch, wantedPitch, 3.0 * aDelta);
            crouch = flat > 14.0 && bot.reloadIn <= 0.0;
            bot.aiming = flat > 10.0 && bot.reloadIn <= 0.0;
            auto const forward = facing(bot.yaw);
            vec3 const right{ -forward.z, 0.0, forward.x };
            if (across(clear_way(bot, right * bot.strafe) - right * bot.strafe) > 1e-6)
                bot.strafe = -bot.strafe;
            wish = right * bot.strafe;
            if (flat > 18.0)
                wish += steer(bot, enemy.feet);
            else if (flat < 6.0 || bot.reloadIn > 0.0)
                wish -= forward;
            auto const error = std::abs(wrap_angle(wantedYaw - bot.yaw)) + std::abs(wantedPitch - bot.pitch);
            if (bot.reaction <= 0.0 && error < 0.12 && bot.fireCooldown <= 0.0 && bot.ammo > 0 && bot.reloadIn <= 0.0)
            {
                if (bot.burst <= 0)
                    bot.burst = flat < 8.0 ? std::uniform_int_distribution<int>{ 5, 9 }(iRandom) : std::uniform_int_distribution<int>{ 3, 5 }(iRandom);
                // (its aim is less sure further away)
                std::normal_distribution<scalar> jitter{ 0.0, 0.01 + flat * 0.0008 };
                auto const direction = facing(bot.yaw, bot.pitch) + vec3{ jitter(iRandom), jitter(iRandom), jitter(iRandom) };
                fire(aBot, direction.normalized());
                // (a pause between bursts to bring the aim back down)
                if (--bot.burst <= 0)
                    bot.fireCooldown = 0.25 + unit(iRandom) * 0.3;
            }
        }
        else
        {
            // roam: along a way to a goal (an enemy spawn point, or somewhere near any spawn point; its own base when out of rounds;
            // where it last saw an enemy, if it lost sight of one); another goal when it's reached (or as near as it can get)
            std::optional<vec3> destination;
            bool hunting = false;
            if (resupply)
            {
                std::optional<vec3> nearest;
                for (auto const& p : iLevel.spawn_points(bot.team))
                    if (!nearest || (p.position - bot.feet).magnitude() < (*nearest - bot.feet).magnitude())
                        nearest = p.position;
                if (nearest)
                    bot.goal = nearest;
                destination = bot.goal;
            }
            else if (bot.lastSeen)
            {
                // (no one there: it gives up)
                if (across(*bot.lastSeen - bot.feet) < 1.5)
                    bot.lastSeen = std::nullopt;
                else
                {
                    destination = bot.lastSeen;
                    hunting = true;
                }
            }
            if (!destination)
            {
                bool const reached = bot.goal && (across(*bot.goal - bot.feet) < 2.5 ||
                    (bot.pathTo && across(*bot.pathTo - *bot.goal) < 1e-6 && bot.waypoint + 1u >= bot.path.size() && !bot.path.empty() &&
                        across(bot.path.back() - bot.feet) < 1.0));
                if (!bot.goal || reached)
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
                destination = bot.goal;
            }
            if (destination)
            {
                wish = steer(bot, *destination);
                if (across(wish) > 1e-6)
                    bot.yaw = turn_towards(bot.yaw, std::atan2(-wish.x, -wish.z), 3.0 * aDelta);
                bot.pitch = turn_towards(bot.pitch, 0.0, 2.0 * aDelta);
                // (sprinting while the destination is far, but not while turning, nor hunting (it goes carefully))
                bot.sprinting = !hunting && across(*destination - bot.feet) > 12.0 && across(wish) > 1e-6 &&
                    std::abs(wrap_angle(std::atan2(-wish.x, -wish.z) - bot.yaw)) < 0.3;
            }
        }
        wish = clear_way(bot, wish);
        // (stuck even so: jump, the other way, another goal, a new way)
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
            bot.lastSeen = std::nullopt;
            bot.repathIn = 0.0;
            bot.strafe = -bot.strafe;
            bot.stuckFor = 0.0;
        }
        if (wish.magnitude() > 0.0)
            wish = wish.normalized();
        stance(bot, crouch, aDelta);
        // (topping up the magazine when there's no one to fight, or when it's empty)
        weapon(bot, !bot.enemy && bot.ammo < Magazine / 2, aDelta);
        auto const speed = bot.sprinting ? SprintSpeed : bot.aiming ? AimSpeed : WalkSpeed;
        move(bot, wish, jump, speed + (CrouchSpeed - speed) * bot.crouch, aDelta);
    }

    void match::fire(std::size_t aShooter, vec3 const& aDirection)
    {
        auto& shooter = iFighters[aShooter];
        shooter.fireCooldown = FireInterval;
        --shooter.ammo;
        // (the round goes within the weapon's spread of where it's aimed)
        std::normal_distribution<scalar> scatter{ 0.0, weapon_spread(shooter) };
        auto const direction = (aDirection + vec3{ scatter(iRandom), scatter(iRandom), scatter(iRandom) }).normalized();
        shooter.bloom = std::min(shooter.bloom + BloomPerShot * (shooter.aiming ? 0.5 : 1.0), MaxBloom);
        // (recoil: the aim kicks up, and a little to one side)
        auto const steadiness = (1.0 - 0.4 * shooter.crouch) * (shooter.aiming ? 0.7 : 1.0);
        auto const kickPitch = std::uniform_real_distribution<scalar>{ 0.007, 0.011 }(iRandom) * steadiness;
        auto const kickYaw = std::uniform_real_distribution<scalar>{ -0.004, 0.004 }(iRandom) * steadiness;
        shooter.pitch = std::clamp(shooter.pitch + kickPitch, -1.45, 1.45);
        shooter.yaw += kickYaw;
        if (iHasPlayer && aShooter == 0u)
        {
            iPlayerKickPitch += kickPitch;
            iPlayerKickYaw += kickYaw;
        }
        auto const origin = shooter.eye();
        auto const levelHit = iLevel.raycast(origin, direction, WeaponRange);
        auto const maxDistance = levelHit ? levelHit->distance : WeaponRange;
        auto const forward = facing(shooter.yaw);
        vec3 const right{ -forward.z, 0.0, forward.x };
        auto const muzzle = right * 0.12 - vec3{ 0.0, 0.12, 0.0 } + direction * BoltGlow;
        // (a bolt: flying, striking what it reaches (see fly))
        if (shooter.plasma)
        {
            iBolts.push_back(bolt{ origin, direction, maxDistance, levelHit ? levelHit->normal : vec3{}, muzzle, 0.0, aShooter, shooter.team });
            return;
        }
        scalar height = 0.0;
        auto const fighterHit = hit_by(origin, direction, maxDistance, aShooter, height);
        auto const distance = fighterHit ? fighterHit->first : maxDistance;
        // (a tracer every third round, flying from the muzzle)
        if (shooter.ammo % 3 == 0)
        {
            auto const from = origin + right * 0.12 - vec3{ 0.0, 0.12, 0.0 } + direction * 1.0;
            auto const flight = (origin + direction * distance - from).magnitude() / TracerSpeed;
            iTracers.push_back(tracer{ from, origin + direction * distance, shooter.team, flight, flight });
        }
        // (where it struck: dust and a hole in the level, or a fighter)
        if (fighterHit || levelHit)
            struck(origin + direction * distance, fighterHit ? -direction : levelHit->normal,
                fighterHit ? std::optional<std::size_t>{ fighterHit->second } : std::nullopt, false);
        if (fighterHit)
            strike(aShooter, fighterHit->second, height, distance);
    }

    void match::fly(scalar aDelta)
    {
        for (auto b = iBolts.begin(); b != iBolts.end();)
        {
            // (this step's way: a fighter in it struck, else the level if it gets there)
            auto const step = std::min(BoltSpeed * aDelta, b->left);
            scalar height = 0.0;
            auto const fighterHit = b->shooter < iFighters.size() ? hit_by(b->position, b->direction, step, b->shooter, height) : std::nullopt;
            if (fighterHit)
            {
                struck(b->position + b->direction * fighterHit->first, -b->direction, fighterHit->second, true);
                strike(b->shooter, fighterHit->second, height, b->flown + fighterHit->first);
                b = iBolts.erase(b);
                continue;
            }
            b->position += b->direction * step;
            b->flown += step;
            b->left -= step;
            if (b->left <= 1e-9)
            {
                // (the level, or as far as it goes)
                if (b->normal != vec3{})
                    struck(b->position, b->normal, std::nullopt, true);
                b = iBolts.erase(b);
                continue;
            }
            ++b;
        }
    }

    void match::struck(vec3 const& aPoint, vec3 const& aNormal, std::optional<std::size_t> aFighter, bool aPlasma)
    {
        iImpacts.push_back(impact{ aPoint, aNormal, aFighter.has_value(), ImpactTime, aFighter, aPlasma });
        ++iImpactCount;
        if (iImpacts.size() > 64u)
            iImpacts.pop_front();
    }

    void match::strike(std::size_t aShooter, std::size_t aVictim, scalar aHeight, scalar aDistance)
    {
        auto& victim = iFighters[aVictim];
        if (!victim.alive())
            return;
        bool const head = aHeight > HeadFrom;
        auto const damage = head ? HeadDamage : aHeight < LegsBelow ? LegDamage : BodyDamage;
        auto const falloff = std::clamp(1.0 - (aDistance - FullDamageRange) / (100.0 - FullDamageRange) * 0.3, 0.7, 1.0);
        victim.health -= static_cast<int>(std::round(damage * falloff));
        // (being hit throws the aim)
        std::uniform_real_distribution<scalar> flinch{ -0.02, 0.02 };
        auto const flinchYaw = flinch(iRandom);
        auto const flinchPitch = std::abs(flinch(iRandom)) + 0.005;
        victim.yaw += flinchYaw;
        victim.pitch = std::clamp(victim.pitch + flinchPitch, -1.45, 1.45);
        if (iHasPlayer && aVictim == 0u)
        {
            ++iPlayerHurt;
            iPlayerKickYaw += flinchYaw;
            iPlayerKickPitch += flinchPitch;
        }
        if (iHasPlayer && aShooter == 0u)
            ++iPlayerHits;
        if (victim.bot && !victim.enemy)
        {
            // (it turns to face who shot it)
            victim.enemy = aShooter;
            victim.reaction = 0.4;
        }
        if (victim.health <= 0)
            killed(aVictim, aShooter, head);
    }

    std::optional<std::pair<scalar, std::size_t>> match::hit_by(vec3 const& aOrigin, vec3 const& aDirection, scalar aMaxDistance, std::size_t aExcept, scalar& aHeight) const
    {
        auto fighterHit = hit_fighter(aOrigin, aDirection, aMaxDistance, aExcept, aHeight);
        if (fighterHit)
        {
            // (the head is narrower than the shoulders: a round at head height that passes it to one side misses, going on)
            auto const& target = iFighters[fighterHit->second];
            scalar lateral = 0.0;
            if (auto const across = std::hypot(aDirection.x, aDirection.z); across > 1e-6)
                lateral = std::abs((target.feet.x - aOrigin.x) * aDirection.z - (target.feet.z - aOrigin.z) * aDirection.x) / across;
            if (aHeight > HeadFrom && lateral > HeadRadius)
                fighterHit = std::nullopt;
        }
        return fighterHit;
    }

    bool match::can_see(fighter const& aFrom, fighter const& aTo) const
    {
        auto const toTarget = (aTo.eye() - vec3{ 0.0, 0.3, 0.0 }) - aFrom.eye();
        auto const distance = toTarget.magnitude();
        return distance < 1e-6 || !iLevel.raycast(aFrom.eye(), toTarget, distance).has_value();
    }

    std::optional<std::pair<scalar, std::size_t>> match::hit_fighter(vec3 const& aOrigin, vec3 const& aDirection, scalar aMaxDistance, std::size_t aExcept, scalar& aHeight) const
    {
        std::optional<std::pair<scalar, std::size_t>> nearest;
        auto const& shooter = iFighters[aExcept];
        for (std::size_t i = 0u; i < iFighters.size(); ++i)
        {
            auto const& f = iFighters[i];
            // (teammates passed by, without friendly fire)
            if (i == aExcept || !f.alive() || (!iFriendlyFire && f.team == shooter.team))
                continue;
            vec3 const min{ f.feet.x - Radius, f.feet.y, f.feet.z - Radius };
            vec3 const max{ f.feet.x + Radius, f.feet.y + f.height(), f.feet.z + Radius };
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
            aHeight = ((aOrigin + aDirection * tNear).y - f.feet.y) / f.height();
        }
        return nearest;
    }

    void match::killed(std::size_t aVictim, std::size_t aKiller, bool aHeadshot)
    {
        auto& victim = iFighters[aVictim];
        auto& killer = iFighters[aKiller];
        victim.respawnIn = RespawnDelay;
        victim.health = 0;
        victim.reloadIn = 0.0;
        ++victim.deaths;
        // (a fall scores for no one; nor (friendly fire) does a team kill)
        if (aKiller == aVictim)
            iKillFeed.push_back(kill_feed_entry{ {}, victim.name, false, 6.0 });
        else if (killer.team == victim.team)
            iKillFeed.push_back(kill_feed_entry{ killer.name, victim.name, aHeadshot, 6.0 });
        else
        {
            ++killer.kills;
            (killer.team == "red" ? iRedScore : iBlueScore) += 1;
            iKillFeed.push_back(kill_feed_entry{ killer.name, victim.name, aHeadshot, 6.0 });
        }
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
