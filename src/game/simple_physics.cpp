// simple_physics.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2018, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neogfx/neogfx.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <numbers>
#include <optional>
#include <unordered_map>
#include <mutex>
#include <unordered_set>
#include <vector>

#include <neogfx/core/async_thread.hpp>
#include <neogfx/game/ecs.hpp>
#include <neogfx/game/mesh_render_cache.hpp>
#include <neogfx/game/engine_physics.hpp>
#include <neogfx/game/joint.hpp>
#include <neogfx/game/simple_physics.hpp>

namespace neogfx::game
{
    physics& standard_physics(i_ecs& aEcs)
    {
        if (!aEcs.shared_component_registered<physics>())
            aEcs.register_shared_component<physics>();
        if (aEcs.shared_component<physics>().component_data().empty())
            aEcs.populate_shared<physics>("Standard Universe", physics{ 6.67408e-11f });
        return aEcs.shared_component<physics>()[0];
    }

    namespace
    {
        // Joints (see joint_3d) for neoGFX's own physics: extended position based dynamics (XPBD: Müller et al., "Detailed Rigid Body
        // Simulation with Extended Position Based Dynamics", 2020). A jointed body moves (and turns) as a rigid body does: about
        // its centre of mass, with its inertia (its collider's, as a solid of its mass), turned by its joints and by what it touches.
        namespace joint_solver
        {
            using namespace engine_physics_detail;

            // (an inertia tensor, or its inverse: a symmetric matrix, row major)
            using tensor = std::array<float, 9>;

            inline vec3f times(tensor const& aT, vec3f const& aV)
            {
                return vec3f{ aT[0] * aV.x + aT[1] * aV.y + aT[2] * aV.z, aT[3] * aV.x + aT[4] * aV.y + aT[5] * aV.z, aT[6] * aV.x + aT[7] * aV.y + aT[8] * aV.z };
            }

            inline vec4f conjugate(vec4f const& aQ)
            {
                return vec4f{ -aQ.x, -aQ.y, -aQ.z, aQ.w };
            }

            // a body's inverse inertia (in its own space: about its centre of mass), from its collider's shape: a box, a sphere, a
            // capsule or a cylinder as a solid of its mass (any other: the box bounding its points)
            inline tensor inverse_inertia(engine_shape const& aShape, float aMass)
            {
                tensor result{};
                if (aMass <= 0.0f)
                    return result;
                vec3f moments;
                switch (aShape.type)
                {
                case engine_shape::kind::Sphere:
                    moments = vec3f{ 1.0f, 1.0f, 1.0f } * (0.4f * aMass * aShape.radius * aShape.radius);
                    break;
                case engine_shape::kind::Capsule:
                case engine_shape::kind::Cylinder:
                    {
                        // (along its y; a capsule's ends as a cylinder's, lengthened by half its radius)
                        auto const r = aShape.radius;
                        auto const length = 2.0f * aShape.halfHeight + (aShape.type == engine_shape::kind::Capsule ? r : 0.0f);
                        auto const across = aMass * (3.0f * r * r + length * length) / 12.0f;
                        moments = vec3f{ across, 0.5f * aMass * r * r, across };
                    }
                    break;
                default:
                    {
                        vec3f extents = aShape.halfExtents * 2.0f;
                        if (!aShape.points.empty())
                        {
                            vec3f low = aShape.points[0];
                            vec3f high = aShape.points[0];
                            for (auto const& p : aShape.points)
                                for (int i = 0; i < 3; ++i)
                                {
                                    low[i] = std::min(low[i], p[i]);
                                    high[i] = std::max(high[i], p[i]);
                                }
                            extents = high - low + vec3f{ 2.0f, 2.0f, 2.0f } * aShape.radius;
                        }
                        auto const& e = extents;
                        moments = vec3f{ e.y * e.y + e.z * e.z, e.x * e.x + e.z * e.z, e.x * e.x + e.y * e.y } * (aMass / 12.0f);
                    }
                    break;
                }
                // (no moment less than a quarter of its greatest: a thin limb, rolled by a touch at its edge, would spin, its inertia
                // about its length tiny)
                auto const greatest = std::max({ moments.x, moments.y, moments.z });
                for (int i = 0; i < 3; ++i)
                    moments[i] = std::max(moments[i], 0.25f * greatest);
                // (turned as its shape is in its body: R diag(1/moments) R^T)
                auto const r = to_rotation_matrix(aShape.points.empty() ? aShape.rotation : vec4f{ 0.0f, 0.0f, 0.0f, 1.0f });
                auto const m = [&](int aRow, int aColumn) { return r[aColumn][aRow]; };
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                    {
                        float sum = 0.0f;
                        for (int k = 0; k < 3; ++k)
                            sum += m(i, k) * m(j, k) / std::max(moments[k], 1e-6f);
                        result[i * 3 + j] = sum;
                    }
                return result;
            }

            // where a body's centre of mass is in it: its collider's shape's centre (a hull's: its points' middle)
            inline vec3f centre_of_mass(engine_shape const& aShape)
            {
                if (aShape.points.empty())
                    return aShape.centre;
                vec3f sum;
                for (auto const& p : aShape.points)
                    sum = sum + p;
                return sum / static_cast<float>(aShape.points.size());
            }

            struct body
            {
                entity_id entity = null_entity;
                engine_shape shape;         ///< (in its space: from its position)
                vec3f centre;               ///< (its centre of mass, in its space)
                float inverseMass = 0.0f;   ///< (0: it doesn't move (static or kinematic))
                tensor inverseInertia{};    ///< (in its space)
                vec3f x;                    ///< (its centre of mass, in the world)
                vec4f q = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
                vec3f v;
                vec3f w;
                vec3f acceleration;
                vec3f x0;
                vec4f q0;
                // (its inverse inertia in the world, turned as it is now)
                tensor world_inverse_inertia() const
                {
                    tensor result{};
                    if (inverseMass <= 0.0f)
                        return result;
                    auto const r = to_rotation_matrix(q);
                    auto const m = [&](int aRow, int aColumn) { return r[aColumn][aRow]; };
                    for (int i = 0; i < 3; ++i)
                        for (int j = 0; j < 3; ++j)
                        {
                            float sum = 0.0f;
                            for (int k = 0; k < 3; ++k)
                                for (int l = 0; l < 3; ++l)
                                    sum += m(i, k) * inverseInertia[k * 3 + l] * m(j, l);
                            result[i * 3 + j] = sum;
                        }
                    return result;
                }
                vec3f origin() const
                {
                    return x - rotate(q, centre);
                }
                void set_origin(vec3f const& aOrigin, vec4f const& aOrientation)
                {
                    q = normalized_quaternion(aOrientation);
                    x = aOrigin + rotate(q, centre);
                }
            };

            struct joint
            {
                std::size_t first;
                std::size_t second;
                engine_joint made;
            };

            // turned by a rotation vector (its axis, its length an angle (small))
            inline vec4f turned(vec4f const& aQ, vec3f const& aRotation)
            {
                auto const dq = quaternion_multiply(vec4f{ aRotation.x, aRotation.y, aRotation.z, 0.0f }, aQ);
                return normalized_quaternion(vec4f{ aQ.x + 0.5f * dq.x, aQ.y + 0.5f * dq.y, aQ.z + 0.5f * dq.z, aQ.w + 0.5f * dq.w });
            }

            // moving a point of each body (at aR1 and aR2 from their centres of mass) aCorrection (the first along it, the second
            // against it) as far as they can be, with aCompliance (0: rigid); its generalized inverse mass back
            inline float generalized_inverse_mass(body const& aBody, tensor const& aInverseInertia, vec3f const& aR, vec3f const& aN)
            {
                if (aBody.inverseMass <= 0.0f)
                    return 0.0f;
                auto const rn = aR.cross(aN);
                return aBody.inverseMass + rn.dot(times(aInverseInertia, rn));
            }

            inline void move_apart(body& aFirst, body* aSecond, vec3f const& aR1, vec3f const& aR2, vec3f const& aCorrection, float aCompliance, float aDt)
            {
                auto const c = aCorrection.magnitude();
                if (c < 1e-9f)
                    return;
                auto const n = aCorrection / c;
                auto const i1 = aFirst.world_inverse_inertia();
                auto const i2 = aSecond ? aSecond->world_inverse_inertia() : tensor{};
                auto const w1 = generalized_inverse_mass(aFirst, i1, aR1, n);
                auto const w2 = aSecond ? generalized_inverse_mass(*aSecond, i2, aR2, n) : 0.0f;
                auto const alpha = aCompliance / (aDt * aDt);
                if (w1 + w2 + alpha <= 0.0f)
                    return;
                auto const p = n * (c / (w1 + w2 + alpha));
                if (aFirst.inverseMass > 0.0f)
                {
                    aFirst.x = aFirst.x + p * aFirst.inverseMass;
                    aFirst.q = turned(aFirst.q, times(i1, aR1.cross(p)));
                }
                if (aSecond && aSecond->inverseMass > 0.0f)
                {
                    aSecond->x = aSecond->x - p * aSecond->inverseMass;
                    aSecond->q = turned(aSecond->q, times(i2, aR2.cross(p)) * -1.0f);
                }
            }

            // turning the first body by aRotation (a rotation vector), the second the other way, as far as they can be, with
            // aCompliance
            inline void turn_apart(body& aFirst, body& aSecond, vec3f const& aRotation, float aCompliance, float aDt)
            {
                auto const angle = aRotation.magnitude();
                if (angle < 1e-9f)
                    return;
                auto const n = aRotation / angle;
                auto const i1 = aFirst.world_inverse_inertia();
                auto const i2 = aSecond.world_inverse_inertia();
                auto const w1 = n.dot(times(i1, n));
                auto const w2 = n.dot(times(i2, n));
                auto const alpha = aCompliance / (aDt * aDt);
                if (w1 + w2 + alpha <= 0.0f)
                    return;
                auto const p = n * (angle / (w1 + w2 + alpha));
                aFirst.q = turned(aFirst.q, times(i1, p));
                aSecond.q = turned(aSecond.q, times(i2, p) * -1.0f);
            }

            // the signed angle from aFrom to aTo about aAxis (all at right angles to it)
            inline float angle_about(vec3f const& aFrom, vec3f const& aTo, vec3f const& aAxis)
            {
                return std::atan2(aFrom.cross(aTo).dot(aAxis), aFrom.dot(aTo));
            }

            // a joint's frames: their points (from their bodies' centres of mass, in the world) and their axes (in the world)
            struct frames
            {
                vec3f r1;
                vec3f r2;
                vec4f axes1;
                vec4f axes2;
            };

            inline frames frames_of(body const& aFirst, body const& aSecond, engine_joint const& aJoint)
            {
                return frames{
                    rotate(aFirst.q, aJoint.firstPoint - aFirst.centre),
                    rotate(aSecond.q, aJoint.secondPoint - aSecond.centre),
                    normalized_quaternion(quaternion_multiply(aFirst.q, aJoint.firstAxes)),
                    normalized_quaternion(quaternion_multiply(aSecond.q, aJoint.secondAxes)) };
            }

            // (a joint's limits give a little (radians per newton metre): pressed against what a body lies on, a limb held at a limit
            // would jitter between the two)
            constexpr float LimitCompliance = 0.0002f;

            // a joint's turning: limited (a hinge's axes kept together and its angle within its limits; a ball's swing within its
            // cone and its twist within its limits), and its spring
            inline void solve_turning(body& aFirst, body& aSecond, engine_joint const& aJoint, float aDt)
            {
                vec3f const x{ 1.0f, 0.0f, 0.0f };
                vec3f const z{ 0.0f, 0.0f, 1.0f };
                auto f = frames_of(aFirst, aSecond, aJoint);
                auto a = rotate(f.axes1, z);
                auto b = rotate(f.axes2, z);
                if (aJoint.type == joint_type::Hinge)
                {
                    // (its axes together)
                    turn_apart(aFirst, aSecond, a.cross(b), 0.0f, aDt);
                    f = frames_of(aFirst, aSecond, aJoint);
                    a = rotate(f.axes1, z);
                    if (aJoint.twist_limited())
                    {
                        auto const angle = angle_about(rotate(f.axes1, x), rotate(f.axes2, x), a);
                        auto const limited = std::clamp(angle, aJoint.lowerTwist, aJoint.upperTwist);
                        if (angle != limited)
                            turn_apart(aFirst, aSecond, a * (angle - limited), LimitCompliance, aDt);
                    }
                }
                else
                {
                    if (aJoint.swing_limited())
                    {
                        auto const swing = std::acos(std::clamp(a.dot(b), -1.0f, 1.0f));
                        if (swing > aJoint.swing)
                        {
                            auto axis = a.cross(b);
                            if (axis.magnitude() < 1e-6f)
                                axis = rotate(f.axes1, x);
                            turn_apart(aFirst, aSecond, axis / axis.magnitude() * (swing - aJoint.swing), LimitCompliance, aDt);
                        }
                    }
                    if (aJoint.twist_limited())
                    {
                        f = frames_of(aFirst, aSecond, aJoint);
                        a = rotate(f.axes1, z);
                        b = rotate(f.axes2, z);
                        auto n = a + b;
                        if (n.magnitude() > 1e-6f)
                        {
                            n = n / n.magnitude();
                            auto const across = [&](vec3f const& aV) { auto const p = aV - n * aV.dot(n); return p / std::max(p.magnitude(), 1e-9f); };
                            auto const twist = angle_about(across(rotate(f.axes1, x)), across(rotate(f.axes2, x)), n);
                            auto const limited = std::clamp(twist, aJoint.lowerTwist, aJoint.upperTwist);
                            if (twist != limited)
                                turn_apart(aFirst, aSecond, n * (twist - limited), LimitCompliance, aDt);
                        }
                    }
                }
                // its spring: the second frame turned towards its target (from the first), as stiff as the spring's hertz makes it
                if (aJoint.hertz > 0.0f)
                {
                    f = frames_of(aFirst, aSecond, aJoint);
                    auto const wanted = normalized_quaternion(quaternion_multiply(f.axes1, aJoint.target));
                    auto error = quaternion_multiply(wanted, conjugate(f.axes2));
                    if (error.w < 0.0f)
                        error = error * -1.0f;
                    vec3f const axis{ error.x, error.y, error.z };
                    auto const s = axis.magnitude();
                    if (s > 1e-7f)
                    {
                        auto const angle = 2.0f * std::atan2(s, error.w);
                        auto const n = axis / s;
                        auto const i1 = aFirst.world_inverse_inertia();
                        auto const i2 = aSecond.world_inverse_inertia();
                        auto const w = n.dot(times(i1, n)) + n.dot(times(i2, n));
                        auto const omega = 2.0f * std::numbers::pi_v<float> * aJoint.hertz;
                        // (compliance: the inverse of its stiffness, its bodies' inertia about the axis times its angular frequency squared)
                        auto const compliance = w / (omega * omega);
                        turn_apart(aFirst, aSecond, n * -angle, compliance, aDt);
                    }
                }
            }

            // a joint's points kept together
            inline void solve_point(body& aFirst, body& aSecond, engine_joint const& aJoint, float aDt)
            {
                auto const f = frames_of(aFirst, aSecond, aJoint);
                auto const p1 = aFirst.x + f.r1;
                auto const p2 = aSecond.x + f.r2;
                move_apart(aFirst, &aSecond, f.r1, f.r2, p2 - p1, 0.0f, aDt);
            }

            // a joint's spring's damping and its friction, on its bodies' turning
            inline void solve_velocities(body& aFirst, body& aSecond, engine_joint const& aJoint, float aDt)
            {
                auto const relative = [&]
                {
                    auto r = aSecond.w - aFirst.w;
                    if (aJoint.type == joint_type::Hinge)
                    {
                        // (about its axis only: its other turning is held by its limits)
                        auto const axis = rotate(normalized_quaternion(quaternion_multiply(aFirst.q, aJoint.firstAxes)), vec3f{ 0.0f, 0.0f, 1.0f });
                        r = axis * r.dot(axis);
                    }
                    return r;
                };
                auto const slow = [&](vec3f const& aBy)
                {
                    auto const m = aBy.magnitude();
                    if (m < 1e-9f)
                        return;
                    auto const n = aBy / m;
                    auto const i1 = aFirst.world_inverse_inertia();
                    auto const i2 = aSecond.world_inverse_inertia();
                    auto const w = n.dot(times(i1, n)) + n.dot(times(i2, n));
                    if (w <= 0.0f)
                        return;
                    // (an angular impulse: the first turns towards the second's turning, the second towards the first's)
                    auto const p = n * (m / w);
                    aFirst.w = aFirst.w + times(i1, p);
                    aSecond.w = aSecond.w - times(i2, p);
                };
                if (aJoint.hertz > 0.0f)
                {
                    auto const omega = 2.0f * std::numbers::pi_v<float> * aJoint.hertz;
                    slow(relative() * std::min(2.0f * aJoint.dampingRatio * omega * aDt, 1.0f));
                }
                if (aJoint.friction > 0.0f)
                {
                    auto const r = relative();
                    auto const m = r.magnitude();
                    if (m > 1e-9f)
                    {
                        auto const n = r / m;
                        auto const i1 = aFirst.world_inverse_inertia();
                        auto const i2 = aSecond.world_inverse_inertia();
                        auto const w = n.dot(times(i1, n)) + n.dot(times(i2, n));
                        if (w > 0.0f)
                        {
                            // (as much of it stopped as its friction's torque can, this step)
                            auto const stop = m / w;
                            auto const impulse = std::min(stop, aJoint.friction * aDt);
                            slow(n * (impulse * w));
                        }
                    }
                }
            }

            // the points of a body that touch what it's pressed into (a direction: a unit vector), in the world: its capsule's ends, its
            // box's corners, its hull's points (each rounded: as far along the direction as its radius); put in points, in place of what
            // was there (the caller's, kept from call to call for its capacity)
            inline void extremities(body const& aBody, vec3f const& aDirection, std::vector<vec3f>& points)
            {
                auto const origin = aBody.origin();
                auto const& s = aBody.shape;
                points.clear();
                switch (s.type)
                {
                case engine_shape::kind::Sphere:
                    points.push_back(s.centre);
                    break;
                case engine_shape::kind::Capsule:
                case engine_shape::kind::Cylinder:
                    {
                        auto const end = rotate(s.rotation, vec3f{ 0.0f, s.halfHeight, 0.0f });
                        points.push_back(s.centre - end);
                        points.push_back(s.centre + end);
                    }
                    break;
                case engine_shape::kind::Box:
                    {
                        auto const e = s.halfExtents - vec3f{ s.radius, s.radius, s.radius };
                        for (int i = 0; i < 8; ++i)
                            points.push_back(s.centre + rotate(s.rotation, vec3f{ (i & 1) ? e.x : -e.x, (i & 2) ? e.y : -e.y, (i & 4) ? e.z : -e.z }));
                    }
                    break;
                default:
                    points = s.points;
                    break;
                }
                if (points.empty())
                    points.push_back(aBody.centre);
                auto const radius = s.type == engine_shape::kind::Cylinder ? 0.0f : s.radius;
                for (auto& p : points)
                    p = origin + rotate(aBody.q, p) + aDirection * radius;
            }

            // the deepest of them
            inline vec3f deepest(body const& aBody, vec3f const& aDirection)
            {
                thread_local std::vector<vec3f> points;
                extremities(aBody, aDirection, points);
                return *std::max_element(points.begin(), points.end(), [&](vec3f const& a, vec3f const& b) { return a.dot(aDirection) < b.dot(aDirection); });
            }

            // what a body touches that it can't move (or doesn't, this step: e.g. the level): a plane (a point on it, and which
            // way it faces, the way the body is pushed), as it was when they were found touching, kept to until the next
            struct plane
            {
                std::size_t body;
                vec3f point;
                vec3f normal;
                bool soft = false;  // (a moving body's (not jointed): kept out of it no faster than SoftDepenetration (see step))
            };

            // two bodies' speed into each other at a point stopped (aRestitution of it bounced back) and along each other slowed
            // (aFriction: the Coulomb coefficient); the second, if any, pushed the other way
            inline void stop(body& aFirst, body* aSecond, vec3f const& aPoint, vec3f const& aNormal, float aRestitution, float aFriction)
            {
                auto const r1 = aPoint - aFirst.x;
                auto const r2 = aSecond ? aPoint - aSecond->x : vec3f{};
                auto const i1 = aFirst.world_inverse_inertia();
                auto const i2 = aSecond ? aSecond->world_inverse_inertia() : tensor{};
                auto const velocity = [&] { return (aFirst.v + aFirst.w.cross(r1)) - (aSecond ? aSecond->v + aSecond->w.cross(r2) : vec3f{}); };
                auto const push = [&](vec3f const& aImpulse)
                {
                    aFirst.v = aFirst.v + aImpulse * aFirst.inverseMass;
                    aFirst.w = aFirst.w + times(i1, r1.cross(aImpulse));
                    if (aSecond)
                    {
                        aSecond->v = aSecond->v - aImpulse * aSecond->inverseMass;
                        aSecond->w = aSecond->w - times(i2, r2.cross(aImpulse));
                    }
                };
                auto const into = velocity().dot(aNormal);
                if (into >= 0.0f)
                    return;
                auto const wn = generalized_inverse_mass(aFirst, i1, r1, aNormal) + (aSecond ? generalized_inverse_mass(*aSecond, i2, r2, aNormal) : 0.0f);
                if (wn <= 0.0f)
                    return;
                auto const j = -(1.0f + aRestitution) * into / wn;
                push(aNormal * j);
                auto const along = velocity() - aNormal * velocity().dot(aNormal);
                auto const speed = along.magnitude();
                if (speed < 1e-6f)
                    return;
                auto const t = along / speed;
                auto const wt = generalized_inverse_mass(aFirst, i1, r1, t) + (aSecond ? generalized_inverse_mass(*aSecond, i2, r2, t) : 0.0f);
                if (wt <= 0.0f)
                    return;
                push(t * -std::min(aFriction * j, speed / wt));
            }

            // a step (aH seconds, in aSubsteps): the bodies moved (under their accelerations) and turned (by their spin), held by
            // their joints, kept out of what they touch (aPlanes), its friction slowing them
            inline void step(std::vector<body>& aBodies, std::vector<joint> const& aJoints, std::vector<plane> const& aPlanes, float aH,
                std::uint32_t aSubsteps, float aRestitution, float aFriction)
            {
                constexpr float RollingResistance = 10.0f;  // (per second)
                constexpr float StaticSlip = 0.15f;         // (metres per second)
                constexpr float RestingSpeed = 0.3f;        // (metres per second: slower, touching something, it's brought to rest)
                constexpr float RestingDamping = 8.0f;      // (per second)
                constexpr float SoftDepenetration = 1.0f;   // (metres per second: as fast as a body is pushed out of a soft plane)
                // (how deep a point is in a plane)
                auto const depth = [&](plane const& aPlane, vec3f const& aPoint) { return (aPlane.point - aPoint).dot(aPlane.normal); };
                auto const dt = aH / static_cast<float>(aSubsteps);
                thread_local std::vector<vec3f> points;     // (see extremities)
                // (as deep in what they touch as they start: moved out of it first, a move, not a speed (else they'd be flung out);
                // their joints kept together as they're moved (a few times over), so that a body moved out of something (e.g. made
                // inside it: a rifle dropped by the body it's dropped in) takes the bodies joined to it with it, rather than leaving
                // its joints apart, to be pulled together in a substep, and flung by it)
                for (int iteration = 0; iteration < 8; ++iteration)
                {
                    bool apart = false;
                    for (auto const& p : aPlanes)
                    {
                        extremities(aBodies[p.body], p.normal, points);
                        for (std::size_t k = 0u, count = points.size(); k < count; ++k)
                        {
                            auto& b = aBodies[p.body];
                            extremities(b, p.normal * -1.0f, points);
                            auto const point = points[k];
                            auto const d = depth(p, point);
                            if (d > 0.0f)
                            {
                                move_apart(b, nullptr, point - b.x, vec3f{}, p.normal * d, 0.0f, dt);
                                apart = apart || d > 0.01f;  // (deeper than resting on it: put in it)
                            }
                        }
                    }
                    if (!apart)
                        break;
                    for (auto const& j : aJoints)
                        solve_turning(aBodies[j.first], aBodies[j.second], j.made, dt);
                    for (auto const& j : aJoints)
                        solve_point(aBodies[j.first], aBodies[j.second], j.made, dt);
                }
                for (std::uint32_t s = 0u; s < aSubsteps; ++s)
                {
                    for (auto& b : aBodies)
                    {
                        b.x0 = b.x;
                        b.q0 = b.q;
                        if (b.inverseMass <= 0.0f)
                            continue;
                        b.v = b.v + b.acceleration * dt;
                        b.x = b.x + b.v * dt;
                        b.q = turned(b.q, b.w * dt);
                    }
                    // (joints and what they touch, twice over: else each undoes the other, and limbs pressed between them jitter)
                    for (int iteration = 0; iteration < 2; ++iteration)
                    {
                        for (auto const& j : aJoints)
                            solve_turning(aBodies[j.first], aBodies[j.second], j.made, dt);
                        for (auto const& j : aJoints)
                            solve_point(aBodies[j.first], aBodies[j.second], j.made, dt);
                        for (auto const& p : aPlanes)
                        {
                            extremities(aBodies[p.body], p.normal, points);
                            for (std::size_t k = 0u, count = points.size(); k < count; ++k)
                            {
                                // (each point in it pushed out of it, where it is now (the others having been); out of a soft one no
                                // faster than SoftDepenetration)
                                auto& b = aBodies[p.body];
                                extremities(b, p.normal * -1.0f, points);
                                auto const point = points[k];
                                auto d = depth(p, point);
                                if (d <= 0.0f)
                                    continue;
                                if (p.soft)
                                    d = std::min(d, SoftDepenetration * dt);
                                move_apart(b, nullptr, point - b.x, vec3f{}, p.normal * d, 0.0f, dt);
                                // (static friction: where it touches, slipping slowly (less than StaticSlip) this substep, held still)
                                auto const r = point - b.x;
                                auto const before = b.x0 + rotate(b.q0, rotate(conjugate(b.q), r));
                                auto slip = point - before;
                                slip = slip - p.normal * slip.dot(p.normal);
                                if (slip.magnitude() < StaticSlip * dt && slip.magnitude() > 1e-9f)
                                    move_apart(b, nullptr, r, vec3f{}, slip * -1.0f, 0.0f, dt);
                            }
                        }
                    }
                    for (auto& b : aBodies)
                    {
                        if (b.inverseMass <= 0.0f)
                            continue;
                        b.v = (b.x - b.x0) / dt;
                        auto dq = quaternion_multiply(b.q, conjugate(b.q0));
                        if (dq.w < 0.0f)
                            dq = dq * -1.0f;
                        b.w = vec3f{ dq.x, dq.y, dq.z } * (2.0f / dt);
                    }
                    for (auto const& j : aJoints)
                        solve_velocities(aBodies[j.first], aBodies[j.second], j.made, dt);
                    for (auto const& p : aPlanes)
                    {
                        extremities(aBodies[p.body], p.normal * -1.0f, points);
                        bool touched = false;
                        for (auto const& point : points)
                            if (depth(p, point) > -0.002f)
                            {
                                stop(aBodies[p.body], nullptr, point, p.normal, aRestitution, aFriction);
                                touched = true;
                            }
                        if (touched)
                        {
                            // (rolling and twisting on what it touches resisted: limbs aren't cylinders or balls; and, moving slowly,
                            // brought to rest)
                            auto& b = aBodies[p.body];
                            if (b.v.magnitude() < RestingSpeed && b.w.magnitude() < RestingSpeed * 10.0f)
                            {
                                auto const settle = 1.0f - std::min(RestingDamping * dt, 1.0f);
                                b.v = b.v * settle;
                                b.w = b.w * settle;
                            }
                            auto const twisting = p.normal * b.w.dot(p.normal);
                            b.w = b.w - (b.w - twisting) * std::min(RollingResistance * dt, 1.0f) - twisting * std::min(0.5f * RollingResistance * dt, 1.0f);
                        }
                    }
                }
            }

            // a contact: the first body moved along aNormal by aDepth separates it from the second (if any: else something that
            // doesn't move), touching at its deepest point; their speed into each other stopped (aRestitution of it bounced back),
            // along each other slowed (aFriction: the Coulomb coefficient)
            inline void touch(body& aFirst, body* aSecond, vec3f const& aNormal, float aDepth, float aRestitution, float aFriction)
            {
                constexpr float Slop = 0.0005f;
                auto const point = deepest(aFirst, aNormal * -1.0f);
                auto const r1 = point - aFirst.x;
                auto const r2 = aSecond ? point - aSecond->x : vec3f{};
                if (aDepth > Slop)
                    move_apart(aFirst, aSecond, r1, r2, aNormal * (aDepth - Slop), 0.0f, 1.0f);
                stop(aFirst, aSecond, point, aNormal, aRestitution, aFriction);
            }
        }
    }

    // the bodies joints join (this step's: from their rigid bodies and colliders, or a static collider's) and the joints, and
    // (between steps) their orientations (kept as quaternions while the game doesn't change their angles)
    template <typename ColliderType>
    struct simple_physics<ColliderType>::jointed
    {
        std::vector<joint_solver::body> bodies;
        std::vector<joint_solver::joint> joints;
        std::unordered_map<entity_id, std::size_t> index;
        struct kept
        {
            vec4f orientation;
            vec3f angle;
        };
        std::unordered_map<entity_id, kept> orientations;
        // (what they touched as last found (see respond), as planes: kept to through the next step)
        struct touching
        {
            entity_id body;
            vec3f point;
            vec3f normal;
            bool soft = false;
        };
        std::vector<touching> touched;
        std::vector<joint_solver::plane> planes;
        joint_solver::body* moving(entity_id aEntity)
        {
            auto const b = index.find(aEntity);
            return b != index.end() && bodies[b->second].inverseMass > 0.0f ? &bodies[b->second] : nullptr;
        }
    };

    // (3D) sleeping: a free body (with mass and a collider, not jointed, not accelerating itself) that has rested on something,
    // barely moving (slower than SleepSpeed, and turning so slowly its furthest point (its box's corner) moves slower than that
    // too (so a small body's jitter doesn't keep it awake: a paper clip turning at 0.1 rad/s moves its ends 1.5 mm a second);
    // without a box, turning slower than SleepSpin; touching it this step or the last, and as fast as a
    // step's fall more, for one resting on something touches it only every other step), for SleepTime is put to sleep: it isn't moved (nor
    // falls), its pairs with what isn't moving aren't tested (see collision_detector::set_resting), and what touches it finds it
    // immovable. It's woken by something touching it that moves faster than WakeSpeed, or pushes into it more than WakeDepth;
    // by the game changing its rigid body; by what it rested on (touched as it fell asleep) going, moving (more than WakeDepth)
    // or changing (its entity id reused for another: its collider's mask or number of points not the same, or it isn't where it
    // was); and (all of them are) by a collider without a
    // rigid body being added (one, still, put where one sleeps: their pair isn't tested; one with a rigid body wakes those it
    // touches, as it moves). n.b. not with universal gravitation, or without collision response.
    // (3D) Where pairs touched, from one step to the next (as each one's own points: see respond), and how hard they pushed
    // there: reused while they barely move against each other (no new points worked out), and their pushes the next step's
    // starting point (warm starting: resting things push much as they did)
    template <typename ColliderType>
    struct simple_physics<ColliderType>::contacts
    {
        static constexpr float Moved = 0.001f;      // metres: further, and its points are worked out again
        struct key
        {
            entity_id first;
            entity_id second;
            bool operator==(key const&) const = default;
        };
        struct key_hash
        {
            std::size_t operator()(key const& aKey) const
            {
                return std::hash<entity_id>{}(aKey.first) * 0x9e3779b97f4a7c15ull ^ std::hash<entity_id>{}(aKey.second);
            }
        };
        struct pair
        {
            std::uint64_t response = 0u;                    // (when they last touched)
            std::array<void const*, 2u> shapes = {};        // (their colliders' points: the same colliders?)
            std::array<std::size_t, 2u> sizes = {};
            std::uint32_t count = 0u;
            std::array<vec3f, 4u> firstLocal;               // (the points, in each one's space)
            std::array<vec3f, 4u> secondLocal;
            std::array<vec3f, 4u> impulse = {};             // (what pushed at each: along the normal, and each way across it)
        };
        std::unordered_map<key, pair, key_hash> pairs;
        std::uint64_t response = 0u;
    };

    template <typename ColliderType>
    struct simple_physics<ColliderType>::sleeping
    {
        static constexpr float SleepSpeed = 0.05f;  // metres per second
        static constexpr float SleepSpin = 0.05f;   // radians per second (a body without a box: see turning_slowly)
        static constexpr float SleepTime = 0.5f;    // seconds
        static constexpr float WakeSpeed = 0.1f;    // metres per second
        static constexpr float WakeDepth = 0.01f;   // metres

        std::unordered_map<entity_id, float> resting;           // (awake: how long it has been at rest)
        std::unordered_map<entity_id, rigid_body> asleep;       // (asleep: its rigid body as it was left)
        struct support
        {
            entity_id entity;
            std::uint64_t mask;
            std::size_t points;
            std::optional<vec3f> position;  // (its rigid body's, if it has one)
        };
        std::unordered_map<entity_id, std::vector<support>> supports;   // (asleep: what it rested on)
        std::unordered_set<entity_id> touched;
        std::unordered_set<entity_id> touchedBefore;    // (the step before's)
        std::vector<contact> contactsBefore;            // (the step before's)
        std::mutex requestedMutex;
        std::unordered_set<entity_id> requested;        // (to be put to sleep: see put_to_sleep)
        std::size_t colliders = 0u;
        std::size_t statics = 0u;                       // (colliders without a rigid body)

        bool is_asleep(entity_id aEntity) const
        {
            return asleep.contains(aEntity);
        }
        // (turning slowly enough to sleep: its furthest point (from its box's centre, half the box's diagonal) slower than SleepSpeed;
        // without a box, slower than SleepSpin)
        static bool turning_slowly(rigid_body const& aRigidBody, collider_type const& aCollider)
        {
            if (!aCollider.currentAabb)
                return aRigidBody.spin.magnitude() < SleepSpin;
            auto const radius = std::max((aCollider.currentAabb->max - aCollider.currentAabb->min).magnitude() / 2.0f, 0.01f);
            return aRigidBody.spin.magnitude() * radius < SleepSpeed;
        }
        bool enabled(simple_physics const& aPhysics) const
        {
            return aPhysics.iResponse.has_value() && !(aPhysics.universal_gravitation_enabled() && aPhysics.iPhysicalConstants.gravitationalConstant != 0.0);
        }
        void wake(simple_physics& aPhysics, entity_id aEntity)
        {
            if (asleep.erase(aEntity) != 0u)
                aPhysics.iCollisionDetector.set_resting(aEntity, false);
            supports.erase(aEntity);
            resting.erase(aEntity);
        }
        void wake_all(simple_physics& aPhysics)
        {
            for (auto const& s : asleep)
                aPhysics.iCollisionDetector.set_resting(s.first, false);
            asleep.clear();
            supports.clear();
            resting.clear();
        }
        // (before a step: those the game has changed, that are gone or jointed, or whose supports are gone or changed, woken; all
        // of them if a collider without a rigid body came)
        void check(simple_physics& aPhysics)
        {
            if (!enabled(aPhysics))
            {
                wake_all(aPhysics);
                return;
            }
            auto const count = aPhysics.iColliders.component_data().size();
            if (count != colliders)
            {
                colliders = count;
                std::size_t now = 0u;
                for (auto const& collider : aPhysics.iColliders.component_data())
                    if (auto const entity = aPhysics.iColliders.entity(collider); entity != null_entity && !aPhysics.iRigidBodies.has_entity_record_no_lock(entity))
                        ++now;
                bool const more = now > statics;
                statics = now;
                if (more)
                {
                    wake_all(aPhysics);
                    return;
                }
            }
            auto const gone = [&](support const& aSupport)
            {
                if (!aPhysics.iColliders.has_entity_record_no_lock(aSupport.entity) || aPhysics.iInfos.entity_record_no_lock(aSupport.entity).destroyed)
                    return true;
                auto const& collider = aPhysics.iColliders.entity_record_no_lock(aSupport.entity);
                if (collider.mask != aSupport.mask || collider.hull.size() != aSupport.points)
                    return true;
                bool const hasRigidBody = aPhysics.iRigidBodies.has_entity_record_no_lock(aSupport.entity);
                if (hasRigidBody != aSupport.position.has_value())
                    return true;
                return hasRigidBody && (aPhysics.iRigidBodies.entity_record_no_lock(aSupport.entity).position - *aSupport.position).magnitude() > WakeDepth;
            };
            for (auto s = asleep.begin(); s != asleep.end();)
            {
                auto const entity = s->first;
                bool wakes = !aPhysics.iRigidBodies.has_entity_record_no_lock(entity) || aPhysics.iInfos.entity_record_no_lock(entity).destroyed ||
                    aPhysics.iJointed->index.contains(entity);
                if (!wakes)
                {
                    auto const& now = aPhysics.iRigidBodies.entity_record_no_lock(entity);
                    auto const& left = s->second;
                    wakes = now.position != left.position || now.velocity != left.velocity || now.acceleration != left.acceleration ||
                        now.angle != left.angle || now.spin != left.spin || now.mass != left.mass;
                }
                if (!wakes)
                    if (auto const sup = supports.find(entity); sup != supports.end())
                        wakes = std::any_of(sup->second.begin(), sup->second.end(), gone);
                if (wakes)
                {
                    aPhysics.iCollisionDetector.set_resting(entity, false);
                    supports.erase(entity);
                    s = asleep.erase(s);
                }
                else
                    ++s;
            }
        }
        // (after detection, before the response: those touched by something moving, or pushed into, woken)
        void wake_touched(simple_physics& aPhysics, std::vector<contact> const& aContacts)
        {
            if (asleep.empty())
                return;
            auto const speed = [&](entity_id aEntity)
            {
                return aPhysics.iRigidBodies.has_entity_record_no_lock(aEntity) ? aPhysics.iRigidBodies.entity_record_no_lock(aEntity).velocity.magnitude() : 0.0f;
            };
            for (auto const& c : aContacts)
            {
                if (is_asleep(c.first) && (c.depth > WakeDepth || (!is_asleep(c.second) && speed(c.second) > WakeSpeed)))
                    wake(aPhysics, c.first);
                if (is_asleep(c.second) && (c.depth > WakeDepth || (!is_asleep(c.first) && speed(c.first) > WakeSpeed)))
                    wake(aPhysics, c.second);
            }
        }
        // (after the response: those at rest on something for long enough put to sleep)
        void update(simple_physics& aPhysics, std::vector<contact> const& aContacts, float aElapsed)
        {
            if (!enabled(aPhysics))
            {
                std::scoped_lock lock{ requestedMutex };
                requested.clear();
                return;
            }
            touchedBefore.swap(touched);
            touched.clear();
            for (auto const& c : aContacts)
            {
                touched.insert(c.first);
                touched.insert(c.second);
            }
            auto const fall = (aPhysics.iPhysicalConstants.uniformGravity ? aPhysics.iPhysicalConstants.uniformGravity->magnitude() : 0.0f) * aElapsed;
            // (those put to sleep (see put_to_sleep): now, if they can sleep, however they're moving)
            std::unordered_set<entity_id> toSleep;
            {
                std::scoped_lock lock{ requestedMutex };
                toSleep.swap(requested);
            }
            thread_local std::vector<entity_id> fellAsleep;
            fellAsleep.clear();
            for (auto& rigidBody : aPhysics.iRigidBodies.component_data())
            {
                auto const entity = aPhysics.iRigidBodies.entity(rigidBody);
                if (is_asleep(entity))
                    continue;
                bool const canSleep = rigidBody.mass > 0.0f &&
                    !aPhysics.iInfos.entity_record_no_lock(entity).destroyed && aPhysics.iColliders.has_entity_record_no_lock(entity) &&
                    !aPhysics.iJointed->index.contains(entity) && rigidBody.acceleration == vec3f{};
                bool const put = canSleep && !toSleep.empty() && toSleep.contains(entity);
                bool const candidate = put || (canSleep && (touched.contains(entity) || touchedBefore.contains(entity)) &&
                    rigidBody.velocity.magnitude() < SleepSpeed + fall && turning_slowly(rigidBody, aPhysics.iColliders.entity_record_no_lock(entity)));
                if (!candidate)
                {
                    resting.erase(entity);
                    continue;
                }
                auto& time = resting[entity];
                time += aElapsed;
                if (time < SleepTime && !put)
                    continue;
                resting.erase(entity);
                rigidBody.velocity = vec3f{};
                rigidBody.spin = vec3f{};
                asleep[entity] = rigidBody;
                aPhysics.iCollisionDetector.set_resting(entity, true);
                fellAsleep.push_back(entity);
            }
            // (what those that fell asleep rested on: what they touched this step or the last)
            if (!fellAsleep.empty())
            {
                // (each with each thing it touched, in order, once)
                thread_local std::vector<std::pair<entity_id, entity_id>> partners;
                partners.clear();
                std::sort(fellAsleep.begin(), fellAsleep.end());
                auto const fell = [&](entity_id aEntity) { return std::binary_search(fellAsleep.begin(), fellAsleep.end(), aEntity); };
                for (auto const* list : std::array<std::vector<contact> const*, 2u>{ &aContacts, &contactsBefore })
                    for (auto const& c : *list)
                    {
                        if (fell(c.first))
                            partners.emplace_back(c.first, c.second);
                        if (fell(c.second))
                            partners.emplace_back(c.second, c.first);
                    }
                std::sort(partners.begin(), partners.end());
                partners.erase(std::unique(partners.begin(), partners.end()), partners.end());
                auto next = partners.begin();
                for (auto const entity : fellAsleep)
                {
                    auto& list = supports[entity];
                    list.clear();
                    for (; next != partners.end() && next->first == entity; ++next)
                    {
                        auto const other = next->second;
                        if (aPhysics.iColliders.has_entity_record_no_lock(other))
                        {
                            auto const& collider = aPhysics.iColliders.entity_record_no_lock(other);
                            std::optional<vec3f> position;
                            if (aPhysics.iRigidBodies.has_entity_record_no_lock(other))
                                position = aPhysics.iRigidBodies.entity_record_no_lock(other).position;
                            list.push_back(support{ other, collider.mask, collider.hull.size(), position });
                        }
                    }
                }
            }
            contactsBefore = aContacts;
        }
    };

    template <typename ColliderType>
    void simple_physics<ColliderType>::put_to_sleep(entity_id aEntity)
    {
        std::scoped_lock lock{ iSleeping->requestedMutex };
        iSleeping->requested.insert(aEntity);
    }

    template <typename ColliderType>
    simple_physics<ColliderType>::simple_physics(i_ecs& aEcs) :
        system<rigid_body, ColliderType>{ aEcs },
        iTime{ aEcs.system<game::time>() },
        iWorldClock{ aEcs.shared_component<game::clock>()[0] },
        iGameWorld{ aEcs.system<game_world>() },
        iCollisionDetector{ aEcs.system<collision_detector_t<ColliderType>>() },
        iPhysicalConstants{ standard_physics(aEcs) },
        iInfos{ aEcs.component<entity_info>() },
        iRigidBodies{ aEcs.component<rigid_body>() },
        iColliders{ aEcs.component<collider_type>() },
        iJointed{ std::make_unique<jointed>() },
        iSleeping{ std::make_unique<sleeping>() },
        iContactCache{ std::make_unique<contacts>() }
    {
        iSink += iCollisionDetector.Contact([this](entity_id aFirst, entity_id aSecond, vec3 const& aNormal, scalar aDepth)
        {
            if (!iResponse)
                return;
            std::scoped_lock lock{ iContactsMutex };
            iContacts.push_back(contact{ aFirst, aSecond, aNormal.as<float>(), static_cast<float>(aDepth) });
        });
        this->start_thread_if();
    }

    template <typename ColliderType>
    simple_physics<ColliderType>::~simple_physics()
    {
        // (nothing left resting for the collision detector: see sleeping)
        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            if (!iSleeping->asleep.empty())
                iCollisionDetector.clear_resting();
    }

    template <typename ColliderType>
    const system_id& simple_physics<ColliderType>::id() const
    {
        return meta::id();
    }

    template <typename ColliderType>
    const i_string& simple_physics<ColliderType>::name() const
    {
        return meta::name();
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::apply()
    {
        if (!this->can_apply())
            throw cannot_apply();
        if (this->paused())
            return false;
        if (iGameWorld.physics_pump() != physics_pump::Event)
            return false;

        return step_until(iTime.system_time());
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::step(std::uint32_t aSteps)
    {
        if (!this->can_apply())
            throw cannot_apply();
        if (this->paused())
            return false;
        if (iGameWorld.physics_pump() != physics_pump::Step || aSteps == 0u)
            return false;

        return step_until(iWorldClock.time.load() + iWorldClock.timestep * static_cast<step_time>(aSteps) - 1);
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::step_until(step_time aTime)
    {
        this->start_update();

        std::optional<scoped_component_lock<decltype(iRigidBodies), decltype(iColliders)>> lock;
        lock.emplace(iRigidBodies, iColliders);

        auto const now = aTime;
        auto const uniformGravity = iPhysicalConstants.uniformGravity != std::nullopt ?
            *iPhysicalConstants.uniformGravity : vec3f{};
        bool didWork = false;
        auto currentTimestep = iWorldClock.timestep;
        auto previousTime = iWorldClock.time.load();
        auto nextTime = previousTime + currentTimestep;
        while ((previousTime = iWorldClock.time.load()) <= now)
        {
            auto elapsedTime = static_cast<float>(from_step_time(nextTime - previousTime).count());
            this->start_update(1);
            iGameWorld.ApplyingPhysics(previousTime);
            this->start_update(2);
            if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            {
                gather_jointed();
                iSleeping->check(*this);
            }
            bool useUniversalGravitation = (universal_gravitation_enabled() && iPhysicalConstants.gravitationalConstant != 0.0);
            if (useUniversalGravitation)
                iRigidBodies.sort([](const rigid_body& lhs, const rigid_body& rhs) { return lhs.mass > rhs.mass; });
            auto firstMassless = useUniversalGravitation ?
                std::find_if(iRigidBodies.component_data().begin(), iRigidBodies.component_data().end(), [](const rigid_body& body) { return body.mass == 0.0; }) :
                iRigidBodies.component_data().begin();
            for (auto& rigidBody1 : iRigidBodies.component_data())
            {
                auto entity1 = iRigidBodies.entity(rigidBody1);
                auto const& entity1Info = iInfos.entity_record_no_lock(entity1);
                if (entity1Info.destroyed)
                    continue; // todo: add support for skip iterators
                didWork = true;
                vec3f totalForce = rigidBody1.mass * uniformGravity;
                if (useUniversalGravitation)
                {
                    for (auto iterRigidBody2 = iRigidBodies.component_data().begin(); iterRigidBody2 != firstMassless; ++iterRigidBody2)
                    {
                        auto& rigidBody2 = *iterRigidBody2;
                        auto entity2 = iRigidBodies.entity(rigidBody2);
                        auto const& entity2Info = iInfos.entity_record(entity2);
                        if (entity2Info.destroyed)
                            continue; // todo: add support for skip iterators
                        vec3f distance = rigidBody1.position - rigidBody2.position;
                        if (distance.magnitude() > 0.0f) // avoid division by zero or rigidBody1 == rigidBody2
                            totalForce += -iPhysicalConstants.gravitationalConstant * rigidBody2.mass * rigidBody1.mass * distance / std::pow(distance.magnitude(), 3.0f);
                    }
                }
                if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
                {
                    // (a jointed body: moved by the joint solver, below)
                    if (auto* jointedBody = iJointed->moving(entity1))
                    {
                        jointedBody->acceleration = totalForce / rigidBody1.mass + rotation_matrix(rigidBody1.angle) * rigidBody1.acceleration;
                        continue;
                    }
                    // (asleep: not moved, see sleeping)
                    if (iSleeping->is_asleep(entity1))
                        continue;
                }
                // GCSE-level physics (Newtonian) going on here... :)
                // v = u + at
                // F = ma; a = F/m
                auto v0 = rigidBody1.velocity;
                auto p0 = rigidBody1.position;
                auto a0 = rigidBody1.angle;
                rigidBody1.velocity = v0 + ((rigidBody1.mass == 0.0f ? vec3f{} : totalForce / rigidBody1.mass) + 
                    (rotation_matrix(rigidBody1.angle) * rigidBody1.acceleration)).scale(vec3f{ elapsedTime, elapsedTime, elapsedTime });
                rigidBody1.position = rigidBody1.position + vec3f{ 1.0f, 1.0f, 1.0f }.scale(elapsedTime * (v0 + rigidBody1.velocity) / 2.0f);
                if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
                {
                    // (turned by its spin (an angular velocity, in the world), as a rotation: its angles (about z, then y, then x) don't
                    // add up as a rotation's do, but for one about a single axis)
                    if (rigidBody1.spin != vec3f{})
                        rigidBody1.angle = engine_physics_detail::quaternion_to_euler(joint_solver::turned(engine_physics_detail::euler_to_quaternion(rigidBody1.angle),
                            rigidBody1.spin * elapsedTime));
                }
                else
                    rigidBody1.angle = (rigidBody1.angle + rigidBody1.spin * elapsedTime) % (2.0f * boost::math::constants::pi<float>());
                if (p0 != rigidBody1.position || a0 != rigidBody1.angle)
                    set_render_cache_dirty_no_lock(this->ecs(), entity1);
            }
            if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            {
                if (!iJointed->joints.empty())
                {
                    // (in substeps of at most a 960th of a second)
                    auto const substeps = std::max(4u, static_cast<std::uint32_t>(std::ceil(elapsedTime * 960.0f)));
                    joint_solver::step(iJointed->bodies, iJointed->joints, iJointed->planes, elapsedTime, substeps,
                        iResponse ? iResponse->restitution : 0.0f, iResponse ? iResponse->friction : 0.5f);
                    write_back_jointed();
                }
            }
            this->end_update(2);
            {
                iCollisionDetector.apply();
                if (iResponse)
                {
                    thread_local std::vector<contact> contacts;     // (its capacity and iContacts' swapped, each step)
                    contacts.clear();
                    {
                        std::scoped_lock lock2{ iContactsMutex };
                        contacts.swap(iContacts);
                    }
                    if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
                        iSleeping->wake_touched(*this, contacts);
                    respond(contacts, elapsedTime);
                    if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
                        iSleeping->update(*this, contacts, elapsedTime);
                }
                iTime.apply();
            }
            if (didWork)
                iGameWorld.PhysicsApplied(previousTime);
            iWorldClock.time.store(nextTime);
            currentTimestep = std::min(static_cast<i64>(currentTimestep * iWorldClock.timestepGrowth), 
                std::max(iWorldClock.timestep, iWorldClock.maximumTimestep));
            nextTime += currentTimestep;
            this->end_update(1);
        }

        lock.reset();

        this->end_update();

        return didWork;
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::universal_gravitation_enabled() const
    {
        return this->ecs().template system<game_world>().universal_gravitation_enabled();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::enable_universal_gravitation()
    {
        return this->ecs().template system<game_world>().enable_universal_gravitation();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::disable_universal_gravitation()
    {
        return this->ecs().template system<game_world>().disable_universal_gravitation();
    }

    template <typename ColliderType>
    bool simple_physics<ColliderType>::collision_response_enabled() const
    {
        return iResponse.has_value();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::enable_collision_response(float aRestitution, float aFriction)
    {
        iResponse = response{ aRestitution, aFriction };
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::disable_collision_response()
    {
        iResponse = std::nullopt;
        std::scoped_lock lock{ iContactsMutex };
        iContacts.clear();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::respond(std::vector<contact> const& aContacts, float aElapsed)
    {
        // (overlaps this small are left: resting bodies don't jitter)
        constexpr float Slop = 0.0005f;
        // (then, for those not jointed, their speeds into each other stopped again, a few times over: one on another, on another,
        // on the floor, each brought to rest by the one under it, not left falling (and never asleep) as the one under it is stopped)
        constexpr int VelocityIterations = 6;
        struct pair
        {
            rigid_body* first;
            rigid_body* second;
            vec3f normal;
            float w1;
            float w2;
        };
        thread_local std::vector<pair> pairs;
        pairs.clear();
        // (3D: what touches, where (each body: its collider's points as it is placed, and how hard it is to turn), and the points
        // where they touch: their speeds into each other there stopped, a few times over (sequential impulses, accumulated: never
        // pulling them together), turning them: so a body on another's edge, its centre of mass over nothing, tips off it)
        struct solid
        {
            rigid_body* body = nullptr;
            float inverseMass = 0.0f;
            joint_solver::tensor inverseInertia{};
            vec3f centre;
            box_collider_3d const* collider = nullptr;
            mat44 placement = mat44::identity();
            // (its collider's points as it is placed (in worldPoints, below): found once, if needed (see place))
            std::size_t worldBegin = 0u;
            std::size_t worldCount = 0u;
            bool placed = false;
        };
        struct touch_point
        {
            solid* a;
            solid* b;
            vec3f ra;
            vec3f rb;
            vec3f normal;
            float target;       // (its speed apart along the normal, after: bouncing back)
            vec3f impulse;      // (what pushes: along the normal, and along each way across it (see solve))
            vec3f* kept;        // (that, kept for the next step: see contacts)
        };
        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            ++iContactCache->response;
        thread_local std::unordered_map<entity_id, solid> solidsHere;
        thread_local std::vector<touch_point> touchPointsHere;
        thread_local std::vector<vec3f> worldPointsHere;
        auto& solids = solidsHere;      // (named: the physics threads (see physics_parallel) see this thread's)
        auto& touchPoints = touchPointsHere;
        auto& worldPoints = worldPointsHere;
        solids.clear();
        touchPoints.clear();
        worldPoints.clear();
        bool touchedJointed = false;
        // (a point placed by a placement; a placement's inverse (affine: its linear part by its adjugate))
        auto const placed = [](mat44 const& aM, vec3f const& aPoint)
        {
            return vec3f{ static_cast<float>(aM[0][0] * aPoint.x + aM[1][0] * aPoint.y + aM[2][0] * aPoint.z + aM[3][0]),
                static_cast<float>(aM[0][1] * aPoint.x + aM[1][1] * aPoint.y + aM[2][1] * aPoint.z + aM[3][1]),
                static_cast<float>(aM[0][2] * aPoint.x + aM[1][2] * aPoint.y + aM[2][2] * aPoint.z + aM[3][2]) };
        };
        auto const local_of = [](mat44 const& aM)
        {
            auto const a = aM[0][0], b = aM[1][0], c = aM[2][0];
            auto const d = aM[0][1], e = aM[1][1], f = aM[2][1];
            auto const g = aM[0][2], h = aM[1][2], i = aM[2][2];
            auto const determinant = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
            mat44 result = mat44::identity();
            if (determinant == 0.0)
                return result;
            auto const k = 1.0 / determinant;
            result[0][0] = (e * i - f * h) * k; result[1][0] = (c * h - b * i) * k; result[2][0] = (b * f - c * e) * k;
            result[0][1] = (f * g - d * i) * k; result[1][1] = (a * i - c * g) * k; result[2][1] = (c * d - a * f) * k;
            result[0][2] = (d * h - e * g) * k; result[1][2] = (b * g - a * h) * k; result[2][2] = (a * e - b * d) * k;
            for (int row = 0; row < 3; ++row)
                result[3][row] = -(result[0][row] * aM[3][0] + result[1][row] * aM[3][1] + result[2][row] * aM[3][2]);
            return result;
        };
        // (generic: made only for 3D, where called)
        auto const solid_of = [&](auto aEntity, auto* aBody, float aInverseMass) -> solid*
        {
            auto [existing, made] = solids.try_emplace(aEntity);
            auto& result = existing->second;
            if (!made)
                return &result;
            result.body = aBody;
            result.inverseMass = aInverseMass;
            if (!iColliders.has_entity_record_no_lock(aEntity))
            {
                result.centre = aBody ? aBody->position : vec3f{};
                return &result;
            }
            auto const& collider = iColliders.entity_record_no_lock(aEntity);
            result.collider = &collider;
            if (collider.currentTransformation)
                result.placement = *collider.currentTransformation;
            else if (collider.transformation)
                result.placement = collider.transformation->template as<scalar>();
            auto const& m = result.placement;
            auto const local = collider.untransformedAabb ? *collider.untransformedAabb : to_aabb(collider.hull);
            auto const rounding = collider.radius;
            result.centre = aBody ? aBody->position : vec3f{ static_cast<float>(m[3][0]), static_cast<float>(m[3][1]), static_cast<float>(m[3][2]) };
            if (aBody && aInverseMass > 0.0f)
            {
                // (as a solid box of its mass, its collider's; no moment less than a quarter of its greatest (see joint_solver::
                // inverse_inertia), turned as it is)
                auto const e = (local.max - local.min) + vec3f{ 2.0f * rounding, 2.0f * rounding, 2.0f * rounding };
                vec3f moments = vec3f{ e.y * e.y + e.z * e.z, e.x * e.x + e.z * e.z, e.x * e.x + e.y * e.y } * (aBody->mass / 12.0f);
                auto const greatest = std::max({ moments.x, moments.y, moments.z });
                for (int i = 0; i < 3; ++i)
                    moments[i] = std::max({ moments[i], 0.25f * greatest, 1e-9f });
                auto const r = engine_physics_detail::to_rotation_matrix(engine_physics_detail::euler_to_quaternion(aBody->angle));
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                    {
                        float sum = 0.0f;
                        for (int k = 0; k < 3; ++k)
                            sum += r[k][i] * r[k][j] / moments[k];
                        result.inverseInertia[i * 3 + j] = sum;
                    }
            }
            return &result;
        };
        // (a body's collider's points as it is placed (in worldPoints, from worldBegin: room made for them), if it has any facing
        // others (see facing))
        auto const has_points = [](solid const& aSolid)
        {
            return aSolid.collider != nullptr && aSolid.collider->shape != collider_shape::Triangles && !aSolid.collider->hull.empty();
        };
        auto const point_count = [](solid const& aSolid) -> std::size_t
        {
            return aSolid.collider->shape == collider_shape::Box ? 8u : aSolid.collider->hull.size();
        };
        auto const place = [&](solid const& aSolid)
        {
            auto const& collider = *aSolid.collider;
            mat44f const m = aSolid.placement.template as<float>();
            auto* to = worldPoints.data() + aSolid.worldBegin;
            auto const place = [&](vec3f const& aPoint)
            {
                *to++ = vec3f{ m[0][0] * aPoint.x + m[1][0] * aPoint.y + m[2][0] * aPoint.z + m[3][0],
                    m[0][1] * aPoint.x + m[1][1] * aPoint.y + m[2][1] * aPoint.z + m[3][1],
                    m[0][2] * aPoint.x + m[1][2] * aPoint.y + m[2][2] * aPoint.z + m[3][2] };
            };
            if (collider.shape == collider_shape::Box)
            {
                auto const box = collider.untransformedAabb ? *collider.untransformedAabb : to_aabb(collider.hull);
                for (int corner = 0; corner < 8; ++corner)
                    place(vec3f{ (corner & 1) ? box.max.x : box.min.x, (corner & 2) ? box.max.y : box.min.y, (corner & 4) ? box.max.z : box.min.z });
            }
            else
                for (auto const& point : collider.hull)
                    place(point.template as<float>());
        };
        // (a body's points facing the other (aFacing: the way to the other), as far that way as any, give or take aTolerance (its
        // rounding added); and how far that way they reach: its points placed (see place))
        auto const facing = [&](solid const& aSolid, vec3f const& aFacing, float aTolerance, std::vector<vec3f>& aPoints) -> float
        {
            if (!has_points(aSolid))
                return -std::numeric_limits<float>::infinity();
            auto const& collider = *aSolid.collider;
            auto const* const first = worldPoints.data() + aSolid.worldBegin;
            auto const* const last = first + aSolid.worldCount;
            float extreme = -std::numeric_limits<float>::infinity();
            for (auto const* w = first; w != last; ++w)
                extreme = std::max(extreme, w->dot(aFacing));
            for (auto const* w = first; w != last; ++w)
                if (w->dot(aFacing) >= extreme - aTolerance)
                    aPoints.push_back(*w);
            return extreme + collider.radius;
        };
        // (2D, across the normal: a convex hull, anticlockwise (monotone chain); and one clipped by another (Sutherland-Hodgman))
        using flat = vec2f;
        auto const convex = [](std::vector<flat>& aPoints)
        {
            std::sort(aPoints.begin(), aPoints.end(), [](flat const& a, flat const& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
            if (aPoints.size() < 3u)
                return;
            auto const turn = [](flat const& o, flat const& a, flat const& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
            thread_local std::vector<flat> hull;    // (swapped with aPoints, below: their capacities too)
            hull.resize(2u * aPoints.size());
            std::size_t k = 0u;
            for (std::size_t i = 0u; i < aPoints.size(); ++i)
            {
                while (k >= 2u && turn(hull[k - 2u], hull[k - 1u], aPoints[i]) <= 1e-12f)
                    --k;
                hull[k++] = aPoints[i];
            }
            for (std::size_t i = aPoints.size() - 1u, lower = k + 1u; i > 0u; --i)
            {
                while (k >= lower && turn(hull[k - 2u], hull[k - 1u], aPoints[i - 1u]) <= 1e-12f)
                    --k;
                hull[k++] = aPoints[i - 1u];
            }
            hull.resize(k > 1u ? k - 1u : k);
            aPoints.swap(hull);
        };
        // (a contact (3D): where they touch (up to four points) worked out (see work_out: on the physics threads), then its touch
        // points made, in order (see touch_points); its bodies' speeds as they were when it came (what's touched after moves them))
        struct touching
        {
            contact const* source;
            solid* a;
            solid* b;
            typename contacts::pair* kept;
            std::uint64_t previous;         // (when they last touched, as it was: see contacts)
            bool again;                     // (touching already, this step: worked out after the others)
            std::array<vec3f, 4u> motion;   // (a's velocity and spin, then b's)
            std::size_t count = 0u;
            std::array<vec3f, 4u> points;
            std::array<vec3f, 4u> impulses = {};
        };
        thread_local std::vector<touching> touchingsHere;
        auto& touchings = touchingsHere;    // (named: the physics threads see this thread's)
        touchings.clear();
        auto const add_contact_points = [&](contact const& aContact, auto* aFirst, auto* aSecond, float aW1, float aW2)
        {
            auto& t = touchings.emplace_back();
            t.source = &aContact;
            t.a = solid_of(aContact.first, aFirst, aW1);
            t.b = solid_of(aContact.second, aSecond, aW2);
            t.kept = &iContactCache->pairs[typename contacts::key{ aContact.first, aContact.second }];
            t.previous = t.kept->response;
            t.again = t.previous == iContactCache->response;
            t.kept->response = iContactCache->response;
            t.motion = { t.a->body ? t.a->body->velocity : vec3f{}, t.a->body ? t.a->body->spin : vec3f{},
                t.b->body ? t.b->body->velocity : vec3f{}, t.b->body ? t.b->body->spin : vec3f{} };
        };
        auto const work_out = [&](touching& aTouching)
        {
            auto const& aContact = *aTouching.source;
            auto* const a = aTouching.a;
            auto* const b = aTouching.b;
            auto& kept = *aTouching.kept;
            auto const& n = aContact.normal;
            auto const t1 = (std::abs(n.x) < 0.9f ? vec3f{ 1.0f, 0.0f, 0.0f } : vec3f{ 0.0f, 1.0f, 0.0f }).cross(n).normalized();
            auto const t2 = n.cross(t1);
            // (as they touched the step before, if they're the same and have barely moved against each other: its points, and
            // what pushed there (to start from: see the solve, below); see contacts)
            std::array<void const*, 2u> const shapes = { a->collider ? a->collider->hull.data() : nullptr, b->collider ? b->collider->hull.data() : nullptr };
            std::array<std::size_t, 2u> const sizes = { a->collider ? a->collider->hull.size() : 0u, b->collider ? b->collider->hull.size() : 0u };
            thread_local std::vector<vec3f> points;
            points.clear();
            bool reused = aTouching.previous + 1u == iContactCache->response && kept.shapes == shapes && kept.sizes == sizes && kept.count > 0u;
            for (std::uint32_t k = 0u; reused && k < kept.count; ++k)
            {
                auto const onFirst = placed(a->placement, kept.firstLocal[k]);
                auto const onSecond = placed(b->placement, kept.secondLocal[k]);
                if ((onFirst - onSecond).magnitude() > contacts::Moved)
                    reused = false;
                else
                    points.push_back((onFirst + onSecond) / 2.0f);
            }
            std::array<vec3f, 4u> impulses = {};
            if (reused)
                impulses = kept.impulse;
            else
            {
                points.clear();
                // (each one's points facing the other (the first's against the normal), seen along the normal: where they touch, the
                // overlap of their outlines (two wires crossing: where they cross), halfway between them)
                thread_local std::vector<vec3f> pointsA;
                thread_local std::vector<vec3f> pointsB;
                pointsA.clear();
                pointsB.clear();
                auto const tolerance = 0.003f + std::max(aContact.depth, 0.0f);
                auto const reachA = facing(*a, n * -1.0f, tolerance, pointsA);
                auto const reachB = facing(*b, n, tolerance, pointsB);
                thread_local std::vector<flat> outlineA;
                thread_local std::vector<flat> outlineB;
                thread_local std::vector<flat> overlap;
                outlineA.clear();
                outlineB.clear();
                for (auto const& p : pointsA)
                    outlineA.push_back(flat{ p.dot(t1), p.dot(t2) });
                for (auto const& p : pointsB)
                    outlineB.push_back(flat{ p.dot(t1), p.dot(t2) });
                convex(outlineA);
                convex(outlineB);
                overlap.clear();
                if (outlineA.empty() || outlineB.empty())
                    overlap = outlineA.empty() ? outlineB : outlineA;
                else if (outlineA.size() < 3u || outlineB.size() < 3u)
                {
                    // (a point or an edge: its points nearest the other's outline's middle; or, both edges, where they cross)
                    auto const& thin = outlineA.size() <= outlineB.size() ? outlineA : outlineB;
                    auto const& other = outlineA.size() <= outlineB.size() ? outlineB : outlineA;
                    if (thin.size() == 2u && other.size() == 2u)
                    {
                        auto const d1 = thin[1] - thin[0];
                        auto const d2 = other[1] - other[0];
                        auto const denominator = d1.x * d2.y - d1.y * d2.x;
                        if (std::abs(denominator) > 1e-9f)
                        {
                            auto const w = other[0] - thin[0];
                            auto const s = std::clamp((w.x * d2.y - w.y * d2.x) / denominator, 0.0f, 1.0f);
                            overlap.push_back(thin[0] + d1 * s);
                        }
                        else
                            overlap = thin;
                    }
                    else
                        overlap = thin;
                }
                else
                {
                    overlap = outlineA;
                    thread_local std::vector<flat> input;
                    for (std::size_t edge = 0u; edge < outlineB.size() && !overlap.empty(); ++edge)
                    {
                        auto const& p = outlineB[edge];
                        auto const& q = outlineB[(edge + 1u) % outlineB.size()];
                        auto const side = [&](flat const& r) { return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x); };
                        input.swap(overlap);
                        overlap.clear();
                        for (std::size_t i = 0u; i < input.size(); ++i)
                        {
                            auto const& current = input[i];
                            auto const& next = input[(i + 1u) % input.size()];
                            auto const sc = side(current);
                            auto const sn = side(next);
                            if (sc >= 0.0f)
                                overlap.push_back(current);
                            if ((sc >= 0.0f) != (sn >= 0.0f))
                                overlap.push_back(current + (next - current) * (sc / (sc - sn)));
                        }
                    }
                    // (not overlapping (a touch at an edge's end): the nearer outline's points)
                    if (overlap.empty())
                        overlap = outlineA.size() <= outlineB.size() ? outlineA : outlineB;
                }
                if (overlap.empty())
                    overlap.push_back(flat{ a->centre.dot(t1), a->centre.dot(t2) });
                // (at most four: those furthest out across the normal, either way, two ways)
                if (overlap.size() > 4u)
                {
                    std::array<std::size_t, 4u> pick{};
                    std::array<float, 4u> best{ std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
                        std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() };
                    for (std::size_t i = 0u; i < overlap.size(); ++i)
                    {
                        if (overlap[i].x < best[0]) { best[0] = overlap[i].x; pick[0] = i; }
                        if (overlap[i].x > best[1]) { best[1] = overlap[i].x; pick[1] = i; }
                        if (overlap[i].y < best[2]) { best[2] = overlap[i].y; pick[2] = i; }
                        if (overlap[i].y > best[3]) { best[3] = overlap[i].y; pick[3] = i; }
                    }
                    std::sort(pick.begin(), pick.end());
                    thread_local std::vector<flat> four;
                    four.clear();
                    for (std::size_t k = 0u; k < pick.size(); ++k)
                        if (k == 0u || pick[k] != pick[k - 1u])
                            four.push_back(overlap[pick[k]]);
                    overlap.swap(four);
                }
                // (halfway between them along the normal: the first's furthest towards the second (-reachA along it), the second's
                // furthest towards the first)
                auto const along = std::isfinite(reachA) && std::isfinite(reachB) ? (reachB - reachA) / 2.0f :
                    std::isfinite(reachA) ? -reachA : std::isfinite(reachB) ? reachB : a->centre.dot(n);
                for (auto const& o : overlap)
                    points.push_back(t1 * o.x + t2 * o.y + n * along);
                // (what pushed where they touched before, at the nearest of its points now (within 2 cm))
                auto const inverse = local_of(a->placement);
                for (std::size_t k = 0u; k < points.size() && k < 4u && aTouching.previous + 1u == iContactCache->response && kept.shapes == shapes; ++k)
                {
                    auto const local = placed(inverse, points[k]);
                    float nearest = 0.02f;
                    for (std::uint32_t j = 0u; j < kept.count; ++j)
                        if (auto const d = (kept.firstLocal[j] - local).magnitude(); d < nearest)
                        {
                            nearest = d;
                            impulses[k] = kept.impulse[j];
                        }
                }
                kept.count = static_cast<std::uint32_t>(std::min<std::size_t>(points.size(), 4u));
                auto const inverseSecond = local_of(b->placement);
                for (std::uint32_t k = 0u; k < kept.count; ++k)
                {
                    kept.firstLocal[k] = placed(inverse, points[k]);
                    kept.secondLocal[k] = placed(inverseSecond, points[k]);
                }
                kept.shapes = shapes;
                kept.sizes = sizes;
            }
            kept.impulse.fill(vec3f{});
            aTouching.count = std::min<std::size_t>(points.size(), 4u);
            std::copy(points.begin(), points.begin() + aTouching.count, aTouching.points.begin());
            aTouching.impulses = impulses;
        };
        auto const touch_points = [&](touching const& aTouching)
        {
            auto const velocity_at = [](solid const& aSolid, vec3f const& aVelocity, vec3f const& aSpin, vec3f const& aR)
            {
                return aSolid.body ? aVelocity + aSpin.cross(aR) : vec3f{};
            };
            auto const& m = aTouching.motion;
            for (std::size_t index = 0u; index < aTouching.count; ++index)
            {
                auto const& point = aTouching.points[index];
                touch_point t{ aTouching.a, aTouching.b, point - aTouching.a->centre, point - aTouching.b->centre, aTouching.source->normal, 0.0f,
                    aTouching.impulses[index], &aTouching.kept->impulse[index] };
                // (bouncing back only if hitting it hard: else resting things jitter)
                auto const into = (velocity_at(*aTouching.a, m[0], m[1], t.ra) - velocity_at(*aTouching.b, m[2], m[3], t.rb)).dot(t.normal);
                t.target = into < -1.0f ? -iResponse->restitution * into : 0.0f;
                touchPoints.push_back(t);
            }
        };
        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            iJointed->touched.clear();
        for (auto const& c : aContacts)
        {
            if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            {
                // a jointed body: touching where it touches (and so turned); what it touches (if it moves) moved as a body that
                // doesn't turn (unless it's jointed too)
                auto* const first = iJointed->moving(c.first);
                auto* const second = iJointed->moving(c.second);
                if (first || second)
                {
                    auto const other = [&](entity_id aEntity) -> std::optional<joint_solver::body>
                    {
                        if (!iRigidBodies.has_entity_record_no_lock(aEntity) || iInfos.entity_record_no_lock(aEntity).destroyed)
                            return {};
                        auto const& rigidBody = iRigidBodies.entity_record_no_lock(aEntity);
                        // (asleep: immovable, see sleeping)
                        if (rigidBody.mass <= 0.0f || iSleeping->is_asleep(aEntity))
                            return {};
                        joint_solver::body b;
                        b.entity = aEntity;
                        b.inverseMass = 1.0f / rigidBody.mass;
                        b.x = rigidBody.position;
                        b.v = rigidBody.velocity;
                        return b;
                    };
                    auto const update = [&](joint_solver::body const& aBody)
                    {
                        auto& rigidBody = iRigidBodies.entity_record_no_lock(aBody.entity);
                        rigidBody.position = aBody.x;
                        rigidBody.velocity = aBody.v;
                        set_render_cache_dirty_no_lock(this->ecs(), aBody.entity);
                    };
                    // (what a jointed body touches, if not jointed too: a plane, kept to through the next step; a moving body's soft:
                    // it moves on, and it's pushed away as well (see touch))
                    auto const plane = [&](joint_solver::body& aBody, vec3f const& aNormal, float aDepth, entity_id aOther)
                    {
                        auto const point = joint_solver::deepest(aBody, aNormal * -1.0f) + aNormal * aDepth;
                        iJointed->touched.push_back(typename jointed::touching{ aBody.entity, point, aNormal, other(aOther).has_value() });
                    };
                    if (first && !second)
                        plane(*first, c.normal, c.depth, c.second);
                    else if (second && !first)
                        plane(*second, c.normal * -1.0f, c.depth, c.first);
                    if (first)
                    {
                        auto otherBody = second ? std::optional<joint_solver::body>{} : other(c.second);
                        joint_solver::touch(*first, second ? second : otherBody ? &*otherBody : nullptr, c.normal, c.depth, iResponse->restitution, iResponse->friction);
                        if (otherBody)
                            update(*otherBody);
                    }
                    else
                    {
                        auto otherBody = other(c.first);
                        joint_solver::touch(*second, otherBody ? &*otherBody : nullptr, c.normal * -1.0f, c.depth, iResponse->restitution, iResponse->friction);
                        if (otherBody)
                            update(*otherBody);
                    }
                    touchedJointed = true;
                    continue;
                }
            }
            auto const body = [&](entity_id aEntity) -> rigid_body*
            {
                if (!iRigidBodies.has_entity_record_no_lock(aEntity) || iInfos.entity_record_no_lock(aEntity).destroyed)
                    return nullptr;
                return &iRigidBodies.entity_record_no_lock(aEntity);
            };
            auto* const first = body(c.first);
            auto* const second = body(c.second);
            // (inverse masses: an immovable body's zero (as is one asleep: see sleeping))
            bool asleep1 = false;
            bool asleep2 = false;
            if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            {
                asleep1 = iSleeping->is_asleep(c.first);
                asleep2 = iSleeping->is_asleep(c.second);
            }
            float const w1 = first && first->mass > 0.0f && !asleep1 ? 1.0f / first->mass : 0.0f;
            float const w2 = second && second->mass > 0.0f && !asleep2 ? 1.0f / second->mass : 0.0f;
            if (w1 + w2 <= 0.0f)
                continue;
            pairs.push_back(pair{ first, second, c.normal, w1, w2 });
            if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            {
                // (3D: moved apart (below) and where they touch found (up to four points): their speeds there into each other stopped,
                // and along each other slowed, turning them (see solve_contacts))
                // (moved only part of the way apart each step (moving it all the way lifts a body touching at a corner whole, and
                // it's off what it rests on the next step, and rocks))
                constexpr float Correction = 0.4f;
                auto const correction3d = Correction * std::max(c.depth - Slop, 0.0f) / (w1 + w2);
                if (first && w1 > 0.0f && correction3d > 0.0f)
                {
                    first->position = first->position + c.normal * (correction3d * w1);
                    set_render_cache_dirty_no_lock(this->ecs(), c.first);
                }
                if (second && w2 > 0.0f && correction3d > 0.0f)
                {
                    second->position = second->position - c.normal * (correction3d * w2);
                    set_render_cache_dirty_no_lock(this->ecs(), c.second);
                }
                add_contact_points(c, first, second, w1, w2);
                continue;
            }
            // apart
            auto const correction = std::max(c.depth - Slop, 0.0f) / (w1 + w2);
            if (first && w1 > 0.0f && correction > 0.0f)
            {
                first->position = first->position + c.normal * (correction * w1);
                set_render_cache_dirty_no_lock(this->ecs(), c.first);
            }
            if (second && w2 > 0.0f && correction > 0.0f)
            {
                second->position = second->position - c.normal * (correction * w2);
                set_render_cache_dirty_no_lock(this->ecs(), c.second);
            }
            // their speed into each other: stopped (bounced back by the restitution); along each other: slowed (friction)
            auto const v1 = first ? first->velocity : vec3f{};
            auto const v2 = second ? second->velocity : vec3f{};
            auto const relative = v1 - v2;
            auto const into = relative.dot(c.normal);
            if (into >= 0.0f)
                continue;
            auto const j = -(1.0f + iResponse->restitution) * into / (w1 + w2);
            auto impulse = c.normal * j;
            auto const along = relative - c.normal * into;
            auto const alongSpeed = along.magnitude();
            if (alongSpeed > 1e-6f)
                impulse = impulse - along * (std::min(iResponse->friction * j, alongSpeed / (w1 + w2)) / alongSpeed);
            if (first && w1 > 0.0f)
                first->velocity = first->velocity + impulse * w1;
            if (second && w2 > 0.0f)
                second->velocity = second->velocity - impulse * w2;
        }
        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
        {
            // (3D: the bodies' points placed (room made for them, in order), then where each contact touches worked out, on the
            // physics threads (see physics_parallel; a pair touching again, after), then their touch points made, in order)
            std::size_t placedCount = 0u;
            thread_local std::vector<solid const*> placingHere;
            auto& placing = placingHere;    // (named: the physics threads see this thread's)
            placing.clear();
            for (auto const& t : touchings)
                for (auto* const touched : { t.a, t.b })
                    if (!touched->placed && has_points(*touched))
                    {
                        touched->placed = true;
                        touched->worldBegin = placedCount;
                        touched->worldCount = point_count(*touched);
                        placedCount += touched->worldCount;
                        placing.push_back(touched);
                    }
            worldPoints.resize(placedCount);
            // (in parts of at least 64 bodies, then 32 contacts)
            auto const placingParts = std::min(physics_parallelism(), (placing.size() + 63u) / 64u);
            physics_parallel(placingParts, [&](std::size_t aPart)
            {
                for (auto i = aPart; i < placing.size(); i += placingParts)
                    place(*placing[i]);
            });
            auto const touchingParts = std::min(physics_parallelism(), (touchings.size() + 31u) / 32u);
            physics_parallel(touchingParts, [&](std::size_t aPart)
            {
                for (auto i = aPart; i < touchings.size(); i += touchingParts)
                    if (!touchings[i].again)
                        work_out(touchings[i]);
            });
            for (auto& t : touchings)
                if (t.again)
                    work_out(t);
            for (auto const& t : touchings)
                touch_points(t);
            // (3D: where they touch, their speeds into each other stopped (each touch's push accumulated: never pulling them together)
            // and along each other slowed (no more than the friction of the push), a few times over, turning them)
            // the bodies' speeds, as solved (copied, then written back), and each touch's three ways (along its normal, and two
            // across it) with what doesn't change as they're solved worked out once: how hard each body is to move that way there
            struct motion
            {
                vec3f v;
                vec3f w;
                float inverseMass;
                rigid_body* body;
            };
            struct row
            {
                vec3f way;
                vec3f turnA;        // (a's ra x way, and its inverse inertia's turn of it: b's likewise)
                vec3f spinA;
                vec3f turnB;
                vec3f spinB;
                float mass;         // (1 / how hard to move that way, both)
            };
            struct solving
            {
                std::uint32_t a;    // (motions; none: not moving)
                std::uint32_t b;
                std::array<row, 3u> rows;
                float target;
                vec3f impulse;
                vec3f* kept;
                std::uint32_t group = 0u;   // (its island)
            };
            constexpr std::uint32_t Still = ~std::uint32_t{};
            thread_local std::vector<motion> motions;
            thread_local std::vector<std::uint32_t> island;     // (each motion's: union-find)
            thread_local std::vector<solving> touches;
            motions.clear();
            touches.clear();
            thread_local std::unordered_map<solid const*, std::uint32_t> motionOf;
            motionOf.clear();
            // (a body that doesn't move by what it touches (massless: e.g. moved by the game) has a motion all the same: its speed, which
            // what touches it is stopped against)
            auto const motion_of = [&](solid* aSolid) -> std::uint32_t
            {
                if (aSolid->body == nullptr)
                    return Still;
                auto [existing, added] = motionOf.try_emplace(aSolid, static_cast<std::uint32_t>(motions.size()));
                if (added)
                    motions.push_back(motion{ aSolid->body->velocity, aSolid->body->spin, aSolid->inverseMass, aSolid->body });
                return existing->second;
            };
            for (auto const& t : touchPoints)
            {
                solving s{ motion_of(t.a), motion_of(t.b), {}, t.target, t.impulse, t.kept };
                auto const movesA = s.a != Still && motions[s.a].inverseMass > 0.0f;
                auto const movesB = s.b != Still && motions[s.b].inverseMass > 0.0f;
                if (!movesA && !movesB)
                    continue;
                auto const& n = t.normal;
                auto const t1 = (std::abs(n.x) < 0.9f ? vec3f{ 1.0f, 0.0f, 0.0f } : vec3f{ 0.0f, 1.0f, 0.0f }).cross(n).normalized();
                auto const t2 = n.cross(t1);
                std::array<vec3f, 3u> const ways = { n, t1, t2 };
                bool ok = true;
                for (std::uint32_t r = 0u; r < 3u; ++r)
                {
                    auto& row = s.rows[r];
                    row.way = ways[r];
                    row.turnA = t.ra.cross(row.way);
                    row.turnB = t.rb.cross(row.way);
                    row.spinA = movesA ? joint_solver::times(t.a->inverseInertia, row.turnA) : vec3f{};
                    row.spinB = movesB ? joint_solver::times(t.b->inverseInertia, row.turnB) : vec3f{};
                    auto const k = (movesA ? t.a->inverseMass + row.turnA.dot(row.spinA) : 0.0f) +
                        (movesB ? t.b->inverseMass + row.turnB.dot(row.spinB) : 0.0f);
                    if (k <= 0.0f)
                    {
                        ok = false;
                        break;
                    }
                    row.mass = 1.0f / k;
                }
                if (ok)
                    touches.push_back(s);
                else
                    *t.kept = vec3f{};
            }
            // (islands: bodies touching, or touching what touches them (not through what doesn't move), solved apart, each until
            // it agrees: most are at rest, agreeing at once)
            island.resize(motions.size());
            for (std::uint32_t m = 0u; m < motions.size(); ++m)
                island[m] = m;
            auto const root = [&](std::uint32_t m)
            {
                while (island[m] != m)
                    m = island[m] = island[island[m]];
                return m;
            };
            auto const moves = [&](std::uint32_t m) { return m != Still && motions[m].inverseMass > 0.0f; };
            for (auto const& t : touches)
                if (moves(t.a) && moves(t.b))
                {
                    auto const ra = root(t.a);
                    auto const rb = root(t.b);
                    if (ra != rb)
                        island[std::max(ra, rb)] = std::min(ra, rb);
                }
            // (each island's touches together, in order: placed by island, not sorted (a touch is big to move))
            thread_local std::vector<std::uint32_t> groupStart;
            thread_local std::vector<solving> grouped;
            groupStart.assign(motions.size() + 1u, 0u);
            for (auto& t : touches)
            {
                t.group = root(moves(t.a) ? t.a : t.b);
                ++groupStart[t.group + 1u];
            }
            for (std::size_t g = 1u; g < groupStart.size(); ++g)
                groupStart[g] += groupStart[g - 1u];
            grouped.resize(touches.size());
            for (auto const& t : touches)
                grouped[groupStart[t.group]++] = t;
            touches.swap(grouped);
            // (islands solved on the physics threads (see physics_parallel): named, so they see this thread's)
            auto* const bodies = motions.data();
            auto* const solved = touches.data();
            auto const speed_along = [bodies](solving const& t, row const& r)
            {
                float result = 0.0f;
                if (t.a != Still)
                    result += bodies[t.a].v.dot(r.way) + bodies[t.a].w.dot(r.turnA);
                if (t.b != Still)
                    result -= bodies[t.b].v.dot(r.way) + bodies[t.b].w.dot(r.turnB);
                return result;
            };
            // (only what moves by what it touches is pushed: what doesn't (massless) is only read)
            auto const push = [bodies](solving const& t, row const& r, float aImpulse)
            {
                if (t.a != Still && bodies[t.a].inverseMass > 0.0f)
                {
                    bodies[t.a].v = bodies[t.a].v + r.way * (aImpulse * bodies[t.a].inverseMass);
                    bodies[t.a].w = bodies[t.a].w + r.spinA * aImpulse;
                }
                if (t.b != Still && bodies[t.b].inverseMass > 0.0f)
                {
                    bodies[t.b].v = bodies[t.b].v - r.way * (aImpulse * bodies[t.b].inverseMass);
                    bodies[t.b].w = bodies[t.b].w - r.spinB * aImpulse;
                }
            };
            // (more times over than in 2D: points spread over a body, turning it, take more to agree; starting from what pushed
            // the step before, there (warm started), and stopping once no push changes a speed by more than a tenth of a millimetre
            // a second; friction: what pushes across it no more than the friction of what pushes along it, either way)
            constexpr int VelocityIterations3D = 10;
            constexpr float Converged = 1e-3f;
            auto const friction = iResponse->friction;
            // (a touch solved once more: how much its pushes changed a speed)
            auto const solve_touch = [&](solving& t) -> float
            {
                auto const previous = t.impulse;
                // (along the normal: never pulling)
                t.impulse[0] = std::max(previous[0] + (t.target - speed_along(t, t.rows[0])) * t.rows[0].mass, 0.0f);
                push(t, t.rows[0], t.impulse[0] - previous[0]);
                // (across it)
                t.impulse[1] = previous[1] - speed_along(t, t.rows[1]) * t.rows[1].mass;
                t.impulse[2] = previous[2] - speed_along(t, t.rows[2]) * t.rows[2].mass;
                auto const across = std::sqrt(t.impulse[1] * t.impulse[1] + t.impulse[2] * t.impulse[2]);
                auto const most = friction * t.impulse[0];
                if (across > most)
                {
                    auto const scale = across > 0.0f ? most / across : 0.0f;
                    t.impulse[1] *= scale;
                    t.impulse[2] *= scale;
                }
                push(t, t.rows[1], t.impulse[1] - previous[1]);
                push(t, t.rows[2], t.impulse[2] - previous[2]);
                float change = 0.0f;
                for (std::uint32_t r = 0u; r < 3u; ++r)
                    change = std::max(change, std::abs(t.impulse[r] - previous[r]) / t.rows[r].mass);
                return change;
            };
            auto const warm_start = [&](std::size_t first, std::size_t last)
            {
                for (auto i = first; i < last; ++i)
                    for (std::uint32_t r = 0u; r < 3u; ++r)
                        if (solved[i].impulse[r] != 0.0f)
                            push(solved[i], solved[i].rows[r], solved[i].impulse[r]);
            };
            auto const solve_island = [&](std::size_t first, std::size_t last)
            {
                warm_start(first, last);
                for (int iteration = 0; iteration < VelocityIterations3D; ++iteration)
                {
                    float change = 0.0f;
                    for (auto i = first; i < last; ++i)
                        change = std::max(change, solve_touch(solved[i]));
                    if (change < Converged)
                        break;
                }
            };
            // (the islands, the biggest first, each to the part least busy so far)
            thread_local std::vector<std::pair<std::size_t, std::size_t>> islandsHere;
            auto& islands = islandsHere;
            islands.clear();
            for (std::size_t first = 0u; first < touches.size();)
            {
                auto last = first + 1u;
                while (last < touches.size() && touches[last].group == touches[first].group)
                    ++last;
                islands.emplace_back(first, last);
                first = last;
            }
            // (in parts of at least 256 touches)
            auto const parts = std::min({ physics_parallelism(), islands.size(), (touches.size() + 255u) / 256u });
            if (parts <= 1u)
                for (auto const& range : islands)
                    solve_island(range.first, range.second);
            else
            {
                std::sort(islands.begin(), islands.end(), [](auto const& l, auto const& r) { return l.second - l.first > r.second - r.first; });
                thread_local std::vector<std::vector<std::size_t>> partsHere;
                auto& work = partsHere;
                // (never fewer: those over keep their capacity)
                if (work.size() < parts)
                    work.resize(parts);
                for (auto& w : work)
                    w.clear();
                thread_local std::vector<std::size_t> load;
                load.assign(parts, 0u);
                for (std::size_t i = 0u; i < islands.size(); ++i)
                {
                    auto const least = static_cast<std::size_t>(std::distance(load.begin(), std::min_element(load.begin(), load.end())));
                    work[least].push_back(i);
                    load[least] += islands[i].second - islands[i].first;
                }
                auto const* const islandList = islands.data();
                auto const* const workList = work.data();
                physics_parallel(parts, [&, islandList, workList](std::size_t aPart)
                {
                    for (auto i : workList[aPart])
                        solve_island(islandList[i].first, islandList[i].second);
                });
            }
            for (auto const& m : motions)
                if (m.inverseMass > 0.0f)
                {
                    m.body->velocity = m.v;
                    m.body->spin = m.w;
                }
            for (auto const& t : touches)
                *t.kept = t.impulse;
            // (pairs not touching this step forgotten)
            std::erase_if(iContactCache->pairs, [&](auto const& aPair) { return aPair.second.response != iContactCache->response; });
            // (turning slowly on what it touches: brought to rest, not left rocking)
            constexpr float RestingSpin = 1.0f;     // radians per second
            constexpr float RestingDamping = 8.0f;  // per second
            for (auto& [entity, solid] : solids)
                if (solid.inverseMass > 0.0f && solid.body->spin.magnitude() < RestingSpin && solid.body->velocity.magnitude() < 0.3f)
                    solid.body->spin = solid.body->spin * (1.0f - std::min(RestingDamping * aElapsed, 1.0f));
        }
        // (2D: no bounce after the first: those still moving into each other stopped, and slowed along each other)
        else if (pairs.size() > 1u)
            for (int iteration = 1; iteration < VelocityIterations; ++iteration)
            {
                bool any = false;
                for (auto const& p : pairs)
                {
                    auto const v1 = p.first ? p.first->velocity : vec3f{};
                    auto const v2 = p.second ? p.second->velocity : vec3f{};
                    auto const relative = v1 - v2;
                    auto const into = relative.dot(p.normal);
                    if (into >= -1e-5f)
                        continue;
                    any = true;
                    auto const j = -into / (p.w1 + p.w2);
                    auto impulse = p.normal * j;
                    auto const along = relative - p.normal * into;
                    auto const alongSpeed = along.magnitude();
                    if (alongSpeed > 1e-6f)
                        impulse = impulse - along * (std::min(iResponse->friction * j, alongSpeed / (p.w1 + p.w2)) / alongSpeed);
                    if (p.first && p.w1 > 0.0f)
                        p.first->velocity = p.first->velocity + impulse * p.w1;
                    if (p.second && p.w2 > 0.0f)
                        p.second->velocity = p.second->velocity - impulse * p.w2;
                }
                if (!any)
                    break;
            }
        if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
            if (touchedJointed)
                write_back_jointed();
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::gather_jointed()
    {
        using namespace engine_physics_detail;
        auto& j = *iJointed;
        j.bodies.clear();
        j.joints.clear();
        j.index.clear();
        auto& ecs = this->ecs();
        if (!ecs.component_registered(joint_3d::meta::id()))
        {
            j.orientations.clear();
            return;
        }
        auto& joints = ecs.template component<joint_3d>();
        scoped_component_lock<neolib::ecs::component<joint_3d>> lock{ joints };
        // (a body: a rigid body's (its centre of mass and inertia its collider's), or a static collider's)
        auto const add = [&](entity_id aEntity) -> std::optional<std::size_t>
        {
            auto const existing = j.index.find(aEntity);
            if (existing != j.index.end())
                return existing->second;
            if (aEntity == null_entity || !iColliders.has_entity_record_no_lock(aEntity) || iInfos.entity_record_no_lock(aEntity).destroyed)
                return {};
            auto const& collider = iColliders.entity_record_no_lock(aEntity);
            auto const placement = decompose(collider.transformation);
            joint_solver::body b;
            b.entity = aEntity;
            if (iRigidBodies.has_entity_record_no_lock(aEntity))
            {
                auto const& rigidBody = iRigidBodies.entity_record_no_lock(aEntity);
                b.shape = to_engine_shape(collider, placement, true);
                b.centre = joint_solver::centre_of_mass(b.shape);
                b.inverseMass = rigidBody.mass > 0.0f ? 1.0f / rigidBody.mass : 0.0f;
                b.inverseInertia = joint_solver::inverse_inertia(b.shape, rigidBody.mass);
                auto const kept = j.orientations.find(aEntity);
                auto const orientation = kept != j.orientations.end() && kept->second.angle == rigidBody.angle ?
                    kept->second.orientation : euler_to_quaternion(rigidBody.angle);
                b.set_origin(rigidBody.position, orientation);
                b.v = rigidBody.velocity;
                b.w = rigidBody.spin;
            }
            else
            {
                auto shapePlacement = placement;
                shapePlacement.translation = vec3f{};
                shapePlacement.rotation = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
                b.shape = to_engine_shape(collider, shapePlacement, false);
                b.set_origin(placement.translation, placement.rotation);
            }
            j.index[aEntity] = j.bodies.size();
            j.bodies.push_back(std::move(b));
            return j.bodies.size() - 1u;
        };
        for (auto const& joint : joints.component_data())
        {
            auto const entity = joints.entity(joint);
            if (entity == null_entity || iInfos.entity_record_no_lock(entity).destroyed || joint.first == joint.second)
                continue;
            auto const first = add(joint.first);
            auto const second = add(joint.second);
            if (!first || !second || (j.bodies[*first].inverseMass <= 0.0f && j.bodies[*second].inverseMass <= 0.0f))
                continue;
            engine_joint made;
            made.entity = entity;
            made.first = joint.first;
            made.second = joint.second;
            made.type = joint.type;
            made.firstPoint = joint.firstPoint;
            made.firstAxes = normalized_quaternion(joint.firstAxes);
            made.secondPoint = joint.secondPoint;
            made.secondAxes = normalized_quaternion(joint.secondAxes);
            made.swing = joint.swing;
            made.lowerTwist = joint.lowerTwist;
            made.upperTwist = joint.upperTwist;
            made.target = normalized_quaternion(joint.target);
            made.hertz = std::max(joint.hertz, 0.0f);
            made.dampingRatio = std::max(joint.dampingRatio, 0.0f);
            made.friction = std::max(joint.friction, 0.0f);
            j.joints.push_back(joint_solver::joint{ *first, *second, made });
        }
        // (what they touched, as planes)
        j.planes.clear();
        for (auto const& t : j.touched)
            if (auto const b = j.index.find(t.body); b != j.index.end() && j.bodies[b->second].inverseMass > 0.0f)
                j.planes.push_back(joint_solver::plane{ b->second, t.point, t.normal, t.soft });
        // (orientations kept only for the bodies still jointed)
        for (auto i = j.orientations.begin(); i != j.orientations.end();)
            if (!j.index.contains(i->first))
                i = j.orientations.erase(i);
            else
                ++i;
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::write_back_jointed()
    {
        using namespace engine_physics_detail;
        auto& j = *iJointed;
        for (auto const& b : j.bodies)
        {
            if (b.inverseMass <= 0.0f || !iRigidBodies.has_entity_record_no_lock(b.entity))
                continue;
            auto& rigidBody = iRigidBodies.entity_record_no_lock(b.entity);
            rigidBody.position = b.origin();
            rigidBody.angle = quaternion_to_euler(b.q);
            rigidBody.velocity = b.v;
            rigidBody.spin = b.w;
            j.orientations[b.entity] = typename jointed::kept{ b.q, rigidBody.angle };
            set_render_cache_dirty_no_lock(this->ecs(), b.entity);
        }
    }

    template <typename ColliderType>
    void simple_physics<ColliderType>::yield_after(std::chrono::duration<double, std::milli> aTime)
    {
        iYieldTime = aTime;
    }

    template class simple_physics<box_collider_2d>;
    template class simple_physics<box_collider_3d>;
}