// scene_editor.hpp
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

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <neolib/file/json.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/hid/i_nest.hpp>
#include <neogfx/app/action.hpp>
#include <neogfx/gui/window/window.hpp>
#include <neogfx/gui/widget/toolbar.hpp>
#include <neogfx/gui/widget/splitter.hpp>
#include <neogfx/gui/widget/tree_view.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gui/widget/spin_box.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/status_bar.hpp>
#include <neogfx/gui/widget/text_widget.hpp>
#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/game/scene_components.hpp>
#include <neogfx/tools/DesignStudio/i_element.hpp>
#include <neogfx/tools/DesignStudio/i_element_library.hpp>
#include <neogfx/tools/DesignStudio/i_project.hpp>
#include <neogfx/tools/DesignStudio/scene_template.hpp>

namespace neogfx::DesignStudio
{
    // The geometry the scene editor works with: transformations, picking and gizmo dragging (world space, y up, glTF's conventions)
    namespace scene_editing
    {
        namespace sg = neogfx::scene_graph;

        inline vec3 transform_point(mat44 const& aMatrix, vec3 const& aPoint)
        {
            return vec3{
                aMatrix[0][0] * aPoint.x + aMatrix[1][0] * aPoint.y + aMatrix[2][0] * aPoint.z + aMatrix[3][0],
                aMatrix[0][1] * aPoint.x + aMatrix[1][1] * aPoint.y + aMatrix[2][1] * aPoint.z + aMatrix[3][1],
                aMatrix[0][2] * aPoint.x + aMatrix[1][2] * aPoint.y + aMatrix[2][2] * aPoint.z + aMatrix[3][2] };
        }

        inline vec3 transform_direction(mat44 const& aMatrix, vec3 const& aDirection)
        {
            return vec3{
                aMatrix[0][0] * aDirection.x + aMatrix[1][0] * aDirection.y + aMatrix[2][0] * aDirection.z,
                aMatrix[0][1] * aDirection.x + aMatrix[1][1] * aDirection.y + aMatrix[2][1] * aDirection.z,
                aMatrix[0][2] * aDirection.x + aMatrix[1][2] * aDirection.y + aMatrix[2][2] * aDirection.z };
        }

        inline vec3 translation_of(mat44 const& aMatrix)
        {
            return vec3{ aMatrix[3][0], aMatrix[3][1], aMatrix[3][2] };
        }

        // a general 4x4 inverse (column major); std::nullopt if singular
        inline std::optional<mat44> inverse(mat44 const& aMatrix)
        {
            scalar m[16];
            for (std::uint32_t c = 0u; c < 4u; ++c)
                for (std::uint32_t r = 0u; r < 4u; ++r)
                    m[c * 4u + r] = aMatrix[c][r];
            scalar inv[16];
            inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
            inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
            inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
            inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
            inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
            inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
            inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
            inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
            inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
            inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
            inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
            inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
            inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
            inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
            inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
            inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
            scalar const det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
            if (std::abs(det) < 1e-18)
                return {};
            mat44 result;
            for (std::uint32_t c = 0u; c < 4u; ++c)
                for (std::uint32_t r = 0u; r < 4u; ++r)
                    result[c][r] = inv[c * 4u + r] / det;
            return result;
        }

        // a quaternion (x, y, z, w) rotating a vector
        inline vec3 rotate(vec4 const& aQ, vec3 const& aV)
        {
            vec3 const u{ aQ.x, aQ.y, aQ.z };
            auto const s = aQ.w;
            return u * (2.0 * u.dot(aV)) + aV * (s * s - u.dot(u)) + u.cross(aV) * (2.0 * s);
        }

        // Euler angles (radians) in the order the editor shows them: a rotation about y (yaw), then x (pitch), then z (roll), i.e.
        // q = qy * qx * qz
        inline vec4 from_euler(vec3 const& aAngles)
        {
            auto const c1 = std::cos(aAngles.x / 2.0), c2 = std::cos(aAngles.y / 2.0), c3 = std::cos(aAngles.z / 2.0);
            auto const s1 = std::sin(aAngles.x / 2.0), s2 = std::sin(aAngles.y / 2.0), s3 = std::sin(aAngles.z / 2.0);
            return vec4{
                s1 * c2 * c3 + c1 * s2 * s3,
                c1 * s2 * c3 - s1 * c2 * s3,
                c1 * c2 * s3 - s1 * s2 * c3,
                c1 * c2 * c3 + s1 * s2 * s3 };
        }

        inline vec3 to_euler(vec4 const& aQ)
        {
            auto const q = aQ.magnitude() > 0.0 ? aQ / aQ.magnitude() : vec4{ 0.0, 0.0, 0.0, 1.0 };
            auto const x = q.x, y = q.y, z = q.z, w = q.w;
            scalar const m11 = 1.0 - 2.0 * (y * y + z * z);
            scalar const m13 = 2.0 * (x * z + y * w);
            scalar const m21 = 2.0 * (x * y + z * w);
            scalar const m22 = 1.0 - 2.0 * (x * x + z * z);
            scalar const m23 = 2.0 * (y * z - x * w);
            scalar const m31 = 2.0 * (x * z - y * w);
            scalar const m33 = 1.0 - 2.0 * (x * x + y * y);
            vec3 result;
            result.x = std::asin(std::clamp(-m23, -1.0, 1.0));
            if (std::abs(m23) < 0.9999999)
            {
                result.y = std::atan2(m13, m33);
                result.z = std::atan2(m21, m22);
            }
            else
            {
                result.y = std::atan2(-m31, m11);
                result.z = 0.0;
            }
            return result;
        }

        // a node's local transformation as translation, rotation and scale (a matrix is decomposed: no shear assumed)
        inline sg::i_node::trs_transform node_trs(sg::i_node const& aNode)
        {
            if (aNode.transform_flavour() == sg::i_node::local_transform_flavour::TRS)
                return aNode.trs();
            auto const& m = aNode.matrix();
            sg::i_node::trs_transform result;
            result.translation = vec3{ m[3][0], m[3][1], m[3][2] };
            vec3 axes[3];
            for (std::uint32_t c = 0u; c < 3u; ++c)
            {
                axes[c] = vec3{ m[c][0], m[c][1], m[c][2] };
                result.scale[c] = axes[c].magnitude();
                if (result.scale[c] > 0.0)
                    axes[c] = axes[c] / result.scale[c];
            }
            // rotation matrix (columns = axes) to quaternion
            scalar const m00 = axes[0].x, m10 = axes[0].y, m20 = axes[0].z;
            scalar const m01 = axes[1].x, m11 = axes[1].y, m21 = axes[1].z;
            scalar const m02 = axes[2].x, m12 = axes[2].y, m22 = axes[2].z;
            scalar const trace = m00 + m11 + m22;
            vec4 q;
            if (trace > 0.0)
            {
                scalar const s = std::sqrt(trace + 1.0) * 2.0;
                q = vec4{ (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25 * s };
            }
            else if (m00 > m11 && m00 > m22)
            {
                scalar const s = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
                q = vec4{ 0.25 * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s };
            }
            else if (m11 > m22)
            {
                scalar const s = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
                q = vec4{ (m01 + m10) / s, 0.25 * s, (m12 + m21) / s, (m02 - m20) / s };
            }
            else
            {
                scalar const s = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
                q = vec4{ (m02 + m20) / s, (m12 + m21) / s, 0.25 * s, (m10 - m01) / s };
            }
            result.rotation = q;
            return result;
        }

        // the local bounds of a mesh (its primitives' POSITION accessors' min and max)
        inline std::optional<std::pair<vec3, vec3>> mesh_bounds(sg::i_scene_graph const& aGraph, sg::index aMesh)
        {
            if (aMesh >= aGraph.mesh_count())
                return {};
            std::optional<std::pair<vec3, vec3>> result;
            auto const& mesh = aGraph.mesh(aMesh);
            for (std::uint32_t p = 0u; p < mesh.primitive_count(); ++p)
            {
                auto const& attributes = mesh.primitive(p).attributes();
                if (!attributes.has_attribute(sg::vertex_attribute::POSITION))
                    continue;
                auto const a = attributes.attribute(sg::vertex_attribute::POSITION);
                if (a >= aGraph.accessor_count() || aGraph.accessor(a).min().size() < 3u || aGraph.accessor(a).max().size() < 3u)
                    continue;
                auto const& accessor = aGraph.accessor(a);
                vec3 const min{ accessor.min()[0], accessor.min()[1], accessor.min()[2] };
                vec3 const max{ accessor.max()[0], accessor.max()[1], accessor.max()[2] };
                if (!result)
                    result.emplace(min, max);
                else
                    for (std::uint32_t i = 0u; i < 3u; ++i)
                    {
                        result->first[i] = std::min(result->first[i], min[i]);
                        result->second[i] = std::max(result->second[i], max[i]);
                    }
            }
            return result;
        }

        // the distance along a ray to a box (local space), if it hits it
        inline std::optional<scalar> ray_box(vec3 const& aOrigin, vec3 const& aDirection, vec3 const& aMin, vec3 const& aMax)
        {
            scalar tNear = 0.0;
            scalar tFar = std::numeric_limits<scalar>::max();
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                if (std::abs(aDirection[a]) < 1e-12)
                {
                    if (aOrigin[a] < aMin[a] || aOrigin[a] > aMax[a])
                        return {};
                    continue;
                }
                auto t1 = (aMin[a] - aOrigin[a]) / aDirection[a];
                auto t2 = (aMax[a] - aOrigin[a]) / aDirection[a];
                if (t1 > t2)
                    std::swap(t1, t2);
                tNear = std::max(tNear, t1);
                tFar = std::min(tFar, t2);
                if (tNear > tFar)
                    return {};
            }
            return tNear;
        }

        inline std::optional<scalar> ray_sphere(vec3 const& aOrigin, vec3 const& aDirection, vec3 const& aCentre, scalar aRadius)
        {
            auto const toCentre = aCentre - aOrigin;
            auto const along = toCentre.dot(aDirection);
            if (along < 0.0)
                return {};
            auto const nearestSquared = toCentre.dot(toCentre) - along * along;
            if (nearestSquared > aRadius * aRadius)
                return {};
            return along - std::sqrt(aRadius * aRadius - nearestSquared);
        }

        // the parameter (along aDirection, a unit vector) of the point of a line nearest a ray
        inline std::optional<scalar> line_parameter(vec3 const& aPoint, vec3 const& aDirection, vec3 const& aRayOrigin, vec3 const& aRayDirection)
        {
            auto const w0 = aPoint - aRayOrigin;
            auto const b = aDirection.dot(aRayDirection);
            auto const d = aDirection.dot(w0);
            auto const e = aRayDirection.dot(w0);
            auto const denominator = 1.0 - b * b;
            if (std::abs(denominator) < 1e-9)
                return {}; // (looking along the line)
            return (b * e - d) / denominator;
        }

        inline scalar snapped(scalar aValue, scalar aStep)
        {
            return aStep > 0.0 ? std::round(aValue / aStep) * aStep : aValue;
        }

        inline point distance_point(point const&, point const& aPoint)
        {
            return aPoint;
        }

        // the distance from a point to a line segment (canvas coordinates)
        inline scalar distance_to_segment(point const& aPoint, point const& aA, point const& aB)
        {
            vec2 const p{ aPoint.x, aPoint.y }, a{ aA.x, aA.y }, b{ aB.x, aB.y };
            auto const ab = b - a;
            auto const lengthSquared = ab.dot(ab);
            auto const t = lengthSquared > 0.0 ? std::clamp((p - a).dot(ab) / lengthSquared, 0.0, 1.0) : 0.0;
            return ((a + ab * t) - p).magnitude();
        }
    }

    // The scene editor's view of its scene: a scene_graph_canvas with the editor's own camera (orbit or fly), the left button for
    // the editor (selection and gizmos: see the On* handlers) and the others for the camera:
    //     orbit: right drag orbits, middle (or shift + right) drag pans, wheel dollies, W/A/S/D pan over the ground, Q/E down/up
    //     fly:   right drag looks, W/A/S/D/Q/E move (shift: faster), wheel moves forward
    class scene_viewport : public scene_graph_canvas
    {
        typedef scene_graph_canvas base_type;
    public:
        enum class camera_mode { Orbit, Fly };
    public:
        std::function<void(point const&, key_modifier)> OnLeftPressed;
        std::function<void(point const&)> OnLeftDragged;
        std::function<void(point const&)> OnLeftReleased;
        std::function<bool(key_code_e, key_modifier)> OnKey;
        std::function<void()> OnCameraChanged;
    public:
        scene_viewport(i_layout& aLayout) :
            base_type{ aLayout }
        {
            set_mouse_camera_control(false);
            set_focus_policy(focus_policy::ClickFocus);
            apply_camera();
        }
    public:
        camera_mode mode() const
        {
            return iMode;
        }
        void set_mode(camera_mode aMode)
        {
            if (iMode == aMode)
                return;
            // keep looking at the same thing
            auto const world = camera_world();
            auto const eye = scene_editing::translation_of(world);
            auto const forward = -vec3{ world[2][0], world[2][1], world[2][2] };
            if (aMode == camera_mode::Fly)
            {
                iEye = eye;
                iYaw = std::atan2(-forward.x, -forward.z);
                iPitch = std::asin(std::clamp(forward.y, -1.0, 1.0));
            }
            else
            {
                iTarget = eye + forward * iDistance;
                iYaw = std::atan2(-forward.x, -forward.z);
                iPitch = std::asin(std::clamp(-forward.y, -1.0, 1.0));
            }
            iMode = aMode;
            apply_camera();
        }
        // orbit: looking at aTarget from aDistance, aYaw about +y (0: from +z) and aPitch down
        void set_orbit(vec3 const& aTarget, scalar aDistance, scalar aYaw, scalar aPitch)
        {
            iMode = camera_mode::Orbit;
            iTarget = aTarget;
            iDistance = std::max(aDistance, 0.05);
            iYaw = aYaw;
            iPitch = std::clamp(aPitch, -1.55, 1.55);
            apply_camera();
        }
        // fly: at aEye facing aYaw (0: -z) and aPitch (up)
        void set_fly(vec3 const& aEye, scalar aYaw, scalar aPitch)
        {
            iMode = camera_mode::Fly;
            iEye = aEye;
            iYaw = aYaw;
            iPitch = std::clamp(aPitch, -1.55, 1.55);
            apply_camera();
        }
        // bring something into view (a centre and radius)
        void frame(vec3 const& aCentre, scalar aRadius)
        {
            auto const distance = std::max(aRadius, 0.25) / std::sin(iYfov / 2.0) * 1.2;
            if (iMode == camera_mode::Orbit)
            {
                iTarget = aCentre;
                iDistance = distance;
            }
            else
                iEye = aCentre - forward() * distance;
            apply_camera();
        }
        mat44 camera_world() const
        {
            vec3 eye;
            vec4 rotation;
            if (iMode == camera_mode::Orbit)
            {
                eye = iTarget + vec3{ std::cos(iPitch) * std::sin(iYaw), std::sin(iPitch), std::cos(iPitch) * std::cos(iYaw) } * iDistance;
                rotation = scene_graph::scene_graph_3d::look_at(eye, iTarget);
            }
            else
            {
                eye = iEye;
                rotation = scene_graph::scene_graph_3d::multiply(
                    scene_graph::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, iYaw),
                    scene_graph::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, iPitch));
            }
            return scene_graph::i_node::to_matrix(scene_graph::i_node::trs_transform{ eye, rotation });
        }
        vec3 eye() const
        {
            return scene_editing::translation_of(camera_world());
        }
        // where the camera is looking at on (or towards) the ground: the orbit target, or a point ahead of the fly camera
        vec3 focus() const
        {
            return iMode == camera_mode::Orbit ? iTarget : iEye + forward() * 10.0;
        }
        scalar near_plane() const
        {
            return iMode == camera_mode::Orbit ? std::clamp(iDistance * 0.005, 0.01, 1.0) : 0.05;
        }
    public:
        bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) override
        {
            if (aWheel != mouse_wheel::Vertical || aDelta.dy == 0.0)
                return base_type::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
            if (iMode == camera_mode::Orbit)
                iDistance = std::clamp(iDistance * std::pow(0.85, aDelta.dy), 0.05, 1e5);
            else
                iEye = iEye + forward() * (aDelta.dy * speed(aKeyModifier) * 0.25);
            apply_camera();
            return true;
        }
        void mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override
        {
            widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
            iLastMouse = aPosition;
            if (aButton == mouse_button::Left)
            {
                iDragging = mouse_button::Left;
                if (OnLeftPressed)
                    OnLeftPressed(aPosition, aKeyModifier);
            }
            else if (aButton == mouse_button::Right || aButton == mouse_button::Middle)
            {
                iDragging = aButton;
                iPanning = (aButton == mouse_button::Middle) || (aKeyModifier & key_modifier::SHIFT) != key_modifier::None;
            }
        }
        void mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override
        {
            // (as a click: the editor selects; no camera reset)
            mouse_button_clicked(aButton, aPosition, aKeyModifier);
        }
        void mouse_button_released(mouse_button aButton, const point& aPosition) override
        {
            widget::mouse_button_released(aButton, aPosition);
            if (iDragging == mouse_button::Left && aButton == mouse_button::Left && OnLeftReleased)
                OnLeftReleased(aPosition);
            if (iDragging == aButton)
                iDragging = std::nullopt;
        }
        void mouse_moved(const point& aPosition, key_modifier aKeyModifier) override
        {
            widget::mouse_moved(aPosition, aKeyModifier);
            auto const dx = aPosition.x - iLastMouse.x;
            auto const dy = aPosition.y - iLastMouse.y;
            iLastMouse = aPosition;
            if (!iDragging)
                return;
            if (*iDragging == mouse_button::Left)
            {
                if (OnLeftDragged)
                    OnLeftDragged(aPosition);
                return;
            }
            if (iMode == camera_mode::Orbit && iPanning)
            {
                auto const world = camera_world();
                vec3 const right{ world[0][0], world[0][1], world[0][2] };
                vec3 const up{ world[1][0], world[1][1], world[1][2] };
                auto const unitsPerPixel = 2.0 * iDistance * std::tan(iYfov / 2.0) / std::max(client_rect().extents().cy, 1.0);
                iTarget = iTarget - right * (dx * unitsPerPixel) + up * (dy * unitsPerPixel);
            }
            else if (iMode == camera_mode::Orbit)
            {
                iYaw -= dx * 0.01;
                iPitch = std::clamp(iPitch + dy * 0.01, -1.55, 1.55);
            }
            else
            {
                iYaw -= dx * 0.005;
                iPitch = std::clamp(iPitch - dy * 0.005, -1.55, 1.55);
            }
            apply_camera();
        }
        bool key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override
        {
            if ((aKeyModifier & key_modifier::CTRL) == key_modifier::None && is_movement_key(aKeyCode))
            {
                iKeysDown.insert(aKeyCode);
                iModifiers = aKeyModifier;
                if (!iMover)
                {
                    iLastMove = std::chrono::steady_clock::now();
                    iMover.emplace(*this, [this](widget_timer& aTimer) { move_tick(aTimer); }, std::chrono::milliseconds{ 16 });
                }
                return true;
            }
            if (OnKey && OnKey(aKeyCode, aKeyModifier))
                return true;
            return base_type::key_pressed(aScanCode, aKeyCode, aKeyModifier);
        }
        bool key_released(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override
        {
            iKeysDown.erase(aKeyCode);
            iModifiers = aKeyModifier;
            return base_type::key_released(aScanCode, aKeyCode, aKeyModifier);
        }
        void focus_lost(focus_reason aFocusReason) override
        {
            base_type::focus_lost(aFocusReason);
            iKeysDown.clear();
        }
    private:
        static bool is_movement_key(key_code_e aKeyCode)
        {
            switch (aKeyCode)
            {
            case KeyCode_w:
            case KeyCode_a:
            case KeyCode_s:
            case KeyCode_d:
            case KeyCode_q:
            case KeyCode_e:
                return true;
            default:
                return false;
            }
        }
        scalar speed(key_modifier aKeyModifier) const
        {
            scalar const base = iMode == camera_mode::Orbit ? std::max(iDistance * 0.6, 2.0) : 6.0;
            return (aKeyModifier & key_modifier::SHIFT) != key_modifier::None ? base * 4.0 : base;
        }
        vec3 forward() const
        {
            auto const world = camera_world();
            return -vec3{ world[2][0], world[2][1], world[2][2] };
        }
        void move_tick(widget_timer& aTimer)
        {
            auto const now = std::chrono::steady_clock::now();
            scalar const seconds = std::min(std::chrono::duration<scalar>(now - iLastMove).count(), 0.1);
            iLastMove = now;
            if (iKeysDown.empty())
            {
                iMover = std::nullopt;
                return;
            }
            aTimer.again();
            auto const world = camera_world();
            vec3 const right{ world[0][0], world[0][1], world[0][2] };
            vec3 ahead = forward();
            if (iMode == camera_mode::Orbit)
            {
                // over the ground
                ahead.y = 0.0;
                ahead = ahead.magnitude() > 0.0 ? ahead.normalized() : vec3{ 0.0, 0.0, -1.0 };
            }
            vec3 move{};
            if (iKeysDown.contains(KeyCode_w)) move += ahead;
            if (iKeysDown.contains(KeyCode_s)) move -= ahead;
            if (iKeysDown.contains(KeyCode_d)) move += right;
            if (iKeysDown.contains(KeyCode_a)) move -= right;
            if (iKeysDown.contains(KeyCode_e)) move += vec3{ 0.0, 1.0, 0.0 };
            if (iKeysDown.contains(KeyCode_q)) move -= vec3{ 0.0, 1.0, 0.0 };
            if (move.magnitude() == 0.0)
                return;
            move = move.normalized() * (speed(iModifiers) * seconds);
            if (iMode == camera_mode::Orbit)
                iTarget += move;
            else
                iEye += move;
            apply_camera();
        }
        void apply_camera()
        {
            set_camera_view(camera_view{ camera_world(), iYfov, near_plane(), 5000.0 });
            if (OnCameraChanged)
                OnCameraChanged();
        }
    private:
        camera_mode iMode = camera_mode::Orbit;
        scalar iYfov = to_rad(60.0);
        vec3 iTarget{};
        scalar iDistance = 25.0;
        vec3 iEye{ 0.0, 1.7, 10.0 };
        scalar iYaw = std::numbers::pi / 4.0;
        scalar iPitch = 0.6;
        std::optional<mouse_button> iDragging;
        bool iPanning = false;
        point iLastMouse;
        std::set<key_code_e> iKeysDown;
        key_modifier iModifiers = key_modifier::None;
        std::optional<widget_timer> iMover;
        std::chrono::steady_clock::time_point iLastMove;
    };

    // A scene's editor (the element's id is its glTF file's path, .gltf or .glb): the scene's node hierarchy, a 3D view of it and an
    // inspector of the selected node: its name, transformation and game components (its NEOGFX_game extension: see
    // neogfx/game/scene_components.hpp), edited as JSON.
    //
    // In the view the left button selects a node (a mesh, or the marker drawn for a node without one: spawn points, lights) and drags
    // the selected node's gizmo: Move (along the world's axes), Rotate (about the node's own axes) and Scale (along them); with Snap,
    // to the grid (the scene's "editor" component's "grid" metres), 15 degrees and tenths. Brushes, for blocking out levels, are
    // scaled unit boxes with a collider component. Keys: 1-4 tools, F frame the selection, Delete, Ctrl+D duplicate, Ctrl+Z/Y undo
    // and redo, Ctrl+S save. A changed scene (its title is marked "*") is saved when the project is (File|Save), or by its own Save.
    class scene_editor : public window
    {
        typedef window base_type;
        typedef scene_graph::index node_index;
        typedef basic_item_tree_model<node_index> hierarchy_model;
        typedef basic_item_presentation_model<hierarchy_model> hierarchy_presentation_model;
        static constexpr std::size_t MaxUndo = 100u;
    public:
        enum class tool { Select, Move, Rotate, Scale };
    private:
        struct drag
        {
            int axis = -1;                      ///< (gizmo handle: 0 x, 1 y, 2 z; -1 none)
            scene_graph::i_node::trs_transform start;
            vec3 origin;                        ///< (the gizmo's origin, world)
            vec3 direction;                     ///< (the handle's axis, world, unit)
            scalar startParameter = 0.0;        ///< (Move/Scale: along the axis; Rotate: unused)
            point startMouse;
            bool changed = false;
        };
    public:
        scene_editor(i_element& aElement, i_widget& aParent, window_style aStyle) :
            window{ aParent, window_placement{ rect{ point{}, size{ 1280.0_dip, 760.0_dip } } }, aStyle },
            iElement{ aElement },
            iPath{ aElement.id().to_std_string() },
            iToolbar{ client_layout() },
            iSplitter{ client_layout(), splitter_style::Horizontal | splitter_style::DrawGrip },
            iHierarchy{ iSplitter.layout() },
            iViewport{ iSplitter.layout() },
            iInspector{ iSplitter.layout() },
            iInspectorLayout{ iInspector },
            iNameRow{ iInspectorLayout },
            iNameLabel{ iNameRow, "Name"_t },
            iName{ iNameRow },
            iTranslationLabel{ iInspectorLayout, "Position (m)"_t },
            iTranslationRow{ iInspectorLayout },
            iTranslation{ { double_spin_box{ iTranslationRow }, double_spin_box{ iTranslationRow }, double_spin_box{ iTranslationRow } } },
            iRotationLabel{ iInspectorLayout, "Rotation (degrees: yaw y, pitch x, roll z)"_t },
            iRotationRow{ iInspectorLayout },
            iRotation{ { double_spin_box{ iRotationRow }, double_spin_box{ iRotationRow }, double_spin_box{ iRotationRow } } },
            iScaleLabel{ iInspectorLayout, "Scale (a brush's size, m)"_t },
            iScaleRow{ iInspectorLayout },
            iScale{ { double_spin_box{ iScaleRow }, double_spin_box{ iScaleRow }, double_spin_box{ iScaleRow } } },
            iLightRow{ iInspectorLayout },
            iLightLabel{ iLightRow, "Light intensity"_t },
            iLightIntensity{ iLightRow },
            iComponentsLabel{ iInspectorLayout, "Game components (NEOGFX_game) and other extensions, JSON"_t },
            iComponents{ iInspectorLayout },
            iApplyComponents{ iInspectorLayout, "Apply"_t },
            iSave{ "Save"_t },
            iUndo{ "Undo"_t },
            iRedo{ "Redo"_t },
            iSelectTool{ "Select"_t },
            iMoveTool{ "Move"_t },
            iRotateTool{ "Rotate"_t },
            iScaleTool{ "Scale"_t },
            iSnap{ "Snap"_t },
            iFly{ "Fly"_t },
            iFrame{ "Frame"_t },
            iAddBrush{ "Brush"_t },
            iAddSpawn{ "Spawn Point"_t },
            iAddLight{ "Light"_t },
            iAddEmpty{ "Empty"_t },
            iDuplicate{ "Duplicate"_t },
            iDelete{ "Delete"_t }
        {
            set_minimum_size(size{ 640.0_dip, 400.0_dip });
            title_bar().set_icon(aElement.library().element_icon(aElement.type()));
            create_status_bar<neogfx::status_bar>(neogfx::status_bar::style::DisplayMessage | neogfx::status_bar::style::DisplaySizeGrip |
                neogfx::status_bar::style::BackgroundAsWindowBorder);
            iSelectionInfo = status_bar().add_permanent_widget<text_widget>();
            iCameraInfo = status_bar().add_permanent_widget<text_widget>();
            iSelectionInfo->set_font_role(font_role::StatusBar);
            iCameraInfo->set_font_role(font_role::StatusBar);
            // (once nested (MDI) in the workspace it is sized to most of it)
            if (has_native_window())
                iSink += native_window().added_to_nest([this]()
                {
                    auto& nest = service<i_surface_manager>().find_nest(native_window());
                    if (nest.type() != nest_type::MDI || iSizedToWorkspace || native_window().is_maximized())
                        return;
                    iSizedToWorkspace = true;
                    auto const at = position();
                    resize(nest.widget().client_rect(false).extents() * 0.85);
                    move(at);
                });

            init_toolbar();
            init_inspector();
            init_hierarchy();
            init_viewport();

            iSplitter.set_size_policy(size_constraint::Expanding);
            iHierarchy.set_weight(size{ 0.18, 1.0 });
            iViewport.set_weight(size{ 0.57, 1.0 });
            iInspector.set_weight(size{ 0.25, 1.0 });

            load();

            // (the project's File|Save saves it too)
            iSink += service<i_app>().action_file_save().triggered([this]()
            {
                if (iModified)
                    save();
            });
        }
    public:
        scene_graph::scene_graph_3d const& scene() const
        {
            return *iModel;
        }
        std::optional<node_index> const& selection() const
        {
            return iSelection;
        }
        void select(std::optional<node_index> const& aNode)
        {
            if (aNode && *aNode >= iModel->node_count())
                return;
            iSelection = aNode;
            update_inspector();
            update_hierarchy_selection();
            update_selection_info();
            iViewport.update();
        }
        bool save()
        {
            try
            {
                std::error_code ec;
                std::filesystem::create_directories(std::filesystem::path{ iPath }.parent_path(), ec);
                neogfx::file::gltf::write(*iModel, iPath);
                iModified = false;
                update_title();
                status_bar().set_message(string{ "Saved " + iPath });
                return true;
            }
            catch (std::exception const& e)
            {
                service<i_surface_manager>().display_error_message("Save Scene"_t, string{ e.what() });
                return false;
            }
        }
        // a new node at the focus of the view (on the ground in front of the camera), made the selection
        node_index add_brush()
        {
            begin_change();
            auto const at = new_node_position();
            vec3 const size{ 2.0, 2.0, 2.0 };
            auto const n = iModel->add_node(unique_name("brush"), vec3{ at.x, at.y + size.y / 2.0, at.z }, vec4{ 0.0, 0.0, 0.0, 1.0 }, size,
                new_node_parent(), scene_template_detail::brush_mesh(*iModel, color{ 160, 160, 160 }));
            iModel->node(n).set_extensions(scene_template_detail::components("\"collider\":{}"));
            attach_root(n);
            end_change(true);
            select(n);
            return n;
        }
        node_index add_marker(std::string const& aName, std::string const& aComponents)
        {
            begin_change();
            auto const n = iModel->add_node(unique_name(aName), new_node_position(), vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, new_node_parent());
            if (!aComponents.empty())
                iModel->node(n).set_extensions(scene_template_detail::components(aComponents));
            attach_root(n);
            end_change(true);
            select(n);
            return n;
        }
        node_index add_light()
        {
            begin_change();
            scene_graph::light newLight{ scene_graph::light_type::Point, vec3{ 1.0, 0.9, 0.75 }, 40.0, 12.0 };
            auto const name = unique_name("light");
            newLight.set_name(name);
            auto const light = iModel->add(newLight);
            auto const at = new_node_position();
            auto const n = iModel->add_node(name, vec3{ at.x, at.y + 3.0, at.z }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, new_node_parent());
            iModel->node(n).set_light(light);
            attach_root(n);
            end_change(true);
            select(n);
            return n;
        }
        void duplicate()
        {
            if (!iSelection)
                return;
            begin_change();
            auto const parent = parent_of(*iSelection);
            auto const copy = copy_node(*iSelection, parent ? *parent : scene_graph::invalid_index);
            if (!parent)
                attach_root(copy);
            // (beside it)
            auto trs = scene_editing::node_trs(iModel->node(copy));
            trs.translation.x += std::max(grid(), 1.0);
            iModel->node(copy).set_trs(trs);
            end_change(true);
            select(copy);
        }
        void remove_selection()
        {
            if (!iSelection)
                return;
            begin_change();
            iModel->remove_node(*iSelection);
            iSelection = std::nullopt;
            end_change(true);
            select(std::nullopt);
        }
        void undo()
        {
            if (iUndo_.empty())
                return;
            iRedo_.push_back(*iModel);
            *iModel = std::move(iUndo_.back());
            iUndo_.pop_back();
            restored();
        }
        void redo()
        {
            if (iRedo_.empty())
                return;
            iUndo_.push_back(*iModel);
            *iModel = std::move(iRedo_.back());
            iRedo_.pop_back();
            restored();
        }
        void frame_selection()
        {
            auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
            std::optional<std::pair<vec3, vec3>> bounds;
            auto include = [&](vec3 const& aPoint)
            {
                if (!bounds)
                    bounds.emplace(aPoint, aPoint);
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    bounds->first[a] = std::min(bounds->first[a], aPoint[a]);
                    bounds->second[a] = std::max(bounds->second[a], aPoint[a]);
                }
            };
            for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
            {
                if (!world[n] || (iSelection && !is_self_or_descendant(n, *iSelection)))
                    continue;
                auto const local = iModel->node(n).has_mesh() ? scene_editing::mesh_bounds(*iModel, iModel->node(n).mesh()) : std::nullopt;
                if (local)
                {
                    for (int corner = 0; corner < 8; ++corner)
                        include(scene_editing::transform_point(*world[n], vec3{ (corner & 1) ? local->second.x : local->first.x,
                            (corner & 2) ? local->second.y : local->first.y, (corner & 4) ? local->second.z : local->first.z }));
                }
                else
                    include(scene_editing::translation_of(*world[n]));
            }
            if (bounds)
                iViewport.frame((bounds->first + bounds->second) / 2.0, std::max((bounds->second - bounds->first).magnitude() / 2.0, 1.0));
        }
    private:
        // the scene's file, else a new scene (empty: the New Scene command writes its template first)
        void load()
        {
            std::shared_ptr<scene_graph::scene_graph_3d> model;
            if (std::filesystem::exists(iPath))
            {
                try
                {
                    neogfx::file::gltf file{ iPath };
                    model = std::make_shared<scene_graph::scene_graph_3d>(scene_graph::scene_graph_model{ file.model() });
                    for (auto const& warning : file.warnings())
                        status_bar().set_message(string{ warning });
                }
                catch (std::exception const& e)
                {
                    service<i_surface_manager>().display_error_message("Open Scene"_t, string{ e.what() });
                }
            }
            if (!model)
            {
                model = make_scene(scene_template::Empty, std::filesystem::path{ iPath }.stem().string());
                iModified = true;
            }
            iModel = model;
            if (iModel->active_scene() == scene_graph::invalid_index)
                iModel->add_scene("scene", {});
            iViewport.set_graph(std::static_pointer_cast<scene_graph::i_scene_graph>(iModel));
            iViewport.set_lighting(true);
            apply_editor_component();
            rebuild_hierarchy();
            select(std::nullopt);
            update_title();
        }
        // the scene's "editor" component (on its first root node): the camera and grid to start with
        void apply_editor_component()
        {
            auto const& scene = iModel->scene(iModel->active_scene());
            std::optional<game::scene_component> editor;
            if (!scene.nodes().empty() && scene.nodes()[0] < iModel->node_count())
                editor = game::find_scene_component(iModel->node(scene.nodes()[0]), "editor");
            iGrid = editor ? editor->number("grid", 1.0) : 1.0;
            if (editor && editor->text("camera") == "fly")
            {
                // at eye height at the scene's first spawn point, if it has one, else at the edge of the scene looking in
                for (node_index n : game::nodes_with_scene_component(*iModel, "spawn_point"))
                {
                    auto const world = world_of(n);
                    if (!world)
                        continue;
                    auto const forward = scene_editing::transform_direction(*world, vec3{ 0.0, 0.0, -1.0 });
                    iViewport.set_fly(scene_editing::translation_of(*world) + vec3{ 0.0, 1.7, 0.0 }, std::atan2(-forward.x, -forward.z), -0.1);
                    iFly.set_checked(true);
                    return;
                }
                iViewport.set_fly(vec3{ 0.0, 1.7, 15.0 }, 0.0, -0.1);
                iFly.set_checked(true);
            }
            else
            {
                auto const pitch = editor ? to_rad(editor->number("pitch", 35.0)) : to_rad(35.0);
                iViewport.set_orbit(vec3{}, 30.0, std::numbers::pi / 4.0, pitch);
                frame_selection();
                iFly.set_checked(false);
            }
        }
        void init_toolbar()
        {
            for (auto* toolAction : { &iSelectTool, &iMoveTool, &iRotateTool, &iScaleTool })
                toolAction->set_checkable(true);
            iMoveTool.set_checked(true);
            iSnap.set_checkable(true);
            iSnap.set_checked(true);
            iFly.set_checkable(true);
            iToolbar.add_action(iSave);
            iToolbar.add_separator();
            iToolbar.add_action(iUndo);
            iToolbar.add_action(iRedo);
            iToolbar.add_separator();
            iToolbar.add_action(iSelectTool);
            iToolbar.add_action(iMoveTool);
            iToolbar.add_action(iRotateTool);
            iToolbar.add_action(iScaleTool);
            iToolbar.add_action(iSnap);
            iToolbar.add_separator();
            iToolbar.add_action(iFly);
            iToolbar.add_action(iFrame);
            iToolbar.add_separator();
            iToolbar.add_action(iAddBrush);
            iToolbar.add_action(iAddSpawn);
            iToolbar.add_action(iAddLight);
            iToolbar.add_action(iAddEmpty);
            iToolbar.add_separator();
            iToolbar.add_action(iDuplicate);
            iToolbar.add_action(iDelete);
            iSink += iSave.triggered([this]() { save(); });
            iSink += iUndo.triggered([this]() { undo(); });
            iSink += iRedo.triggered([this]() { redo(); });
            auto choose = [this](tool aTool)
            {
                iTool = aTool;
                iSelectTool.set_checked(aTool == tool::Select);
                iMoveTool.set_checked(aTool == tool::Move);
                iRotateTool.set_checked(aTool == tool::Rotate);
                iScaleTool.set_checked(aTool == tool::Scale);
                iViewport.update();
            };
            iSink += iSelectTool.triggered([choose]() { choose(tool::Select); });
            iSink += iMoveTool.triggered([choose]() { choose(tool::Move); });
            iSink += iRotateTool.triggered([choose]() { choose(tool::Rotate); });
            iSink += iScaleTool.triggered([choose]() { choose(tool::Scale); });
            iChooseTool = choose;
            iSink += iSnap.triggered([this]() { iViewport.update(); });
            iSink += iFly.triggered([this]()
            {
                iViewport.set_mode(iFly.is_checked() ? scene_viewport::camera_mode::Fly : scene_viewport::camera_mode::Orbit);
                iViewport.set_focus();
            });
            iSink += iFrame.triggered([this]() { frame_selection(); });
            iSink += iAddBrush.triggered([this]() { add_brush(); });
            iSink += iAddSpawn.triggered([this]() { add_marker("spawn point", "\"spawn_point\":{}"); });
            iSink += iAddLight.triggered([this]() { add_light(); });
            iSink += iAddEmpty.triggered([this]() { add_marker("node", {}); });
            iSink += iDuplicate.triggered([this]() { duplicate(); });
            iSink += iDelete.triggered([this]() { remove_selection(); });
            update_actions();
        }
        void init_inspector()
        {
            iInspector.set_minimum_size(size{ 200.0_dip, 0.0 });
            iName.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
            for (auto* boxes : { &iTranslation, &iRotation, &iScale })
                for (auto& box : *boxes)
                {
                    box.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
                    box.set_minimum(-1e6);
                    box.set_maximum(1e6);
                    box.set_step(boxes == &iRotation ? 5.0 : 0.1);
                }
            for (auto& box : iScale)
                box.set_minimum(0.001);
            iLightIntensity.set_minimum(0.0);
            iLightIntensity.set_maximum(1e6);
            iLightIntensity.set_step(1.0);
            iComponents.set_size_policy(size_constraint::Expanding);
            iComponents.set_minimum_size(size{ 0.0, 120.0_dip });
            iSink += iName.TextChanged([this]()
            {
                if (iUpdatingInspector || !iSelection)
                    return;
                begin_change();
                iModel->node(*iSelection).set_name(iName.text().to_std_string());
                end_change(false);
                update_hierarchy_names();
            });
            auto transform_changed = [this]()
            {
                if (iUpdatingInspector || !iSelection)
                    return;
                begin_change();
                scene_graph::i_node::trs_transform trs;
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    trs.translation[a] = iTranslation[a].value();
                    trs.scale[a] = iScale[a].value();
                }
                trs.rotation = scene_editing::from_euler(vec3{ to_rad(iRotation[1].value()), to_rad(iRotation[0].value()), to_rad(iRotation[2].value()) });
                iModel->node(*iSelection).set_trs(trs);
                end_change(false);
            };
            for (auto* boxes : { &iTranslation, &iRotation, &iScale })
                for (auto& box : *boxes)
                    iSink += box.ValueChanged(transform_changed);
            iSink += iLightIntensity.ValueChanged([this]()
            {
                if (iUpdatingInspector || !iSelection || !iModel->node(*iSelection).has_light())
                    return;
                begin_change();
                iModel->light(iModel->node(*iSelection).light()).set_intensity(iLightIntensity.value());
                end_change(false);
            });
            iSink += iApplyComponents.Clicked([this]() { apply_components(); });
        }
        void init_hierarchy()
        {
            iHierarchy.set_minimum_size(size{ 128.0_dip, 0.0 });
            iHierarchyModel.set_column_name(0u, "Node"_t);
            iHierarchyPresentationModel.set_item_model(iHierarchyModel);
            iHierarchyPresentationModel.set_column_read_only(0u);
            iHierarchy.set_presentation_model(iHierarchyPresentationModel);
            iHierarchy.selection_model().set_mode(item_selection_mode::SingleSelection);
            iSink += iHierarchy.selection_model().current_index_changed([this](optional_item_presentation_model_index const& aCurrent, optional_item_presentation_model_index const&)
            {
                if (iUpdatingHierarchy)
                    return;
                if (aCurrent)
                    select(iHierarchyModel.item(iHierarchyPresentationModel.to_item_model_index(*aCurrent)));
                else
                    select(std::nullopt);
            });
        }
        void init_viewport()
        {
            iViewport.set_minimum_size(size{ 240.0_dip, 160.0_dip });
            iViewport.set_size_policy(size_constraint::Expanding);
            iViewport.OnLeftPressed = [this](point const& aPosition, key_modifier) { left_pressed(aPosition); };
            iViewport.OnLeftDragged = [this](point const& aPosition) { left_dragged(aPosition); };
            iViewport.OnLeftReleased = [this](point const&) { left_released(); };
            iViewport.OnKey = [this](key_code_e aKey, key_modifier aModifiers) { return key(aKey, aModifiers); };
            iViewport.OnCameraChanged = [this]() { update_camera_info(); };
            iSink += iViewport.Painted([this](i_graphics_context& aGc) { paint_overlay(aGc); });
        }
    private:
        // undo: the scene as it was before a change (a change made by dragging or typing is one change until it ends)
        void begin_change()
        {
            if (iInChange)
                return;
            iInChange = true;
            iUndo_.push_back(*iModel);
            if (iUndo_.size() > MaxUndo)
                iUndo_.erase(iUndo_.begin());
            iRedo_.clear();
        }
        void end_change(bool aStructural)
        {
            if (!iDrag)
                iInChange = false;
            modified();
            if (aStructural)
                rebuild_hierarchy();
            update_actions();
            iViewport.update();
        }
        void restored()
        {
            if (iSelection && *iSelection >= iModel->node_count())
                iSelection = std::nullopt;
            iViewport.rebuild();
            rebuild_hierarchy();
            modified();
            update_actions();
            select(iSelection);
        }
        void modified()
        {
            if (!iModified)
            {
                iModified = true;
                update_title();
            }
            if (!iElement.project().dirty())
                iElement.project().set_dirty();
        }
        void update_title()
        {
            title_bar().set_title(string{ std::filesystem::path{ iPath }.filename().string() + (iModified ? " *" : "") });
        }
        void update_actions()
        {
            iUndo.enable(!iUndo_.empty());
            iRedo.enable(!iRedo_.empty());
            iDuplicate.enable(iSelection.has_value());
            iDelete.enable(iSelection.has_value());
        }
        scalar grid() const
        {
            return iGrid > 0.0 ? iGrid : 1.0;
        }
        bool snapping() const
        {
            return iSnap.is_checked();
        }
    private:
        // structure
        std::optional<node_index> parent_of(node_index aNode) const
        {
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                for (auto child : iModel->node(n).children())
                    if (child == aNode)
                        return n;
            return {};
        }
        bool is_self_or_descendant(node_index aNode, node_index aAncestor) const
        {
            for (std::optional<node_index> n = aNode; n; n = parent_of(*n))
                if (*n == aAncestor)
                    return true;
            return false;
        }
        std::optional<mat44> world_of(node_index aNode) const
        {
            auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
            return aNode < world.size() ? world[aNode] : std::nullopt;
        }
        // new nodes go in the scene's (first) root node, if it has one with no mesh (a group, as made by New Scene), else at the root
        node_index new_node_parent() const
        {
            auto const& scene = iModel->scene(iModel->active_scene());
            if (scene.nodes().size() == 1u && scene.nodes()[0] < iModel->node_count() && !iModel->node(scene.nodes()[0]).has_mesh())
                return scene.nodes()[0];
            return scene_graph::invalid_index;
        }
        void attach_root(node_index aNode)
        {
            if (parent_of(aNode))
                return;
            auto& roots = iModel->scene(iModel->active_scene()).nodes();
            if (std::find(roots.begin(), roots.end(), aNode) == roots.end())
                roots.push_back(aNode);
            iModel->touch();
        }
        node_index copy_node(node_index aNode, node_index aParent)
        {
            // (n.b. the source is copied first: adding nodes may move them)
            auto const source = iModel->node(aNode);
            auto const copy = iModel->add_node(source.name().has_value() ? std::optional<std::string>{ unique_name(source.name().value().to_std_string()) } : std::nullopt,
                scene_editing::node_trs(source), aParent, source.has_mesh() ? source.mesh() : scene_graph::invalid_index);
            auto& target = iModel->node(copy);
            target.set_extensions(source.extensions());
            target.set_extras(source.extras());
            if (source.has_light())
                target.set_light(source.light());
            if (source.has_camera())
                target.set_camera(source.camera());
            std::vector<node_index> const children{ source.children().begin(), source.children().end() };
            for (auto child : children)
                copy_node(child, copy);
            return copy;
        }
        std::string unique_name(std::string const& aBase) const
        {
            auto taken = [&](std::string const& aName)
            {
                for (node_index n = 0u; n < iModel->node_count(); ++n)
                    if (iModel->node(n).name().has_value() && iModel->node(n).name().value().to_std_string() == aName)
                        return true;
                return false;
            };
            // ("brush 3" -> "brush 4")
            auto stem = aBase;
            auto const space = stem.find_last_of(' ');
            if (space != std::string::npos && space + 1 < stem.size() && std::all_of(stem.begin() + space + 1, stem.end(), [](char c) { return c >= '0' && c <= '9'; }))
                stem = stem.substr(0, space);
            if (!taken(stem))
                return stem;
            for (int i = 2;; ++i)
                if (!taken(stem + " " + std::to_string(i)))
                    return stem + " " + std::to_string(i);
        }
        // where to put a new node: where the view's centre meets the ground (y = 0), else in front of the camera; on the grid
        vec3 new_node_position() const
        {
            auto const extents = iViewport.client_rect().extents();
            auto const ray = iViewport.ray(point{ extents.cx / 2.0, extents.cy / 2.0 });
            vec3 at = iViewport.focus();
            if (ray && ray->second.y < -1e-3)
            {
                auto const t = -ray->first.y / ray->second.y;
                if (t > 0.0 && t < 500.0)
                    at = ray->first + ray->second * t;
            }
            at.y = std::max(at.y, 0.0);
            return vec3{ scene_editing::snapped(at.x, grid()), scene_editing::snapped(at.y, grid()), scene_editing::snapped(at.z, grid()) };
        }
    private:
        // hierarchy
        void rebuild_hierarchy()
        {
            iUpdatingHierarchy = true;
            iHierarchyModel.clear();
            auto const sceneIndex = iModel->active_scene();
            if (sceneIndex != scene_graph::invalid_index)
            {
                std::function<void(i_item_model::const_iterator, node_index)> add = [&](i_item_model::const_iterator aParent, node_index aNode)
                {
                    if (aNode >= iModel->node_count())
                        return;
                    auto const& node = iModel->node(aNode);
                    auto const name = string{ node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(aNode) };
                    auto const item = iHierarchyModel.append_item(aParent, aNode, name);
                    for (auto child : node.children())
                        add(item, child);
                };
                for (auto root : iModel->scene(sceneIndex).nodes())
                {
                    if (root >= iModel->node_count())
                        continue;
                    auto const& node = iModel->node(root);
                    auto const name = string{ node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(root) };
                    auto const item = iHierarchyModel.insert_item(iHierarchyModel.send(), root, name);
                    for (auto child : node.children())
                        add(item, child);
                }
            }
            // (all expanded)
            for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
                iHierarchyPresentationModel.expand_to(item_model_index{ row });
            iUpdatingHierarchy = false;
            update_hierarchy_selection();
        }
        void update_hierarchy_names()
        {
            for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
            {
                auto const n = iHierarchyModel.item(item_model_index{ row });
                if (n < iModel->node_count() && iModel->node(n).name().has_value())
                    iHierarchyModel.update_cell_data(item_model_index{ row }, string{ iModel->node(n).name().value().to_std_string() });
            }
        }
        void update_hierarchy_selection()
        {
            iUpdatingHierarchy = true;
            bool found = false;
            if (iSelection)
                for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
                    if (iHierarchyModel.item(item_model_index{ row }) == *iSelection)
                    {
                        iHierarchyPresentationModel.expand_to(item_model_index{ row });
                        iHierarchy.selection_model().set_current_index(iHierarchyPresentationModel.from_item_model_index(item_model_index{ row }));
                        found = true;
                        break;
                    }
            if (!found)
                iHierarchy.selection_model().clear_current_index();
            iUpdatingHierarchy = false;
        }
    private:
        // inspector
        void update_inspector()
        {
            iUpdatingInspector = true;
            bool const selected = iSelection.has_value();
            iName.enable(selected);
            for (auto* boxes : { &iTranslation, &iRotation, &iScale })
                for (auto& box : *boxes)
                    box.enable(selected);
            iComponents.enable(selected);
            iApplyComponents.enable(selected);
            if (selected)
            {
                auto const& node = iModel->node(*iSelection);
                iName.set_text(string{ node.name().has_value() ? node.name().value().to_std_string() : std::string{} });
                auto const trs = scene_editing::node_trs(node);
                auto const euler = scene_editing::to_euler(trs.rotation);
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    iTranslation[a].set_value(trs.translation[a], false);
                    iScale[a].set_value(trs.scale[a], false);
                }
                // (shown yaw (y), pitch (x), roll (z))
                iRotation[0].set_value(to_deg(euler.y), false);
                iRotation[1].set_value(to_deg(euler.x), false);
                iRotation[2].set_value(to_deg(euler.z), false);
                bool const light = node.has_light() && node.light() < iModel->light_count();
                iLightIntensity.enable(light);
                iLightIntensity.set_value(light ? iModel->light(node.light()).intensity() : 0.0, false);
                iComponents.set_text(string{ pretty_json(node.extensions().to_std_string()) });
            }
            else
            {
                iName.set_text(string{});
                iLightIntensity.enable(false);
                iComponents.set_text(string{});
            }
            update_actions();
            iUpdatingInspector = false;
        }
        // (the transformation boxes, as a gizmo is dragged)
        void update_inspector_transform()
        {
            if (!iSelection)
                return;
            iUpdatingInspector = true;
            auto const trs = scene_editing::node_trs(iModel->node(*iSelection));
            auto const euler = scene_editing::to_euler(trs.rotation);
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                iTranslation[a].set_value(trs.translation[a], false);
                iScale[a].set_value(trs.scale[a], false);
            }
            iRotation[0].set_value(to_deg(euler.y), false);
            iRotation[1].set_value(to_deg(euler.x), false);
            iRotation[2].set_value(to_deg(euler.z), false);
            iUpdatingInspector = false;
        }
        void apply_components()
        {
            if (!iSelection)
                return;
            auto text = iComponents.plain_text().to_std_string();
            auto const first = text.find_first_not_of(" \t\r\n");
            if (first == std::string::npos)
                text.clear();
            else
            {
                neolib::json document;
                std::istringstream input{ text };
                if (!document.read(input) || !document.has_root() || document.root().type() != neolib::json_type::Object)
                {
                    status_bar().set_message(string{ "Game components: not a JSON object" + (document.error_text().empty() ? std::string{} : ": " + document.error_text()) });
                    return;
                }
            }
            begin_change();
            iModel->node(*iSelection).set_extensions(string{ text });
            end_change(false);
            status_bar().set_message("Game components applied"_t);
            iViewport.update();
        }
        static std::string pretty_json(std::string const& aJson)
        {
            if (aJson.empty())
                return {};
            neolib::json document;
            std::istringstream input{ aJson };
            if (!document.read(input) || !document.has_root())
                return aJson;
            std::ostringstream output;
            document.write(output, "  ");
            return output.str();
        }
        void update_selection_info()
        {
            if (!iSelection)
            {
                iSelectionInfo->set_text(string{ std::to_string(iModel->node_count()) + " nodes" });
                return;
            }
            auto const& node = iModel->node(*iSelection);
            std::string info = node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(*iSelection);
            for (auto const& component : game::scene_components(node))
                info += " [" + component.name() + "]";
            iSelectionInfo->set_text(string{ info });
        }
        void update_camera_info()
        {
            if (!iCameraInfo)
                return;
            auto const eye = iViewport.eye();
            std::ostringstream text;
            text.precision(1);
            text << std::fixed << (iViewport.mode() == scene_viewport::camera_mode::Fly ? "Fly" : "Orbit") << "  (" << eye.x << ", " << eye.y << ", " << eye.z << ")";
            iCameraInfo->set_text(string{ text.str() });
        }
    private:
        // the view: picking, gizmos and keys
        std::optional<node_index> pick(point const& aPosition) const
        {
            auto const ray = iViewport.ray(aPosition);
            if (!ray)
                return {};
            auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
            std::optional<std::pair<scalar, node_index>> nearest;
            for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
            {
                if (!world[n])
                    continue;
                auto const& node = iModel->node(n);
                std::optional<scalar> distance;
                auto const bounds = node.has_mesh() ? scene_editing::mesh_bounds(*iModel, node.mesh()) : std::nullopt;
                if (bounds)
                {
                    // (in the node's own space; the distance measured back in the world's)
                    auto const inverse = scene_editing::inverse(*world[n]);
                    if (!inverse)
                        continue;
                    auto const localOrigin = scene_editing::transform_point(*inverse, ray->first);
                    auto const localDirection = scene_editing::transform_direction(*inverse, ray->second);
                    auto const t = scene_editing::ray_box(localOrigin, localDirection, bounds->first, bounds->second);
                    if (t)
                        distance = (scene_editing::transform_point(*world[n], localOrigin + localDirection * *t) - ray->first).magnitude();
                }
                else if (is_marker(n))
                    distance = scene_editing::ray_sphere(ray->first, ray->second, scene_editing::translation_of(*world[n]), marker_radius(scene_editing::translation_of(*world[n])));
                if (distance && (!nearest || *distance < nearest->first))
                    nearest.emplace(*distance, n);
            }
            if (nearest)
                return nearest->second;
            return {};
        }
        // a node drawn (and picked) as a marker: no mesh and no children (e.g. a spawn point or a light)
        bool is_marker(node_index aNode) const
        {
            auto const& node = iModel->node(aNode);
            return !node.has_mesh() && node.children().empty();
        }
        scalar marker_radius(vec3 const& aPosition) const
        {
            // (about 10 pixels: a little bigger further away)
            return std::clamp((aPosition - iViewport.eye()).magnitude() * 0.02, 0.15, 5.0);
        }
        // the gizmo: its origin and its handles' axes (world: Move along the world's; Rotate and Scale the node's own)
        std::optional<std::pair<vec3, std::array<vec3, 3>>> gizmo() const
        {
            if (!iSelection || iTool == tool::Select)
                return {};
            auto const world = world_of(*iSelection);
            if (!world)
                return {};
            std::array<vec3, 3> axes{ vec3{ 1.0, 0.0, 0.0 }, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, 0.0, 1.0 } };
            if (iTool != tool::Move)
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    auto const axis = scene_editing::transform_direction(*world, axes[a]);
                    if (axis.magnitude() > 1e-9)
                        axes[a] = axis.normalized();
                }
            return std::make_pair(scene_editing::translation_of(*world), axes);
        }
        scalar gizmo_length(vec3 const& aOrigin) const
        {
            return std::max((aOrigin - iViewport.eye()).magnitude() * 0.15, 0.05);
        }
        int gizmo_handle_at(point const& aPosition) const
        {
            auto const g = gizmo();
            if (!g)
                return -1;
            auto const origin = iViewport.project(g->first);
            if (!origin)
                return -1;
            auto const length = gizmo_length(g->first);
            int nearest = -1;
            scalar nearestDistance = 8.0_dip;
            for (int a = 0; a < 3; ++a)
            {
                auto const end = iViewport.project(g->first + g->second[a] * length);
                if (!end)
                    continue;
                auto const distance = scene_editing::distance_to_segment(aPosition, *origin, *end);
                if (distance < nearestDistance)
                {
                    nearest = a;
                    nearestDistance = distance;
                }
            }
            return nearest;
        }
        void left_pressed(point const& aPosition)
        {
            iViewport.set_focus();
            auto const handle = gizmo_handle_at(aPosition);
            if (handle >= 0)
            {
                auto const g = *gizmo();
                drag d;
                d.axis = handle;
                d.start = scene_editing::node_trs(iModel->node(*iSelection));
                d.origin = g.first;
                d.direction = g.second[handle];
                d.startMouse = aPosition;
                if (auto const ray = iViewport.ray(aPosition))
                    d.startParameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second).value_or(0.0);
                iDrag = d;
                return;
            }
            select(pick(aPosition));
        }
        void left_dragged(point const& aPosition)
        {
            if (!iDrag || !iSelection)
                return;
            auto& d = *iDrag;
            auto trs = d.start;
            if (iTool == tool::Move || iTool == tool::Scale)
            {
                auto const ray = iViewport.ray(aPosition);
                if (!ray)
                    return;
                auto const parameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second);
                if (!parameter)
                    return;
                if (iTool == tool::Move)
                {
                    auto amount = *parameter - d.startParameter;
                    // (snapped: the axis's coordinate on the grid)
                    auto worldPosition = d.origin + d.direction * amount;
                    if (snapping())
                        worldPosition[static_cast<std::uint32_t>(d.axis)] = scene_editing::snapped(worldPosition[static_cast<std::uint32_t>(d.axis)], grid());
                    // (to the parent's space)
                    auto const parent = parent_of(*iSelection);
                    auto const parentWorld = parent ? world_of(*parent) : std::nullopt;
                    auto const inverseParent = parentWorld ? scene_editing::inverse(*parentWorld) : std::nullopt;
                    trs.translation = inverseParent ? scene_editing::transform_point(*inverseParent, worldPosition) : worldPosition;
                }
                else
                {
                    // (the handle's length: the ratio of the distances along it from the origin)
                    auto const from = std::abs(d.startParameter) > 1e-6 ? d.startParameter : gizmo_length(d.origin);
                    auto factor = std::max(*parameter / from, 0.001);
                    auto value = d.start.scale[static_cast<std::uint32_t>(d.axis)] * factor;
                    if (snapping())
                        value = std::max(scene_editing::snapped(value, 0.1), 0.1);
                    trs.scale[static_cast<std::uint32_t>(d.axis)] = std::max(value, 0.001);
                }
            }
            else if (iTool == tool::Rotate)
            {
                auto angle = (aPosition.x - d.startMouse.x - (aPosition.y - d.startMouse.y)) * 0.01;
                if (snapping())
                    angle = scene_editing::snapped(angle, to_rad(15.0));
                vec3 localAxis{};
                localAxis[static_cast<std::uint32_t>(d.axis)] = 1.0;
                trs.rotation = scene_graph::scene_graph_3d::multiply(d.start.rotation, scene_graph::scene_graph_3d::axis_angle(localAxis, angle));
            }
            if (!d.changed)
            {
                begin_change();
                d.changed = true;
            }
            iModel->node(*iSelection).set_trs(trs);
            update_inspector_transform();
            iViewport.update();
        }
        void left_released()
        {
            if (!iDrag)
                return;
            bool const changed = iDrag->changed;
            iDrag = std::nullopt;
            if (changed)
                end_change(false);
        }
        bool key(key_code_e aKey, key_modifier aModifiers)
        {
            bool const ctrl = (aModifiers & key_modifier::CTRL) != key_modifier::None;
            bool const shift = (aModifiers & key_modifier::SHIFT) != key_modifier::None;
            if (ctrl)
            {
                switch (aKey)
                {
                case KeyCode_z:
                    shift ? redo() : undo();
                    return true;
                case KeyCode_y:
                    redo();
                    return true;
                case KeyCode_d:
                    duplicate();
                    return true;
                case KeyCode_s:
                    save();
                    return true;
                default:
                    return false;
                }
            }
            switch (aKey)
            {
            case KeyCode_1:
                iChooseTool(tool::Select);
                return true;
            case KeyCode_2:
                iChooseTool(tool::Move);
                return true;
            case KeyCode_3:
                iChooseTool(tool::Rotate);
                return true;
            case KeyCode_4:
                iChooseTool(tool::Scale);
                return true;
            case KeyCode_f:
                frame_selection();
                return true;
            case KeyCode_DELETE:
                remove_selection();
                return true;
            case KeyCode_ESCAPE:
                select(std::nullopt);
                return true;
            default:
                return false;
            }
        }
    private:
        // the overlay: grid, selection, markers and gizmo, drawn over the scene (n.b. the canvas's logical coordinates are y up)
        void paint_overlay(i_graphics_context& aGc) const
        {
            auto const height = iViewport.client_rect().extents().cy;
            auto const to_gc = [height](point const& aPoint) { return point{ aPoint.x, height - aPoint.y }; };
            auto const world_line = [&](vec3 const& aFrom, vec3 const& aTo, pen const& aPen)
            {
                // (clipped to in front of the camera)
                auto const camera = iViewport.camera_world();
                vec3 const back{ camera[2][0], camera[2][1], camera[2][2] };
                auto const eye = scene_editing::translation_of(camera);
                auto const nearPlane = iViewport.near_plane() * 1.01;
                auto depth = [&](vec3 const& p) { return -(p - eye).dot(back); };
                auto a = aFrom, b = aTo;
                auto const da = depth(a), db = depth(b);
                if (da < nearPlane && db < nearPlane)
                    return;
                if (da < nearPlane)
                    a = a + (b - a) * ((nearPlane - da) / (db - da));
                else if (db < nearPlane)
                    b = b + (a - b) * ((nearPlane - db) / (da - db));
                auto const pa = iViewport.project(a);
                auto const pb = iViewport.project(b);
                if (pa && pb)
                    aGc.draw_line(to_gc(*pa), to_gc(*pb), aPen);
            };
            // grid on the ground (y = 0) around where the camera is looking
            {
                auto const step = grid();
                int const lines = 40;
                auto const focus = iViewport.focus();
                scalar const cx = std::round(focus.x / step) * step;
                scalar const cz = std::round(focus.z / step) * step;
                scalar const extent = lines * step;
                for (int i = -lines; i <= lines; ++i)
                {
                    bool const major = (static_cast<int>(std::round((cx / step))) + i) % 10 == 0;
                    pen const line{ color::White.with_alpha(major ? 0.22 : 0.08), major ? 1.0 : 0.5 };
                    world_line(vec3{ cx + i * step, 0.0, cz - extent }, vec3{ cx + i * step, 0.0, cz + extent }, line);
                    bool const majorZ = (static_cast<int>(std::round((cz / step))) + i) % 10 == 0;
                    pen const lineZ{ color::White.with_alpha(majorZ ? 0.22 : 0.08), majorZ ? 1.0 : 0.5 };
                    world_line(vec3{ cx - extent, 0.0, cz + i * step }, vec3{ cx + extent, 0.0, cz + i * step }, lineZ);
                }
            }
            auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
            color const selectionColor = color::Orange;
            // markers: nodes without meshes (spawn points by team, lights, monster spawns, others)
            for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
            {
                if (!world[n] || !is_marker(n))
                    continue;
                auto const position = scene_editing::translation_of(*world[n]);
                auto const at = iViewport.project(position);
                if (!at)
                    continue;
                auto const& node = iModel->node(n);
                color markerColor = color::LightGray;
                if (node.has_light())
                    markerColor = color::Gold;
                else if (auto spawn = game::find_scene_component(node, "spawn_point"))
                {
                    auto const team = spawn->text("team");
                    markerColor = team == "red" ? color::Tomato : team == "blue" ? color::DeepSkyBlue : color::White;
                }
                else if (game::find_scene_component(node, "monster_spawn"))
                    markerColor = color::MediumPurple;
                bool const selected = iSelection && *iSelection == n;
                aGc.draw_circle(to_gc(*at), selected ? 7.0_dip : 5.0_dip, pen{ selected ? selectionColor : markerColor, 2.0 }, brush{ markerColor.with_alpha(0.5) });
                // (facing: -z)
                world_line(position, position + scene_editing::transform_direction(*world[n], vec3{ 0.0, 0.0, -1.0 }).normalized() * 0.8,
                    pen{ selected ? selectionColor : markerColor, 2.0 });
                if (auto monsters = game::find_scene_component(node, "monster_spawn"))
                {
                    // (its radius on the ground)
                    auto const radius = monsters->number("radius", 0.0);
                    for (int s = 0; s < 32 && radius > 0.0; ++s)
                    {
                        auto const a0 = s * std::numbers::pi / 16.0, a1 = (s + 1) * std::numbers::pi / 16.0;
                        world_line(position + vec3{ std::cos(a0), 0.0, std::sin(a0) } * radius, position + vec3{ std::cos(a1), 0.0, std::sin(a1) } * radius,
                            pen{ markerColor.with_alpha(0.6), 1.0 });
                    }
                }
            }
            // the selection's box
            if (iSelection && *iSelection < world.size() && world[*iSelection] && iModel->node(*iSelection).has_mesh())
            {
                if (auto const bounds = scene_editing::mesh_bounds(*iModel, iModel->node(*iSelection).mesh()))
                {
                    vec3 corners[8];
                    for (int c = 0; c < 8; ++c)
                        corners[c] = scene_editing::transform_point(*world[*iSelection], vec3{ (c & 1) ? bounds->second.x : bounds->first.x,
                            (c & 2) ? bounds->second.y : bounds->first.y, (c & 4) ? bounds->second.z : bounds->first.z });
                    static constexpr int sEdges[12][2] = { {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7} };
                    for (auto const& edge : sEdges)
                        world_line(corners[edge[0]], corners[edge[1]], pen{ selectionColor, 2.0 });
                }
            }
            // the gizmo
            if (auto const g = gizmo())
            {
                auto const length = gizmo_length(g->first);
                color const axisColors[3] = { color::Red, color::LimeGreen, color::DodgerBlue };
                for (int a = 0; a < 3; ++a)
                {
                    bool const active = iDrag && iDrag->axis == a;
                    auto const end = g->first + g->second[a] * length;
                    world_line(g->first, end, pen{ active ? color::Yellow : axisColors[a], 3.0 });
                    if (auto const tip = iViewport.project(end))
                    {
                        if (iTool == tool::Scale)
                            aGc.draw_rect(rect{ to_gc(*tip) - point{ 4.0, 4.0 }, size{ 8.0, 8.0 } }, pen{ axisColors[a], 1.0 }, brush{ axisColors[a] });
                        else if (iTool == tool::Rotate)
                            aGc.draw_circle(to_gc(*tip), 5.0, pen{ axisColors[a], 2.0 });
                        else
                            aGc.draw_circle(to_gc(*tip), 4.0, pen{ axisColors[a], 1.0 }, brush{ axisColors[a] });
                    }
                }
            }
        }
    private:
        i_element& iElement;
        std::string iPath;
        std::shared_ptr<scene_graph::scene_graph_3d> iModel;
        std::vector<scene_graph::scene_graph_3d> iUndo_;
        std::vector<scene_graph::scene_graph_3d> iRedo_;
        bool iInChange = false;
        bool iModified = false;
        std::optional<node_index> iSelection;
        std::optional<drag> iDrag;
        tool iTool = tool::Move;
        std::function<void(tool)> iChooseTool;
        scalar iGrid = 1.0;
        bool iUpdatingInspector = false;
        bool iUpdatingHierarchy = false;
        bool iSizedToWorkspace = false;
        // (before the tree view that presents them: destroyed after it)
        hierarchy_model iHierarchyModel;
        hierarchy_presentation_model iHierarchyPresentationModel;
        neogfx::toolbar iToolbar;
        splitter iSplitter;
        tree_view iHierarchy;
        scene_viewport iViewport;
        widget<> iInspector;
        vertical_layout iInspectorLayout;
        horizontal_layout iNameRow;
        label iNameLabel;
        line_edit iName;
        label iTranslationLabel;
        horizontal_layout iTranslationRow;
        std::array<double_spin_box, 3> iTranslation;
        label iRotationLabel;
        horizontal_layout iRotationRow;
        std::array<double_spin_box, 3> iRotation;
        label iScaleLabel;
        horizontal_layout iScaleRow;
        std::array<double_spin_box, 3> iScale;
        horizontal_layout iLightRow;
        label iLightLabel;
        double_spin_box iLightIntensity;
        label iComponentsLabel;
        text_edit iComponents;
        push_button iApplyComponents;
        neogfx::action iSave;
        neogfx::action iUndo;
        neogfx::action iRedo;
        neogfx::action iSelectTool;
        neogfx::action iMoveTool;
        neogfx::action iRotateTool;
        neogfx::action iScaleTool;
        neogfx::action iSnap;
        neogfx::action iFly;
        neogfx::action iFrame;
        neogfx::action iAddBrush;
        neogfx::action iAddSpawn;
        neogfx::action iAddLight;
        neogfx::action iAddEmpty;
        neogfx::action iDuplicate;
        neogfx::action iDelete;
        ref_ptr<text_widget> iSelectionInfo;
        ref_ptr<text_widget> iCameraInfo;
        sink iSink;
    };

    template <>
    struct element_traits<scene_editor> : element_traits<i_element>
    {
        static constexpr bool needsCaddy = false;
    };
}
