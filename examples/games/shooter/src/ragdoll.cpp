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

#include <shooter/ragdoll.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

#include <neogfx/game/ecs.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/box_collider.hpp>
#include <neogfx/game/joint.hpp>

namespace shooter
{
    namespace
    {
        namespace game = neogfx::game;

        // (quaternions: x, y, z, w)
        vec4 times(vec4 const& a, vec4 const& b)
        {
            return vec4{
                a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2] };
        }
        vec4 conjugate(vec4 const& q) { return vec4{ -q[0], -q[1], -q[2], q[3] }; }
        vec4 unit_q(vec4 const& q)
        {
            auto const l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            return l > 0.0 ? q / l : vec4{ 0.0, 0.0, 0.0, 1.0 };
        }
        vec3 rotate(vec4 const& q, vec3 const& v)
        {
            vec3 const u{ q[0], q[1], q[2] };
            auto const t = u.cross(v) * 2.0;
            return v + t * q[3] + u.cross(t);
        }
        vec4 axis_angle(vec3 const& aAxis, scalar aAngle)
        {
            auto const a = aAxis.magnitude() > 1e-12 ? aAxis / aAxis.magnitude() : vec3{ 1.0, 0.0, 0.0 };
            auto const s = std::sin(aAngle / 2.0);
            return vec4{ a.x * s, a.y * s, a.z * s, std::cos(aAngle / 2.0) };
        }
        vec3 unit(vec3 const& v) { return v.magnitude() > 1e-12 ? v / v.magnitude() : vec3{}; }

        // the rotation whose columns (the axes it turns x, y and z to) these are
        vec4 from_columns(vec3 const& x, vec3 const& y, vec3 const& z)
        {
            auto const trace = x.x + y.y + z.z;
            vec4 q;
            if (trace > 0.0)
            {
                auto const s = std::sqrt(trace + 1.0) * 2.0;
                q = vec4{ (y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, 0.25 * s };
            }
            else if (x.x > y.y && x.x > z.z)
            {
                auto const s = std::sqrt(1.0 + x.x - y.y - z.z) * 2.0;
                q = vec4{ 0.25 * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s };
            }
            else if (y.y > z.z)
            {
                auto const s = std::sqrt(1.0 + y.y - x.x - z.z) * 2.0;
                q = vec4{ (y.x + x.y) / s, 0.25 * s, (z.y + y.z) / s, (z.x - x.z) / s };
            }
            else
            {
                auto const s = std::sqrt(1.0 + z.z - x.x - y.y) * 2.0;
                q = vec4{ (z.x + x.z) / s, (z.y + y.z) / s, 0.25 * s, (x.y - y.x) / s };
            }
            return unit_q(q);
        }

        // a rigid body's angles (see neogfx::rotation_matrix: about z, then y, then x) from a rotation, and back
        neogfx::vec3f euler_of(vec4 const& q)
        {
            auto const x = rotate(q, vec3{ 1.0, 0.0, 0.0 });
            auto const y = rotate(q, vec3{ 0.0, 1.0, 0.0 });
            auto const z = rotate(q, vec3{ 0.0, 0.0, 1.0 });
            // (r(row, column): the columns x, y and z)
            auto const sy = std::clamp(-x.z, -1.0, 1.0);
            auto const ay = std::asin(sy);
            if (std::abs(sy) < 1.0 - 1e-12)
                return vec3{ std::atan2(y.z, z.z), ay, std::atan2(x.y, x.x) }.as<float>();
            return vec3{ 0.0, ay, std::atan2(-y.x, y.y) }.as<float>();
        }
        vec4 rotation_of_euler(neogfx::vec3f const& aAngles)
        {
            auto const m = neogfx::rotation_matrix(aAngles).as<scalar>();
            // (column major: m[column][row])
            return from_columns(vec3{ m[0][0], m[0][1], m[0][2] }, vec3{ m[1][0], m[1][1], m[1][2] }, vec3{ m[2][0], m[2][1], m[2][2] });
        }

        // a (column major) transformation's translation and rotation (its scale, if any, taken out)
        bone_pose decompose(neogfx::mat44 const& m)
        {
            auto const column = [&](int c) { return unit(vec3{ m[c][0], m[c][1], m[c][2] }); };
            return bone_pose{ vec3{ m[3][0], m[3][1], m[3][2] }, from_columns(column(0), column(1), column(2)) };
        }

        // a joint's frame (in a soldier's space, in its bind pose): its z the way the bone it joins on points, its x across that,
        // as near the way the soldier faces (-z) as it can be
        vec4 frame(vec3 const& aZ, vec3 const& aX)
        {
            auto const z = unit(aZ);
            auto x = unit(aX - z * aX.dot(z));
            if (x.magnitude() < 0.5)
                x = unit(vec3{ 1.0, 0.0, 0.0 } - z * z.x);
            return from_columns(x, z.cross(x), z);
        }

        // how each bone joins its parent: a ball joint (its swing, its cone tilted forwards; its twist) or a hinge (bending one way)
        enum class muscle_group { None, Spine, Neck, Shoulder, Elbow, Hip, Knee, Ankle };
        struct joint_spec
        {
            ragdoll_bone parent;
            game::joint_type type;
            scalar swing;
            scalar twist;
            scalar tilt;
            muscle_group group;
        };
        joint_spec const& spec(ragdoll_bone aBone)
        {
            static std::array<joint_spec, BoneCount> const sSpecs
            {
                joint_spec{ Pelvis, game::joint_type::Ball, 0.0, 0.0, 0.0, muscle_group::None },
                joint_spec{ Pelvis, game::joint_type::Ball, 0.55, 0.45, 0.2, muscle_group::Spine },
                joint_spec{ Torso, game::joint_type::Ball, 0.65, 0.8, 0.25, muscle_group::Neck },
                joint_spec{ Torso, game::joint_type::Ball, 1.35, 1.0, 0.0, muscle_group::Shoulder },
                joint_spec{ UpperArmLeft, game::joint_type::Hinge, 0.0, 0.0, 0.0, muscle_group::Elbow },
                joint_spec{ Torso, game::joint_type::Ball, 1.35, 1.0, 0.0, muscle_group::Shoulder },
                joint_spec{ UpperArmRight, game::joint_type::Hinge, 0.0, 0.0, 0.0, muscle_group::Elbow },
                joint_spec{ Pelvis, game::joint_type::Ball, 1.0, 0.4, 0.5, muscle_group::Hip },
                joint_spec{ ThighLeft, game::joint_type::Hinge, 0.0, 0.0, 0.0, muscle_group::Knee },
                joint_spec{ ShinLeft, game::joint_type::Hinge, 0.0, 0.0, 0.0, muscle_group::Ankle },
                joint_spec{ Pelvis, game::joint_type::Ball, 1.0, 0.4, 0.5, muscle_group::Hip },
                joint_spec{ ThighRight, game::joint_type::Hinge, 0.0, 0.0, 0.0, muscle_group::Knee },
                joint_spec{ ShinRight, game::joint_type::Hinge, 0.0, 0.0, 0.0, muscle_group::Ankle }
            };
            return sSpecs[aBone];
        }

        // (a little randomness, from a ragdoll's own)
        scalar chance(std::uint32_t& aState)
        {
            aState ^= aState << 13;
            aState ^= aState >> 17;
            aState ^= aState << 5;
            return static_cast<scalar>(aState & 0xFFFFFFu) / static_cast<scalar>(0x1000000u);
        }

        // how stiff a muscle group's servos are, as friction (newton metres): a cyborg's; a human's, a twelfth
        scalar servo_friction(muscle_group aGroup)
        {
            switch (aGroup)
            {
            case muscle_group::Spine: return 40.0;
            case muscle_group::Neck: return 10.0;
            case muscle_group::Shoulder: return 15.0;
            case muscle_group::Elbow: return 8.0;
            case muscle_group::Hip: return 30.0;
            case muscle_group::Knee: return 20.0;
            case muscle_group::Ankle: return 6.0;
            default: return 0.0;
            }
        }

        bool legs(muscle_group aGroup)
        {
            return aGroup == muscle_group::Hip || aGroup == muscle_group::Knee || aGroup == muscle_group::Ankle;
        }

        // a jerk away from how a joint stood (a spasm's: its legs' smaller, so that it doesn't leap)
        vec4 jerk(ragdoll& aRagdoll, ragdoll_bone aBone)
        {
            auto& r = aRagdoll.random;
            auto const angle = (0.15 + 0.3 * chance(r)) * (legs(spec(aBone).group) ? 0.4 : 1.0);
            if (spec(aBone).type == game::joint_type::Hinge)
                return unit_q(times(aRagdoll.stance[aBone], axis_angle(vec3{ 0.0, 0.0, 1.0 }, (chance(r) < 0.5 ? -angle : angle))));
            vec3 const axis{ chance(r) - 0.5, chance(r) - 0.5, chance(r) - 0.5 };
            return unit_q(times(aRagdoll.stance[aBone], axis_angle(axis, angle)));
        }
    }

    game::entity_archetype const& ragdoll_body_archetype()
    {
        static game::entity_archetype const sArchetype{ "Shooter Ragdoll Bone", { game::rigid_body::meta::id(), game::box_collider_3d::meta::id() } };
        return sArchetype;
    }

    game::entity_archetype const& ragdoll_joint_archetype()
    {
        static game::entity_archetype const sArchetype{ "Shooter Ragdoll Joint", { game::joint_3d::meta::id() } };
        return sArchetype;
    }

    ragdoll make_ragdoll(game::i_ecs& aPhysics, ragdoll_skeleton const& aSkeleton, std::vector<std::optional<neogfx::mat44>> const& aWorld,
        vec3 const& aVelocity, vec3 const& aPush, bool aHeadshot, std::uint64_t aMask, std::uint32_t aSeed)
    {
        ragdoll result;
        result.random = aSeed | 1u;
        auto& r = result.random;
        // how it dies: a human crumples; a cyborg's machinery fails (a headshot: it short-circuits, more often than not)
        auto const roll = chance(r);
        if (!aSkeleton.metal)
            result.how = death::Crumple;
        else if (aHeadshot)
            result.how = roll < 0.55 ? death::Spasm : roll < 0.8 ? death::Seize : death::PowerDown;
        else
            result.how = roll < 0.3 ? death::Seize : roll < 0.6 ? death::Buckle : roll < 0.75 ? death::Spasm : death::PowerDown;
        result.spasm = 0.7 + 0.5 * chance(r);
        // its bones as they are: where their nodes are (and how they're turned), as bodies
        std::array<bone_pose, BoneCount> now;
        for (std::size_t b = 0u; b < BoneCount; ++b)
        {
            auto const node = aSkeleton.bones[b].node;
            now[b] = node < aWorld.size() && aWorld[node] ? decompose(*aWorld[node]) : bone_pose{ vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 } };
        }
        // (the push: at its head, or its chest (and shoulders), less at its hips; a cyborg, heavier, pushed less; one that seizes
        // topples, stiff, the way it was pushed (or forwards); one whose knees fail pitches forwards)
        auto const facing = rotate(now[Pelvis].rotation, rotate(conjugate(aSkeleton.bones[Pelvis].bindRotation), vec3{ 0.0, 0.0, -1.0 }));
        auto const forwards = unit(vec3{ facing.x, 0.0, facing.z });
        result.forwards = forwards;
        // (a cyborg whose knees fail barely rocked by the round (it pitches forwards, as its back gives: see animate_ragdoll); one
        // whose power fails sinking where it stands)
        auto push = aPush * (!aSkeleton.metal ? 1.0 : result.how == death::Buckle ? 0.15 : result.how == death::PowerDown ? 0.3 : 0.6);
        if (result.how == death::Seize)
            push = push + (push.magnitude() > 0.1 ? unit(vec3{ push.x, 0.0, push.z }) : forwards) * 0.9;
        auto const pushed = [&](std::size_t aBone)
        {
            switch (aBone)
            {
            case Skull: return aHeadshot ? 1.0 : 0.6;
            case Torso: return aHeadshot ? 0.5 : 1.0;
            case UpperArmLeft:
            case UpperArmRight: return 0.6;
            case Pelvis: return 0.25;
            default: return 0.0;
            }
        };
        for (std::size_t b = 0u; b < BoneCount; ++b)
        {
            auto const& bone = aSkeleton.bones[b];
            game::rigid_body body{ now[b].position.as<float>(), static_cast<float>(bone.mass * (aSkeleton.metal ? 1.6 : 1.0)) };
            body.angle = euler_of(now[b].rotation);
            body.velocity = (aVelocity + push * pushed(b) + vec3{ chance(r) - 0.5, chance(r) - 0.5, chance(r) - 0.5 } * 0.2).as<float>();
            game::box_collider_3d collider{ aMask };
            collider.hull.push_back(rotate(conjugate(bone.bindRotation), bone.bindFrom - bone.bindStart).as<float>());
            collider.hull.push_back(rotate(conjugate(bone.bindRotation), bone.bindTo - bone.bindStart).as<float>());
            collider.shape = game::collider_shape::Hull;
            collider.radius = static_cast<float>(bone.radius);
            result.bodies[b] = aPhysics.create_entity(ragdoll_body_archetype(), body, collider);
        }
        // its joints: their frames as its bind pose has them, holding it as it died (its stance)
        vec3 const forward{ 0.0, 0.0, -1.0 };
        vec3 const up{ 0.0, 1.0, 0.0 };
        result.joints.fill(game::null_entity);
        for (std::size_t b = 1u; b < BoneCount; ++b)
        {
            auto const& s = spec(static_cast<ragdoll_bone>(b));
            auto const& child = aSkeleton.bones[b];
            auto const& parent = aSkeleton.bones[s.parent];
            auto const aim = child.bindAim;
            game::joint_3d joint;
            joint.first = result.bodies[s.parent];
            joint.second = result.bodies[b];
            joint.type = s.type;
            vec4 parentFrame;
            vec4 childFrame;
            if (s.type == game::joint_type::Ball)
            {
                auto const across = aim.cross(forward).magnitude() > 0.2 ? aim.cross(forward) : aim.cross(up);
                childFrame = frame(aim, across);
                // (its cone tilted forwards: turned about its x, its z towards the front)
                parentFrame = unit_q(times(axis_angle(rotate(childFrame, vec3{ 1.0, 0.0, 0.0 }), s.tilt), childFrame));
                joint.swing = static_cast<float>(s.swing);
                joint.lowerTwist = static_cast<float>(-s.twist);
                joint.upperTwist = static_cast<float>(s.twist);
            }
            else
            {
                // (a hinge: about the way it bends (as in the bind pose, if it's bent there: elbows), bending positively; an elbow
                // forwards, a knee backwards, a foot's toes up)
                auto const bent = parent.bindAim.cross(aim);
                vec3 axis;
                scalar bend = 0.0;
                if (s.group == muscle_group::Ankle)
                    axis = aim.cross(up);
                else if (bent.magnitude() > 0.2 * parent.bindAim.magnitude() * aim.magnitude())
                {
                    axis = bent;
                    bend = std::acos(std::clamp(unit(parent.bindAim).dot(unit(aim)), -1.0, 1.0));
                }
                else
                    axis = s.group == muscle_group::Knee ? forward.cross(aim) : aim.cross(forward);
                if (axis.magnitude() < 1e-6)
                    axis = vec3{ 1.0, 0.0, 0.0 };
                childFrame = parentFrame = frame(axis, aim);
                if (s.group == muscle_group::Ankle)
                {
                    joint.lowerTwist = -0.7f;
                    joint.upperTwist = 0.45f;
                }
                else
                {
                    joint.lowerTwist = static_cast<float>(-bend - 0.05);
                    joint.upperTwist = static_cast<float>(2.5 - bend);
                }
            }
            joint.firstPoint = rotate(conjugate(parent.bindRotation), child.bindStart - parent.bindStart).as<float>();
            joint.firstAxes = unit_q(times(conjugate(parent.bindRotation), parentFrame)).as<float>();
            joint.secondPoint = neogfx::vec3f{};
            joint.secondAxes = unit_q(times(conjugate(child.bindRotation), childFrame)).as<float>();
            // (its stance: the second frame's rotation from the first, as it died)
            auto const first = times(now[s.parent].rotation, joint.firstAxes.as<scalar>());
            auto const second = times(now[b].rotation, joint.secondAxes.as<scalar>());
            result.stance[b] = unit_q(times(conjugate(first), second));
            if (s.type == game::joint_type::Hinge)
                result.stance[b] = unit_q(vec4{ 0.0, 0.0, result.stance[b][2], result.stance[b][3] });
            result.twitch[b] = result.stance[b];
            result.twitchIn[b] = 0.0;
            // (how soon its muscle gives out: a human's legs first, at random (one before the other), then its arms, its neck and
            // its back)
            switch (s.group)
            {
            case muscle_group::Knee: result.giveOut[b] = 0.06 + 0.06 * chance(r); break;
            case muscle_group::Ankle: result.giveOut[b] = 0.08; break;
            case muscle_group::Hip: result.giveOut[b] = 0.12 + 0.08 * chance(r); break;
            case muscle_group::Elbow: result.giveOut[b] = 0.1 + 0.1 * chance(r); break;
            case muscle_group::Shoulder: result.giveOut[b] = 0.12 + 0.13 * chance(r); break;
            case muscle_group::Neck: result.giveOut[b] = 0.15 + 0.15 * chance(r); break;
            case muscle_group::Spine: result.giveOut[b] = 0.25 + 0.15 * chance(r); break;
            default: result.giveOut[b] = 0.2; break;
            }
            // (a cyborg's power fails part by part: its arms first (they drop), then, as it sinks, its neck, its back and its legs)
            if (result.how == death::PowerDown)
                result.giveOut[b] = (s.group == muscle_group::Shoulder || s.group == muscle_group::Elbow ? 0.2 : s.group == muscle_group::Neck ? 0.6 :
                    s.group == muscle_group::Spine ? 0.75 : 0.7) + 0.1 * chance(r);
            joint.target = result.stance[b].as<float>();
            result.joints[b] = aPhysics.create_entity(ragdoll_joint_archetype(), joint);
        }
        std::vector<spark_burst> none;
        animate_ragdoll(aPhysics, result, aSkeleton.metal, 0.0, none);
        return result;
    }

    void animate_ragdoll(game::i_ecs& aPhysics, ragdoll& aRagdoll, bool aMetal, scalar aDelta, std::vector<spark_burst>& aSparks)
    {
        auto const before = aRagdoll.time;
        aRagdoll.time += aDelta;
        auto const t = aRagdoll.time;
        auto const crossed = [&](scalar aWhen) { return before <= aWhen && t > aWhen && aDelta > 0.0; };
        auto& r = aRagdoll.random;
        auto& rigidBodies = aPhysics.component<game::rigid_body>();
        auto& joints = aPhysics.component<game::joint_3d>();
        auto const at = [&](ragdoll_bone aBone) { return rigidBodies.entity_record_no_lock(aRagdoll.bodies[aBone]).position.as<scalar>(); };
        auto const sparks = [&](ragdoll_bone aBone, int aCount) { if (aMetal) aSparks.push_back(spark_burst{ at(aBone), aCount }); };
        // a cyborg's sparks, as its machinery fails
        switch (aRagdoll.how)
        {
        case death::Seize:
            if (before == 0.0 && aDelta > 0.0)
            {
                sparks(Torso, 10);
                sparks(Skull, 6);
                sparks(UpperArmLeft, 5);
                sparks(UpperArmRight, 5);
            }
            for (scalar when : { 0.35, 0.7, 1.05 })
                if (crossed(when))
                    sparks(static_cast<ragdoll_bone>(1u + static_cast<std::size_t>(chance(r) * (BoneCount - 1u))), 4);
            break;
        case death::Buckle:
            if (before == 0.0 && aDelta > 0.0)
            {
                sparks(ShinLeft, 10);
                sparks(ShinRight, 10);
            }
            if (crossed(0.45))
            {
                // (its weight thrown forwards as its back gives)
                for (auto bone : { Torso, Skull, UpperArmLeft, UpperArmRight })
                {
                    auto& body = rigidBodies.entity_record_no_lock(aRagdoll.bodies[bone]);
                    body.velocity = body.velocity + (aRagdoll.forwards * (bone == Torso ? 1.4 : 1.8) + vec3{ 0.0, 0.3, 0.0 }).as<float>();
                }
            }
            if (crossed(0.55))
                sparks(Torso, 8);
            break;
        case death::Spasm:
            if (crossed(aRagdoll.spasm))
            {
                sparks(Skull, 14);
                sparks(Torso, 10);
            }
            break;
        case death::PowerDown:
            if (before == 0.0 && aDelta > 0.0)
                sparks(Torso, 6);
            break;
        default:
            break;
        }
        // its muscles
        for (std::size_t b = 1u; b < BoneCount; ++b)
        {
            auto const bone = static_cast<ragdoll_bone>(b);
            auto const group = spec(bone).group;
            auto const servo = servo_friction(group);
            scalar hertz = 0.0;
            scalar damping = 1.0;
            scalar friction = 0.0;
            vec4 target = aRagdoll.stance[b];
            switch (aRagdoll.how)
            {
            case death::Crumple:
                {
                    // (a human's: giving out (to a third, as long as it takes), then gone; a little friction, limp but heavy)
                    auto const strength = std::exp(-t / aRagdoll.giveOut[b]);
                    hertz = strength > 0.04 ? 7.0 * strength : 0.0;
                    friction = servo / 6.0;
                }
                break;
            case death::Seize:
                // (its servos locked: stiff, it topples as one)
                hertz = 16.0;
                friction = servo;
                break;
            case death::Buckle:
                // (its knees, hips and ankles fail; it holds itself up a moment, then its back and neck go too; its arms stay locked)
                if (legs(group))
                    friction = servo * 0.15;
                else if (group == muscle_group::Spine || group == muscle_group::Neck)
                {
                    hertz = t < 0.55 ? 14.0 : 14.0 * std::exp(-(t - 0.55) / 0.15);
                    if (hertz < 0.5)
                        hertz = 0.0;
                    friction = servo * (t < 0.55 ? 1.0 : 0.4);
                }
                else
                {
                    hertz = 14.0;
                    friction = servo;
                }
                break;
            case death::Spasm:
                if (t < aRagdoll.spasm)
                {
                    // (jerked one way and another, as its circuits short; a spark now and then)
                    aRagdoll.twitchIn[b] -= aDelta;
                    if (aRagdoll.twitchIn[b] <= 0.0)
                    {
                        aRagdoll.twitch[b] = jerk(aRagdoll, bone);
                        aRagdoll.twitchIn[b] = 0.06 + 0.07 * chance(r);
                        if (aDelta > 0.0 && chance(r) < 0.25)
                            sparks(bone, 4);
                    }
                    hertz = 7.0;
                    damping = 0.4;
                    friction = servo * 0.2;
                    target = aRagdoll.twitch[b];
                }
                else
                    friction = servo * 0.6;
                break;
            case death::PowerDown:
                {
                    // (its servos relaxing into a slump over a second, as it sinks into a crouch (its knees and hips bending, its back
                    // and head bowed), then their power gone, part by part (its arms first), its servos dragging)
                    auto const sag = std::clamp(t, 0.0, 1.0);
                    auto const slump = sag * sag * (3.0 - 2.0 * sag);
                    auto const bend = group == muscle_group::Knee ? 1.3 : group == muscle_group::Hip ? 1.0 : group == muscle_group::Ankle ? 0.45 :
                        group == muscle_group::Spine ? 0.45 : group == muscle_group::Neck ? 0.6 : 0.0;
                    auto const axis = spec(bone).type == game::joint_type::Hinge ? vec3{ 0.0, 0.0, 1.0 } : vec3{ 1.0, 0.0, 0.0 };
                    target = unit_q(times(axis_angle(axis, bend * slump), aRagdoll.stance[b]));
                    auto const remaining = std::clamp(1.0 - (t - aRagdoll.giveOut[b]) / 0.5, 0.0, 1.0);
                    hertz = remaining > 0.03 ? 10.0 * remaining : 0.0;
                    friction = servo * (0.3 + 0.7 * remaining);
                }
                break;
            }
            auto& joint = joints.entity_record_no_lock(aRagdoll.joints[b]);
            joint.hertz = static_cast<float>(hertz);
            joint.dampingRatio = static_cast<float>(damping);
            joint.friction = static_cast<float>(friction);
            joint.target = target.as<float>();
        }
    }

    std::array<bone_pose, BoneCount> ragdoll_bones(game::i_ecs& aPhysics, ragdoll const& aRagdoll)
    {
        std::array<bone_pose, BoneCount> result;
        auto& rigidBodies = aPhysics.component<game::rigid_body>();
        for (std::size_t b = 0u; b < BoneCount; ++b)
        {
            auto const& body = rigidBodies.entity_record_no_lock(aRagdoll.bodies[b]);
            result[b] = bone_pose{ body.position.as<scalar>(), rotation_of_euler(body.angle) };
        }
        return result;
    }

    void destroy_ragdoll(game::i_ecs& aPhysics, ragdoll const& aRagdoll)
    {
        for (auto joint : aRagdoll.joints)
            if (joint != game::null_entity)
                aPhysics.destroy_entity(joint);
        for (auto body : aRagdoll.bodies)
            if (body != game::null_entity)
                aPhysics.destroy_entity(body);
    }
}
