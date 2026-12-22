// joint.hpp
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

#pragma once

#include <neogfx/neogfx.hpp>

#include <neolib/core/uuid.hpp>
#include <neolib/core/string.hpp>

#include <neogfx/game/ecs_ids.hpp>
#include <neogfx/game/i_component_data.hpp>

namespace neogfx::game
{
    enum class joint_type : std::uint32_t
    {
        Ball,   // (e.g. a shoulder or a hip)
        Hinge   // (e.g. an elbow or a knee)
    };

    // A joint between two dynamic bodies (entities with rigid_body and box_collider_3d components: see physics_world_3d and
    // engine_physics), on an entity of its own. Each body has a frame: a point in it (in its space: from its position, turned by
    // its angle) and axes (a quaternion (x, y, z, w) turning its own). The joint keeps the two points together and lets the second
    // frame turn from the first as a ball joint does (its z within a cone of half angle swing about the first's z, twisting about
    // its z between lowerTwist and upperTwist) or as a hinge does (about their shared z, between lowerTwist and upperTwist); angles
    // in radians (a negative swing, or a lower twist above the upper: no limit). A spring (a muscle: hertz, its stiffness, and
    // dampingRatio; none at 0 hertz) turns the second frame towards target (a rotation from the first: a ball's any, a hinge's about
    // z) and friction (a torque, in newton metres) resists turning. Its bodies collide with each other (as any do) unless their
    // colliders' masks share a bit (e.g. a ragdoll's, all sharing one).
    //   A joint's frames, its type and its limits are taken as it is made (by the physics, when it first sees it, its bodies
    // made too); changing them makes it again. Its spring and friction can change as it goes (e.g. a ragdoll's muscles giving out).
    struct joint_3d
    {
        entity_id first;
        entity_id second;
        joint_type type = joint_type::Ball;
        vec3f firstPoint;
        vec4f firstAxes = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        vec3f secondPoint;
        vec4f secondAxes = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        float swing = -1.0f;
        float lowerTwist = 1.0f;
        float upperTwist = -1.0f;
        vec4f target = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        float hertz = 0.0f;
        float dampingRatio = 1.0f;
        float friction = 0.0f;

        struct meta : i_component_data::meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0xdad01c69, 0x555c, 0x4591, 0x923c, { 0x81, 0x07, 0x6a, 0xc6, 0xbc, 0x91 } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "Joint (3D)";
                return sName;
            }
            static std::uint32_t field_count()
            {
                return 14;
            }
            static component_data_field_type field_type(std::uint32_t aFieldIndex)
            {
                switch (aFieldIndex)
                {
                case 0:
                case 1:
                    return component_data_field_type::Id;
                case 2:
                    return component_data_field_type::Uint32;
                case 3:
                case 5:
                    return component_data_field_type::Vec3f;
                case 4:
                case 6:
                case 10:
                    return component_data_field_type::Vec4f;
                case 7:
                case 8:
                case 9:
                case 11:
                case 12:
                case 13:
                    return component_data_field_type::Float32;
                default:
                    throw invalid_field_index();
                }
            }
            static const i_string& field_name(std::uint32_t aFieldIndex)
            {
                static const string sFieldNames[] =
                {
                    "First",
                    "Second",
                    "Type",
                    "First Point",
                    "First Axes",
                    "Second Point",
                    "Second Axes",
                    "Swing",
                    "Lower Twist",
                    "Upper Twist",
                    "Target",
                    "Hertz",
                    "Damping Ratio",
                    "Friction"
                };
                return sFieldNames[aFieldIndex];
            }
        };
    };
}
