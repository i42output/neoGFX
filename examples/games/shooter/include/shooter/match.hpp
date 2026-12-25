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

#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <neogfx/core/numerical.hpp>
#include <neogfx/gfx/color.hpp>

#include <game_scene/level.hpp>
#include <game_scene/navigation.hpp>
#include <game_scene/walker.hpp>

namespace shooter
{
    using neogfx::vec3;
    using neogfx::scalar;

    // A team deathmatch on a level (its spawn points by team, its colliders and its game_mode's score and time limits): the
    // simulation, without drawing (the view draws it; a server will run it). Fighter 0 is the player when there is one (its
    // input is given to step()); the others are bots.
    //
    // Everyone carries the same automatic rifle: 30 round magazines (90 rounds spare, topped up at the team's own spawn points),
    // a reload of a few seconds, a spread that grows when moving, in the air or firing (less crouched or aiming down the sights),
    // recoil that kicks the aim up, damage by where a round hits (head, body, legs) falling off with range, and a flinch when hit.
    // Movement has momentum (it takes a moment to get up to speed and to stop), real gravity, crouching, sprinting (not while
    // firing or aiming) and damage from long falls. Bots find their way round walls (along paths across the level's floor: see
    // neogames::scene::navigation), keep from walking into them while fighting, and hunt enemies they lose sight of where they
    // last saw them.
    class match
    {
    public:
        static constexpr scalar Radius = 0.35;
        static constexpr scalar Height = 1.8;
        static constexpr scalar CrouchHeight = 1.35;    // (kneeling)
        static constexpr scalar EyeHeight = 1.6;
        static constexpr scalar CrouchEyeHeight = 1.2;
        static constexpr scalar RespawnDelay = 3.0;
        static constexpr int Magazine = 30;
        static constexpr int MaxReserve = 90;
        static constexpr scalar ReloadTime = 2.4;
    public:
        struct input
        {
            vec3 wish;              // the direction to move in (world, horizontal; zero to stand)
            bool run = false;       // sprint (forwards only; not while crouched, aiming or firing)
            bool jump = false;
            bool crouch = false;
            bool aim = false;       // down the sights
            bool fire = false;
            bool reload = false;
            scalar yaw = 0.0;       // radians about +y; 0 faces -z
            scalar pitch = 0.0;     // radians up
        };
        // (its feet, velocity, whether it's on the ground and how far it's crouched (0 standing .. 1 crouched): see
        // neogames::scene::walker)
        struct fighter : neogames::scene::walker
        {
            std::string name;
            std::string team;
            bool plasma = false;    // its weapon fires plasma bolts (flying, at BoltSpeed: the cyborgs', blue), not rounds
            bool bot = true;
            scalar yaw = 0.0;
            scalar pitch = 0.0;
            int health = 100;
            bool sprinting = false;
            bool aiming = false;
            scalar respawnIn = 0.0; // seconds (dead while positive)
            scalar fireCooldown = 0.0;
            int ammo = Magazine;    // in the magazine
            int reserve = MaxReserve;
            scalar reloadIn = 0.0;  // seconds (reloading while positive)
            scalar bloom = 0.0;     // radians: spread added by firing, recovering when not
            scalar spread = 0.0;    // radians: the weapon's spread now (for the view's crosshair)
            int kills = 0;
            int deaths = 0;
            // (bots)
            std::optional<vec3> goal;
            std::optional<std::size_t> enemy;
            std::optional<vec3> lastSeen;   // where it last saw an enemy it has lost sight of (it goes there)
            std::vector<vec3> path;         // the way it's following (see steer), and how far along it is
            std::size_t waypoint = 0u;
            std::optional<vec3> pathTo;     // (where the way leads)
            scalar repathIn = 0.0;
            scalar thinkIn = 0.0;
            scalar reaction = 0.0;  // before firing at an enemy just seen
            scalar strafe = 1.0;
            int burst = 0;          // rounds left in the burst being fired
            vec3 lastProgressAt;
            scalar stuckFor = 0.0;
            bool alive() const { return respawnIn <= 0.0; }
            scalar height() const { return Height - crouch * (Height - CrouchHeight); }
            vec3 eye() const { return feet + vec3{ 0.0, EyeHeight - crouch * (EyeHeight - CrouchEyeHeight), 0.0 }; }
        };
        struct tracer
        {
            vec3 from;
            vec3 to;
            std::string team;
            scalar ttl;
            scalar life;            // (its ttl when fired: it flies from 'from' to 'to' at TracerSpeed)
        };
        // a plasma bolt in flight (see fighter::plasma): it strikes what it reaches first, a fighter or the level (left away)
        struct bolt
        {
            vec3 position;
            vec3 direction;
            scalar left;            // (to the level: where it strikes, if no fighter is in the way)
            vec3 normal;            // (the level's, there)
            vec3 offset;            // (from its shooter's eye to the muzzle: where it's seen to come from, closing in as it flies)
            scalar flown = 0.0;
            std::size_t shooter;
            std::string team;
        };
        // where a round (or bolt) struck: the level (leaving a hole, or a scorch) or a fighter (which)
        struct impact
        {
            vec3 point;
            vec3 normal;
            bool flesh;
            scalar ttl;
            std::optional<std::size_t> fighter;
            bool plasma = false;
        };
        // a kill (or a fall: no killer), as a view shows it (in its own words)
        struct kill_feed_entry
        {
            std::string killer;
            std::string victim;
            bool headshot;
            scalar ttl;
        };
        static constexpr scalar TracerSpeed = 850.0;    // m/s
        static constexpr scalar BoltSpeed = 140.0;      // m/s
        static constexpr scalar BoltGlow = 0.9;         // m: how far it's seen to have come from the muzzle when it's drawn (see offset)
        static constexpr scalar ImpactTime = 0.6;       // seconds an impact's dust (or blood) lingers
    public:
        match(neogames::scene::level const& aLevel, bool aPlayer, int aRedBots, int aBlueBots, std::uint32_t aSeed = 2026u);
    public:
        void new_match();
        // fighter 0 the player's (its input given to step()) or another red bot (e.g. for a demo behind a menu); n.b. for a match
        // made with a player
        void set_player(bool aPlayer);
        // friendly fire (off by default): rounds strike teammates (a team kill scores nothing), else pass by them
        bool friendly_fire() const { return iFriendlyFire; }
        void set_friendly_fire(bool aFriendlyFire) { iFriendlyFire = aFriendlyFire; }
        bool has_player() const { return iHasPlayer; }
        // advance by aDelta seconds; aPlayer: the player's input (if there is a player and it's alive)
        void step(scalar aDelta);
        void step(scalar aDelta, input const& aPlayer);
    public:
        std::vector<fighter> const& fighters() const { return iFighters; }
        std::deque<tracer> const& tracers() const { return iTracers; }
        std::deque<bolt> const& bolts() const { return iBolts; }
        // the impacts still lingering (oldest first) and how many there have ever been (so a view can tell which are new)
        std::deque<impact> const& impacts() const { return iImpacts; }
        std::uint64_t impact_count() const { return iImpactCount; }
        std::deque<kill_feed_entry> const& kill_feed() const { return iKillFeed; }
        int score(std::string const& aTeam) const { return aTeam == "red" ? iRedScore : iBlueScore; }
        int score_limit() const { return iScoreLimit; }
        scalar time_left() const { return iTimeLimit - iMatchTime; }
        bool over() const { return iMatchOverFor > 0.0; }
        scalar next_match_in() const { return iMatchOverFor; }
        std::string const& winner() const { return iWinner; }
        // the player's hits on others and hits it has taken since the last step (for the view's hit marker and damage flash)
        int player_hits() const { return iPlayerHits; }
        int player_hurt() const { return iPlayerHurt; }
        // how far the player's aim was thrown (radians: recoil and flinching) since the last step (the view adds it to its aim)
        scalar player_kick_yaw() const { return iPlayerKickYaw; }
        scalar player_kick_pitch() const { return iPlayerKickPitch; }
        int matches_played() const { return iMatchesPlayed; }
        static vec3 facing(scalar aYaw, scalar aPitch = 0.0);
    private:
        void spawn(fighter& aFighter);
        void stance(fighter& aFighter, bool aCrouch, scalar aDelta);
        void weapon(fighter& aFighter, bool aReload, scalar aDelta);
        void move(fighter& aFighter, vec3 const& aWish, bool aJump, scalar aSpeed, scalar aDelta);
        void think(std::size_t aBot, scalar aDelta);
        // (bots) which way to go (horizontal, unit length) to get to a destination round what's in the way (by the level's
        // navigation: a path, planned again every couple of seconds or when the destination moves)
        vec3 steer(fighter& aBot, vec3 const& aDestination);
        // (bots) a direction (any length) turned aside from a wall just ahead, if need be (zero if there's no way on)
        vec3 clear_way(fighter const& aBot, vec3 const& aDirection) const;
        void fire(std::size_t aShooter, vec3 const& aDirection);
        // the bolts in flight flown on, striking what they reach
        void fly(scalar aDelta);
        // a fighter struck (by a round or a bolt), aDistance from its shooter, aHeight up it (see hit_fighter)
        void strike(std::size_t aShooter, std::size_t aVictim, scalar aHeight, scalar aDistance);
        void struck(vec3 const& aPoint, vec3 const& aNormal, std::optional<std::size_t> aFighter, bool aPlasma);
        bool can_see(fighter const& aFrom, fighter const& aTo) const;
        // aHeight: how far up the fighter hit (0 its feet, 1 the top of its head)
        std::optional<std::pair<scalar, std::size_t>> hit_fighter(vec3 const& aOrigin, vec3 const& aDirection, scalar aMaxDistance, std::size_t aExcept, scalar& aHeight) const;
        // (as hit_fighter, but the head narrower than the shoulders: a round at head height that passes it to one side misses)
        std::optional<std::pair<scalar, std::size_t>> hit_by(vec3 const& aOrigin, vec3 const& aDirection, scalar aMaxDistance, std::size_t aExcept, scalar& aHeight) const;
        void killed(std::size_t aVictim, std::size_t aKiller, bool aHeadshot = false);
        void end(std::string const& aWinner);
    private:
        neogames::scene::level const& iLevel;
        scalar iFloor;                              // (the floor's height: the lowest spawn point's)
        neogames::scene::navigation iNavigation;    // (the ways across its floor, for the bots)
        bool iHasPlayer;
        bool iFriendlyFire = false;
        std::vector<fighter> iFighters;
        std::deque<tracer> iTracers;
        std::deque<bolt> iBolts;
        std::deque<impact> iImpacts;
        std::uint64_t iImpactCount = 0u;
        std::deque<kill_feed_entry> iKillFeed;
        int iRedScore = 0;
        int iBlueScore = 0;
        int iScoreLimit = 50;
        scalar iTimeLimit = 600.0;
        scalar iMatchTime = 0.0;
        scalar iMatchOverFor = 0.0;
        std::string iWinner;
        int iPlayerHits = 0;
        int iPlayerHurt = 0;
        scalar iPlayerKickYaw = 0.0;
        scalar iPlayerKickPitch = 0.0;
        int iMatchesPlayed = 0;
        std::mt19937 iRandom;
    };
}
