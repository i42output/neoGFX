// ragdoll.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.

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

#include <neogfx/game/ragdoll.hpp>
#include <neogfx/game/ecs.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/box_collider.hpp>

namespace neogfx::game
{
    namespace
    {
        using sg3d = scene_graph::scene_graph_3d;

        vec3 unit(vec3 const& aVector)
        {
            auto const magnitude = aVector.magnitude();
            return magnitude > 1e-12 ? aVector / magnitude : vec3{};
        }

        // a joint's frame (in the bind pose): its z aZ, its x across that, as near aX as it can be (or, if aX is the way aZ is,
        // as near +x)
        vec4 frame(vec3 const& aZ, vec3 const& aX)
        {
            auto const z = unit(aZ);
            auto x = unit(aX - z * aX.dot(z));
            if (x.magnitude() < 0.5)
                x = unit(vec3{ 1.0, 0.0, 0.0 } - z * z.x);
            return sg3d::from_axes(x, z.cross(x), z);
        }

        ragdoll_bone_pose pose_of(mat44 const& aTransformation)
        {
            return ragdoll_bone_pose{ vec3{ aTransformation[3][0], aTransformation[3][1], aTransformation[3][2] }, sg3d::rotation_of(aTransformation) };
        }
    }

    entity_archetype const& ragdoll_body_archetype()
    {
        static entity_archetype const sArchetype{ "Ragdoll Bone", { rigid_body::meta::id(), box_collider_3d::meta::id() } };
        return sArchetype;
    }

    entity_archetype const& ragdoll_joint_archetype()
    {
        static entity_archetype const sArchetype{ "Ragdoll Joint", { joint_3d::meta::id() } };
        return sArchetype;
    }

    ragdoll make_ragdoll(i_ecs& aPhysics, std::span<ragdoll_bone const> aBones, std::vector<std::optional<mat44>> const& aWorld,
        std::span<vec3 const> aVelocities, std::uint64_t aMask)
    {
        ragdoll result;
        result.bodies.assign(aBones.size(), null_entity);
        result.joints.assign(aBones.size(), null_entity);
        result.stance.assign(aBones.size(), vec4{ 0.0, 0.0, 0.0, 1.0 });
        // its bones as they are: where their nodes are (and how they're turned), as bodies (capsules)
        std::vector<ragdoll_bone_pose> now(aBones.size(), ragdoll_bone_pose{ vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 } });
        for (std::size_t b = 0u; b < aBones.size(); ++b)
        {
            auto const& bone = aBones[b];
            if (bone.node < aWorld.size() && aWorld[bone.node])
                now[b] = pose_of(*aWorld[bone.node]);
            rigid_body body{ now[b].position.as<float>(), static_cast<float>(bone.mass) };
            body.angle = sg3d::euler_angles(now[b].rotation).as<float>();
            if (b < aVelocities.size())
                body.velocity = aVelocities[b].as<float>();
            box_collider_3d collider{ aMask };
            collider.hull.push_back(sg3d::rotate(sg3d::conjugate(bone.bindRotation), bone.bindFrom - bone.bindStart).as<float>());
            collider.hull.push_back(sg3d::rotate(sg3d::conjugate(bone.bindRotation), bone.bindTo - bone.bindStart).as<float>());
            collider.shape = collider_shape::Hull;
            collider.radius = static_cast<float>(bone.radius);
            result.bodies[b] = aPhysics.create_entity(ragdoll_body_archetype(), body, collider);
        }
        // its joints: their frames as its bind pose has them, holding it as it is (its stance)
        vec3 const forward{ 0.0, 0.0, -1.0 };
        vec3 const up{ 0.0, 1.0, 0.0 };
        for (std::size_t b = 0u; b < aBones.size(); ++b)
        {
            auto const& child = aBones[b];
            if (!child.parent || *child.parent >= b)
                continue;
            auto const p = *child.parent;
            auto const& parent = aBones[p];
            joint_3d joint;
            joint.first = result.bodies[p];
            joint.second = result.bodies[b];
            joint.type = child.joint;
            vec4 parentFrame;
            vec4 childFrame;
            if (child.joint == joint_type::Ball)
            {
                auto const aim = child.bindAim;
                auto const across = aim.cross(forward).magnitude() > 0.2 ? aim.cross(forward) : aim.cross(up);
                childFrame = frame(aim, across);
                // (its cone tilted forwards: turned about its x, its z towards the front)
                parentFrame = sg3d::normalized(sg3d::multiply(sg3d::axis_angle(sg3d::rotate(childFrame, vec3{ 1.0, 0.0, 0.0 }), child.tilt), childFrame));
                joint.swing = static_cast<float>(child.swing);
                joint.lowerTwist = static_cast<float>(-child.twist);
                joint.upperTwist = static_cast<float>(child.twist);
            }
            else
            {
                childFrame = parentFrame = frame(child.hingeAxis.magnitude() > 1e-6 ? child.hingeAxis : vec3{ 1.0, 0.0, 0.0 }, child.bindAim);
                joint.lowerTwist = static_cast<float>(child.lowerBend);
                joint.upperTwist = static_cast<float>(child.upperBend);
            }
            joint.firstPoint = sg3d::rotate(sg3d::conjugate(parent.bindRotation), child.bindStart - parent.bindStart).as<float>();
            joint.firstAxes = sg3d::normalized(sg3d::multiply(sg3d::conjugate(parent.bindRotation), parentFrame)).as<float>();
            joint.secondPoint = vec3f{};
            joint.secondAxes = sg3d::normalized(sg3d::multiply(sg3d::conjugate(child.bindRotation), childFrame)).as<float>();
            // (its stance: the second frame's rotation from the first, as it is; a hinge's, about its axis)
            auto const first = sg3d::multiply(now[p].rotation, joint.firstAxes.as<scalar>());
            auto const second = sg3d::multiply(now[b].rotation, joint.secondAxes.as<scalar>());
            result.stance[b] = sg3d::normalized(sg3d::multiply(sg3d::conjugate(first), second));
            if (child.joint == joint_type::Hinge)
                result.stance[b] = sg3d::normalized(vec4{ 0.0, 0.0, result.stance[b][2], result.stance[b][3] });
            joint.target = result.stance[b].as<float>();
            result.joints[b] = aPhysics.create_entity(ragdoll_joint_archetype(), joint);
        }
        return result;
    }

    std::vector<ragdoll_bone_pose> ragdoll_bones(i_ecs& aPhysics, ragdoll const& aRagdoll)
    {
        std::vector<ragdoll_bone_pose> result;
        result.reserve(aRagdoll.bodies.size());
        auto& rigidBodies = aPhysics.component<rigid_body>();
        for (auto body : aRagdoll.bodies)
        {
            if (body == null_entity)
            {
                result.push_back(ragdoll_bone_pose{ vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 } });
                continue;
            }
            auto const& record = rigidBodies.entity_record_no_lock(body);
            result.push_back(ragdoll_bone_pose{ record.position.as<scalar>(), sg3d::from_euler_angles(record.angle.as<scalar>()) });
        }
        return result;
    }

    void destroy_ragdoll(i_ecs& aPhysics, ragdoll const& aRagdoll)
    {
        for (auto joint : aRagdoll.joints)
            if (joint != null_entity)
                aPhysics.destroy_entity(joint);
        for (auto body : aRagdoll.bodies)
            if (body != null_entity)
                aPhysics.destroy_entity(body);
    }
}
