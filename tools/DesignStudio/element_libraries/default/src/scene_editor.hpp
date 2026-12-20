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
#include <array>
#include <bit>
#include <cmath>
#include <filesystem>
#include <cctype>
#include <functional>
#include <map>
#include <random>
#include <string_view>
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
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/layout/grid_layout.hpp>
#include <neogfx/app/file_dialog.hpp>
#include <neogfx/gui/widget/check_box.hpp>
#include <neogfx/gui/widget/color_widget.hpp>
#include <neogfx/gui/widget/group_box.hpp>
#include <neogfx/gui/widget/radio_button.hpp>
#include <neogfx/gui/widget/drop_list.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gui/widget/splitter.hpp>
#include "editor_panels.hpp"
#include <neogfx/gui/widget/tree_view.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gui/widget/spin_box.hpp>
#include <neolib/core/scoped.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/status_bar.hpp>
#include <neogfx/gui/widget/text_widget.hpp>
#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/gui/widget/progress_bar.hpp>
#include <neogfx/app/event_processing_context.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/app/drag_drop.hpp>
#include <fstream>
#include <neogfx/game/scene_components.hpp>
#include <neogfx/game/box_collider.hpp>
#include <neogfx/game/entity_info.hpp>
#include <neogfx/game/entity_archetype.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/physics.hpp>
#include <neogfx/game/clock.hpp>
#include <neogfx/game/game_world.hpp>
#ifdef NEOGFX_PHYSICS_JOLT
#include <neogfx/game/jolt_physics.hpp>
#endif
#ifdef NEOGFX_PHYSICS_BULLET
#include <neogfx/game/bullet_physics.hpp>
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
#include <neogfx/game/physx_physics.hpp>
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
#include <neogfx/game/box3d_physics.hpp>
#endif
#include <neogfx/game/ecs.hpp>
#include <neogfx/game/ecs_helpers.hpp>
#include <neogfx/game/renderable_entity_archetype.hpp>
#include <neogfx/game/mesh_renderer.hpp>
#include <neogfx/game/mesh_filter.hpp>
#include <neogfx/game/mesh_render_cache.hpp>
#include <neogfx/game/model_transformation.hpp>
#include <neogfx/app/settings.hpp>
#include <neogfx/tools/DesignStudio/settings.hpp>
#include <neogfx/tools/DesignStudio/i_element.hpp>
#include <neogfx/tools/DesignStudio/i_element_library.hpp>
#include <neogfx/tools/DesignStudio/i_project.hpp>
#include <neogfx/tools/DesignStudio/i_ide.hpp>
#include <neogfx/tools/DesignStudio/scene_template.hpp>

#include "mesh_modeling.hpp"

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

        // The grid on the ground (y = 0) as seen from aEye, looking at something aDistance away: what of it is in view (aView: the
        // directions of rays through the view's edges), out to where it fades away (beyond what is looked at). Its spacing is aStep
        // times a power of ten that grows with the camera's height and with how far it looks (so its lines are never too dense); a
        // line fades in as the spacing it belongs to grows (every tenth line belongs to the next, so
        // thickens and brightens into a major line) and fades out with distance. The lines are flat quads, about aPixel wide (world
        // units per pixel at unit distance), lifted off the ground by enough for the depth buffer (aNear: the near plane) to draw
        // them over it. They are sorted by opacity into aBands meshes: band b (1 to aBands) is drawn at b / aBands of the full opacity
        // (band 0, too faint to draw, is left empty).
        inline std::vector<game::mesh> ground_grid(vec3 const& aEye, scalar aDistance, std::vector<vec3> const& aView, scalar aStep, scalar aPixel, 
            scalar aNear, std::size_t aBands)
        {
            std::vector<game::mesh> result(aBands + 1u);
            if (aStep <= 0.0 || aBands == 0u)
                return result;
            // the spacing: its lines at least about a thirtieth of the camera's height (or of half the distance it looks) apart; v0:
            // how far beyond that it is (each tenfold coarser spacing adds one)
            scalar const height = std::max(std::max(std::abs(aEye.y), aDistance * 0.5), 1e-3);
            scalar const finest = height / 30.0;
            int const power = std::max(0, static_cast<int>(std::ceil(std::log10(finest / aStep) - 1e-9)));
            scalar const spacing = aStep * std::pow(10.0, power);
            scalar const v0 = std::log10(spacing / finest);
            // how far it reaches (on the ground, from below the camera) before it has faded away
            scalar const reach = std::min(std::max(spacing * 100.0, aDistance * 2.0), 4000.0);
            vec3 const below{ aEye.x, 0.0, aEye.z };
            // the region in view: where the rays meet the ground (or, for those above the horizon, towards where they point)
            std::optional<std::pair<vec2, vec2>> region;
            auto include = [&](vec2 const& aPoint)
            {
                region = region ? std::make_pair(vec2{ std::min(region->first.x, aPoint.x), std::min(region->first.y, aPoint.y) },
                    vec2{ std::max(region->second.x, aPoint.x), std::max(region->second.y, aPoint.y) }) : std::make_pair(aPoint, aPoint);
            };
            for (auto const& direction : aView)
            {
                vec2 offset;
                if (direction.y * aEye.y < 0.0)
                {
                    auto const t = -aEye.y / direction.y;
                    offset = vec2{ direction.x * t, direction.z * t };
                }
                else
                {
                    vec2 const horizontal{ direction.x, direction.z };
                    if (horizontal.magnitude() < 1e-9)
                        continue;
                    offset = horizontal.normalized() * reach;
                }
                if (offset.magnitude() > reach)
                    offset = offset.normalized() * reach;
                include(vec2{ below.x + offset.x, below.z + offset.y });
            }
            if (!region)
                return result;
            // (the rays only sample the view's edges: a margin for the arcs between them)
            scalar const margin = reach * 0.1;
            vec2 const low{ std::max(region->first.x - margin, below.x - reach), std::max(region->first.y - margin, below.z - reach) };
            vec2 const high{ std::min(region->second.x + margin, below.x + reach), std::min(region->second.y + margin, below.z + reach) };
            scalar const piece = reach / 24.0;
            auto add_line = [&](bool aAlongZ, scalar aAt, long long aIndex)
            {
                // its opacity (as a fraction of a major line's) and width (pixels) by the spacing it belongs to
                int const level = aIndex % 100 == 0 ? 2 : aIndex % 10 == 0 ? 1 : 0;
                scalar const v = v0 + level;
                scalar const opacity = std::clamp(v / 2.0, 0.0, 1.0);
                scalar const width = 1.0 + 0.5 * std::clamp(v - 1.0, 0.0, 1.0);
                if (opacity <= 0.0)
                    return;
                // (within reach)
                scalar const across = aAt - (aAlongZ ? below.x : below.z);
                if (std::abs(across) >= reach)
                    return;
                scalar const chord = std::sqrt(reach * reach - across * across);
                scalar const centre = aAlongZ ? below.z : below.x;
                scalar const from = std::max(aAlongZ ? low.y : low.x, centre - chord);
                scalar const to = std::min(aAlongZ ? high.y : high.x, centre + chord);
                vec3 const sideways = aAlongZ ? vec3{ 1.0, 0.0, 0.0 } : vec3{ 0.0, 0.0, 1.0 };
                auto point_at = [&](scalar aAlong) { return aAlongZ ? vec3{ aAt, 0.0, aAlong } : vec3{ aAlong, 0.0, aAt }; };
                // a corner pair: half a width either side (wider where the line is seen edge on), lifted off the ground
                auto edge = [&](vec3 const& aPoint, std::array<vec3f, 2>& aCorners)
                {
                    auto const toPoint = aPoint - aEye;
                    auto const distance = std::max(toPoint.magnitude(), 1e-6);
                    auto const foreshortening = std::sqrt(std::max(0.0, 1.0 - std::pow(sideways.dot(toPoint) / distance, 2.0)));
                    auto const half = 0.5 * width * aPixel * distance / std::max(foreshortening, 0.25);
                    auto const lift = 0.001 + 8.0 * distance * distance / (std::max(aNear, 1e-4) * 16777216.0);
                    auto const lifted = aPoint + vec3{ 0.0, aEye.y >= 0.0 ? lift : -lift, 0.0 };
                    aCorners[0] = (lifted - sideways * half).as<float>();
                    aCorners[1] = (lifted + sideways * half).as<float>();
                };
                for (scalar a = from; a < to; a += piece)
                {
                    scalar const b = std::min(a + piece, to);
                    auto const middle = point_at((a + b) / 2.0);
                    auto const ground = std::hypot(middle.x - below.x, middle.z - below.z) / reach;
                    // (full to 40% of its reach, then fading)
                    scalar const t = std::clamp((ground - 0.4) / 0.6, 0.0, 1.0);
                    scalar const fade = 1.0 - t * t * (3.0 - 2.0 * t);
                    auto const band = static_cast<std::size_t>(std::round(opacity * fade * static_cast<scalar>(aBands)));
                    if (band == 0u)
                        continue;
                    auto& mesh = result[std::min(band, aBands)];
                    std::array<vec3f, 2> start, end;
                    edge(point_at(a), start);
                    edge(point_at(b), end);
                    // (both windings, seen from either side whatever faces are culled; each its own vertices, so normals calculated from
                    // the faces don't cancel out)
                    for (bool back : { false, true })
                    {
                        auto const first = static_cast<std::uint32_t>(mesh.vertices.size());
                        mesh.vertices.push_back(start[0]);
                        mesh.vertices.push_back(start[1]);
                        mesh.vertices.push_back(end[1]);
                        mesh.vertices.push_back(end[0]);
                        if (!back)
                        {
                            mesh.faces.push_back(game::face{ first, first + 1u, first + 2u });
                            mesh.faces.push_back(game::face{ first, first + 2u, first + 3u });
                        }
                        else
                        {
                            mesh.faces.push_back(game::face{ first, first + 2u, first + 1u });
                            mesh.faces.push_back(game::face{ first, first + 3u, first + 2u });
                        }
                    }
                }
            };
            for (auto i = static_cast<long long>(std::ceil(low.x / spacing)); i * spacing <= high.x; ++i)
                add_line(true, static_cast<scalar>(i) * spacing, i);
            for (auto i = static_cast<long long>(std::ceil(low.y / spacing)); i * spacing <= high.y; ++i)
                add_line(false, static_cast<scalar>(i) * spacing, i);
            return result;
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
    // the editor (selection and gizmos: see the On* handlers) and the others for the camera. It is shaded physically based, with
    // shadows, under the default environment (a sky above a ground: see i_pbr_shader::clear_environment), which is also its
    // background; the grid on the ground (see scene_editing::ground_grid) is drawn with the scene, so what is in front of it hides it,
    // and in a colour of its own (it only emits light: black, so that the scene's lights and shadows hardly change it).
    //     orbit: right drag orbits, middle (or shift + right) drag pans, wheel dollies, W/A/S/D pan over the ground, Q/E down/up
    //     fly:   right drag looks, W/A/S/D/Q/E move (shift: faster), wheel moves forward
    //     walk (first person view): as fly but at eye height over the ground (W/A/S/D walk, shift: run)
    //     chase (third person view): as orbit but around a point at eye height over the ground (where a player would be: W/A/S/D 
    //            walk it, shift: run), from a few metres behind and above it (wheel: nearer or further)
    //     isometric (2.5D): an orthographic camera looking down at the isometric angle (35.26 degrees) from one of the four 
    //            diagonals: right (or middle) drag and W/A/S/D pan over the ground, Q/E turn the view a quarter turn, wheel zooms
    //     (walk and chase: the player is a capsule kept out of the scene's colliders (by neoGFX's own collision, or by a physics 
    //     engine: see set_physics_engine and move_player), up steps and falling onto what is below it, or onto the ground (y = 0); 
    //     the chase camera comes nearer rather than go through them)
    class scene_viewport : public drag_drop_target<scene_graph_canvas>
    {
        typedef drag_drop_target<scene_graph_canvas> base_type;
    public:
        enum class camera_mode { Orbit, Fly, Walk, Chase, Isometric };
        // (isometric: the angle down (atan(1/sqrt(2))), and how far back its (orthographic) camera is: far enough not to clip)
        static constexpr scalar IsometricPitch = 0.6154797086703873;
        static scalar isometric_eye_distance(scalar aHalfHeight) { return std::max(200.0, aHalfHeight * 20.0); }
        static constexpr scalar EyeHeight = 1.7;
        static constexpr scalar ChaseDistance = 4.0;
        // the player (walk and chase): a capsule (feet to head), the height of a step it walks up, and gravity
        static constexpr scalar PlayerRadius = 0.3;
        static constexpr scalar PlayerHeight = 1.8;
        static constexpr scalar StepHeight = 0.35;
        static constexpr scalar Gravity = 9.81;
    public:
        std::function<void(point const&, key_modifier)> OnLeftPressed;
        std::function<void(point const&)> OnLeftDragged;
        std::function<void(point const&)> OnLeftReleased;
        std::function<bool(key_code_e, key_modifier)> OnKey;
        std::function<void()> OnCameraChanged;
    public:
        scene_viewport(i_layout& aLayout);
    public:
        camera_mode mode() const;
        void set_mode(camera_mode aMode);
        physics_engine physics() const;
        void set_physics_engine(physics_engine aEngine);
        std::vector<scalar> camera_state() const;
        bool set_camera_state(std::vector<scalar> const& aState);
        void set_orbit(vec3 const& aTarget, scalar aDistance, scalar aYaw, scalar aPitch);
        void place_player(vec3 const& aFeet, std::optional<scalar> const& aYaw = {});
        void set_fly(vec3 const& aEye, scalar aYaw, scalar aPitch);
        void frame(vec3 const& aCentre, scalar aRadius);
        mat44 camera_world() const;
        vec3 eye() const;
        vec3 focus() const;
        scalar near_plane() const;
        void set_grid(scalar aStep);
        bool grid_shown() const;
        void show_grid(bool aShow);
    public:
        bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) override;
        void mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_button_released(mouse_button aButton, const point& aPosition) override;
        void mouse_moved(const point& aPosition, key_modifier aKeyModifier) override;
        bool key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override;
        bool key_released(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override;
        void focus_lost(focus_reason aFocusReason) override;
    private:
        static bool is_movement_key(key_code_e aKeyCode);
        scalar speed(key_modifier aKeyModifier) const;
        vec3 forward() const;
        void move_tick(widget_timer& aTimer);
        bool orbiting() const;
        bool on_ground() const;
        vec3 orbit_direction() const;
    private:
        vec3& player_eye();
        static bool overlap(aabb const& aLeft, aabb const& aRight);
        struct nearby_collider
        {
            game::box_collider_3d const* collider;
            std::optional<mat44> transformation;
        };
        std::vector<nearby_collider> colliders_near(aabb const& aBounds) const;
        static game::box_collider_3d player_collider(vec3 const& aFeet);
        static bool resolve(std::vector<nearby_collider> const& aColliders, vec3& aFeet, bool aDown = false);
        static bool penetrates(std::vector<nearby_collider> const& aColliders, vec3 const& aFeet);
        void move_player(vec3 aMove, scalar aSeconds);
        void settle();
        // A physics engine's world (see set_physics_engine): an ECS of its own with the engine's system (stepped in fixed steps by
        // the editor), the scene's colliders (copies of the canvas's: static bodies, kept in step with them), the ground (y = 0) 
        // and the player: a dynamic capsule (kept upright), walked by its velocity, the engine resolving its collisions (so up 
        // what its rounded foot rides over) and gravity bringing it down.
        static constexpr scalar EngineTimeStep = 1.0 / 120.0;
        static constexpr float PlayerMass = 80.0f;
        struct engine_world
        {
            std::shared_ptr<game::ecs> ecs;
            std::function<void(std::uint32_t)> step;
            entity_id player = {};
            std::map<entity_id, entity_id> colliders; // (the canvas's colliders: their copies)
            scalar owed = 0.0; // (time not yet stepped)
        };
        static game::entity_archetype const& engine_collider_archetype();
        static game::entity_archetype const& engine_player_archetype();
        engine_world& physics_world();
        void update_engine_colliders(engine_world& aWorld) const;
        game::rigid_body& engine_player(engine_world& aWorld, std::optional<vec3> const& aFeet = {});
        void move_engine_player(vec3 const& aMove, scalar aSeconds);
        void settle_engine_player();
        scalar chase_clearance() const;
        void apply_camera();
        void draw_grid(i_graphics_context& aGc);
        void draw_player(i_graphics_context& aGc);
    public:
        void set_cursor(std::optional<neogfx::mouse_cursor> const& aCursor);
        neogfx::mouse_cursor mouse_cursor() const override;
    private:
        // what the grid was made for
        struct grid_view
        {
            mat44 camera;
            size extents;
            scalar step;
            scalar nearPlane;
            scalar distance;
            bool operator==(grid_view const&) const = default;
        };
    private:
        camera_mode iMode = camera_mode::Orbit;
        scalar iYfov = to_rad(60.0);
        vec3 iTarget{};
        scalar iDistance = 25.0;
        scalar iChaseClearance = std::numeric_limits<scalar>::max(); // (see chase_clearance)
        scalar iFall = 0.0; // (the player's speed falling)
        physics_engine iPhysicsEngine = physics_engine::NeoGfx;
        std::optional<engine_world> iEngineWorld; // (see physics_world)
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
        scalar iGridStep = 1.0;
        bool iGridShown = true;
        std::shared_ptr<game::i_ecs> iGridEcs;
        std::vector<entity_id> iGridEntities;
        std::optional<grid_view> iGridView;
        sink iGridSink;
        std::shared_ptr<game::i_ecs> iPlayerEcs; // (see draw_player)
        entity_id iPlayer = {};
        std::optional<neogfx::mouse_cursor> iCursor; // (see set_cursor)
    };

    // A scene's editor (the element's id is its glTF file's path, .gltf or .glb): the scene's node hierarchy, a 3D view of it and an
    // inspector of the selected node: its name, transformation and game components (its NEOGFX_game extension: see
    // neogfx/game/scene_components.hpp), edited as JSON.
    //
    // In the view the left button selects a node (a mesh, or the marker drawn for a node without one: spawn points, lights; with Ctrl
    // or Shift, adds it to the selection or takes it out of it) and drags the selected node's gizmo: Move (along the world's axes),
    // Rotate (about the node's own axes) and Scale (along them); with Snap, to the grid (its size the scene's "editor" component's 
    // "grid" (metres), else a setting: scene_editor.general.grid_size), 15 degrees and tenths. Brushes, for blocking out levels, are scaled unit shapes (a box, a wedge, a cylinder, stairs and
    // so on: see scene_template_detail::brush_shape) with a collider component: the Brush button toggles brush mode, in which a click
    // in the view (not on the gizmo) puts a brush of the shape chosen in the Toolbox (it shows the shapes while a scene editor is 
    // active) where it is clicked (on what is there, else on the ground). Alt+drag on a gizmo handle (or any drag of one in clone 
    // mode: the Duplicate button toggles it) clones the selection: the copies are made as the drag begins (not on a click) and are 
    // dragged, the originals left where they were; while snapping, moved by whole lengths of the selection along the handle's axis 
    // (beside the originals: no gap, no overlap). Alt+Shift+drag (moving) paints copies, each beside the one before, wherever it is
    // dragged along the axis. Paint mode makes the selection a paintbrush: a drag over surfaces paints copies of it (spaced, scaled 
    // and turned as the Toolbox's settings say; Shift+drag erases them). Model mode edits the selected node's mesh: its vertices, 
    // edges and faces (see mesh_modeling), with the tools in the Toolbox. Assets dragged from the asset toolbox are dropped into the
    // view (see drop_asset). Keys: 1-4 tools (in Model mode, 1-3 vertex, edge and face), F frame the selection, Delete, Ctrl+D 
    // duplicate, Ctrl+Z/Y undo and redo, Ctrl+S save. A changed scene (its title is marked "*") is saved when the project is 
    // (File|Save), or by its own Save.
    // An inspector spin box, with a lock for the mouse wheel to the left of its step buttons: unlocked, the wheel isn't the box's
    // (it scrolls what the box is in); locked, the wheel steps it, and its steps (by the wheel, its step buttons or its arrow
    // keys) step the other locked boxes of its row (see scene_editor::init_inspector) as much, so that, e.g., x, y and z can be
    // scaled together.
    // the IDE (see default_element_library::ide_ready): the active scene editor's hierarchy and inspector are in its Explorer's and 
    // Properties' Scene tabs (without one they are beside the editor's viewport)
    inline i_ide*& scene_editor_ide()
    {
        static i_ide* sIde = nullptr;
        return sIde;
    }

    // a layout's buttons not taking the focus when clicked (so not from a scene editor: only its text boxes do)
    inline void set_buttons_no_focus(i_layout& aLayout)
    {
        for (layout_item_index i = 0u; i < aLayout.count(); ++i)
        {
            auto& item = aLayout.item_at(i);
            if (item.is_layout())
                set_buttons_no_focus(item.as_layout());
            else if (item.is_widget() && dynamic_cast<i_button*>(&item.as_widget()) != nullptr)
                item.as_widget().set_focus_policy(focus_policy::NoFocus);
        }
    }

    // a node of the inspector's tree: its header (an expander arrow and its title: clicked, it is expanded or collapsed) and, while 
    // expanded, its content (indented under it); aExpanding: its content takes the space left over (e.g. a text box)
    class inspector_node : public widget<>
    {
    public:
        inspector_node(i_layout& aLayout, i_string const& aTitle, bool aExpanding = false);
    public:
        i_layout& content();
        bool expanded() const;
        void set_expanded(bool aExpanded);
    private:
        vertical_layout iLayout;
        push_button iHeader;
        widget<> iContent;
        vertical_layout iContentLayout;
        sink iSink;
    };

    class inspector_spin_box : public double_spin_box
    {
    public:
        inspector_spin_box(i_layout& aLayout);
    public:
        bool wheel_locked() const;
        bool stepping() const;
    protected:
        bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) override;
        bool key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override;
    private:
        void update_lock();
    private:
        ref_ptr<push_button> iLock;
        bool iStepping = false;
        sink iSink;
    };

    // an asset (see asset_toolbox): a texture, material or mesh of a scene (by its index), or a file in the project's assets folder
    enum class asset_kind
    {
        Texture,
        Material,
        Mesh
    };
    struct asset_ref
    {
        asset_kind kind = asset_kind::Mesh;
        bool inProject = false;
        scene_graph::index index = scene_graph::invalid_index;  ///< (a scene's)
        std::string path;                                       ///< (the project's: its file)
        bool operator==(asset_ref const&) const = default;
    };
    // (the asset being dragged, if what is being dragged is one: see asset_toolbox)
    inline std::function<std::optional<asset_ref>(i_drag_drop_object const&)>& dragged_asset()
    {
        static std::function<std::optional<asset_ref>(i_drag_drop_object const&)> sDraggedAsset;
        return sDraggedAsset;
    }
    // (called when the active scene editor changes, or its scene does: see asset_toolbox)
    inline std::function<void()>& scene_assets_changed()
    {
        static std::function<void()> sChanged;
        return sChanged;
    }

    // a progress bar (in a modal splash centred on aParent, once the work has taken a moment: quick work shows none) while a scene or 
    // model is opened, or a mesh read to be modelled: set as stages are done (n.b. events are processed (the splash drawn) as it is, 
    // so the editor must be drawable then); build: a view's entities made (see scene_graph_canvas::build_entities), filling the rest
    class opening_progress
    {
    public:
        opening_progress(i_window& aParent);
    public:
        void set(double aFraction);
        void build(scene_graph_canvas& aCanvas, double aFrom);
    private:
        i_window& iParent;
        scoped_mouse_cursor iCursor;
        event_processing_context iEpc;
        std::chrono::steady_clock::time_point iStarted;
        std::chrono::steady_clock::time_point iLastProcessed;
        std::optional<window> iPopup;
        std::optional<progress_bar> iProgress;
    };

    class scene_editor : public window
    {
        typedef window base_type;
    private:
        static i_layout& panel_layout(splitter& aSplitter, i_layout& (i_ide::*aLayout)());
        static std::vector<scene_editor*>& editors();
        void show_panels(bool aShow);
    public:
        void update_click_focus(i_widget& aCandidateWidget, const point& aClickPos) override;
    private:
        bool iUpdatingClickFocus = false;   ///< (update_click_focus calls itself for the clicked widget's ancestors)
        typedef scene_graph::index node_index;
        typedef basic_item_tree_model<node_index> hierarchy_model;
        // the hierarchy: column 0 the nodes' names, column 1 their visibility toggles (an eye, open or not: see Hidden) and column 2 their
        // lock toggles (a padlock, shut or not: see Locked)
        class hierarchy_presentation_model : public basic_item_presentation_model<hierarchy_model>
        {
        public:
            std::function<bool(node_index)> Hidden;
            std::function<bool(node_index)> Locked;
        public:
            optional_size cell_image_size(item_presentation_model_index const& aIndex) const override
            {
                if (aIndex.column() == 1u || aIndex.column() == 2u)
                    return size{ 16.0_dip, 16.0_dip };
                return basic_item_presentation_model<hierarchy_model>::cell_image_size(aIndex);
            }
            optional_texture cell_image(item_presentation_model_index const& aIndex) const override
            {
                if ((aIndex.column() != 1u || !Hidden) && (aIndex.column() != 2u || !Locked))
                    return {};
                auto const node = item_model().item(to_item_model_index(aIndex));
                bool const on = aIndex.column() == 1u ? Hidden(node) : Locked(node);
                auto& icon = iIcons[(aIndex.column() - 1u) * 2u + (on ? 1u : 0u)];
                if (!icon)
                {
                    static char const* const sIcons[] = { "visible", "hidden", "unlocked", "locked" };
                    icon.emplace(neogfx::image{ string{ std::string{ ":/neogfx/DesignStudio/default_nel/resources/scene_editor/" } + 
                        sIcons[(aIndex.column() - 1u) * 2u + (on ? 1u : 0u)] + ".svg" } });
                }
                return *icon;
            }
        private:
            mutable std::array<std::optional<texture>, 4> iIcons;  ///< (visible, hidden, unlocked, locked)
        };
        // the hierarchy's view: a click on a row's visibility or lock toggle (column 1 or 2) is the toggle's (see OnToggleClicked), not a 
        // selection
        class hierarchy_view : public tree_view
        {
        public:
            using tree_view::tree_view;
        public:
            std::function<void(item_presentation_model_index const&)> OnToggleClicked;
        protected:
            void mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override
            {
                if (toggle_clicked(aButton, aPosition))
                    return;
                tree_view::mouse_button_clicked(aButton, aPosition, aKeyModifier);
            }
            void mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override
            {
                if (toggle_clicked(aButton, aPosition))
                    return;
                tree_view::mouse_button_double_clicked(aButton, aPosition, aKeyModifier);
            }
        private:
            bool toggle_clicked(mouse_button aButton, const point& aPosition)
            {
                if (aButton != mouse_button::Left || !OnToggleClicked)
                    return false;
                auto const item = item_at(aPosition, false);
                if (!item || (item->column() != 1u && item->column() != 2u))
                    return false;
                OnToggleClicked(*item);
                return true;
            }
        };
        static constexpr std::size_t MaxUndo = 100u;
    public:
        enum class tool { Select, Move, Rotate, Scale };
    private:
        // (the rotation gizmo's handles beyond its axes' rings (0-2): see rotation_handle_at)
        static constexpr int ViewRing = 3;      ///< (the ring about the view's direction, around the others)
        static constexpr int FreeRotation = 4;  ///< (within the rings, off them: turned freely, as a trackball)
        static constexpr scalar ViewRingScale = 1.2; ///< (the view ring's radius: the others' times this)
        // a drag of the rotation gizmo (see begin_rotate and rotate_dragged)
        struct rotate_drag
        {
            int handle = -1;
            vec3 axis;                  ///< (a ring's axis (world, unit); the view ring's: towards the camera)
            point centre;               ///< (the gizmo's origin on the screen)
            bool around = true;         ///< (a ring's angle: the mouse's around the centre; else (the ring edge on) along its tangent)
            vec2 tangent;               ///< (a ring edge on: the way it turns on the screen where it was grabbed (unit))
            scalar radius = 1.0;        ///< (the rings' radius on the screen (pixels))
            scalar lastAngle = 0.0;     ///< (around: the mouse's angle around the centre, last)
            scalar angle = 0.0;         ///< (a ring's: the angle turned so far (before snapping))
            point startMouse;
            vec3 right;                 ///< (free: the camera's right and up (world))
            vec3 up;
        };
        // (a directional light moved: what it was turned to keep pointing at (see aim_light))
        struct light_aim
        {
            node_index node;
            scene_graph::i_node::trs_transform turned;  ///< (the light as it was left: if it isn't still, this is out of date)
            vec3 target;                                ///< (world)
        };
        struct drag
        {
            int axis = -1;                      ///< (gizmo handle: 0 x, 1 y, 2 z (Rotate: their rings, ViewRing, FreeRotation); -1 none)
            scene_graph::i_node::trs_transform start;
            vec3 origin;                        ///< (the gizmo's origin, world)
            vec3 direction;                     ///< (the handle's axis, world, unit)
            scalar startParameter = 0.0;        ///< (Move/Scale: along the axis; Rotate: unused)
            point startMouse;
            bool changed = false;
            bool clone = false;                 ///< (Alt: the selection's copies dragged (see left_pressed))
            bool moved = false;                 ///< (a clone's: dragged (more than a click's jitter): the copies made (else none))
            std::optional<scalar> step;         ///< (a clone's (moved): the selection's length along the axis (see left_dragged))
            std::optional<std::pair<scalar, scalar>> span; ///< (Move: the selection's near and far sides along the axis, from the origin, as it began)
            bool paint = false;                 ///< (Alt+Shift: copies painted, one beside another, where dragged (see drag_paint))
            bool painting = false;                          ///< (a paint's: begun (its originals and step known))
            std::optional<node_index> paintPrimary;         ///< (a paint's: the originals' primary)
            std::vector<node_index> paintOriginals;         ///< (a paint's: the originals)
            std::map<int, std::vector<node_index>> painted; ///< (a paint's copies: by how many lengths along the axis they are from the originals)
            std::vector<scene_graph::i_node::trs_transform> starts; ///< (the selection's (iSelected's), local)
            std::vector<vec3> startPositions;   ///< (the selection's, world)
            std::optional<rotate_drag> rotation;            ///< (Rotate's)
            std::array<vec3, 3> primaryAxes;                ///< (Rotate: the primary's own axes (world, unit) as it began)
            std::vector<std::array<vec3, 3>> startAxes;     ///< (Rotate: the selection's (iSelected's) likewise)
        };
    public:
        scene_editor(i_element& aElement, i_widget& aParent, window_style aStyle);
    public:
        void close() override;
    public:
        scene_graph::scene_graph_3d const& scene() const;
    public:
        static scene_editor*& active();
        std::filesystem::path folder() const;
        std::string const& path() const;
        scene_graph::index new_material();
        void rename_asset(asset_ref const& aAsset, std::string const& aName);
        void duplicate_asset(asset_ref const& aAsset);
        bool delete_asset(asset_ref const& aAsset, std::string& aWhy);
        void edit_mesh(scene_graph::index aMesh);
        void model_first_mesh();
    private:
        std::string unique_asset_name(asset_kind aKind, std::string const& aBase) const;
        vec3 drop_position(point const& aPosition) const;
        std::optional<std::pair<node_index, std::uint32_t>> pick_element(point const& aPosition) const;
        bool can_drop_asset(asset_ref const& aAsset, point const& aPosition) const;
        void drop_asset(asset_ref const& aAsset, point const& aPosition);
    public:

        std::optional<node_index> const& selection() const;
        void select(std::optional<node_index> const& aNode);
        void select(std::optional<node_index> aPrimary, std::vector<node_index> aSelected, bool aUpdateHierarchy);
        bool selected(node_index aNode) const;
        std::vector<node_index> selection_roots() const;
        bool save();
        node_index add_brush(scene_template_detail::brush_shape aShape = scene_template_detail::brush_shape::Box, std::optional<vec3> const& aBase = {});
        bool paint_mode() const;
        void start_painting();
        std::optional<node_index> node_named(std::string const& aName) const;
        void begin_stroke(bool aErase);
        std::string painted_with() const;
        void paint_at(point const& aPosition);
        void erase_at(point const& aPosition);
        void end_stroke();
        std::vector<game::mesh> const& pick_meshes(scene_graph::index aMesh) const;
        std::optional<std::pair<vec3, vec3>> pick_surface(point const& aPosition, std::vector<node_index> const& aExcluded) const;
        std::array<neogfx::action*, 9> mode_actions();
        void update_mode_icons(bool aIconSizeChanged = true);
        static scalar glow_radius(scalar aDpiScale);
        void animate_glow();
        bool pulse_mode_icons() const;
        void stop_glow(neogfx::action& aAction);
        toolbar_button* toolbar_button_of(i_action const& aAction);
        static double glow_alpha();
        std::optional<neogfx::mouse_cursor> brush_cursor();
        bool brush_mode() const;
        void choose_brush(scene_template_detail::brush_shape aShape);
        void brush_label_look(push_button& aButton, bool aChosen);
        void size_brush_buttons();
        std::pair<texture, texture> brush_icons(neogfx::image const& aIcon) const;
        void place_brush(point const& aPosition);
        node_index add_marker(std::string const& aName, std::string const& aComponents);
        void add_models();
        node_index add_light();
        void duplicate(bool aBeside = true);
        void remove_selection();
        void undo();
        void redo();
        void revert();
        void frame_selection();
        std::optional<std::pair<vec3, vec3>> selection_bounds() const;
        std::optional<std::pair<scalar, scalar>> selection_span(vec3 const& aDirection) const;
        void for_each_selection_point(std::function<void(vec3 const&)> const& include) const;
    private:
        void load();
        i_window& progress_parent();
        void save_panel_widths();
        std::string camera_key() const;
        std::string camera_key(std::string const& aPerspective) const;
        void save_camera();
        void update_camera_mode();
        std::optional<scene_viewport::camera_mode> perspective_mode() const;
        void apply_perspective();
        void restore_camera();
        void reset_player();
        std::optional<game::scene_component> editor_component() const;
        void update_grid();
        void update_shadows();
        void update_shadows_button();
        void apply_editor_component();
        void init_toolbar();
        void init_inspector();
        void init_hierarchy();
        void init_viewport();
    private:
        void begin_change();
        void end_change(bool aStructural);
        void notify_assets_changed();
        void end_nodes_added(std::uint64_t aRevision, std::vector<node_index> const& aRoots);
        void end_nodes_removed(std::uint64_t aRevision, std::vector<node_index> const& aRemoved);
        void restored();
        void update_display(bool aStructural);
        bool model_has_colliders(node_index aNode) const;
        void for_each_model_mesh(std::function<void(node_index, mat44 const&, std::pair<vec3, vec3> const&)> const& aFunction) const;
        void modified();
        void update_title();
        void update_actions();
        scalar grid() const;
        bool snapping() const;
    private:
        std::optional<node_index> parent_of(node_index aNode) const;
        bool is_self_or_descendant(node_index aNode, node_index aAncestor) const;
        std::optional<mat44> world_of(node_index aNode) const;
        bool is_directional_light(node_index aNode) const;
        std::optional<vec3> light_target(node_index aNode) const;
        bool aim_light(node_index aNode, scene_graph::i_node::trs_transform& aMoved);
        node_index new_node_parent() const;
        void attach_root(node_index aNode);
        node_index copy_node(node_index aNode, node_index aParent);
        std::string unique_name(std::string const& aBase) const;
        vec3 new_node_position() const;
    private:
        void rebuild_hierarchy();
        void update_hierarchy_names();
        void collapse_hierarchy();
        void expand_hierarchy();
        void add_to_hierarchy(node_index aNode);
        void remove_from_hierarchy(std::vector<node_index> const& aRemoved);
        void update_hierarchy_selection();
    private:
        void update_inspector();
        std::optional<scene_graph::index> selected_mesh() const;
        std::vector<scene_graph::index> selected_materials() const;
        std::optional<scene_graph::index> selected_material() const;
        void assign_material(std::optional<std::uint32_t> aElement, scene_graph::index aMaterial);
        std::vector<scene_graph::index> shared_materials() const;
        bool mesh_shared() const;
        void copy_mesh();
        std::vector<scene_graph::index> mesh_accessors(scene_graph::index aMesh) const;
        bool geometry_shared() const;
        void copy_geometry();
        void make_mesh_unique();
        void update_make_unique();
        void make_materials_unique();
        void update_material_slots();
        void material_changed(scene_graph::index aMaterial);
        void update_material_inspector();
        void update_toolbox();
        bool modeling() const;
        modeling_view modeling_view_of() const;
        void start_modeling();
        void stop_modeling();
        void update_modeling_nodes();
        void modeling_geometry_changed();
        void modeling_positions_changed();
        std::optional<std::pair<vec3, std::array<vec3, 3>>> modeling_gizmo() const;
        void modeling_pressed(point const& aPosition, key_modifier aModifiers);
        void modeling_dragged(point const& aPosition);
        void store_modeling_positions(mesh_modeling& aState);
        void modeling_released();
        void sculpt_at(point const& aPosition);
        bool modeling_key(key_code_e aKey, key_modifier aModifiers);
        void modeling_tool(std::string const& aTool);
        void update_inspector_transform();
        void remember_transform_boxes();
        void apply_components();
        static std::string pretty_json(std::string const& aJson);
        void update_selection_info();
        void update_camera_info();
    private:
        std::optional<node_index> pick(point const& aPosition) const;
        std::optional<std::pair<scalar, node_index>> pick_nearest(point const& aPosition, bool aLocked = false) const;
        // a node drawn (and picked) as a marker: no mesh and no children (e.g. a spawn point or a light)
        // (the hierarchy's toggles: visibility (its eyes) and locks (its padlocks): a node hidden or locked in the editor has its 
        // "hidden_in_editor" or "locked_in_editor" flag (a game component in its glTF extras, not its extensions: not the game's), so
        // that it is saved with the scene, undone, and kept as nodes are renumbered; and so are its descendants (a model's too): hidden,
        // not drawn in the view (nor picked there); locked, not picked there (but placed on: see place_brush) and with no gizmo (so not
        // moved there), though selected and changed in the hierarchy and inspector; see update_hidden)
        static constexpr char const* HiddenInEditor = "hidden_in_editor";
        static constexpr char const* LockedInEditor = "locked_in_editor";
        bool flag(node_index aNode, char const* aFlag) const;
        bool hidden(node_index aNode) const;
        bool locked(node_index aNode) const;
        std::vector<bool> flagged(char const* aFlag) const;
        void update_hidden();
        void toggle_flag(node_index aNode, char const* aFlag);
        bool is_marker(node_index aNode) const;
        scalar marker_radius(vec3 const& aPosition) const;
        std::optional<std::pair<vec3, std::array<vec3, 3>>> gizmo() const;
        scalar gizmo_length(vec3 const& aOrigin) const;
        int gizmo_handle_at(point const& aPosition) const;
        static std::vector<vec3> ring_points(vec3 const& aOrigin, vec3 const& aAxis, scalar aRadius, std::uint32_t aSegments = 64u);
        vec3 camera_axis(std::uint32_t aAxis) const;
        std::optional<scalar> screen_radius(vec3 const& aCentre, scalar aRadius) const;
        std::array<vec3, 3> world_axes(node_index aNode) const;
        static vec3 local_axis(std::array<vec3, 3> const& aAxes, vec3 const& aWorldAxis);
        int rotation_handle_at(point const& aPosition, std::pair<vec3, std::array<vec3, 3>> const& aGizmo) const;
        rotate_drag begin_rotate(int aHandle, std::pair<vec3, std::array<vec3, 3>> const& aGizmo, point const& aPosition) const;
        std::pair<vec3, scalar> rotate_dragged(rotate_drag& aDrag, point const& aPosition, vec3 const& aOrigin) const;
        void left_pressed(point const& aPosition, key_modifier aModifiers);
        void left_dragged(point const& aPosition);
        void left_released();
        void capture_starts(drag& aDrag) const;
        void drag_paint(drag& aDrag, point const& aPosition);
        void move_selection(vec3 const& aOffset);
        void clone_selection(drag& aDrag);
        bool key(key_code_e aKey, key_modifier aModifiers);
    private:
        void paint_overlay(i_graphics_context& aGc) const;
    private:
        i_element& iElement;
        std::string iPath;
        // where the project keeps its editors' numbers (pane widths, cameras: see editor_panels), as last found (the project may have 
        // gone when the editor is closed)
        std::optional<editor_panels::location> iPanels;
        std::shared_ptr<scene_graph::scene_graph_3d> iModel;
        // what the viewport shows: the scene, else (if it refers to models: see game::model_component) a copy with them (see 
        // update_display)
        std::shared_ptr<scene_graph::scene_graph_3d> iDisplay;
        node_index iDisplayFirst = 0u;          ///< (iDisplay's first node of the models')
        std::vector<node_index> iDisplayOwners; ///< (the node referring to each of iDisplay's nodes from iDisplayFirst on)
        std::vector<node_index> iModelsWithColliders;   ///< (the nodes referring to models that have colliders of their own)
        game::model_cache iModelCache;
        std::vector<scene_graph::scene_graph_3d> iUndo_;
        std::vector<scene_graph::scene_graph_3d> iRedo_;
        bool iInChange = false;
        bool iModified = false;
        std::optional<node_index> iSelection;   ///< (the selection's primary (current) node)
        std::vector<node_index> iSelected;      ///< (the selection: its nodes, iSelection's included (several: selected in the hierarchy))
        std::optional<drag> iDrag;
        std::optional<light_aim> iLightAim;
        tool iTool = tool::Move;
        std::function<void(tool)> iChooseTool;
        scalar iGrid = 1.0;
        neolib::i_setting* iGridSize = nullptr; ///< (the grid's size by default: a setting)
        std::optional<scalar> iSceneGrid;       ///< (the scene's grid's size (its "editor" component's), if it has one)
        bool iUpdatingInspector = false;
        bool iUpdatingHierarchy = false;
        bool iSizedToWorkspace = false;
        // (before the tree view that presents them: destroyed after it)
        hierarchy_model iHierarchyModel;
        hierarchy_presentation_model iHierarchyPresentationModel;
        neogfx::toolbar iToolbar;
        splitter iSplitter;
        hierarchy_view iHierarchy;
        std::vector<bool> iHiddenNodes;     ///< (by the displayed scene's node: see update_hidden)
        std::vector<bool> iLockedNodes;     ///< (likewise)
        scene_viewport iViewport;
        widget<> iInspector;
        vertical_layout iInspectorLayout;
        widget<> iBrushes;                  ///< (the brush shapes: in the IDE's Toolbox (see i_ide::scene_toolbox_layout))
        grid_layout iBrushesLayout;
        // (paint mode's settings: in the IDE's Toolbox while painting (see paint_at))
        widget<> iPaintPanel;
        vertical_layout iPaintLayout;
        label iPaintbrushName;
        grid_layout iPaintGrid;
        label iPaintSpacingLabel;
        double_spin_box iPaintSpacing;      ///< (the copies' spacing: the paintbrush's widths)
        label iPaintScaleLabel;
        horizontal_layout iPaintScaleRow;
        double_spin_box iPaintScaleLeast;   ///< (the copies' scales: at random, from the least to the most)
        double_spin_box iPaintScaleMost;
        label iPaintTurnLabel;
        check_box iPaintTurn;               ///< (the copies turned about the vertical at random)
        label iPaintAlignLabel;
        check_box iPaintAlign;              ///< (the copies' up their surfaces', else the vertical)
        label iPaintHint;
        std::vector<std::unique_ptr<push_button>> iBrushButtons;
        std::vector<std::pair<texture, texture>> iBrushIcons;   ///< (the brushes' icons: plain and glowing (see brush_icons))
        static inline color const BrushGlowColor{ 0xFF, 0xCC, 0x80 };   ///< (the brush icons' colour)
        static inline color const ModeGlowColor{ 0xFF, 0xE0, 0x82 };    ///< (the active mode's toolbar icon's glow: the perspectives' icons' colour)
        scene_template_detail::brush_shape iBrushShape = scene_template_detail::brush_shape::Box;
        // (the last material edit (its material and factor) and the undo it began: see edit_material)
        std::optional<std::pair<scene_graph::index, int>> iLastMaterialEdit;
        std::size_t iLastMaterialEditUndo = 0u;
        std::uint64_t iLastMaterialEditChange = 0u;
        std::uint64_t iChanges = 0u; ///< (changes begun: see begin_change)
        std::string iCameraPerspective; ///< (the perspective the camera is in: see apply_perspective)
        horizontal_layout iNameRow;
        label iNameLabel;
        line_edit iName;
        // (the inspector's tree, under the name: geometry (its transformation), lighting, physics and components)
        inspector_node iGeometry;
        horizontal_layout iMakeMeshUniqueRow;
        push_button iMakeMeshUnique;        ///< (the selection's mesh, if other nodes use it, copied for it: see make_mesh_unique)
        check_box iMakeVerticesUnique;      ///< (checked: its geometry (vertex data) too, if other meshes use it, copied for it)
        inspector_node iTransformation;
        label iTranslationLabel;
        horizontal_layout iTranslationRow;
        std::array<inspector_spin_box, 3> iTranslation;
        label iRotationLabel;
        horizontal_layout iRotationRow;
        std::array<inspector_spin_box, 3> iRotation;
        label iScaleLabel;
        horizontal_layout iScaleRow;
        std::array<inspector_spin_box, 3> iScale;
        // (the transformation boxes' values as last shown or changed: a locked box's step is the change since)
        std::array<std::array<double, 3>, 3> iShownTransform = {};
        inspector_node iMaterial;           ///< (the selection's mesh's materials (shown if it has a mesh): see update_material_inspector)
        // (the material slots: a row for each element (primitive) of the selection's mesh: its radio button ("Element n": on, the 
        // current element, whose material's factors are shown and edited (see selected_materials); hovered, its faces are highlighted
        // in the view) and its material (a drop list: choosing another assigns it); see update_material_slots; first, a row for all 
        // of them ("All elements": on, their materials' factors edited together; its list: their material if they share one, else 
        // "(several)"; choosing one assigns it to all of them))
        grid_layout iMaterialSlots;
        std::vector<std::unique_ptr<radio_button>> iSlotButtons;
        std::vector<std::unique_ptr<drop_list>> iSlotMaterials;
        sink iSlotSink;
        std::optional<std::pair<node_index, scene_graph::index>> iSlotsMesh;    ///< (the node and mesh the rows are for)
        std::vector<std::string> iSlotNames;                                    ///< (the drop lists' items: "(none)" then the materials)
        std::uint32_t iSlot = 0u;
        bool iAllSlots = false;
        static constexpr std::uint32_t AllSlots = std::numeric_limits<std::uint32_t>::max();  ///< (iHoveredSlot: the "All elements" row)
        std::optional<std::uint32_t> iHoveredSlot;
        horizontal_layout iMakeUniqueRow;
        push_button iMakeUnique;            ///< (the mesh's materials that other meshes use too copied for it: see make_materials_unique)
        check_box iMakeUniqueMesh;          ///< (checked: the mesh too, if other nodes use it, copied for the selection first)
        label iMaterialName;
        grid_layout iMaterialGrid;          ///< (two columns: the factors' names and their controls)
        label iBaseColorLabel;
        color_widget iBaseColor;
        label iMetallicLabel;
        double_spin_box iMetallic;
        label iRoughnessLabel;
        double_spin_box iRoughness;
        label iEmissiveLabel;
        color_widget iEmissive;
        label iDoubleSidedLabel;
        check_box iDoubleSided;
        inspector_node iLighting;
        horizontal_layout iLightRow;
        label iLightLabel;
        double_spin_box iLightIntensity;
        inspector_node iPhysics;
        group_box iColliderGroup;
        check_box iColliderMesh;    ///< (the node's "collider" component: its mesh, else its descendants' (e.g. a model's))
        check_box iColliderModel;   ///< (a model's own colliders: its "model" component's "colliders")
        inspector_node iComponentsNode;
        text_edit iComponents;
        push_button iApplyComponents;
        neogfx::action iSave;
        neogfx::action iUndo;
        neogfx::action iRedo;
        neogfx::action iRevert;
        neogfx::action iSelectTool;
        neogfx::action iMoveTool;
        neogfx::action iRotateTool;
        neogfx::action iScaleTool;
        neogfx::action iSnap;
        neogfx::action iShowGrid;
        neogfx::action iShadows;      ///< (shows the shadows' algorithm (or off); switches to the next: see update_shadows_button)
        neogfx::action iCameraMode;   ///< (shows the camera's mode, orbit or fly; switches to the other)
        neogfx::action iFrame;
        neogfx::action iResetPlayer;  ///< (1PV and 3PV: the player put back where it starts (see reset_player))
        neogfx::action iAddBrush;
        neogfx::action iPaint;
        // (modeling mode (see modeling): the selected node's mesh edited (its state), the Modeling panel (in the Toolbox) and a drag of
        // the selection by the gizmo or a sculpting stroke)
        neogfx::action iModeling;
        std::optional<mesh_modeling> iModelingState;
        std::unique_ptr<modeling_panel> iModelingPanel;
        struct modeling_drag
        {
            int axis = -1;
            vec3 origin;
            vec3 direction;
            scalar startParameter = 0.0;
            point startMouse;
            bool changed = false;
            bool sculpt = false;
            std::optional<vec3> grabbed;        ///< (a Grab brush's: where the surface was grabbed (world))
            std::optional<rotate_drag> rotation; ///< (Rotate's)
        };
        std::optional<modeling_drag> iModelingDrag;
        // (paint mode (see paint_mode): the paintbrush (its nodes' names (else "#" and their indices), its primary's first); the stroke
        // being painted; the meshes' triangles picked (see pick_surface), as of the model's geometry (its meshes', accessors' and 
        // buffer's counts and size: not its revision, which every copy painted changes); random yaws)
        std::vector<std::string> iPaintbrush;
        struct paint_stroke
        {
            std::optional<node_index> primary;
            std::vector<node_index> brush;
            scalar spacing = 1.0;
            std::vector<vec3> at;               ///< (where copies were painted)
            std::vector<node_index> copies;     ///< (the copies' roots)
            bool erase = false;                 ///< (Shift: the paintbrush's copies erased, not painted)
            bool changed = false;
        };
        std::optional<paint_stroke> iStroke;
        mutable std::map<scene_graph::index, std::vector<game::mesh>> iPickMeshes;
        mutable std::optional<std::tuple<std::size_t, std::size_t, std::size_t>> iPickGeometry;
        std::mt19937 iPaintRandom{ std::random_device{}() };
        // (the modes' toolbar icons (see update_mode_icons): each's source (its own image) and size (the toolbars' icon size, as 
        // pixels), its glow at full strength (drawn around it while active) and the glow's margin around it, and whether the toolbar 
        // draws them yet)
        std::map<i_action const*, std::pair<texture, size>> iModeIconSources;
        std::map<i_action const*, std::pair<texture, scalar>> iGlows;
        bool iGlowsDrawn = false;
        neolib::i_setting* iPulseModeIcons = nullptr; // (see pulse_mode_icons)
        sink iGlowSink; // (the glows drawn: see update_mode_icons)
        std::optional<std::pair<std::optional<neogfx::mouse_cursor>, dimension>> iBrushCursor; // (see brush_cursor: and its DPI scale)
        widget_timer iGlowAnimator{ *this, [this](widget_timer& aTimer) { aTimer.again(); animate_glow(); }, std::chrono::milliseconds{ 10 } };
        neogfx::action iAddSpawn;
        neogfx::action iAddLight;
        neogfx::action iAddEmpty;
        neogfx::action iAddModel;
        neogfx::action iDuplicate;
        neogfx::action iDelete;
        neogfx::action iCollapseAll;
        neogfx::action iExpandAll;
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
