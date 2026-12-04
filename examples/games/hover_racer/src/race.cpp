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

#include <hover_racer/race.hpp>

#include <algorithm>
#include <numeric>
#include <cmath>
#include <numbers>

namespace hover_racer
{
    namespace handling
    {
        constexpr scalar Thrust = 58.0;                             // m/s^2
        constexpr scalar TopSpeed = 92.0;                           // m/s (without boost)
        constexpr scalar Drag = Thrust / (TopSpeed * TopSpeed);     // quadratic air drag
        constexpr scalar BoostThrust = 1.6;                         // thrust factor when boosting (so ~116 m/s)
        constexpr scalar RollingDrag = 1.5;
        constexpr scalar Brake = 42.0;
        constexpr scalar AirbrakeDrag = 9.0;                        // each
        constexpr scalar ReverseSpeed = 15.0;
        constexpr scalar SteerRate = 2.6;                           // rad/s at rest...
        constexpr scalar SteerFalloff = 70.0;                       // ...halved at this speed
        constexpr scalar AirbrakeRate = 0.9;
        constexpr scalar YawResponse = 9.0;                         // how quickly the yaw rate follows the controls (1/s)
        constexpr scalar Grip = 5.0;                                // side slip decay (1/s)
        constexpr scalar AirbrakeGrip = 1.8;
        constexpr scalar HalfWidth = 1.4;
        constexpr scalar HalfLength = 2.6;
        constexpr scalar WallRestitution = 0.35;
        constexpr scalar TurboDrain = 28.0;                         // energy/s
        constexpr scalar EnergyRegen = 2.5;
        constexpr scalar PadEnergy = 25.0;
        constexpr scalar PadBoost = 1.4;                            // s
        constexpr scalar HoverHeight = 1.1;

        inline scalar steer_rate(scalar aSpeed)
        {
            return SteerRate / (1.0 + std::abs(aSpeed) / SteerFalloff);
        }
        inline scalar airbrake_rate(scalar aSpeed)
        {
            return AirbrakeRate / (1.0 + std::abs(aSpeed) / (SteerFalloff * 2.0));
        }
    }

    namespace
    {
        char const* const sNames[] = { "YOU", "NOVA", "VEGA", "KESTREL", "ONYX", "RAZOR", "HALO", "ZENITH" };

        scalar wrap_angle(scalar aAngle)
        {
            while (aAngle > std::numbers::pi)
                aAngle -= 2.0 * std::numbers::pi;
            while (aAngle < -std::numbers::pi)
                aAngle += 2.0 * std::numbers::pi;
            return aAngle;
        }

        // track frame velocity (tangential, lateral) <-> craft frame (forward, side)
        void to_track(craft const& aCraft, scalar& aTangential, scalar& aLateral)
        {
            auto const c = std::cos(aCraft.yaw);
            auto const s = std::sin(aCraft.yaw);
            aTangential = aCraft.forwardSpeed * c - aCraft.sideSpeed * s;
            aLateral = aCraft.forwardSpeed * s + aCraft.sideSpeed * c;
        }

        void from_track(craft& aCraft, scalar aTangential, scalar aLateral)
        {
            auto const c = std::cos(aCraft.yaw);
            auto const s = std::sin(aCraft.yaw);
            aCraft.forwardSpeed = aTangential * c + aLateral * s;
            aCraft.sideSpeed = -aTangential * s + aLateral * c;
        }
    }

    scalar craft::speed() const
    {
        return std::sqrt(forwardSpeed * forwardSpeed + sideSpeed * sideSpeed);
    }

    scalar craft::progress(scalar aTrackLength) const
    {
        return static_cast<scalar>(lap) * aTrackLength + s;
    }

    race::race(hover_racer::track const& aTrack, std::size_t aCraftCount, std::int32_t aLaps) :
        iTrack{ aTrack },
        iCraftCount{ std::clamp<std::size_t>(aCraftCount, 1u, std::size(sNames)) },
        iLaps{ aLaps },
        iRandom{ 42u }
    {
        restart();
    }

    hover_racer::track const& race::track() const
    {
        return iTrack;
    }

    std::int32_t race::laps() const
    {
        return iLaps;
    }

    void race::restart()
    {
        // (the track may have changed)
        build_ai_profile();
        iCrafts.assign(iCraftCount, craft{});
        std::uniform_real_distribution<scalar> skill{ 0.935, 0.995 };
        std::uniform_real_distribution<scalar> offset{ -1.5, 1.5 };
        std::uniform_real_distribution<scalar> hoverPhase{ 0.0, 2.0 * std::numbers::pi };
        for (std::size_t i = 0; i < iCrafts.size(); ++i)
        {
            auto& c = iCrafts[i];
            c.name = sNames[i];
            c.ai = (i != PlayerIndex);
            // the player starts at the back of the grid
            auto const slot = (i == PlayerIndex) ? iCrafts.size() - 1u : i - 1u;
            c.s = iTrack.wrap(-12.0 - static_cast<scalar>(slot) * 9.0);
            c.x = (slot % 2u == 0u) ? -4.5 : 4.5;
            c.skill = c.ai ? skill(iRandom) : 1.0;
            c.lineOffset = c.ai ? offset(iRandom) : 0.0;
            c.hoverPhase = hoverPhase(iRandom);
        }
        iPhase = phase::Countdown;
        iTime = 0.0;
        iRaceTime = 0.0;
        iAccumulator = 0.0;
        iResultsDelay = std::nullopt;
        iAutopilot = false;
        take_snapshots();
        iInterpolation = 0.0;
        if (iIntegrator)
            iIntegrator->restart(*this);
    }

    void race::set_laps(std::int32_t aLaps)
    {
        iLaps = std::max(aLaps, 1);
    }

    void race::update(scalar aDelta_s, controls const& aPlayerControls)
    {
        iPlayerControls = aPlayerControls;
        if (iIntegrator)
        {
            iIntegrator->advance(*this, aDelta_s);
            return;
        }
        iAccumulator += std::clamp(aDelta_s, 0.0, 0.25);
        while (iAccumulator >= TimeStep)
        {
            step();
            iAccumulator -= TimeStep;
        }
        set_interpolation(iAccumulator / TimeStep);
    }

    void race::set_interpolation(scalar aFraction)
    {
        iInterpolation = std::clamp(aFraction, 0.0, 1.0);
    }

    void race::take_snapshots()
    {
        for (auto& c : iCrafts)
            c.previous = craft::snapshot{ c.s, c.x, c.yaw, c.hoverPhase, c.roll, c.pitch };
    }

    race::i_integrator* race::integrator() const
    {
        return iIntegrator;
    }

    void race::set_integrator(i_integrator* aIntegrator)
    {
        if (aIntegrator == iIntegrator)
            return;
        iIntegrator = aIntegrator;
        // (the race carries on: e.g. paused in the menus, its physics changed)
        if (iIntegrator)
            iIntegrator->restart(*this);
    }

    race::phase race::current_phase() const
    {
        return iPhase;
    }

    scalar race::countdown() const
    {
        return std::max(CountdownDuration - iTime, 0.0);
    }

    scalar race::race_time() const
    {
        return iRaceTime;
    }

    std::optional<scalar> race::finish_time_left() const
    {
        std::optional<scalar> winner;
        for (auto const& c : iCrafts)
            if (c.finishTime && (!winner || *c.finishTime < *winner))
                winner = c.finishTime;
        if (!winner)
            return std::nullopt;
        return std::max(*winner + FinishTimeLimit - iRaceTime, 0.0);
    }

    std::optional<scalar> race::player_finish_time() const
    {
        return player().finishTime;
    }

    std::vector<craft> const& race::crafts() const
    {
        return iCrafts;
    }

    craft const& race::player() const
    {
        return iCrafts[PlayerIndex];
    }

    std::vector<std::size_t> race::standings() const
    {
        std::vector<std::size_t> result(iCrafts.size());
        std::iota(result.begin(), result.end(), 0u);
        std::stable_sort(result.begin(), result.end(), [&](std::size_t a, std::size_t b)
        {
            auto const& ca = iCrafts[a];
            auto const& cb = iCrafts[b];
            if (ca.finished() != cb.finished())
                return ca.finished();
            if (ca.finished())
                return *ca.finishTime < *cb.finishTime;
            return ca.progress(iTrack.length()) > cb.progress(iTrack.length());
        });
        return result;
    }

    std::size_t race::position_of(std::size_t aCraft) const
    {
        auto const order = standings();
        return static_cast<std::size_t>(std::distance(order.begin(), std::find(order.begin(), order.end(), aCraft))) + 1u;
    }

    craft_pose race::pose(std::size_t aCraft) const
    {
        auto const& c = iCrafts[aCraft];
        auto const& p = c.previous;
        auto const t = iInterpolation;
        auto lerp = [t](scalar a, scalar b) { return a + (b - a) * t; };
        auto const s = p.s + iTrack.delta(p.s, c.s) * t;
        auto const x = lerp(p.x, c.x);
        auto const yaw = p.yaw + wrap_angle(c.yaw - p.yaw) * t;
        auto const f = iTrack.at(s);
        craft_pose result;
        result.hover = handling::HoverHeight + 0.12 * std::sin(lerp(p.hoverPhase, c.hoverPhase));
        result.position = f.position + f.right * x + f.up * result.hover;
        result.up = f.up;
        result.forward = (f.tangent * std::cos(yaw) + f.right * std::sin(yaw)).normalized();
        result.right = result.forward.cross(result.up).normalized();
        result.roll = lerp(p.roll, c.roll);
        result.pitch = lerp(p.pitch, c.pitch);
        return result;
    }

    bool race::wrong_way() const
    {
        auto const& p = player();
        scalar tangential, lateral;
        to_track(p, tangential, lateral);
        return iPhase != phase::Countdown && std::abs(p.yaw) > 1.75 && tangential < -2.0;
    }

    bool race::autopilot() const
    {
        return iAutopilot;
    }

    void race::set_autopilot(bool aAutopilot)
    {
        iAutopilot = aAutopilot;
    }

    scalar race::take_impact(std::size_t aCraft)
    {
        auto const result = iCrafts[aCraft].impact;
        for (auto& c : iCrafts)
            c.impact = 0.0;
        return result;
    }

    void race::step()
    {
        if (!begin_step())
            return;
        for (auto& c : iCrafts)
            integrate(c);
        end_step();
    }

    bool race::begin_step()
    {
        take_snapshots();
        iTime += TimeStep;
        if (iPhase == phase::Countdown)
        {
            if (iTime >= CountdownDuration)
            {
                iPhase = phase::Racing;
                iRaceTime = 0.0;
            }
            for (auto& c : iCrafts)
                c.hoverPhase += TimeStep * 2.0 * std::numbers::pi * 1.1;
            return false;
        }
        iRaceTime += TimeStep;
        std::vector<controls> inputs(iCrafts.size());
        for (std::size_t i = 0; i < iCrafts.size(); ++i)
            inputs[i] = (iCrafts[i].ai || iAutopilot) ? ai_controls(i) : iPlayerControls;
        for (std::size_t i = 0; i < iCrafts.size(); ++i)
            prepare(iCrafts[i], inputs[i]);
        return true;
    }

    void race::end_step(collision_candidates const* aCandidates)
    {
        for (auto& c : iCrafts)
            constrain(c);
        if (aCandidates)
        {
            for (auto const& [first, second] : *aCandidates)
                if (first != second && first < iCrafts.size() && second < iCrafts.size())
                    collide(std::min(first, second), std::max(first, second));
        }
        else
        {
            for (std::size_t i = 0; i < iCrafts.size(); ++i)
                for (std::size_t j = i + 1; j < iCrafts.size(); ++j)
                    collide(i, j);
        }
        if (iPhase == phase::Racing)
        {
            bool const allFinished = std::all_of(iCrafts.begin(), iCrafts.end(), [](craft const& c) { return c.finished(); });
            bool over = allFinished;
            // the results a little after the player finishes ...
            if (player().finished())
            {
                if (!iResultsDelay)
                    iResultsDelay = 0.0;
                *iResultsDelay += TimeStep;
                over = over || *iResultsDelay > 4.0;
            }
            // ... or when the time to finish (after the winner) is up
            auto const timeLeft = finish_time_left();
            over = over || (timeLeft && *timeLeft <= 0.0);
            if (over)
                iPhase = phase::Results;
        }
    }

    vec3 race::world_position(std::size_t aCraft) const
    {
        auto const& c = iCrafts[aCraft];
        return iTrack.point(c.s, c.x, handling::HoverHeight);
    }

    vec3 race::world_velocity(std::size_t aCraft) const
    {
        auto const& c = iCrafts[aCraft];
        auto const frame = iTrack.at(c.s);
        auto const forward = frame.tangent * std::cos(c.yaw) + frame.right * std::sin(c.yaw);
        auto const right = frame.right * std::cos(c.yaw) - frame.tangent * std::sin(c.yaw);
        return forward * c.forwardSpeed + right * c.sideSpeed;
    }

    vec3 race::world_acceleration(std::size_t aCraft) const
    {
        auto const& c = iCrafts[aCraft];
        auto const frame = iTrack.at(c.s);
        auto const forward = frame.tangent * std::cos(c.yaw) + frame.right * std::sin(c.yaw);
        auto const right = frame.right * std::cos(c.yaw) - frame.tangent * std::sin(c.yaw);
        // grip: the side slip that the race's own integration decays exponentially, as an acceleration over the step
        auto const sideAcceleration = c.sideSpeed * (std::exp(-c.grip * TimeStep) - 1.0) / TimeStep;
        return forward * c.acceleration + right * sideAcceleration;
    }

    void race::set_world_state(std::size_t aCraft, vec3 const& aPosition, vec3 const& aVelocity)
    {
        auto& c = iCrafts[aCraft];
        // the craft's world heading is where it was pointing; only the circuit beneath it has changed
        auto const before = iTrack.at(c.s);
        auto const heading = before.tangent * std::cos(c.yaw) + before.right * std::sin(c.yaw);
        // the nearest point on the centreline (searching from where the craft was)
        scalar s = c.s;
        for (int iteration = 0; iteration < 4; ++iteration)
        {
            auto const f = iTrack.at(s);
            s += (aPosition - f.position).dot(f.tangent);
        }
        auto const after = iTrack.at(s);
        move_to(c, c.s + iTrack.delta(c.s, iTrack.wrap(s)), (aPosition - after.position).dot(after.right));
        auto const frame = iTrack.at(c.s);
        c.yaw = std::atan2(heading.dot(frame.right), heading.dot(frame.tangent));
        // the velocity on the deck (hovering, any along the deck normal is lost)
        auto const forward = frame.tangent * std::cos(c.yaw) + frame.right * std::sin(c.yaw);
        auto const right = frame.right * std::cos(c.yaw) - frame.tangent * std::sin(c.yaw);
        c.forwardSpeed = aVelocity.dot(forward);
        c.sideSpeed = aVelocity.dot(right);
    }

    void race::build_ai_profile()
    {
        auto const& samples = iTrack.samples();
        auto const n = samples.size();
        auto const hw = iTrack.half_width() - handling::HalfWidth - 1.5;
        // racing line: outside on the approach, inside at the apex
        std::size_t const lead = static_cast<std::size_t>(70.0 / track::SampleSpacing);
        std::vector<scalar> line(n, 0.0);
        for (std::size_t i = 0; i < n; ++i)
        {
            auto const here = iTrack.smoothed_curvature(static_cast<scalar>(i) * track::SampleSpacing);
            auto const ahead = iTrack.smoothed_curvature(static_cast<scalar>(i + lead) * track::SampleSpacing);
            line[i] = std::clamp(260.0 * (2.0 * here - ahead), -hw, hw);
        }
        iRacingLine.assign(n, 0.0);
        std::size_t const window = 12;
        for (std::size_t i = 0; i < n; ++i)
        {
            scalar sum = 0.0;
            for (std::size_t j = 0; j <= window * 2; ++j)
                sum += line[(i + n + j - window) % n];
            iRacingLine[i] = sum / static_cast<scalar>(window * 2 + 1);
        }
        // speed profile: the speed at which the craft can yaw as fast as the track turns (with a margin), then
        // limited by how fast it can brake for what is ahead
        iTargetSpeed.assign(n, 0.0);
        scalar const topSpeed = handling::TopSpeed * std::sqrt(handling::BoostThrust);
        for (std::size_t i = 0; i < n; ++i)
        {
            auto const k = std::abs(iTrack.smoothed_curvature(static_cast<scalar>(i) * track::SampleSpacing));
            if (k < 1e-5)
            {
                iTargetSpeed[i] = topSpeed;
                continue;
            }
            // k * v * (1 + v / falloff) = rate * margin
            scalar const rate = handling::SteerRate * 0.82;
            scalar const a = k / handling::SteerFalloff;
            scalar const b = k;
            scalar const c = -rate;
            iTargetSpeed[i] = std::min(topSpeed, (-b + std::sqrt(b * b - 4.0 * a * c)) / (2.0 * a));
        }
        scalar const deceleration = 30.0;
        for (int pass = 0; pass < 2; ++pass)
            for (std::size_t j = n; j-- > 0;)
            {
                auto const next = iTargetSpeed[(j + 1) % n];
                iTargetSpeed[j] = std::min(iTargetSpeed[j], std::sqrt(next * next + 2.0 * deceleration * track::SampleSpacing));
            }
    }

    controls race::ai_controls(std::size_t aCraft) const
    {
        auto const& c = iCrafts[aCraft];
        controls result;
        scalar const v = c.forwardSpeed;
        scalar const lookAhead = 16.0 + 0.5 * std::max(v, 0.0);
        scalar const limit = iTrack.half_width() - handling::HalfWidth - 0.5;
        // finished: a cool down lap, cruising by the edge of the track (the side it is on), out of the way of those still
        // racing
        bool const coolingDown = c.finished();
        scalar targetX = coolingDown ? (c.x < 0.0 ? -limit : limit) : iTrack.sample_lerp(iRacingLine, c.s + lookAhead) + c.lineOffset;
        // avoid whoever is ahead (the faster we're closing on them, the further ahead we look)
        for (std::size_t i = 0; i < iCrafts.size(); ++i)
        {
            if (i == aCraft)
                continue;
            auto const& other = iCrafts[i];
            auto const ds = iTrack.delta(c.s, other.s);
            auto const range = 28.0 + std::max(v - other.forwardSpeed, 0.0) * 1.2;
            if (ds > 0.0 && ds < range && std::abs(other.x - targetX) < 3.6)
                targetX = other.x + (other.x > c.x ? -4.2 : 4.2);
        }
        targetX = std::clamp(targetX, -limit, limit);
        // aim at the target, allowing for how much the track turns before we get there
        scalar const k = (iTrack.smoothed_curvature(c.s) + iTrack.smoothed_curvature(c.s + lookAhead * 0.5) + iTrack.smoothed_curvature(c.s + lookAhead)) / 3.0;
        scalar const lateral = (targetX - c.x) + k * lookAhead * lookAhead * 0.5;
        scalar const desiredYaw = std::atan2(lateral, lookAhead);
        scalar const error = wrap_angle(desiredYaw - c.yaw);
        result.steer = std::clamp(error * 3.2 - c.sideSpeed * 0.01, -1.0, 1.0);
        if (std::abs(error) > 0.16 && v > 45.0)
        {
            result.airbrakeLeft = error < 0.0;
            result.airbrakeRight = error > 0.0;
        }
        // speed
        auto targetSpeed = iTrack.sample_lerp(iTargetSpeed, c.s + std::max(v, 0.0) * 0.2) * c.skill;
        if (coolingDown)
            targetSpeed = std::min(targetSpeed, CoolDownSpeed);
        if (std::abs(c.yaw) > 1.2)
            targetSpeed = 25.0; // recovering (e.g. after being turned round)
        result.throttle = v < targetSpeed ? 1.0 : (v < targetSpeed + 3.0 ? 0.3 : 0.0);
        result.brake = v > targetSpeed + 5.0 ? 1.0 : 0.0;
        result.turbo = !coolingDown && c.energy > 45.0 && targetSpeed >= handling::TopSpeed * c.skill && std::abs(error) < 0.06;
        return result;
    }

    void race::prepare(craft& aCraft, controls const& aControls)
    {
        using namespace handling;
        auto& c = aCraft;
        c.input = aControls;
        auto const length = iTrack.length();
        scalar const dt = TimeStep;
        scalar const v = c.forwardSpeed;

        // AI rubber banding (gentle) and personality
        scalar thrustFactor = 1.0;
        if (c.ai && !player().finished())
        {
            auto const gap = player().progress(length) - c.progress(length);
            thrustFactor = c.skill * (1.0 + std::clamp(gap / 2500.0, -0.04, 0.06));
        }

        // boost and turbo
        c.boost = std::max(c.boost - dt, 0.0);
        c.turboActive = aControls.turbo && c.energy > 0.0;
        if (c.turboActive)
            c.energy = std::max(c.energy - TurboDrain * dt, 0.0);
        else
            c.energy = std::min(c.energy + EnergyRegen * dt, 100.0);
        bool const boosting = c.boost > 0.0 || c.turboActive;
        if (boosting)
            thrustFactor *= BoostThrust;

        // steering: the craft's heading turns, its momentum (to begin with) doesn't, so its velocity relative
        // to the craft turns the other way
        scalar targetYawRate = std::clamp(aControls.steer, -1.0, 1.0) * steer_rate(v) * (v < 0.0 ? -1.0 : 1.0);
        if (aControls.airbrakeLeft)
            targetYawRate -= airbrake_rate(v);
        if (aControls.airbrakeRight)
            targetYawRate += airbrake_rate(v);
        c.yawRate += (targetYawRate - c.yawRate) * std::min(YawResponse * dt, 1.0);
        auto const turn = c.yawRate * dt;
        c.yaw = wrap_angle(c.yaw + turn);
        auto const forward = c.forwardSpeed * std::cos(turn) + c.sideSpeed * std::sin(turn);
        auto const side = -c.forwardSpeed * std::sin(turn) + c.sideSpeed * std::cos(turn);
        c.forwardSpeed = forward;
        c.sideSpeed = side;

        // longitudinal acceleration and side grip (applied by the integration)
        scalar accel = Thrust * thrustFactor * std::clamp(aControls.throttle, 0.0, 1.0) - Drag * v * std::abs(v);
        if (v > 0.5)
            accel -= RollingDrag + Brake * aControls.brake;
        else if (v < -0.5)
            accel += RollingDrag;
        if (aControls.brake > 0.0 && v <= 0.5 && aControls.throttle <= 0.0)
            accel -= (v > -ReverseSpeed) ? 12.0 * aControls.brake : 0.0;
        if (aControls.airbrakeLeft)
            accel -= AirbrakeDrag * (v > 0.0 ? 1.0 : 0.0);
        if (aControls.airbrakeRight)
            accel -= AirbrakeDrag * (v > 0.0 ? 1.0 : 0.0);
        c.acceleration = accel;
        c.grip = (aControls.airbrakeLeft || aControls.airbrakeRight) ? AirbrakeGrip : Grip;
    }

    void race::integrate(craft& aCraft)
    {
        auto& c = aCraft;
        scalar const dt = TimeStep;
        c.forwardSpeed += c.acceleration * dt;
        c.sideSpeed *= std::exp(-c.grip * dt);
        // move along the track
        scalar tangential, lateral;
        to_track(c, tangential, lateral);
        auto const frame = iTrack.at(c.s);
        auto const stretch = std::max(1.0 - frame.curvature * c.x, 0.2); // the inside of a turn is shorter
        auto const ds = tangential * dt / stretch;
        // the track turns beneath the craft (its world heading is unchanged)
        c.yaw = wrap_angle(c.yaw - frame.curvature * ds);
        move_to(c, c.s + ds, c.x + lateral * dt);
    }

    void race::move_to(craft& aCraft, scalar aS, scalar aX)
    {
        auto const length = iTrack.length();
        aCraft.x = aX;
        aCraft.s = aS;
        if (aCraft.s >= length)
        {
            aCraft.s -= length;
            cross_line(aCraft, 1);
        }
        else if (aCraft.s < 0.0)
        {
            aCraft.s += length;
            cross_line(aCraft, -1);
        }
    }

    void race::constrain(craft& aCraft)
    {
        using namespace handling;
        auto& c = aCraft;
        scalar const dt = TimeStep;

        // walls
        scalar const limit = iTrack.half_width() - HalfWidth;
        if (std::abs(c.x) > limit)
        {
            auto const wall = c.x > 0.0 ? 1.0 : -1.0;
            c.x = wall * limit;
            scalar tangential, lateral;
            to_track(c, tangential, lateral);
            if (lateral * wall > 0.0)
            {
                auto const impact = std::abs(lateral);
                lateral = -lateral * WallRestitution;
                tangential *= std::clamp(1.0 - impact * 0.012, 0.6, 0.98);
                // turned (partly) parallel to the wall
                if (c.yaw * wall > 0.0)
                    c.yaw *= 0.55;
                c.yawRate *= 0.3;
                from_track(c, tangential, lateral);
                c.wallImpact = std::max(c.wallImpact, std::clamp(impact / 25.0, 0.0, 1.0));
                c.impact = std::max(c.impact, std::clamp(impact / 25.0, 0.0, 1.0));
            }
        }
        c.wallImpact = std::max(c.wallImpact - dt * 2.0, 0.0);

        // boost pads
        for (auto const& pad : iTrack.boost_pads())
        {
            auto const along = iTrack.delta(pad.s, c.s);
            if (along >= 0.0 && along <= pad.length && std::abs(c.x - pad.x) <= pad.halfWidth + HalfWidth * 0.5 && c.boost < PadBoost - 0.25)
            {
                c.boost = PadBoost;
                c.energy = std::min(c.energy + PadEnergy, 100.0);
            }
        }

        // visual: hover bob, lean into turns, pitch with acceleration
        c.hoverPhase += dt * 2.0 * std::numbers::pi * 1.1;
        auto const leanTarget = std::clamp(c.yawRate * 0.32 - c.sideSpeed * 0.015, -0.55, 0.55);
        c.roll += (leanTarget - c.roll) * std::min(6.0 * dt, 1.0);
        auto const pitchTarget = std::clamp(c.acceleration * 0.0025, -0.07, 0.07);
        c.pitch += (pitchTarget - c.pitch) * std::min(4.0 * dt, 1.0);
    }

    void race::collide(std::size_t aFirst, std::size_t aSecond)
    {
        using namespace handling;
        auto& a = iCrafts[aFirst];
        auto& b = iCrafts[aSecond];
        auto const ds = iTrack.delta(a.s, b.s); // b relative to a
        auto const dx = b.x - a.x;
        auto const penetrationS = HalfLength * 2.0 - std::abs(ds);
        auto const penetrationX = HalfWidth * 2.0 - std::abs(dx);
        if (penetrationS <= 0.0 || penetrationX <= 0.0)
            return;
        scalar at, al, bt, bl;
        to_track(a, at, al);
        to_track(b, bt, bl);
        scalar impact = 0.0;
        if (penetrationX < penetrationS)
        {
            // side by side
            auto const side = dx >= 0.0 ? 1.0 : -1.0; // direction from a to b
            a.x -= side * penetrationX * 0.5;
            b.x += side * penetrationX * 0.5;
            auto const closing = (al - bl) * side;
            if (closing > 0.0)
            {
                auto const exchange = closing * (1.0 + 0.4) * 0.5;
                al -= side * exchange;
                bl += side * exchange;
                impact = closing;
            }
        }
        else
        {
            // nose to tail
            auto const ahead = ds >= 0.0 ? 1.0 : -1.0; // b ahead of a?
            a.s = iTrack.wrap(a.s - ahead * penetrationS * 0.5);
            b.s = iTrack.wrap(b.s + ahead * penetrationS * 0.5);
            auto const closing = (at - bt) * ahead;
            if (closing > 0.0)
            {
                auto const exchange = closing * (1.0 + 0.3) * 0.5;
                at -= ahead * exchange;
                bt += ahead * exchange;
                impact = closing;
            }
        }
        from_track(a, at, al);
        from_track(b, bt, bl);
        if (impact > 0.0)
        {
            a.impact = std::max(a.impact, std::clamp(impact / 20.0, 0.0, 1.0));
            b.impact = std::max(b.impact, std::clamp(impact / 20.0, 0.0, 1.0));
        }
    }

    void race::cross_line(craft& aCraft, std::int32_t aDirection)
    {
        aCraft.lap += aDirection;
        if (aDirection < 0 || aCraft.lap <= aCraft.maxLap)
            return;
        aCraft.maxLap = aCraft.lap;
        if (aCraft.lap >= 2 && !aCraft.finished())
        {
            auto const lapTime = iRaceTime - aCraft.lapStartTime;
            aCraft.lapTimes.push_back(lapTime);
            if (!aCraft.bestLap || lapTime < *aCraft.bestLap)
                aCraft.bestLap = lapTime;
        }
        aCraft.lapStartTime = iRaceTime;
        if (aCraft.lap > iLaps && !aCraft.finished())
        {
            aCraft.finishTime = iRaceTime;
            if (!aCraft.ai)
                iAutopilot = true;
        }
    }
}
