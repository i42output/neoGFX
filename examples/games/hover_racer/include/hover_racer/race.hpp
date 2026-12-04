/*
neogfx C++ App/Game Engine - Examples - Games - Hover Racer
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

#include <hover_racer/hover_racer.hpp>

#include <string>
#include <vector>
#include <optional>
#include <random>

#include <hover_racer/track.hpp>

namespace hover_racer
{
    struct controls
    {
        scalar throttle = 0.0;  // 0..1
        scalar brake = 0.0;     // 0..1
        scalar steer = 0.0;     // -1 (left)..1 (right)
        bool airbrakeLeft = false;
        bool airbrakeRight = false;
        bool turbo = false;
    };

    // The simulation is track relative: a craft is at distance s along the centreline, lateral offset x, with
    // heading yaw relative to the track's direction of travel (positive to the right) and velocity (forward,
    // side) in its own frame. It hovers, so it follows the deck (and its banking); the side walls are the
    // limits of x.
    struct craft
    {
        std::string name;
        bool ai = true;
        // state
        scalar s = 0.0;
        scalar x = 0.0;
        scalar yaw = 0.0;
        scalar forwardSpeed = 0.0;
        scalar sideSpeed = 0.0;
        scalar yawRate = 0.0;
        scalar energy = 100.0;
        scalar boost = 0.0;          // seconds of (pad) boost left
        bool turboActive = false;
        scalar wallImpact = 0.0;     // recent wall impact (decays; for effects)
        scalar impact = 0.0;         // the strongest wall impact or collision (0..1) since race::take_impact()
        scalar acceleration = 0.0;   // forward (this step)
        scalar grip = 0.0;           // side slip decay rate (this step; 1/s)
        // laps: lap is the number of times the start/finish line has been crossed (so 1 during the first lap)
        std::int32_t lap = 0;
        std::int32_t maxLap = 0;     // (so reversing over the line and back doesn't count a lap)
        scalar lapStartTime = 0.0;
        std::vector<scalar> lapTimes;
        std::optional<scalar> bestLap;
        std::optional<scalar> finishTime;
        // AI personality
        scalar skill = 1.0;
        scalar lineOffset = 0.0;
        // control inputs (as last applied)
        controls input;
        // visual
        scalar hoverPhase = 0.0;
        scalar roll = 0.0;
        scalar pitch = 0.0;
        // the state at the start of the current step (poses are interpolated from it, see race::set_interpolation)
        struct snapshot
        {
            scalar s = 0.0;
            scalar x = 0.0;
            scalar yaw = 0.0;
            scalar hoverPhase = 0.0;
            scalar roll = 0.0;
            scalar pitch = 0.0;
        } previous;
    public:
        scalar speed() const;
        scalar progress(scalar aTrackLength) const;
        bool finished() const { return finishTime.has_value(); }
    };

    struct craft_pose
    {
        vec3 position;
        vec3 forward;
        vec3 up;
        vec3 right;
        scalar roll;
        scalar pitch;
        scalar hover;
    };

    class race
    {
    public:
        // Integrates the crafts' motion in place of the race's own (track relative) integration; each fixed step it
        // calls begin_step(), moves the crafts (from world_position(), world_velocity() and world_acceleration()),
        // hands back where they got to with set_world_state() and calls end_step().
        class i_integrator
        {
        public:
            virtual ~i_integrator() = default;
        public:
            // the race has been restarted, or this integrator (see set_integrator) takes over: put the crafts where (and
            // moving as) the race has them
            virtual void restart(race& aRace) = 0;
            // advance by (real) time aDelta_s (0 while paused)
            virtual void advance(race& aRace, scalar aDelta_s) = 0;
        };
        using collision_candidates = std::vector<std::pair<std::size_t, std::size_t>>;
    public:
        enum class phase
        {
            Countdown,
            Racing,
            Results
        };
    public:
        static constexpr std::size_t PlayerIndex = 0u;
        static constexpr scalar TimeStep = 1.0 / 120.0;
        // a finished craft's cool down lap's speed (m/s)
        static constexpr scalar CoolDownSpeed = 30.0;
        // once the winner has finished, how long (s) the others have to: then the race is over (whoever hasn't, didn't finish)
        static constexpr scalar FinishTimeLimit = 30.0;
        static constexpr scalar CountdownDuration = 3.0;
    public:
        race(hover_racer::track const& aTrack, std::size_t aCraftCount = 6u, std::int32_t aLaps = 3);
    public:
        hover_racer::track const& track() const;
        std::int32_t laps() const;
        void set_laps(std::int32_t aLaps);
        // n.b. the track (referred to) may have been changed: the AI's racing line is made for it again
        void restart();
        // advance by (real) time aDelta_s using the player's controls
        void update(scalar aDelta_s, controls const& aPlayerControls);
        // nullptr (the default): the race's own integration
        i_integrator* integrator() const;
        void set_integrator(i_integrator* aIntegrator);
        phase current_phase() const;
        // seconds of countdown left (Countdown), else race time
        scalar countdown() const;
        scalar race_time() const;
        // the time (race time) the player finished, if they have
        std::optional<scalar> player_finish_time() const;
        // the time (s) left to finish (see FinishTimeLimit), once the winner has
        std::optional<scalar> finish_time_left() const;
        std::vector<craft> const& crafts() const;
        craft const& player() const;
        // craft indices in race order
        std::vector<std::size_t> standings() const;
        std::size_t position_of(std::size_t aCraft) const;
        // where to draw a craft: interpolated between the last two steps (so motion is smooth whatever the frame rate)
        craft_pose pose(std::size_t aCraft) const;
        // the player is facing the wrong way
        bool wrong_way() const;
        // the player's craft is driven by the AI (after finishing, or demo)
        bool autopilot() const;
        void set_autopilot(bool aAutopilot);
        // the strongest wall impact or craft collision (0..1) the craft has had since the last call (which forgets
        // every craft's: what matters is what happens to the craft being watched from now on)
        scalar take_impact(std::size_t aCraft);
    public:
        // one fixed step (TimeStep) in parts, for an integrator: begin_step() applies the controls (false while the
        // countdown runs: nothing moves), end_step() applies the walls, boost pads and laps and resolves collisions
        // between crafts (all pairs, or just the candidates given)
        bool begin_step();
        void end_step(collision_candidates const* aCandidates = nullptr);
        // the crafts' hover position, velocity (on the deck) and acceleration (this step) in world space
        vec3 world_position(std::size_t aCraft) const;
        vec3 world_velocity(std::size_t aCraft) const;
        vec3 world_acceleration(std::size_t aCraft) const;
        // where a craft got to: projected back on to the circuit (the hover constraint)
        void set_world_state(std::size_t aCraft, vec3 const& aPosition, vec3 const& aVelocity);
        // how far (0..1) real time is from the start of the current step to its end: what pose() draws
        void set_interpolation(scalar aFraction);
    private:
        void step();
        void take_snapshots();
        void build_ai_profile();
        controls ai_controls(std::size_t aCraft) const;
        void prepare(craft& aCraft, controls const& aControls);
        void integrate(craft& aCraft);
        void move_to(craft& aCraft, scalar aS, scalar aX);
        void constrain(craft& aCraft);
        void collide(std::size_t aFirst, std::size_t aSecond);
        void cross_line(craft& aCraft, std::int32_t aDirection);
    private:
        hover_racer::track const& iTrack;
        std::size_t iCraftCount;
        std::int32_t iLaps;
        std::vector<craft> iCrafts;
        phase iPhase = phase::Countdown;
        scalar iTime = 0.0;        // since restart
        scalar iRaceTime = 0.0;    // since the start
        scalar iAccumulator = 0.0;
        std::optional<scalar> iResultsDelay;
        bool iAutopilot = false;
        controls iPlayerControls;
        scalar iInterpolation = 0.0;
        i_integrator* iIntegrator = nullptr;
        std::vector<scalar> iRacingLine;
        std::vector<scalar> iTargetSpeed;
        std::mt19937 iRandom;
    };
}
