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

namespace shooter
{
    using neogfx::vec3;
    using neogfx::scalar;

    // A team deathmatch on a level (its spawn points by team, its colliders and its game_mode's score and time limits): the
    // simulation, without drawing (the view draws it; a server will run it). Fighter 0 is the player when there is one (its
    // input is given to step()); the others are bots.
    class match
    {
    public:
        static constexpr scalar Radius = 0.35;
        static constexpr scalar Height = 1.8;
        static constexpr scalar EyeHeight = 1.6;
        static constexpr scalar RespawnDelay = 3.0;
    public:
        struct input
        {
            vec3 wish;              // the direction to move in (world, horizontal; zero to stand)
            bool run = false;
            bool jump = false;
            bool fire = false;
            scalar yaw = 0.0;       // radians about +y; 0 faces -z
            scalar pitch = 0.0;     // radians up
        };
        struct fighter
        {
            std::string name;
            std::string team;
            bool bot = true;
            vec3 feet;
            vec3 velocity;
            scalar yaw = 0.0;
            scalar pitch = 0.0;
            int health = 100;
            bool grounded = false;
            scalar respawnIn = 0.0; // seconds (dead while positive)
            scalar fireCooldown = 0.0;
            int kills = 0;
            int deaths = 0;
            // (bots)
            std::optional<vec3> goal;
            std::optional<std::size_t> enemy;
            scalar thinkIn = 0.0;
            scalar reaction = 0.0;  // before firing at an enemy just seen
            scalar strafe = 1.0;
            vec3 lastProgressAt;
            scalar stuckFor = 0.0;
            bool alive() const { return respawnIn <= 0.0; }
            vec3 eye() const { return feet + vec3{ 0.0, EyeHeight, 0.0 }; }
        };
        struct tracer
        {
            vec3 from;
            vec3 to;
            std::string team;
            scalar ttl;
        };
    public:
        match(neogames::scene::level const& aLevel, bool aPlayer, int aRedBots, int aBlueBots, std::uint32_t aSeed = 2026u);
    public:
        void new_match();
        // advance by aDelta seconds; aPlayer: the player's input (if there is a player and it's alive)
        void step(scalar aDelta);
        void step(scalar aDelta, input const& aPlayer);
    public:
        std::vector<fighter> const& fighters() const { return iFighters; }
        std::deque<tracer> const& tracers() const { return iTracers; }
        std::deque<std::pair<std::string, scalar>> const& kill_feed() const { return iKillFeed; }
        int score(std::string const& aTeam) const { return aTeam == "red" ? iRedScore : iBlueScore; }
        int score_limit() const { return iScoreLimit; }
        scalar time_left() const { return iTimeLimit - iMatchTime; }
        bool over() const { return iMatchOverFor > 0.0; }
        scalar next_match_in() const { return iMatchOverFor; }
        std::string const& winner() const { return iWinner; }
        // the player's hits on others and hits it has taken since the last step (for the view's hit marker and damage flash)
        int player_hits() const { return iPlayerHits; }
        int player_hurt() const { return iPlayerHurt; }
        int matches_played() const { return iMatchesPlayed; }
        static vec3 facing(scalar aYaw, scalar aPitch = 0.0);
    private:
        void spawn(fighter& aFighter);
        void move(fighter& aFighter, vec3 const& aWish, bool aJump, scalar aSpeed, scalar aDelta);
        void think(std::size_t aBot, scalar aDelta);
        void fire(std::size_t aShooter, vec3 const& aDirection);
        bool can_see(fighter const& aFrom, fighter const& aTo) const;
        std::optional<std::pair<scalar, std::size_t>> hit_fighter(vec3 const& aOrigin, vec3 const& aDirection, scalar aMaxDistance, std::size_t aExcept, bool& aHead) const;
        void killed(std::size_t aVictim, std::size_t aKiller);
        void end(std::string const& aWinner);
    private:
        neogames::scene::level const& iLevel;
        bool iHasPlayer;
        std::vector<fighter> iFighters;
        std::deque<tracer> iTracers;
        std::deque<std::pair<std::string, scalar>> iKillFeed;
        int iRedScore = 0;
        int iBlueScore = 0;
        int iScoreLimit = 50;
        scalar iTimeLimit = 600.0;
        scalar iMatchTime = 0.0;
        scalar iMatchOverFor = 0.0;
        std::string iWinner;
        int iPlayerHits = 0;
        int iPlayerHurt = 0;
        int iMatchesPlayed = 0;
        std::mt19937 iRandom;
    };
}
