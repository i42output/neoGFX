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
        scene_viewport(i_layout& aLayout) :
            base_type{ aLayout }
        {
            set_mouse_camera_control(false);
            set_focus_policy(focus_policy::ClickFocus);
            set_lighting_model(scene_lighting::PhysicallyBased);
            set_shadows(true);
            set_shadow_algorithm(game::scene_shadow_algorithm::Cascaded);
            // (the camera usually looks at the scene from a distance: its cascades spaced for that, see shadow_cascade_uniformity)
            set_shadow_cascade_uniformity(0.5);
            set_environment_background(pbr_background_source::Prefiltered);
            // reversed float depth: the precision for the editor's near plane and distant views (and the grid over the ground)
            service<i_rendering_engine>().set_scene_depth(scene_depth::Reversed);
            service<i_rendering_engine>().set_depth_precision(depth_precision::Float32);
            iGridSink += EntitiesRendered([this](i_graphics_context& aGc, std::int32_t aLayer)
            {
                if (aLayer == 0)
                {
                    draw_grid(aGc);
                    draw_player(aGc);
                }
            });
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
            // keep looking at the same thing (isometric: from as far away as would show as much)
            auto const world = camera_world();
            auto const eye = iMode == camera_mode::Isometric ? iTarget + orbit_direction() * (iDistance / std::tan(iYfov / 2.0)) : 
                scene_editing::translation_of(world);
            auto const forward = -vec3{ world[2][0], world[2][1], world[2][2] };
            auto const focused = focus();
            if (aMode == camera_mode::Fly || aMode == camera_mode::Walk)
            {
                iEye = eye;
                iYaw = std::atan2(-forward.x, -forward.z);
                iPitch = std::asin(std::clamp(forward.y, -1.0, 1.0));
                if (aMode == camera_mode::Walk)
                    iPitch = std::clamp(iPitch, -0.4, 0.4); // (looking ahead: dropped onto what is below, see settle)
            }
            else if (aMode == camera_mode::Isometric)
            {
                // (looking at what was being looked at (on the ground), from the diagonal nearest the way it was looked at, showing as 
                // much as was shown there (iDistance: half the view's height))
                iTarget = iMode == camera_mode::Fly || iMode == camera_mode::Walk ? vec3{ focused.x, 0.0, focused.z } : focused;
                auto const shown = iMode == camera_mode::Fly || iMode == camera_mode::Walk ? 10.0 : iDistance;
                iDistance = std::clamp(shown * std::tan(iYfov / 2.0), 0.5, 5000.0);
                auto const quarter = std::numbers::pi / 2.0;
                iYaw = std::round((std::atan2(-forward.x, -forward.z) - quarter / 2.0) / quarter) * quarter + quarter / 2.0;
                iPitch = IsometricPitch;
            }
            else if (aMode == camera_mode::Chase)
            {
                // (behind and above what was being looked at, facing the same way)
                iTarget = vec3{ focused.x, focused.y + EyeHeight, focused.z };
                iDistance = ChaseDistance;
                iYaw = std::atan2(-forward.x, -forward.z);
                iPitch = 0.3;
            }
            else if (iMode == camera_mode::Isometric)
            {
                // (orbiting where it was looking, as far away as shows as much)
                iDistance = iDistance / std::tan(iYfov / 2.0);
                iPitch = std::asin(std::clamp(-forward.y, -1.0, 1.0));
            }
            else
            {
                iTarget = eye + forward * iDistance;
                iYaw = std::atan2(-forward.x, -forward.z);
                iPitch = std::asin(std::clamp(-forward.y, -1.0, 1.0));
            }
            iMode = aMode;
            settle();
            apply_camera();
        }
        // the physics engine that keeps the player (walk and chase) out of the scene's colliders (neoGFX's own (the default), or 
        // one that neoGFX was built with: see available_physics_engines)
        physics_engine physics() const
        {
            return iPhysicsEngine;
        }
        void set_physics_engine(physics_engine aEngine)
        {
            auto const& available = available_physics_engines();
            if (std::find(available.begin(), available.end(), aEngine) == available.end())
                aEngine = physics_engine::NeoGfx;
            if (iPhysicsEngine == aEngine)
                return;
            iPhysicsEngine = aEngine;
            iEngineWorld = std::nullopt;
            settle();
            apply_camera();
        }
        // the camera as numbers (kept between sessions: see scene_editor::save_camera): its mode (0: orbit, 1: fly, 2: walk, 
        // 3: chase), orbit target and distance, fly eye, yaw and pitch
        std::vector<scalar> camera_state() const
        {
            return { static_cast<scalar>(iMode), iTarget.x, iTarget.y, iTarget.z, iDistance, iEye.x, iEye.y, iEye.z, iYaw, iPitch };
        }
        bool set_camera_state(std::vector<scalar> const& aState)
        {
            if (aState.size() != 10u || !std::all_of(aState.begin(), aState.end(), [](scalar aValue) { return std::isfinite(aValue); }))
                return false;
            iMode = static_cast<camera_mode>(std::clamp(static_cast<int>(aState[0]), 0, static_cast<int>(camera_mode::Isometric)));
            iTarget = vec3{ aState[1], aState[2], aState[3] };
            iDistance = std::max(aState[4], 0.05);
            iEye = vec3{ aState[5], aState[6], aState[7] };
            iYaw = aState[8];
            iPitch = std::clamp(aState[9], -1.55, 1.55);
            settle();
            apply_camera();
            return true;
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
        // walk and chase: the player put with its feet at aFeet (then settled onto what is below), facing aYaw (0: -z; else the way 
        // it faces): walk, the camera at eye height looking ahead; chase, the camera behind and above it, looking at it (so its 
        // capsule is in view)
        void place_player(vec3 const& aFeet, std::optional<scalar> const& aYaw = {})
        {
            if (iMode != camera_mode::Walk && iMode != camera_mode::Chase)
                return;
            if (aYaw)
                iYaw = *aYaw;
            iFall = 0.0;
            if (iMode == camera_mode::Walk)
            {
                iEye = aFeet + vec3{ 0.0, EyeHeight, 0.0 };
                iPitch = 0.0;
            }
            else
            {
                iTarget = aFeet + vec3{ 0.0, EyeHeight, 0.0 };
                iDistance = ChaseDistance;
                iPitch = 0.3;
            }
            settle();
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
            else if (iMode == camera_mode::Isometric)
            {
                iTarget = aCentre;
                iDistance = std::max(aRadius, 0.25) * 1.2; // (half the view's height)
            }
            else if (iMode == camera_mode::Chase)
                iTarget = vec3{ aCentre.x, aCentre.y + EyeHeight, aCentre.z };
            else
                iEye = aCentre - forward() * distance;
            settle();
            apply_camera();
        }
        mat44 camera_world() const
        {
            vec3 eye;
            vec4 rotation;
            if (orbiting())
            {
                // (chase: nearer if something is between the camera and the player, see chase_clearance)
                auto const distance = iMode == camera_mode::Chase ? std::min(iDistance, iChaseClearance) : 
                    iMode == camera_mode::Isometric ? isometric_eye_distance(iDistance) : iDistance;
                eye = iTarget + orbit_direction() * distance;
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
        // (isometric: where a perspective camera that showed as much would be (e.g. for the size of handles drawn))
        vec3 eye() const
        {
            if (iMode == camera_mode::Isometric)
                return iTarget + orbit_direction() * (iDistance / std::tan(iYfov / 2.0));
            return scene_editing::translation_of(camera_world());
        }
        // where the camera is looking at on (or towards) the ground: the orbit target, or a point ahead of the fly camera
        vec3 focus() const
        {
            return orbiting() ? iTarget : iEye + forward() * 10.0;
        }
        // the near plane: as far as it can be without clipping what is being looked at, as the depth buffer's precision at a
        // distance is in proportion to it (with it at a few centimetres, surfaces a centimetre apart (e.g. a road on the ground) 
        // fight a few tens of metres away)
        scalar near_plane() const
        {
            if (iMode == camera_mode::Isometric)
                return 1.0;
            return orbiting() ? std::clamp(iDistance * 0.02, 0.05, 5.0) : 0.25;
        }
        // the grid's spacing (0 for no grid)
        void set_grid(scalar aStep)
        {
            iGridStep = aStep;
            iGridView = std::nullopt;
            update();
        }
        bool grid_shown() const
        {
            return iGridShown;
        }
        void show_grid(bool aShow)
        {
            iGridShown = aShow;
            update();
        }
    public:
        bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) override
        {
            if (aWheel != mouse_wheel::Vertical || aDelta.dy == 0.0)
                return base_type::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
            // (the delta is in wheel units: 120 a notch (finer on a high resolution wheel or a touchpad))
            auto const notches = aDelta.dy / 120.0;
            if (iMode == camera_mode::Chase)
                iDistance = std::clamp(iDistance * std::pow(0.85, notches), 1.5, 20.0);
            else if (iMode == camera_mode::Orbit)
                iDistance = std::clamp(iDistance * std::pow(0.85, notches), 0.05, 1e5);
            else if (iMode == camera_mode::Isometric)
                iDistance = std::clamp(iDistance * std::pow(0.85, notches), 0.5, 5000.0); // (half the view's height)
            else if (iMode == camera_mode::Walk)
                move_player(forward() * (notches * speed(aKeyModifier) * 0.25), 0.0);
            else
                iEye = iEye + forward() * (notches * speed(aKeyModifier) * 0.25);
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
            if (iMode == camera_mode::Isometric)
            {
                // (panned over the ground: what is under the mouse stays there)
                auto const world = camera_world();
                vec3 const right{ world[0][0], 0.0, world[0][2] };
                vec3 const ahead = vec3{ -world[2][0], 0.0, -world[2][2] }.normalized();
                auto const unitsPerPixel = 2.0 * iDistance / std::max(client_rect().extents().cy, 1.0);
                iTarget = iTarget - right.normalized() * (dx * unitsPerPixel) + ahead * (dy * unitsPerPixel / std::sin(IsometricPitch));
            }
            else if (iMode == camera_mode::Orbit && iPanning)
            {
                auto const world = camera_world();
                vec3 const right{ world[0][0], world[0][1], world[0][2] };
                vec3 const up{ world[1][0], world[1][1], world[1][2] };
                auto const unitsPerPixel = 2.0 * iDistance * std::tan(iYfov / 2.0) / std::max(client_rect().extents().cy, 1.0);
                iTarget = iTarget - right * (dx * unitsPerPixel) + up * (dy * unitsPerPixel);
            }
            else if (orbiting())
            {
                iYaw -= dx * 0.01;
                iPitch = std::clamp(iPitch + dy * 0.01, iMode == camera_mode::Chase ? -0.3 : -1.55, iMode == camera_mode::Chase ? 1.3 : 1.55);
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
            // (isometric: Q/E turn the view a quarter turn)
            if (iMode == camera_mode::Isometric && (aKeyModifier & key_modifier::CTRL) == key_modifier::None && 
                (aKeyCode == KeyCode_q || aKeyCode == KeyCode_e))
            {
                iYaw += (aKeyCode == KeyCode_q ? -1.0 : 1.0) * std::numbers::pi / 2.0;
                apply_camera();
                return true;
            }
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
            // (walking, and the chase camera's player walking: 4 m/s (running: 16))
            scalar const base = iMode == camera_mode::Orbit ? std::max(iDistance * 0.6, 2.0) : 
                iMode == camera_mode::Isometric ? std::max(iDistance * 1.2, 2.0) : iMode == camera_mode::Fly ? 6.0 : 4.0;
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
            // (and while the player falls)
            if (iKeysDown.empty() && !(on_ground() && iFall > 0.0))
            {
                iMover = std::nullopt;
                return;
            }
            aTimer.again();
            auto const world = camera_world();
            vec3 const right{ world[0][0], world[0][1], world[0][2] };
            vec3 ahead = forward();
            if (iMode != camera_mode::Fly)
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
            if (!on_ground() && iMode != camera_mode::Isometric && iKeysDown.contains(KeyCode_e)) move += vec3{ 0.0, 1.0, 0.0 };
            if (!on_ground() && iMode != camera_mode::Isometric && iKeysDown.contains(KeyCode_q)) move -= vec3{ 0.0, 1.0, 0.0 };
            if (move.magnitude() != 0.0)
                move = move.normalized() * (speed(iModifiers) * seconds);
            else if (!on_ground())
                return;
            if (on_ground())
                move_player(move, seconds);
            else if (orbiting())
                iTarget += move;
            else
                iEye += move;
            apply_camera();
        }
        // orbit and chase: around a target (else the camera is where it is: fly and walk)
        bool orbiting() const
        {
            return iMode == camera_mode::Orbit || iMode == camera_mode::Chase || iMode == camera_mode::Isometric;
        }
        // walk and chase: at eye height over the ground
        bool on_ground() const
        {
            return iMode == camera_mode::Walk || iMode == camera_mode::Chase;
        }
        vec3 orbit_direction() const
        {
            return vec3{ std::cos(iPitch) * std::sin(iYaw), std::sin(iPitch), std::cos(iPitch) * std::cos(iYaw) };
        }
    private:
        // the player (walk and chase): its eye (the walk camera's eye, the chase camera's target)
        vec3& player_eye()
        {
            return iMode == camera_mode::Chase ? iTarget : iEye;
        }
        static bool overlap(aabb const& aLeft, aabb const& aRight)
        {
            return aLeft.min.x <= aRight.max.x && aLeft.max.x >= aRight.min.x && aLeft.min.y <= aRight.max.y && aLeft.max.y >= aRight.min.y &&
                aLeft.min.z <= aRight.max.z && aLeft.max.z >= aRight.min.z;
        }
        struct nearby_collider
        {
            game::box_collider_3d const* collider;
            std::optional<mat44> transformation;
        };
        // the scene's colliders (made by scene_graph_canvas from its "collider" components) whose bounds meet aBounds (n.b. used while 
        // their data is locked)
        std::vector<nearby_collider> colliders_near(aabb const& aBounds) const
        {
            std::vector<nearby_collider> result;
            auto& colliders = ecs().component<game::box_collider_3d>();
            auto& infos = ecs().component<game::entity_info>();
            for (auto entity : colliders.entities())
            {
                if (infos.has_entity_record_no_lock(entity) && infos.entity_record_no_lock(entity).destroyed)
                    continue;
                auto const& collider = colliders.entity_record_no_lock(entity);
                if (collider.hull.empty())
                    continue;
                std::optional<mat44> transformation;
                if (collider.transformation)
                    transformation = collider.transformation->as<scalar>();
                if (overlap(game::collider_aabb(collider, transformation), aBounds))
                    result.push_back(nearby_collider{ &collider, transformation });
            }
            return result;
        }
        // the player's capsule, its feet at aFeet
        static game::box_collider_3d player_collider(vec3 const& aFeet)
        {
            game::box_collider_3d result{ 0u };
            result.shape = game::collider_shape::Hull;
            result.hull.push_back((aFeet + vec3{ 0.0, PlayerRadius, 0.0 }).as<float>());
            result.hull.push_back((aFeet + vec3{ 0.0, PlayerHeight - PlayerRadius, 0.0 }).as<float>());
            result.radius = static_cast<float>(PlayerRadius);
            return result;
        }
        // the player out of the colliders: moved by its deepest penetration (along its normal, by its depth) until it is in none 
        // (as far as eight moves go); whether it was pushed up (onto something: standing on it). aDown: coming down (onto something,
        // so moved straight up out of it, not back off an edge that it is coming down onto)
        static bool resolve(std::vector<nearby_collider> const& aColliders, vec3& aFeet, bool aDown = false)
        {
            bool standing = false;
            for (int i = 0; i < 8; ++i)
            {
                auto const player = player_collider(aFeet);
                std::optional<game::shape_penetration> deepest;
                for (auto const& nearby : aColliders)
                    if (auto const penetration = game::colliders_penetration(player, std::nullopt, *nearby.collider, nearby.transformation); 
                        penetration && (!deepest || penetration->depth > deepest->depth))
                        deepest = penetration;
                if (!deepest || deepest->depth <= 1e-5)
                    break;
                if (aDown && deepest->normal.y > 0.1)
                {
                    aFeet.y += std::min(deepest->depth / deepest->normal.y, StepHeight) + 1e-4;
                    standing = true;
                    continue;
                }
                aFeet += deepest->normal * (deepest->depth + 1e-4);
                if (deepest->normal.y > 0.6)
                    standing = true;
            }
            return standing;
        }
        static bool penetrates(std::vector<nearby_collider> const& aColliders, vec3 const& aFeet)
        {
            auto const player = player_collider(aFeet);
            for (auto const& nearby : aColliders)
                if (game::colliders_overlap(player, std::nullopt, *nearby.collider, nearby.transformation))
                    return true;
            return false;
        }
        // the player moved (over the ground by aMove, up a step if there is one, and down by its fall over aSeconds) and kept out 
        // of the colliders (moving no more than half its radius at a time, so as not to pass through thin ones)
        void move_player(vec3 aMove, scalar aSeconds)
        {
            if (!on_ground())
                return;
            aMove.y = 0.0;
            if (iPhysicsEngine != physics_engine::NeoGfx)
            {
                move_engine_player(aMove, aSeconds);
                return;
            }
            auto& eye = player_eye();
            vec3 feet = eye - vec3{ 0.0, EyeHeight, 0.0 };
            iFall += Gravity * aSeconds;
            auto const fall = iFall * aSeconds;
            auto const reach = aMove.magnitude() + PlayerRadius + StepHeight + fall + 1.0;
            std::optional<scoped_component_data_lock<game::box_collider_3d>> lock;
            std::vector<nearby_collider> colliders;
            if (have_ecs())
            {
                lock.emplace(ecs());
                colliders = colliders_near(aabb{ feet - vec3{ reach, reach, reach }, feet + vec3{ reach, reach + PlayerHeight, reach } });
            }
            scalar const substep = PlayerRadius * 0.5;
            // up a step (unless something is above)
            vec3 at = feet + vec3{ 0.0, StepHeight, 0.0 };
            scalar raised = StepHeight;
            if (penetrates(colliders, at))
            {
                at = feet;
                raised = 0.0;
            }
            // across
            auto const across = std::max<std::size_t>(1u, static_cast<std::size_t>(std::ceil(aMove.magnitude() / substep)));
            for (std::size_t i = 0u; i < across; ++i)
            {
                at += aMove / static_cast<scalar>(across);
                resolve(colliders, at);
            }
            // and down (by the step and its fall), onto what is below (or the ground)
            auto const down = raised + fall;
            auto const downs = std::max<std::size_t>(1u, static_cast<std::size_t>(std::ceil(down / substep)));
            bool standing = false;
            for (std::size_t i = 0u; i < downs && !standing; ++i)
            {
                at.y -= down / static_cast<scalar>(downs);
                standing = resolve(colliders, at, true);
                if (at.y <= 0.0)
                {
                    at.y = 0.0;
                    standing = true;
                }
            }
            if (standing)
                iFall = 0.0;
            eye = at + vec3{ 0.0, EyeHeight, 0.0 };
        }
        // the player (walk and chase) out of the colliders and dropped onto what is below it (or the ground)
        void settle()
        {
            if (!on_ground())
                return;
            iFall = 0.0;
            if (iPhysicsEngine != physics_engine::NeoGfx)
            {
                settle_engine_player();
                return;
            }
            auto& eye = player_eye();
            vec3 at = eye - vec3{ 0.0, EyeHeight, 0.0 };
            at.y = std::max(at.y, 0.0);
            std::optional<scoped_component_data_lock<game::box_collider_3d>> lock;
            std::vector<nearby_collider> colliders;
            if (have_ecs())
            {
                lock.emplace(ecs());
                auto const reach = PlayerRadius + 1.0;
                colliders = colliders_near(aabb{ vec3{ at.x - reach, -1.0, at.z - reach }, vec3{ at.x + reach, at.y + PlayerHeight + 1.0, at.z + reach } });
            }
            bool standing = resolve(colliders, at);
            scalar const substep = PlayerRadius * 0.5;
            while (!standing && at.y > 0.0)
            {
                at.y -= std::min(substep, at.y);
                standing = resolve(colliders, at, true);
            }
            at.y = std::max(at.y, 0.0);
            eye = at + vec3{ 0.0, EyeHeight, 0.0 };
        }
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
        static game::entity_archetype const& engine_collider_archetype()
        {
            static game::entity_archetype const sArchetype{ "SceneEditorCollider", { game::box_collider_3d::meta::id() } };
            return sArchetype;
        }
        static game::entity_archetype const& engine_player_archetype()
        {
            static game::entity_archetype const sArchetype{ "SceneEditorPlayer", { game::rigid_body::meta::id(), game::box_collider_3d::meta::id() } };
            return sArchetype;
        }
        engine_world& physics_world()
        {
            if (iEngineWorld)
                return *iEngineWorld;
            auto constexpr flags = game::ecs_flags::Default | game::ecs_flags::NoThreads;
            engine_world world;
            switch (iPhysicsEngine)
            {
#ifdef NEOGFX_PHYSICS_JOLT
            case physics_engine::Jolt:
                world.ecs = game::make_ecs<game::jolt_physics_3d>(flags);
                world.step = [ecs = world.ecs.get()](std::uint32_t aSteps) { ecs->system<game::jolt_physics_3d>().step(aSteps); };
                break;
#endif
#ifdef NEOGFX_PHYSICS_BULLET
            case physics_engine::Bullet:
                world.ecs = game::make_ecs<game::bullet_physics_3d>(flags);
                world.step = [ecs = world.ecs.get()](std::uint32_t aSteps) { ecs->system<game::bullet_physics_3d>().step(aSteps); };
                break;
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
            case physics_engine::PhysX:
                world.ecs = game::make_ecs<game::physx_physics_3d>(flags);
                world.step = [ecs = world.ecs.get()](std::uint32_t aSteps) { ecs->system<game::physx_physics_3d>().step(aSteps); };
                break;
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
            case physics_engine::Box3D:
                world.ecs = game::make_ecs<game::box3d_physics_3d>(flags);
                world.step = [ecs = world.ecs.get()](std::uint32_t aSteps) { ecs->system<game::box3d_physics_3d>().step(aSteps); };
                break;
#endif
            default:
                throw std::logic_error("neogfx::DesignStudio::scene_viewport: no such physics engine");
            }
            for (auto const* archetype : { &engine_collider_archetype(), &engine_player_archetype() })
                if (!world.ecs->archetype_registered(*archetype))
                    world.ecs->register_archetype(*archetype);
            // (stepped by the editor, in fixed steps, under gravity)
            auto& gameWorld = world.ecs->system<game::game_world>();
            gameWorld.set_physics_pump(game::physics_pump::Step);
            gameWorld.set_time_step(EngineTimeStep);
            auto& worldClock = world.ecs->shared_component<game::clock>()[0];
            worldClock.timestepGrowth = 1.0;
            worldClock.maximumTimestep = worldClock.timestep;
            world.ecs->shared_component<game::physics>()[0].uniformGravity = vec3f{ 0.0f, static_cast<float>(-Gravity), 0.0f };
            // the ground (as far as neoGFX's own colliders' octree reaches: see scene_graph_canvas)
            game::box_collider_3d ground{ SceneColliderMask };
            ground.hull.push_back(vec3f{ -4096.0f, -1.0f, -4096.0f });
            ground.hull.push_back(vec3f{ 4096.0f, 0.0f, 4096.0f });
            world.ecs->create_entity(engine_collider_archetype(), ground);
            // the player (its rigid body at its feet)
            auto capsule = player_collider(vec3{});
            auto const feet = player_eye() - vec3{ 0.0, EyeHeight, 0.0 };
            world.player = world.ecs->create_entity(engine_player_archetype(), game::rigid_body{ feet.as<float>(), PlayerMass }, capsule);
            iEngineWorld.emplace(std::move(world));
            return *iEngineWorld;
        }
        // the engine's copies of the canvas's colliders: new ones made, those moved moved, those gone gone
        void update_engine_colliders(engine_world& aWorld) const
        {
            if (!have_ecs())
                return;
            scoped_component_data_lock<game::box_collider_3d> lock{ ecs() };
            auto& colliders = ecs().component<game::box_collider_3d>();
            auto& infos = ecs().component<game::entity_info>();
            auto& copies = aWorld.ecs->component<game::box_collider_3d>();
            std::set<entity_id> present;
            for (auto entity : colliders.entities())
            {
                if (infos.has_entity_record_no_lock(entity) && infos.entity_record_no_lock(entity).destroyed)
                    continue;
                auto const& collider = colliders.entity_record_no_lock(entity);
                if (collider.hull.empty())
                    continue;
                present.insert(entity);
                auto const existing = aWorld.colliders.find(entity);
                if (existing == aWorld.colliders.end())
                    aWorld.colliders.emplace(entity, aWorld.ecs->create_entity(engine_collider_archetype(), game::box_collider_3d{ collider }));
                else
                {
                    auto& copy = copies.entity_record_no_lock(existing->second);
                    if (copy.transformation != collider.transformation || copy.hull.size() != collider.hull.size() || copy.shape != collider.shape)
                        copy = collider;
                }
            }
            for (auto i = aWorld.colliders.begin(); i != aWorld.colliders.end();)
                if (!present.contains(i->first))
                {
                    aWorld.ecs->destroy_entity(i->second);
                    i = aWorld.colliders.erase(i);
                }
                else
                    ++i;
        }
        // the player's rigid body: upright (and, if given, at aFeet, still)
        game::rigid_body& engine_player(engine_world& aWorld, std::optional<vec3> const& aFeet = {})
        {
            auto& body = aWorld.ecs->component<game::rigid_body>().entity_record_no_lock(aWorld.player);
            body.angle = vec3f{};
            body.spin = vec3f{};
            if (aFeet)
            {
                body.position = aFeet->as<float>();
                body.velocity = vec3f{};
            }
            return body;
        }
        // the player walked (by aMove over aSeconds: its velocity over the ground, keeping its vertical velocity) and the engine 
        // stepped for the time (aSeconds 0 (e.g. the wheel): moved there, then one step)
        void move_engine_player(vec3 const& aMove, scalar aSeconds)
        {
            auto& world = physics_world();
            update_engine_colliders(world);
            auto& eye = player_eye();
            std::uint32_t steps = 1u;
            {
                auto& body = engine_player(world);
                if (aSeconds > 0.0)
                {
                    body.velocity = vec3f{ static_cast<float>(aMove.x / aSeconds), body.velocity.y, static_cast<float>(aMove.z / aSeconds) };
                    world.owed += std::min(aSeconds, 0.1);
                    steps = static_cast<std::uint32_t>(world.owed / EngineTimeStep);
                    world.owed -= steps * EngineTimeStep;
                }
                else
                    body.position = (body.position.as<scalar>() + aMove).as<float>();
            }
            if (steps > 0u)
                world.step(steps);
            auto& body = engine_player(world);
            // (still falling: see move_tick)
            iFall = std::abs(body.velocity.y) > 0.05f ? std::abs(body.velocity.y) : 0.0;
            eye = body.position.as<scalar>() + vec3{ 0.0, EyeHeight, 0.0 };
        }
        // the player put where it is (out of the colliders, by the engine) and dropped onto what is below it: stepped until it 
        // is at rest (as far as five seconds go)
        void settle_engine_player()
        {
            auto& world = physics_world();
            update_engine_colliders(world);
            auto& eye = player_eye();
            auto feet = eye - vec3{ 0.0, EyeHeight, 0.0 };
            feet.y = std::max(feet.y, 0.0);
            engine_player(world, feet);
            world.owed = 0.0;
            for (int i = 0; i < static_cast<int>(5.0 / EngineTimeStep); ++i)
            {
                auto const before = engine_player(world).position;
                world.step(1u);
                auto const& body = engine_player(world);
                if (i > 1 && std::abs(body.velocity.y) < 0.05f && (body.position - before).magnitude() < 1e-4f)
                    break;
            }
            auto& body = engine_player(world);
            body.velocity = vec3f{};
            iFall = 0.0;
            eye = body.position.as<scalar>() + vec3{ 0.0, EyeHeight, 0.0 };
        }
        // how far the chase camera can be from the player before something is in the way (a small sphere (the camera) moved out 
        // from the player's eye in steps of less than its size, so as not to pass through thin colliders; not below the ground)
        scalar chase_clearance() const
        {
            static constexpr scalar Size = 0.15;
            static constexpr scalar Step = 0.1;
            auto const direction = orbit_direction();
            if (!have_ecs())
                return iDistance;
            scoped_component_data_lock<game::box_collider_3d> lock{ ecs() };
            auto const end = iTarget + direction * iDistance;
            aabb const bounds{ vec3{ std::min(iTarget.x, end.x), std::min(iTarget.y, end.y), std::min(iTarget.z, end.z) } - vec3{ Size, Size, Size },
                vec3{ std::max(iTarget.x, end.x), std::max(iTarget.y, end.y), std::max(iTarget.z, end.z) } + vec3{ Size, Size, Size } };
            auto const colliders = colliders_near(bounds);
            game::box_collider_3d camera{ 0u };
            camera.shape = game::collider_shape::Hull;
            camera.radius = static_cast<float>(Size);
            for (scalar distance = PlayerRadius + Size; distance < iDistance; distance += Step)
            {
                auto const at = iTarget + direction * distance;
                camera.hull.clear();
                camera.hull.push_back(at.as<float>());
                bool blocked = at.y < Size;
                for (auto const& nearby : colliders)
                    if (!blocked && game::colliders_overlap(camera, std::nullopt, *nearby.collider, nearby.transformation))
                        blocked = true;
                if (blocked)
                    return std::max(distance - Step, PlayerRadius + Size);
            }
            return iDistance;
        }
        void apply_camera()
        {
            if (iMode == camera_mode::Chase)
                iChaseClearance = chase_clearance();
            set_camera_view(camera_view{ camera_world(), iYfov, near_plane(), 
                iMode == camera_mode::Isometric ? isometric_eye_distance(iDistance) * 2.0 + 5000.0 : 5000.0,
                iMode == camera_mode::Isometric ? std::optional<scalar>{ iDistance } : std::nullopt });
            if (OnCameraChanged)
                OnCameraChanged();
        }
        // the grid: drawn after the scene's entities, depth tested against them (its entities, on an ECS of its own, are made again
        // when the view changes). N.B. the drawing is queued: the shader program's state (its lights, shadows and background) is read
        // when it is done, for the scene and the grid alike, so it isn't changed here.
        void draw_grid(i_graphics_context& aGc)
        {
            static constexpr std::size_t Bands = 12u;
            static constexpr scalar MajorOpacity = 0.35;
            if (!iGridShown || iGridStep <= 0.0 || !entity_transformation())
                return;
            auto const extents = client_rect().extents();
            if (extents.cx < 1.0 || extents.cy < 1.0)
                return;
            if (!iGridEcs)
            {
                iGridEcs = std::make_shared<game::ecs>(ecs_flags::Default | ecs_flags::NoThreads);
                iGridEcs->component<game::mesh_filter>();
                iGridEcs->component<game::mesh_renderer>();
                iGridEcs->component<game::mesh_render_cache>();
                static game::renderable_entity_archetype const sArchetype
                {
                    { 0x0987f192, 0xb41f, 0x4798, 0xa244, { 0xc8, 0x4b, 0x65, 0xfc, 0x2b, 0xdd } },
                    "SceneEditorGrid",
                    { game::mesh_renderer::meta::id(), game::mesh_filter::meta::id(), game::model_transformation::meta::id() }
                };
                if (!iGridEcs->archetype_registered(sArchetype))
                    iGridEcs->register_archetype(sArchetype);
                game::pbr_material emitter;
                emitter.metallic = 0.0;
                emitter.roughness = 1.0;
                emitter.emissive = vec3{ 1.0, 1.0, 1.0 };
                emitter.doubleSided = true;
                for (std::size_t band = 1u; band <= Bands; ++band)
                {
                    game::material material{ neogfx::to_ecs_component(color::Black.with_alpha(MajorOpacity * band / Bands)) };
                    material.pbr = emitter;
                    iGridEntities.push_back(iGridEcs->create_entity(sArchetype,
                        game::mesh_filter{ {}, game::mesh{}, {} },
                        game::mesh_renderer{ material },
                        game::model_transformation{}));
                }
            }
            auto const world = camera_world();
            grid_view const view{ world, extents, iGridStep, near_plane(), 
                iMode == camera_mode::Isometric ? iDistance / std::tan(iYfov / 2.0) : orbiting() ? iDistance : 0.0 };
            if (iGridView != view)
            {
                iGridView = view;
                // rays through the view's edges (isometric: as seen by a (perspective) camera looking the same way, as far away as would
                // show as much, so its lines are spaced and drawn as for orbiting)
                std::vector<vec3> rays;
                auto eye = scene_editing::translation_of(world);
                if (iMode == camera_mode::Isometric)
                    eye = iTarget + orbit_direction() * view.distance;
                for (int i = 0; i <= 8; ++i)
                {
                    scalar const s = i / 8.0;
                    for (auto const& at : { point{ s * extents.cx, 0.0 }, point{ s * extents.cx, extents.cy }, point{ 0.0, s * extents.cy }, point{ extents.cx, s * extents.cy } })
                        if (iMode == camera_mode::Isometric)
                        {
                            vec3 const right{ world[0][0], world[0][1], world[0][2] };
                            vec3 const up{ world[1][0], world[1][1], world[1][2] };
                            vec3 const back{ world[2][0], world[2][1], world[2][2] };
                            auto const tanHalf = std::tan(iYfov / 2.0);
                            auto const x = at.x / std::max(extents.cx, 1.0) * 2.0 - 1.0;
                            auto const y = 1.0 - at.y / std::max(extents.cy, 1.0) * 2.0;
                            rays.push_back((-back + right * (x * tanHalf * extents.cx / std::max(extents.cy, 1.0)) + up * (y * tanHalf)).normalized());
                        }
                        else if (auto const r = ray(at))
                            rays.push_back(r->second);
                }
                auto meshes = scene_editing::ground_grid(eye, view.distance, rays, iGridStep,
                    2.0 * std::tan(iYfov / 2.0) / extents.cy, near_plane(), Bands);
                // (each band's vertices and faces padded (degenerate triangles) to a power of two (at least 1024), so that as the view
                // changes its mesh's size seldom does: a mesh whose size changes is given new space in the vertex buffer, the old freed 
                // only frames later and not merged with free space next to it, so a grid made again every frame grew the buffer without
                // end (until allocating it failed))
                for (auto& mesh : meshes)
                {
                    if (mesh.vertices.empty())
                        continue;
                    auto const vertexCapacity = std::max<std::size_t>(std::bit_ceil(mesh.vertices.size()), 1024u);
                    auto const faceCapacity = std::max<std::size_t>(std::bit_ceil(mesh.faces.size()), 1024u);
                    auto const padding = mesh.vertices[0];
                    while (mesh.vertices.size() < vertexCapacity)
                        mesh.vertices.push_back(padding);
                    while (mesh.faces.size() < faceCapacity)
                        mesh.faces.push_back(game::face{ 0u, 0u, 0u });
                }
                for (std::size_t band = 1u; band <= Bands; ++band)
                {
                    auto const entity = iGridEntities[band - 1u];
                    {
                        scoped_component_data_lock<game::mesh_filter, game::mesh_render_cache> lock{ *iGridEcs };
                        iGridEcs->populate(entity, game::mesh_filter{ {}, std::move(meshes[band]), {} });
                    }
                    game::set_render_cache_dirty(*iGridEcs, entity);
                }
            }
            aGc.draw_entities(*iGridEcs, 0, *entity_transformation(), reversed_depth());
        }
        // 3PV (chase): the player, its capsule (see move_player) where it stands, half transparent (so that it is seen as the 
        // editor's, not the scene's, and what is behind it can be seen)
        void draw_player(i_graphics_context& aGc)
        {
            if (iMode != camera_mode::Chase || !entity_transformation())
                return;
            if (!iPlayerEcs)
            {
                iPlayerEcs = std::make_shared<game::ecs>(ecs_flags::Default | ecs_flags::NoThreads);
                iPlayerEcs->component<game::mesh_filter>();
                iPlayerEcs->component<game::mesh_renderer>();
                iPlayerEcs->component<game::mesh_render_cache>();
                static game::renderable_entity_archetype const sArchetype
                {
                    { 0xa8d57bed, 0xb47f, 0x4cf6, 0x9a79, { 0x65, 0xc8, 0x37, 0xfc, 0x2a, 0xac } },
                    "SceneEditorPlayer",
                    { game::mesh_renderer::meta::id(), game::mesh_filter::meta::id(), game::model_transformation::meta::id() }
                };
                if (!iPlayerEcs->archetype_registered(sArchetype))
                    iPlayerEcs->register_archetype(sArchetype);
                // (a capsule, its feet at its origin: rings from pole to pole, outward faces anticlockwise, smooth)
                static constexpr std::uint32_t Segments = 24u;
                static constexpr std::uint32_t Rings = 8u; // (each hemisphere's)
                game::mesh mesh;
                game::model_transformation model;
                for (std::uint32_t ring = 0u; ring <= Rings * 2u + 1u; ++ring)
                {
                    bool const top = ring > Rings;
                    auto const latitude = std::numbers::pi * ((top ? ring - 1u : ring) / static_cast<scalar>(Rings * 2u) - 0.5);
                    auto const y = (top ? PlayerHeight - PlayerRadius : PlayerRadius) + PlayerRadius * std::sin(latitude);
                    auto const across = PlayerRadius * std::cos(latitude);
                    for (std::uint32_t segment = 0u; segment < Segments; ++segment)
                    {
                        auto const longitude = 2.0 * std::numbers::pi * segment / Segments;
                        vec3 const out{ std::sin(longitude), 0.0, std::cos(longitude) };
                        mesh.vertices.push_back(vec3{ out.x * across, y, out.z * across }.as<float>());
                        mesh.uv.push_back(vec2f{ static_cast<float>(segment) / Segments, static_cast<float>(y / PlayerHeight) });
                        model.vertexNormals.push_back((out * std::cos(latitude) + vec3{ 0.0, std::sin(latitude), 0.0 }).as<float>());
                    }
                }
                for (std::uint32_t ring = 0u; ring <= Rings * 2u; ++ring)
                    for (std::uint32_t segment = 0u; segment < Segments; ++segment)
                    {
                        auto const a = ring * Segments + segment;
                        auto const b = ring * Segments + (segment + 1u) % Segments;
                        auto const c = a + Segments;
                        auto const d = b + Segments;
                        mesh.faces.push_back(game::face{ a, b, d });
                        mesh.faces.push_back(game::face{ a, d, c });
                    }
                game::material material{ neogfx::to_ecs_component(color{ 0xFF, 0x8A, 0x3D }.with_alpha(0.5)) };
                game::pbr_material pbr;
                pbr.metallic = 0.0;
                pbr.roughness = 0.5;
                material.pbr = pbr;
                iPlayer = iPlayerEcs->create_entity(sArchetype,
                    game::mesh_filter{ {}, std::move(mesh), {} },
                    game::mesh_renderer{ material },
                    std::move(model));
            }
            {
                scoped_component_data_lock<game::model_transformation> lock{ *iPlayerEcs };
                // where it stands (moved on the GPU: its vertices are unchanged)
                auto& model = iPlayerEcs->component<game::model_transformation>().entity_record_no_lock(iPlayer);
                auto const feet = iTarget - vec3{ 0.0, EyeHeight, 0.0 };
                model.matrix = mat44f::identity();
                model.matrix[3][0] = static_cast<float>(feet.x);
                model.matrix[3][1] = static_cast<float>(feet.y);
                model.matrix[3][2] = static_cast<float>(feet.z);
            }
            aGc.draw_entities(*iPlayerEcs, 0, *entity_transformation(), reversed_depth());
        }
    public:
        // the cursor over the view (with none, the usual one: see widget::mouse_cursor), e.g. the paint brush in brush and paint modes
        void set_cursor(std::optional<neogfx::mouse_cursor> const& aCursor)
        {
            if (iCursor == aCursor)
                return;
            iCursor = aCursor;
            if (has_root())
                service<i_window_manager>().update_mouse_cursor(root());
        }
        neogfx::mouse_cursor mouse_cursor() const override
        {
            return iCursor ? *iCursor : base_type::mouse_cursor();
        }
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
        inspector_node(i_layout& aLayout, i_string const& aTitle, bool aExpanding = false) :
            widget<>{ aLayout },
            iLayout{ *this },
            iHeader{ iLayout, aTitle, push_button_style::Toolbar },
            iContent{ iLayout },
            iContentLayout{ iContent }
        {
            set_size_policy(size_constraint::Expanding, aExpanding ? size_constraint::Expanding : size_constraint::Minimum);
            iContent.set_size_policy(size_constraint::Expanding, aExpanding ? size_constraint::Expanding : size_constraint::Minimum);
            iLayout.set_padding(neogfx::padding{});
            iLayout.set_spacing(size{ 2.0_dip });
            iContentLayout.set_padding(neogfx::padding{ 16.0_dip, 0.0, 0.0, 2.0_dip });
            iContentLayout.set_spacing(size{ 4.0_dip });
            iHeader.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
            iHeader.set_focus_policy(focus_policy::NoFocus);
            iHeader.set_image_extents(size{ 12.0_dip, 12.0_dip });
            iHeader.label().layout().set_alignment(alignment::Left | alignment::VCenter);
            iHeader.label().text_widget().set_alignment(alignment::Left | alignment::VCenter);
            iSink += iHeader.Clicked([this]() { set_expanded(!expanded()); });
            set_expanded(true);
        }
    public:
        i_layout& content()
        {
            return iContentLayout;
        }
        bool expanded() const
        {
            return iContent.visible();
        }
        void set_expanded(bool aExpanded)
        {
            iContent.show(aExpanded);
            iHeader.set_image(image{ string{ aExpanded ? 
                ":/neogfx/DesignStudio/default_nel/resources/scene_editor/tree_expanded.svg" :
                ":/neogfx/DesignStudio/default_nel/resources/scene_editor/tree_collapsed.svg" } });
        }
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
        inspector_spin_box(i_layout& aLayout) :
            double_spin_box{ aLayout }
        {
            iLock = make_ref<push_button>(push_button_style::Toolbar);
            iLock->set_checkable();
            iLock->set_image_extents(size{ 12.0_dip, 12.0_dip });
            iLock->set_size_policy(size_constraint::Minimum, size_constraint::Expanding);
            // (after its text box: before its step buttons)
            text_box().parent_layout().add_at(1, iLock);
            iSink += iLock->Toggled([this]() { update_lock(); });
            update_lock();
            set_buttons_no_focus(text_box().parent_layout());
        }
    public:
        bool wheel_locked() const
        {
            return iLock->is_checked();
        }
        // is the box being stepped (by the wheel, a step button (held) or an arrow key)? (else its value is being typed or set)
        bool stepping() const
        {
            if (iStepping)
                return true;
            auto const& layout = text_box().parent_layout();
            if (layout.count() == 0u || !layout.item_at(layout.count() - 1u).is_layout())
                return false;
            auto const& buttons = layout.item_at(layout.count() - 1u).as_layout();
            for (layout_item_index b = 0u; b < buttons.count(); ++b)
                if (auto const button = dynamic_cast<i_button const*>(&buttons.get_widget_at(b)); button && button->is_pressed())
                    return true;
            return false;
        }
    protected:
        bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) override
        {
            if (aWheel == mouse_wheel::Vertical && !wheel_locked())
                return framed_widget<>::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
            neolib::scoped_flag stepping{ iStepping };
            return double_spin_box::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
        }
        bool key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override
        {
            neolib::scoped_flag stepping{ iStepping };
            return double_spin_box::key_pressed(aScanCode, aKeyCode, aKeyModifier);
        }
    private:
        void update_lock()
        {
            iLock->set_image(string{ wheel_locked() ? 
                ":/neogfx/DesignStudio/default_nel/resources/scene_editor/wheel_locked.svg" : 
                ":/neogfx/DesignStudio/default_nel/resources/scene_editor/wheel_unlocked.svg" });
        }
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
        opening_progress(i_window& aParent) :
            iParent{ aParent },
            iCursor{ aParent, mouse_system_cursor::Wait },
            iEpc{ "neogfx::DesignStudio::opening_progress" },
            iStarted{ std::chrono::steady_clock::now() }
        {
        }
    public:
        // (aFraction: of the whole, 0 to 1)
        void set(double aFraction)
        {
            auto const now = std::chrono::steady_clock::now();
            if (!iPopup)
            {
                if (now - iStarted < std::chrono::milliseconds{ 250 })
                    return;
                iPopup.emplace(iParent, window_style::SplashScreen | window_style::Modal);
                iPopup->client_layout().set_padding(padding{ 16.0_dip });
                iProgress.emplace(iPopup->client_layout());
                iProgress->set_text("Opening %pct%%%"_t);
                iProgress->text_label().set_size_hint(size_hint{ "Opening 100%"_t }); // (so that the bar doesn't change size as the value does)
                iProgress->bar_widget().set_minimum_width(320.0_dip);
                iLastProcessed = {}; // (shown now)
            }
            iProgress->set_value(std::round(std::clamp(aFraction, 0.0, 1.0) * 100.0));
            if (now - iLastProcessed >= std::chrono::milliseconds{ 50 })
            {
                iPopup->center_on_parent(); // (sized to fit and centred)
                iEpc.process_events();
                iLastProcessed = std::chrono::steady_clock::now();
            }
        }
        // (aFrom: the share of the bar already filled)
        void build(scene_graph_canvas& aCanvas, double aFrom)
        {
            set(aFrom);
            sink building;
            building += aCanvas.building([&](std::uint32_t aDone, std::uint32_t aTotal)
            {
                set(aFrom + (1.0 - aFrom) * aDone / std::max(aTotal, 1u));
            });
            aCanvas.build_entities();
        }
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
        // (the hierarchy's and inspector's layouts: the IDE's Scene tabs', else the editor's splitter's)
        static i_layout& panel_layout(splitter& aSplitter, i_layout& (i_ide::*aLayout)())
        {
            return scene_editor_ide() ? (scene_editor_ide()->*aLayout)() : aSplitter.layout();
        }
        // (the open editors, with an IDE)
        static std::vector<scene_editor*>& editors()
        {
            static std::vector<scene_editor*> sEditors;
            return sEditors;
        }
        // (the Toolbox: see update_toolbox)
        void show_panels(bool aShow)
        {
            iHierarchy.show(aShow);
            iInspector.show(aShow);
            iBrushes.show(aShow && brush_mode());
            iPaintPanel.show(aShow && paint_mode());
            if (iModelingPanel)
                iModelingPanel->show(aShow && modeling());
        }
    public:
        // (clicked, even if already active and focused: the Explorer and Properties show its Scene tabs)
        void update_click_focus(i_widget& aCandidateWidget, const point& aClickPos) override
        {
            if (!iUpdatingClickFocus)
                if (auto const ide = scene_editor_ide())
                    ide->show_scene_tabs(true);
            neolib::scoped_flag updating{ iUpdatingClickFocus };
            base_type::update_click_focus(aCandidateWidget, aClickPos);
        }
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
        scene_editor(i_element& aElement, i_widget& aParent, window_style aStyle) :
            window{ aParent, window_placement{ rect{ point{}, size{ 1280.0_dip, 760.0_dip } } }, aStyle },
            iElement{ aElement },
            iPath{ aElement.id().to_std_string() },
            iToolbar{ client_layout() },
            iSplitter{ client_layout(), splitter_style::Horizontal | splitter_style::DrawGrip },
            iHierarchy{ panel_layout(iSplitter, &i_ide::scene_explorer_layout) },
            iViewport{ iSplitter.layout() },
            iInspector{ panel_layout(iSplitter, &i_ide::scene_properties_layout) },
            iInspectorLayout{ iInspector },
            iBrushes{ panel_layout(iSplitter, &i_ide::scene_toolbox_layout) },
            iBrushesLayout{ iBrushes, 7u, 3u, alignment::Left | alignment::Top },
            iPaintPanel{ panel_layout(iSplitter, &i_ide::scene_toolbox_layout) },
            iPaintLayout{ iPaintPanel },
            iPaintbrushName{ iPaintLayout },
            iPaintGrid{ iPaintLayout, 4u, 2u, alignment::Left | alignment::VCenter },
            iPaintSpacingLabel{ iPaintGrid, "Spacing (widths)"_t },
            iPaintSpacing{ iPaintGrid },
            iPaintScaleLabel{ iPaintGrid, "Scale (least, most)"_t },
            iPaintScaleRow{ iPaintGrid },
            iPaintScaleLeast{ iPaintScaleRow },
            iPaintScaleMost{ iPaintScaleRow },
            iPaintTurnLabel{ iPaintGrid, "Turn at random"_t },
            iPaintTurn{ iPaintGrid, "On"_t },
            iPaintAlignLabel{ iPaintGrid, "Align to surface"_t },
            iPaintAlign{ iPaintGrid, "On"_t },
            iPaintHint{ iPaintLayout, "Drag to paint; Shift+drag to erase"_t },
            iNameRow{ iInspectorLayout },
            iNameLabel{ iNameRow, "Name"_t },
            iName{ iNameRow },
            iGeometry{ iInspectorLayout, "Geometry"_t },
            iMakeMeshUniqueRow{ iGeometry.content() },
            iMakeMeshUnique{ iMakeMeshUniqueRow, "Make unique"_t },
            iMakeVerticesUnique{ iMakeMeshUniqueRow, "Vertices"_t },
            iTransformation{ iGeometry.content(), "Transformation"_t },
            iTranslationLabel{ iTransformation.content(), "Position (m)"_t },
            iTranslationRow{ iTransformation.content() },
            iTranslation{ { inspector_spin_box{ iTranslationRow }, inspector_spin_box{ iTranslationRow }, inspector_spin_box{ iTranslationRow } } },
            iRotationLabel{ iTransformation.content(), "Rotation (degrees: pitch x, yaw y, roll z)"_t },
            iRotationRow{ iTransformation.content() },
            iRotation{ { inspector_spin_box{ iRotationRow }, inspector_spin_box{ iRotationRow }, inspector_spin_box{ iRotationRow } } },
            iScaleLabel{ iTransformation.content(), "Scale (m)"_t },
            iScaleRow{ iTransformation.content() },
            iScale{ { inspector_spin_box{ iScaleRow }, inspector_spin_box{ iScaleRow }, inspector_spin_box{ iScaleRow } } },
            iMaterial{ iInspectorLayout, "Material"_t },
            iMaterialSlots{ iMaterial.content(), 1u, 2u, alignment::Left | alignment::VCenter },
            iMakeUniqueRow{ iMaterial.content() },
            iMakeUnique{ iMakeUniqueRow, "Make unique"_t },
            iMakeUniqueMesh{ iMakeUniqueRow, "Mesh"_t },
            iMaterialName{ iMaterial.content() },
            iMaterialGrid{ iMaterial.content(), 5u, 2u, alignment::Left | alignment::VCenter },
            iBaseColorLabel{ iMaterialGrid, "Base colour"_t },
            iBaseColor{ iMaterialGrid },
            iMetallicLabel{ iMaterialGrid, "Metallic"_t },
            iMetallic{ iMaterialGrid },
            iRoughnessLabel{ iMaterialGrid, "Roughness"_t },
            iRoughness{ iMaterialGrid },
            iEmissiveLabel{ iMaterialGrid, "Emissive colour"_t },
            iEmissive{ iMaterialGrid },
            iDoubleSidedLabel{ iMaterialGrid, "Double sided"_t },
            iDoubleSided{ iMaterialGrid, "On"_t },
            iLighting{ iInspectorLayout, "Lighting"_t },
            iLightRow{ iLighting.content() },
            iLightLabel{ iLightRow, "Light intensity"_t },
            iLightIntensity{ iLightRow },
            iPhysics{ iInspectorLayout, "Physics"_t },
            iColliderGroup{ iPhysics.content(), "Collider"_t },
            iColliderMesh{ iColliderGroup.item_layout(), "Mesh On"_t },
            iColliderModel{ iColliderGroup.item_layout(), "Model On"_t },
            iComponentsNode{ iInspectorLayout, "Components"_t, true },
            iComponents{ iComponentsNode.content() },
            iApplyComponents{ iComponentsNode.content(), "Apply"_t },
            iSave{ "Save"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/save.svg" },
            iUndo{ "Undo"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/undo.svg" },
            iRedo{ "Redo"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/redo.svg" },
            iRevert{ "Revert"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/revert.svg" },
            iSelectTool{ "Select"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/select.svg" },
            iMoveTool{ "Move"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/move.svg" },
            iRotateTool{ "Rotate"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/rotate.svg" },
            iScaleTool{ "Scale"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/scale.svg" },
            iSnap{ "Snap"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/snap.svg" },
            iShowGrid{ "Grid"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/grid.svg" },
            iShadows{ "Shadows"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_cascaded.svg" },
            iCameraMode{ "Orbit"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/orbit.svg" },
            iFrame{ "Frame"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/frame.svg" },
            iResetPlayer{ "Reset player"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/spawn_point.svg" },
            iAddBrush{ "Brush"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/brush.svg" },
            iPaint{ "Paint"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/paint.svg" },
            iModeling{ "Model"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/modeling.svg" },
            iAddSpawn{ "Spawn Point"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/spawn_point.svg" },
            iAddLight{ "Light"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/light.svg" },
            iAddEmpty{ "Empty"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/empty.svg" },
            iAddModel{ "Model"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/model.svg" },
            iDuplicate{ "Duplicate"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/duplicate.svg" },
            iDelete{ "Delete"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/delete.svg" },
            iCollapseAll{ "Collapse All"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/collapse_all.svg" },
            iExpandAll{ "Expand All"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/expand_all.svg" }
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
                    if (nest.type() != nest_type::MDI || iSizedToWorkspace)
                        return;
                    iSizedToWorkspace = true;
                    editor_panels::place_editor(*this, nest.widget().client_rect(false).extents() * 0.85, {});
                });

            init_toolbar();
            init_inspector();
            init_hierarchy();
            init_viewport();

            iSplitter.set_size_policy(size_constraint::Expanding);
            iHierarchy.set_weight(size{ 0.18, 1.0 });
            iViewport.set_weight(size{ 0.57, 1.0 });
            iInspector.set_weight(size{ 0.25, 1.0 });
            // the panes' widths as they were when the project's scene editors' panes were last resized (or one was last closed)
            iPanels = editor_panels::locate(aElement.project());
            if (auto const widths = editor_panels::load(iPanels, "scene"); widths.size() == 3u && !scene_editor_ide())
            {
                iHierarchy.set_weight(size{ widths[0], 1.0 });
                iViewport.set_weight(size{ widths[1], 1.0 });
                iInspector.set_weight(size{ widths[2], 1.0 });
            }
            iSink += iSplitter.Mouse([this](neogfx::mouse_event const& aEvent)
            {
                if (aEvent.type() == neogfx::mouse_event_type::ButtonReleased)
                {
                    iPanels = editor_panels::locate(iElement.project());
                    save_panel_widths();
                }
            });
            // (when closed, possibly after the project (and this editor's element) have gone, e.g. as the app closes: so only what 
            // the editor keeps itself is used (see iPanels), and as these are only conveniences, nothing they throw is let out)
            iSink += closed([this]()
            {
                try
                {
                    save_panel_widths();
                    save_camera();
                }
                catch (...) {}
            });
            // (with an IDE: the active editor's hierarchy and inspector are shown in its Scene tabs, and those tabs are shown, (see 
            // main_window_ex::set_focused_widget for when they aren't); clicking them (other than their text boxes) leaves the focus 
            // with the editor)
            if (auto const ide = scene_editor_ide())
            {
                editors().push_back(this);
                show_panels(false);
                iHierarchy.set_size_policy(size_constraint::Expanding);
                iInspector.set_size_policy(size_constraint::Expanding);
                iBrushes.set_size_policy(size_constraint::Expanding);
                iPaintPanel.set_size_policy(size_constraint::Expanding);
                iSink += activated([this, ide]()
                {
                    for (auto* editor : editors())
                        editor->show_panels(editor == this);
                    ide->show_scene_tabs(true);
                    if (active() != this)
                    {
                        active() = this;
                        notify_assets_changed();
                    }
                });
                iSink += ide->perspective_changed([this]() { apply_perspective(); });
                iSink += closed([this, ide]()
                {
                    show_panels(false);
                    std::erase(editors(), this);
                    if (active() == this)
                    {
                        active() = editors().empty() ? nullptr : editors().back();
                        notify_assets_changed();
                    }
                    if (editors().empty())
                        ide->show_scene_tabs(false);
                });
            }
            iModelingPanel = std::make_unique<modeling_panel>(panel_layout(iSplitter, &i_ide::scene_toolbox_layout));
            iModelingPanel->hide();
            iModelingPanel->OnTool = [this](std::string const& aTool) { modeling_tool(aTool); };
            iModelingPanel->OnMode = [this](mesh_element_mode aMode)
            {
                if (iModelingState)
                {
                    iModelingState->set_mode(aMode);
                    iViewport.update();
                }
            };
            iHierarchy.set_focus_policy(focus_policy::NoFocus);
            iColliderMesh.set_focus_policy(focus_policy::NoFocus);
            iColliderModel.set_focus_policy(focus_policy::NoFocus);
            iApplyComponents.set_focus_policy(focus_policy::NoFocus);
            set_buttons_no_focus(iLightIntensity.text_box().parent_layout());

            load();

            // (the project's File|Save saves it too)
            iSink += service<i_app>().action_file_save().triggered([this]()
            {
                if (iModified)
                    save();
            });
        }
    public:
        // (as a script's editor: see script_widget::close)
        void close() override
        {
            if (iModified)
                switch (editor_panels::ask_to_save(*this, iElement.project(), iPath))
                {
                case standard_button::Save:
                    if (!save())
                        return;
                    break;
                case standard_button::Discard:
                    iModified = false;
                    if (service<i_app>().in_exec())
                        update_title();
                    break;
                default:
                    return;
                }
            base_type::close();
        }
    public:
        scene_graph::scene_graph_3d const& scene() const
        {
            return *iModel;
        }
    public:
        // the active editor (the last activated: its assets are the asset toolbox's Scene assets, see asset_toolbox)
        static scene_editor*& active()
        {
            static scene_editor* sActive = nullptr;
            return sActive;
        }
        std::filesystem::path folder() const
        {
            return std::filesystem::path{ iPath }.parent_path();
        }
        std::string const& path() const
        {
            return iPath;
        }
        // ---- assets (see asset_toolbox): each a change ----
        scene_graph::index new_material()
        {
            begin_change();
            auto const material = iModel->add_material(color::White, false, unique_asset_name(asset_kind::Material, "material"));
            end_change(false);
            update_material_slots();
            return material;
        }
        void rename_asset(asset_ref const& aAsset, std::string const& aName)
        {
            if (aAsset.inProject || aName.empty())
                return;
            begin_change();
            switch (aAsset.kind)
            {
            case asset_kind::Material:
                iModel->material(aAsset.index).set_name(aName);
                break;
            case asset_kind::Mesh:
                iModel->mesh(aAsset.index).set_name(aName);
                break;
            case asset_kind::Texture:
                iModel->texture(aAsset.index).set_name(aName);
                break;
            }
            end_change(false);
            update_material_slots();
        }
        void duplicate_asset(asset_ref const& aAsset)
        {
            if (aAsset.inProject)
                return;
            begin_change();
            auto const copy_name = [&](auto const& aName)
            {
                return unique_asset_name(aAsset.kind, (aName ? aName->to_std_string() : std::string{ "asset" }) + " copy");
            };
            switch (aAsset.kind)
            {
            case asset_kind::Material:
                {
                    auto copy = iModel->material(aAsset.index);
                    copy.set_name(copy_name(copy.name()));
                    iModel->add(copy);
                }
                break;
            case asset_kind::Mesh:
                {
                    auto copy = iModel->mesh(aAsset.index);
                    copy.set_name(copy_name(copy.name()));
                    iModel->add(copy);
                }
                break;
            case asset_kind::Texture:
                {
                    auto copy = iModel->texture(aAsset.index);
                    copy.set_name(copy_name(copy.name()));
                    iModel->add(copy);
                }
                break;
            }
            end_change(false);
            update_material_slots();
        }
        // (only if nothing uses it (else why not))
        bool delete_asset(asset_ref const& aAsset, std::string& aWhy)
        {
            if (aAsset.inProject)
                return false;
            auto const name_of = [](auto const& aThing, std::string const& aKind, std::size_t aIndex)
            {
                return aThing.name() ? aThing.name()->to_std_string() : aKind + " " + std::to_string(aIndex);
            };
            switch (aAsset.kind)
            {
            case asset_kind::Material:
                for (scene_graph::index m = 0u; m < iModel->mesh_count(); ++m)
                    for (std::uint32_t p = 0u; p < iModel->mesh(m).primitive_count(); ++p)
                        if (iModel->mesh(m).primitive(p).material() == aAsset.index)
                            return aWhy = "it is used by the mesh " + name_of(iModel->mesh(m), "mesh", m), false;
                break;
            case asset_kind::Mesh:
                for (node_index n = 0u; n < iModel->node_count(); ++n)
                    if (iModel->node(n).has_mesh() && iModel->node(n).mesh() == aAsset.index)
                        return aWhy = "it is used by the node " + name_of(iModel->node(n), "node", n), false;
                break;
            case asset_kind::Texture:
                for (scene_graph::index m = 0u; m < iModel->material_count(); ++m)
                {
                    auto const& material = iModel->material(m);
                    for (auto const* reference : { static_cast<scene_graph::i_texture_reference const*>(&material.pbr_metallic_roughness().base_color_texture()),
                        static_cast<scene_graph::i_texture_reference const*>(&material.pbr_metallic_roughness().metallic_roughness_texture()) })
                        if (reference->has_texture() && reference->texture() == aAsset.index)
                            return aWhy = "it is used by the material " + name_of(material, "material", m), false;
                    if ((material.normal_texture().has_texture() && material.normal_texture().texture() == aAsset.index) ||
                        (material.occlusion_texture().has_texture() && material.occlusion_texture().texture() == aAsset.index) ||
                        (material.emissive_texture().has_texture() && material.emissive_texture().texture() == aAsset.index))
                        return aWhy = "it is used by the material " + name_of(material, "material", m), false;
                }
                break;
            }
            iModeling.set_checked(false);
            begin_change();
            if (aAsset.kind == asset_kind::Material)
                iModel->remove_material(aAsset.index);
            else if (aAsset.kind == asset_kind::Mesh)
                iModel->remove_mesh(aAsset.index);
            else
                iModel->remove_texture(aAsset.index);
            end_change(true);
            iViewport.rebuild();
            update_material_slots();
            return true;
        }
        // a mesh edited (modeling mode) on the first node that has it (selected)
        void edit_mesh(scene_graph::index aMesh)
        {
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (iModel->node(n).has_mesh() && iModel->node(n).mesh() == aMesh)
                {
                    iModeling.set_checked(false);
                    select(n);
                    iModeling.set_checked(true);
                    return;
                }
            status_bar().set_message(string{ "No node has that mesh: drag it into the scene first" });
        }
        // (the mesh editor: a scene editor opened on a model file, modeling its first node with a mesh)
        void model_first_mesh()
        {
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (iModel->node(n).has_mesh())
                {
                    select(n);
                    iModeling.set_checked(true);
                    return;
                }
        }
    private:
        std::string unique_asset_name(asset_kind aKind, std::string const& aBase) const
        {
            auto const taken = [&](std::string const& aName)
            {
                auto const count = aKind == asset_kind::Material ? iModel->material_count() : aKind == asset_kind::Mesh ? iModel->mesh_count() : iModel->texture_count();
                for (scene_graph::index i = 0u; i < count; ++i)
                {
                    auto const& name = aKind == asset_kind::Material ? iModel->material(i).name() : aKind == asset_kind::Mesh ? iModel->mesh(i).name() : iModel->texture(i).name();
                    if (name && name->to_std_string() == aName)
                        return true;
                }
                return false;
            };
            if (!taken(aBase))
                return aBase;
            for (std::size_t n = 2u;; ++n)
                if (!taken(aBase + " " + std::to_string(n)))
                    return aBase + " " + std::to_string(n);
        }
        // (where a drop puts something: on a surface, else on the ground)
        vec3 drop_position(point const& aPosition) const
        {
            if (auto const surface = pick_surface(aPosition, {}))
                return surface->first;
            if (auto const ray = iViewport.ray(aPosition))
                if (std::abs(ray->second.y) > 1e-9)
                {
                    auto const t = -ray->first.y / ray->second.y;
                    if (t > 0.0 && t < 10000.0)
                        return ray->first + ray->second * t;
                }
            return new_node_position();
        }
        // (the node and element (primitive) under the mouse)
        std::optional<std::pair<node_index, std::uint32_t>> pick_element(point const& aPosition) const
        {
            auto const picked = pick(aPosition);
            if (!picked || !iModel->node(*picked).has_mesh())
                return {};
            auto const world = world_of(*picked);
            auto const ray = iViewport.ray(aPosition);
            auto const inverse = world ? scene_editing::inverse(*world) : std::nullopt;
            if (!ray || !inverse)
                return std::make_pair(*picked, 0u);
            auto const origin = scene_editing::transform_point(*inverse, ray->first);
            auto const direction = scene_editing::transform_direction(*inverse, ray->second);
            auto const& mesh = iModel->mesh(iModel->node(*picked).mesh());
            std::optional<scalar> nearest;
            std::uint32_t element = 0u;
            for (std::uint32_t p = 0u; p < mesh.primitive_count(); ++p)
            {
                game::mesh m;
                if (!scene_graph::to_ecs_mesh(*iModel, mesh.primitive(p), m))
                    continue;
                for (auto const& face : m.faces)
                {
                    if (face[0] >= m.vertices.size() || face[1] >= m.vertices.size() || face[2] >= m.vertices.size())
                        continue;
                    vec3 const a = m.vertices[face[0]].as<scalar>();
                    auto const e1 = m.vertices[face[1]].as<scalar>() - a;
                    auto const e2 = m.vertices[face[2]].as<scalar>() - a;
                    auto const pv = direction.cross(e2);
                    auto const det = e1.dot(pv);
                    if (std::abs(det) < 1e-12)
                        continue;
                    auto const sv = origin - a;
                    auto const u = sv.dot(pv) / det;
                    auto const qv = sv.cross(e1);
                    auto const v = direction.dot(qv) / det;
                    auto const t = e2.dot(qv) / det;
                    if (u >= 0.0 && v >= 0.0 && u + v <= 1.0 && t > 0.0 && (!nearest || t < *nearest))
                    {
                        nearest = t;
                        element = p;
                    }
                }
            }
            return std::make_pair(*picked, element);
        }
        bool can_drop_asset(asset_ref const& aAsset, point const& aPosition) const
        {
            if (aAsset.kind == asset_kind::Mesh)
                return true;
            return pick_element(aPosition).has_value() || (iModelingState && iModelingState->any_face_selected());
        }
        // A dropped asset: a mesh a new node (a project's model file referred to: see add_models) where it was dropped; a material 
        // given to the element dropped on (modeling, with faces selected: to them); a texture made the base colour of that element's
        // material. A project's file is brought into the scene first (a material's file's material and its textures; an image file 
        // embedded).
        void drop_asset(asset_ref const& aAsset, point const& aPosition)
        {
            auto const target = pick_element(aPosition);
            auto const revision = iModel->revision();
            begin_change();
            bool structural = false;
            try
            {
                if (aAsset.kind == asset_kind::Mesh)
                {
                    auto const at = drop_position(aPosition);
                    node_index n;
                    if (aAsset.inProject)
                    {
                        std::filesystem::path const file{ aAsset.path };
                        std::error_code ec;
                        auto const relative = std::filesystem::relative(file, folder(), ec);
                        auto const uri = (ec || relative.empty() ? file : relative).generic_string();
                        n = iModel->add_node(unique_name(file.stem().string()), at, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, new_node_parent());
                        iModel->node(n).set_extensions(scene_template_detail::components("\"model\":{\"uri\":" + game::to_json_string(uri) + "}"));
                        iModel->node(n).set_extensions(string{ game::with_scene_component(iModel->node(n).extensions().to_std_string(), "collider", true) });
                    }
                    else
                    {
                        auto const& mesh = iModel->mesh(aAsset.index);
                        n = iModel->add_node(unique_name(mesh.name() ? mesh.name()->to_std_string() : std::string{ "mesh" }), at, vec4{ 0.0, 0.0, 0.0, 1.0 }, 
                            vec3{ 1.0, 1.0, 1.0 }, new_node_parent(), aAsset.index);
                        // (its base on the surface)
                        if (auto const bounds = scene_editing::mesh_bounds(*iModel, aAsset.index))
                        {
                            auto trs = scene_editing::node_trs(iModel->node(n));
                            trs.translation.y -= bounds->first.y;
                            iModel->node(n).set_trs(trs);
                        }
                    }
                    attach_root(n);
                    end_nodes_added(revision, { n });
                    select(n);
                    return;
                }
                scene_graph::index index = aAsset.index;
                if (aAsset.inProject)
                {
                    if (aAsset.kind == asset_kind::Material)
                    {
                        neogfx::file::gltf file{ aAsset.path };
                        auto const before = iModel->material_count();
                        iModel->append(scene_graph::scene_graph_model{ file.model() });
                        if (iModel->material_count() == before)
                            throw std::runtime_error{ "the file has no material" };
                        index = before;
                    }
                    else
                    {
                        std::ifstream input{ aAsset.path, std::ios::binary };
                        std::vector<char> data{ std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{} };
                        auto const extension = std::filesystem::path{ aAsset.path }.extension().string();
                        auto const mime = extension == ".jpg" || extension == ".jpeg" || extension == ".JPG" ? "image/jpeg" : "image/png";
                        auto const image = iModel->add_image(data.data(), data.size(), mime, std::filesystem::path{ aAsset.path }.stem().string());
                        index = iModel->add_texture(image, {}, std::filesystem::path{ aAsset.path }.stem().string());
                    }
                    structural = true;
                }
                // (the faces being modelled, if some are selected and it is a material)
                if (aAsset.kind == asset_kind::Material && iModelingState && iModelingState->any_face_selected())
                {
                    auto& m = *iModelingState;
                    auto& poly = m.mesh();
                    std::optional<std::uint32_t> element;
                    for (std::uint32_t e = 0u; e < poly.elements.size(); ++e)
                        if (poly.elements[e].material == index)
                            element = e;
                    if (!element)
                    {
                        element = static_cast<std::uint32_t>(poly.elements.size());
                        poly.elements.push_back(me::element_info{ index });
                    }
                    me::assign_element(poly, m.selected_faces(), *element);
                    me::regroup_coplanar(poly, m.selected_faces());
                    m.store(*iModel);
                    end_change(true);
                    modeling_geometry_changed();
                    update_material_slots();
                    return;
                }
                if (!target)
                {
                    end_change(structural);
                    return;
                }
                auto& mesh = iModel->mesh(iModel->node(target->first).mesh());
                if (target->second >= mesh.primitives().size())
                {
                    end_change(structural);
                    return;
                }
                auto& primitive = mesh.primitives()[target->second];
                if (aAsset.kind == asset_kind::Material)
                    primitive.set_material(index);
                else
                {
                    if (!primitive.has_material())
                        primitive.set_material(iModel->add_material(color::White));
                    iModel->material(primitive.material()).pbr_metallic_roughness().base_color_texture().set_texture(index);
                }
                iModel->touch();
                end_change(true);
                iViewport.rebuild();
                select(target->first);
                update_material_slots();
            }
            catch (std::exception const& e)
            {
                end_change(structural);
                status_bar().set_message(string{ std::string{ "Drop: " } + e.what() });
            }
        }
    public:

        std::optional<node_index> const& selection() const
        {
            return iSelection;
        }
        void select(std::optional<node_index> const& aNode)
        {
            if (aNode && *aNode >= iModel->node_count())
                return;
            select(aNode, aNode ? std::vector<node_index>{ *aNode } : std::vector<node_index>{}, true);
        }
        // several (aPrimary: the inspector's; aUpdateHierarchy: false when selected in the hierarchy)
        void select(std::optional<node_index> aPrimary, std::vector<node_index> aSelected, bool aUpdateHierarchy)
        {
            std::erase_if(aSelected, [&](node_index n) { return n >= iModel->node_count(); });
            if (aPrimary && *aPrimary >= iModel->node_count())
                aPrimary = std::nullopt;
            if (aPrimary && std::find(aSelected.begin(), aSelected.end(), *aPrimary) == aSelected.end())
                aSelected.push_back(*aPrimary);
            if (!aPrimary && !aSelected.empty())
                aPrimary = aSelected.back();
            iSelection = aPrimary;
            iSelected = std::move(aSelected);
            update_inspector();
            if (aUpdateHierarchy)
                update_hierarchy_selection();
            update_selection_info();
            update_actions();
            iViewport.update();
        }
        bool selected(node_index aNode) const
        {
            return std::find(iSelected.begin(), iSelected.end(), aNode) != iSelected.end();
        }
        // the selection without the nodes whose ancestors are selected (they move with them)
        std::vector<node_index> selection_roots() const
        {
            std::vector<node_index> result;
            for (auto n : iSelected)
                if (std::none_of(iSelected.begin(), iSelected.end(), [&](node_index other) { return other != n && is_self_or_descendant(n, other); }))
                    result.push_back(n);
            return result;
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
                iPanels = editor_panels::locate(iElement.project());
                save_camera();
                return true;
            }
            catch (std::exception const& e)
            {
                service<i_surface_manager>().display_error_message("Save Scene"_t, string{ e.what() });
                iElement.project().set_dirty(); // (still not saved)
                return false;
            }
        }
        // a new node at aBase (its base's centre), else the focus of the view (on the ground in front of the camera), made the selection
        node_index add_brush(scene_template_detail::brush_shape aShape = scene_template_detail::brush_shape::Box, std::optional<vec3> const& aBase = {})
        {
            auto const revision = iModel->revision();
            begin_change();
            auto const& shape = scene_template_detail::brush_shape_of(aShape);
            auto const at = aBase ? *aBase : new_node_position();
            auto const size = shape.size;
            auto const n = iModel->add_node(unique_name(aShape == scene_template_detail::brush_shape::Box ? std::string{ "brush" } : std::string{ shape.name }),
                vec3{ at.x, at.y + size.y / 2.0, at.z }, vec4{ 0.0, 0.0, 0.0, 1.0 }, size,
                new_node_parent(), scene_template_detail::brush_mesh(*iModel, aShape, color{ 160, 160, 160 }));
            iModel->node(n).set_extensions(scene_template_detail::components(scene_template_detail::brush_collider(aShape)));
            attach_root(n);
            end_nodes_added(revision, { n });
            select(n);
            return n;
        }
        // paint mode (the Paint button): the selection becomes the paintbrush (see start_painting); a drag over surfaces paints copies
        // of it there (see paint_at), one change a stroke
        bool paint_mode() const
        {
            return iPaint.is_checked();
        }
        // (the selection made the paintbrush (by name: kept as nodes are renumbered); with none, paint mode left)
        void start_painting()
        {
            if (!iSelection)
            {
                iPaint.set_checked(false);
                status_bar().set_message("Select what to paint with, then Paint"_t);
                return;
            }
            iAddBrush.set_checked(false);
            iPaintbrush.clear();
            auto const name_of = [&](node_index aNode)
            {
                auto const& name = iModel->node(aNode).name();
                return name.has_value() ? name.value().to_std_string() : "#" + std::to_string(aNode);
            };
            iPaintbrush.push_back(name_of(*iSelection));
            for (auto n : selection_roots())
                if (n != *iSelection)
                    iPaintbrush.push_back(name_of(n));
            status_bar().set_message(string{ "Painting with " + iPaintbrush[0] });
            iPaintbrushName.set_text(string{ "Paintbrush: " + iPaintbrush[0] });
            iViewport.update();
        }
        std::optional<node_index> node_named(std::string const& aName) const
        {
            if (!aName.empty() && aName[0] == '#')
            {
                auto const n = static_cast<node_index>(std::stoul(aName.substr(1)));
                return n < iModel->node_count() ? std::optional<node_index>{ n } : std::nullopt;
            }
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (iModel->node(n).name().has_value() && iModel->node(n).name().value().to_std_string() == aName)
                    return n;
            return {};
        }
        // (a stroke begun (aErase: erasing): the paintbrush found, and the copies' spacing: its footprint (its width or depth, the 
        // greater), as many as the Spacing setting)
        void begin_stroke(bool aErase)
        {
            iStroke = std::nullopt;
            paint_stroke stroke;
            stroke.erase = aErase;
            for (auto const& name : iPaintbrush)
                if (auto const n = node_named(name))
                    stroke.brush.push_back(*n);
            if (stroke.brush.empty())
            {
                status_bar().set_message("The paintbrush has gone: select what to paint with, then Paint"_t);
                iPaint.set_checked(false);
                return;
            }
            stroke.primary = stroke.brush[0];
            select(stroke.primary, stroke.brush, true);
            if (auto const bounds = selection_bounds())
                stroke.spacing = std::max({ bounds->second.x - bounds->first.x, bounds->second.z - bounds->first.z, 0.1 }) * iPaintSpacing.value();
            iStroke = stroke;
        }
        // (the component (in its glTF extras) of a copy painted with the paintbrush: see paint_at and erase_at)
        std::string painted_with() const
        {
            return iPaintbrush.empty() ? std::string{} : "painted_with:" + iPaintbrush[0];
        }
        // (a copy of the paintbrush painted where the mouse is over a surface (not the paintbrush, nor this stroke's copies), unless
        // too near another of the stroke's (see begin_stroke): its base on the surface, upright (or aligned to the surface), turned 
        // about its up at random and scaled at random (as the settings say), marked as painted with the paintbrush; erasing, see 
        // erase_at)
        void paint_at(point const& aPosition)
        {
            if (!iStroke)
                return;
            auto& stroke = *iStroke;
            if (stroke.erase)
            {
                erase_at(aPosition);
                return;
            }
            auto excluded = stroke.brush;
            excluded.insert(excluded.end(), stroke.copies.begin(), stroke.copies.end());
            auto const surface = pick_surface(aPosition, excluded);
            if (!surface)
                return;
            auto const hit = surface->first;
            if (std::any_of(stroke.at.begin(), stroke.at.end(), [&](vec3 const& aAt) { return (aAt - hit).magnitude() < stroke.spacing; }))
                return;
            if (!stroke.changed)
            {
                begin_change();
                stroke.changed = true;
            }
            select(stroke.primary, stroke.brush, true);
            duplicate(false);
            if (!iSelection)
                return;
            // (turned, aligned and scaled about its base's centre, which is put on the surface)
            auto const bounds = selection_bounds();
            if (!bounds)
                return;
            vec3 const pivot{ (bounds->first.x + bounds->second.x) / 2.0, bounds->first.y, (bounds->first.z + bounds->second.z) / 2.0 };
            vec3 const up{ 0.0, 1.0, 0.0 };
            auto const yaw = iPaintTurn.is_checked() ? std::uniform_real_distribution<scalar>{ 0.0, 2.0 * std::numbers::pi }(iPaintRandom) : 0.0;
            vec4 tilt{ 0.0, 0.0, 0.0, 1.0 };
            if (iPaintAlign.is_checked())
            {
                auto const cosine = std::clamp(up.dot(surface->second), -1.0, 1.0);
                if (cosine < -0.9999)
                    tilt = scene_graph::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, std::numbers::pi);
                else if (cosine < 0.9999)
                    tilt = scene_graph::scene_graph_3d::axis_angle(up.cross(surface->second).normalized(), std::acos(cosine));
            }
            auto const turn = scene_graph::scene_graph_3d::multiply(tilt, scene_graph::scene_graph_3d::axis_angle(up, yaw));
            auto const least = std::min(iPaintScaleLeast.value(), iPaintScaleMost.value());
            auto const most = std::max(iPaintScaleLeast.value(), iPaintScaleMost.value());
            auto const scale = most > least ? std::uniform_real_distribution<scalar>{ least, most }(iPaintRandom) : least;
            auto const roots = selection_roots();
            auto const tag = painted_with();
            for (auto n : roots)
            {
                auto const world = world_of(n);
                if (!world)
                    continue;
                auto const position = hit + scene_editing::rotate(turn, (scene_editing::translation_of(*world) - pivot) * scale);
                auto const parent = parent_of(n);
                auto const parentWorld = parent ? world_of(*parent) : std::nullopt;
                auto const inverseParent = parentWorld ? scene_editing::inverse(*parentWorld) : std::nullopt;
                auto trs = scene_editing::node_trs(iModel->node(n));
                trs.translation = inverseParent ? scene_editing::transform_point(*inverseParent, position) : position;
                trs.rotation = scene_graph::scene_graph_3d::multiply(turn, trs.rotation);
                trs.scale = trs.scale * scale;
                iModel->node(n).set_trs(trs);
                iModel->node(n).set_extras(string{ game::with_scene_component(iModel->node(n).extras().to_std_string(), tag, true) });
            }
            stroke.at.push_back(hit);
            stroke.copies.insert(stroke.copies.end(), roots.begin(), roots.end());
            update_display(false);
            iViewport.update();
        }
        // (Shift+drag: the copies painted with the paintbrush (see painted_with) whose bases are near where the mouse is over a surface
        // (within half the spacing, across) erased)
        void erase_at(point const& aPosition)
        {
            auto& stroke = *iStroke;
            auto const surface = pick_surface(aPosition, stroke.brush);
            if (!surface)
                return;
            auto const tag = painted_with();
            auto const radius = std::max(stroke.spacing / 2.0, 0.25);
            std::vector<node_index> erased;
            for (node_index n = 0u; n < iModel->node_count(); ++n)
            {
                auto const extras = iModel->node(n).extras().to_std_string();
                if (game::with_scene_component(extras, tag, false) == extras)
                    continue;
                auto const world = world_of(n);
                if (!world)
                    continue;
                auto const offset = scene_editing::translation_of(*world) - surface->first;
                if (std::sqrt(offset.x * offset.x + offset.z * offset.z) < radius)
                    erased.push_back(n);
            }
            if (erased.empty())
                return;
            if (!stroke.changed)
            {
                begin_change();
                stroke.changed = true;
            }
            select(erased.back(), erased, true);
            remove_selection();
            // (the paintbrush found again: removing renumbers the nodes)
            stroke.brush.clear();
            for (auto const& name : iPaintbrush)
                if (auto const n = node_named(name))
                    stroke.brush.push_back(*n);
            stroke.primary = stroke.brush.empty() ? std::nullopt : std::optional<node_index>{ stroke.brush[0] };
            iViewport.update();
        }
        // (a stroke ended: its copies selected, its change ended)
        void end_stroke()
        {
            auto const stroke = std::move(*iStroke);
            iStroke = std::nullopt;
            if (!stroke.changed)
                return;
            select(stroke.copies.empty() ? std::nullopt : std::optional<node_index>{ stroke.copies.back() }, stroke.copies, true);
            end_change(false);
        }
        // (the triangles of a mesh's primitives, as of the model's geometry)
        std::vector<game::mesh> const& pick_meshes(scene_graph::index aMesh) const
        {
            auto const geometry = std::make_tuple(static_cast<std::size_t>(iModel->mesh_count()), static_cast<std::size_t>(iModel->accessor_count()), 
                iModel->buffer_count() > 0u ? std::as_const(*iModel).buffer(0u).byte_length() : std::size_t{ 0u });
            if (iPickGeometry != geometry)
            {
                iPickMeshes.clear();
                iPickGeometry = geometry;
            }
            auto existing = iPickMeshes.find(aMesh);
            if (existing == iPickMeshes.end())
            {
                std::vector<game::mesh> meshes;
                for (std::uint32_t p = 0u; p < iModel->mesh(aMesh).primitive_count(); ++p)
                {
                    game::mesh m;
                    if (scene_graph::to_ecs_mesh(*iModel, iModel->mesh(aMesh).primitive(p), m))
                        meshes.push_back(std::move(m));
                }
                existing = iPickMeshes.emplace(aMesh, std::move(meshes)).first;
            }
            return existing->second;
        }
        // (where the mouse is over a surface, world, and the surface's normal (towards the view): the nearest of the scene's meshes' 
        // triangles hit (not a hidden node's, nor any of aExcluded's or their descendants'), else of the boxes of the models referred to 
        // (their normal the vertical), else the ground (y 0))
        std::optional<std::pair<vec3, vec3>> pick_surface(point const& aPosition, std::vector<node_index> const& aExcluded) const
        {
            auto const ray = iViewport.ray(aPosition);
            if (!ray)
                return {};
            auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
            auto const excluded = [&](node_index aNode)
            {
                return std::any_of(aExcluded.begin(), aExcluded.end(), [&](node_index aRoot) { return is_self_or_descendant(aNode, aRoot); });
            };
            std::optional<scalar> nearest;
            vec3 normal{ 0.0, 1.0, 0.0 };
            auto const consider = [&](vec3 const& aWorldHit, vec3 const& aNormal)
            {
                auto const distance = (aWorldHit - ray->first).magnitude();
                if (!nearest || distance < *nearest)
                {
                    nearest = distance;
                    normal = aNormal;
                }
            };
            for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
            {
                if (!world[n] || hidden(n) || !iModel->node(n).has_mesh() || iModel->node(n).mesh() >= iModel->mesh_count() || excluded(n))
                    continue;
                auto const bounds = scene_editing::mesh_bounds(*iModel, iModel->node(n).mesh());
                auto const inverse = scene_editing::inverse(*world[n]);
                if (!bounds || !inverse)
                    continue;
                auto const localOrigin = scene_editing::transform_point(*inverse, ray->first);
                auto const localDirection = scene_editing::transform_direction(*inverse, ray->second);
                if (!scene_editing::ray_box(localOrigin, localDirection, bounds->first, bounds->second))
                    continue;
                // (its triangles: Moller-Trumbore, either side)
                for (auto const& mesh : pick_meshes(iModel->node(n).mesh()))
                    for (auto const& face : mesh.faces)
                    {
                        if (face[0] >= mesh.vertices.size() || face[1] >= mesh.vertices.size() || face[2] >= mesh.vertices.size())
                            continue;
                        vec3 const a = mesh.vertices[face[0]].as<scalar>();
                        vec3 const e1 = mesh.vertices[face[1]].as<scalar>() - a;
                        vec3 const e2 = mesh.vertices[face[2]].as<scalar>() - a;
                        auto const p = localDirection.cross(e2);
                        auto const det = e1.dot(p);
                        if (std::abs(det) < 1e-12)
                            continue;
                        auto const s = localOrigin - a;
                        auto const u = s.dot(p) / det;
                        if (u < 0.0 || u > 1.0)
                            continue;
                        auto const q = s.cross(e1);
                        auto const v = localDirection.dot(q) / det;
                        if (v < 0.0 || u + v > 1.0)
                            continue;
                        auto const t = e2.dot(q) / det;
                        if (t > 1e-9)
                        {
                            auto faceNormal = scene_editing::transform_direction(*world[n], e1).cross(scene_editing::transform_direction(*world[n], e2));
                            if (faceNormal.magnitude() > 1e-12)
                                faceNormal = faceNormal.normalized();
                            if (faceNormal.dot(ray->second) > 0.0)
                                faceNormal = -faceNormal;
                            consider(scene_editing::transform_point(*world[n], localOrigin + localDirection * t), faceNormal);
                        }
                    }
            }
            for_each_model_mesh([&](node_index aOwner, mat44 const& aWorld, std::pair<vec3, vec3> const& aBounds)
            {
                if (hidden(aOwner) || excluded(aOwner))
                    return;
                auto const inverse = scene_editing::inverse(aWorld);
                if (!inverse)
                    return;
                auto const localOrigin = scene_editing::transform_point(*inverse, ray->first);
                auto const localDirection = scene_editing::transform_direction(*inverse, ray->second);
                if (auto const t = scene_editing::ray_box(localOrigin, localDirection, aBounds.first, aBounds.second))
                    consider(scene_editing::transform_point(aWorld, localOrigin + localDirection * *t), vec3{ 0.0, 1.0, 0.0 });
            });
            if (nearest)
                return std::make_pair(ray->first + ray->second.normalized() * *nearest, normal);
            if (ray->second.y < -1e-9)
            {
                auto const t = -ray->first.y / ray->second.y;
                if (t > 0.0 && t < 1000.0)
                    return std::make_pair(ray->first + ray->second * t, vec3{ 0.0, 1.0, 0.0 });
            }
            return {};
        }
        // (the modes' toolbar actions: the tools, brush, paint and modeling modes, clone mode and snapping)
        std::array<neogfx::action*, 9> mode_actions()
        {
            return { &iSelectTool, &iMoveTool, &iRotateTool, &iScaleTool, &iAddBrush, &iPaint, &iModeling, &iDuplicate, &iSnap };
        }
        // the modes' toolbar icons' glows: the icons themselves are their own (themable) images at the toolbars' icon size, as the 
        // other buttons' are (so their buttons are the same size and line up when the toolbar wraps); each glow alone (the icon's 
        // size and the glow's margin all round, the icon in the middle, made as the perspectives' icons' glows are), drawn by the 
        // toolbar (before its buttons, so it may reach past the button's image) centred on the button's image while the mode is 
        // active (see animate_glow); made again if the toolbars' icon size (aIconSizeChanged: the toolbar having just sized the 
        // buttons' images to it) changes
        void update_mode_icons(bool aIconSizeChanged = true)
        {
            for (auto* action : mode_actions())
                if (auto* const button = toolbar_button_of(*action))
                {
                    auto& image = button->image_widget();
                    scoped_units su{ image, units::Pixels };
                    auto source = iModeIconSources.find(action);
                    if (source == iModeIconSources.end())
                        source = iModeIconSources.emplace(action, std::make_pair(texture{ action->image() }, size{})).first;
                    if (aIconSizeChanged || source->second.second.cx < 1.0)
                    {
                        if (!image.has_fixed_size())
                            continue;
                        source->second.second = image.fixed_size();
                    }
                    auto const& icon = source->second.first;
                    auto const iconExtents = source->second.second;
                    if (icon.is_empty() || iconExtents.cx < 1.0 || iconExtents.cy < 1.0)
                        continue;
                    auto const radius = glow_radius(image.dpi_scale_factor());
                    auto const margin = std::ceil(blur_filter{ rect{}, radius }.outset());
                    // (each its icon's own colour)
                    auto const glowColor = action == &iAddBrush ? BrushGlowColor : action == &iPaint ? color{ 0xA5, 0xD6, 0xA7 } : 
                        action == &iModeling || action == &iDuplicate ? color{ 0xCE, 0x93, 0xD8 } : action == &iSnap ? color{ 0x80, 0xCB, 0xC4 } : ModeGlowColor;
                    texture glow{ iconExtents + size{ margin * 2.0 }, image.dpi_scale_factor(), texture_sampling::Multisample };
                    {
                        graphics_context gc{ glow };
                        scoped_render_target srt{ gc };
                        rect const all{ point{}, glow.extents() };
                        scoped_filter sf{ gc, blur_filter{ all, radius, gain{ 2.0 } } };
                        sf.front_buffer().draw_texture(rect{ point{ margin, margin }, iconExtents }, icon, glowColor, shader_effect::ColorizeAlpha);
                    }
                    iGlows.insert_or_assign(action, std::make_pair(glow, margin));
                }
            if (!iGlowsDrawn)
            {
                iGlowsDrawn = true;
                iGlowSink += iToolbar.PaintingChildren([this](i_graphics_context& aGc)
                {
                    scoped_units su{ iToolbar, units::Pixels };
                    for (auto* action : mode_actions())
                    {
                        auto const glow = iGlows.find(action);
                        auto* const button = toolbar_button_of(*action);
                        if (!action->is_checked() || glow == iGlows.end() || button == nullptr || !button->effectively_visible())
                            continue;
                        auto const source = iModeIconSources.find(action);
                        if (source == iModeIconSources.end())
                            continue;
                        // (centred on the icon where the button's image draws it (its placement rect: not its client rect's 
                        // centre, which it may be off), the glow (made for the icon at its image's size, its margin all round) 
                        // scaled with it if drawn another size)
                        auto& image = button->image_widget();
                        scoped_units su2{ image, units::Pixels };
                        auto const where = iToolbar.to_client_coordinates(image.to_window_coordinates(image.placement_rect()));
                        auto const& iconExtents = source->second.second;
                        if (where.cx < 1.0 || where.cy < 1.0 || iconExtents.cx < 1.0 || iconExtents.cy < 1.0)
                            continue;
                        auto const margin = glow->second.second;
                        size const extents{ (iconExtents.cx + margin * 2.0) * where.cx / iconExtents.cx, 
                            (iconExtents.cy + margin * 2.0) * where.cy / iconExtents.cy };
                        aGc.draw_texture(rect{ where.center() - point{ extents.cx / 2.0, extents.cy / 2.0 }, extents }, 
                            glow->second.first, color::White.with_alpha(pulse_mode_icons() ? glow_alpha() : 1.0));
                    }
                });
            }
        }
        // (the glow around a mode's icon: its blur's radius, the perspectives' icons' glow's (see main_window_ex::
        // update_perspective_icons): 2.5 dip, whatever the icon's size)
        static scalar glow_radius(scalar aDpiScale)
        {
            return 2.5 * aDpiScale;
        }
        // (an active mode's toolbar icon glowing: its glow at full strength (see update_mode_icons) drawn behind it, with the alpha it is 
        // drawn with rising and falling (see glow_alpha), unless that is turned off (a setting), the timer having the icon drawn again)
        void animate_glow()
        {
            if (!pulse_mode_icons())
                return;
            for (auto* action : mode_actions())
                if (action->is_checked())
                {
                    iToolbar.update();
                    break;
                }
        }
        // (whether the active modes' icons' glows pulse (a setting: on unless turned off))
        bool pulse_mode_icons() const
        {
            return iPulseModeIcons == nullptr || iPulseModeIcons->value<bool>(true);
        }
        // (its icon drawn again, without its glow, as it is no longer active)
        void stop_glow(neogfx::action& aAction)
        {
            if (auto* const button = toolbar_button_of(aAction))
                button->image_widget().update();
        }
        // (the toolbar's button for an action)
        toolbar_button* toolbar_button_of(i_action const& aAction)
        {
            for (std::uint32_t index = 0u; index < iToolbar.button_count(); ++index)
                if (&iToolbar.button(index).action() == &aAction)
                    return &iToolbar.button(index);
            return nullptr;
        }
        // (the glow's alpha now: rising and falling, once a second)
        static double glow_alpha()
        {
            auto const seconds = std::chrono::duration<double>{ std::chrono::steady_clock::now().time_since_epoch() }.count();
            return 0.15 + 0.85 * (0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * std::fmod(seconds, 1.0)));
        }
        // the cursor in brush and paint modes: a paint brush (white, outlined dark, so as to show over any scene), its hotspot the 
        // bristles' tip, made at the view's DPI scale (with its SVG not loaded, the usual cursor)
        std::optional<neogfx::mouse_cursor> brush_cursor()
        {
            auto const dpiScale = iViewport.dpi_scale_factor();
            if (!iBrushCursor || iBrushCursor->second != dpiScale)
            {
                neogfx::image const source{ ":/neogfx/DesignStudio/default_nel/resources/scene_editor/brush_cursor.svg", dpiScale };
                std::optional<neogfx::mouse_cursor> made;
                if (source.cpixels() != nullptr && source.extents().cx >= 1.0 && source.extents().cy >= 1.0)
                {
                    custom_mouse_cursor cursor;
                    cursor.id = custom_mouse_cursor::next_id();
                    cursor.extents = basic_size<std::uint32_t>{ static_cast<std::uint32_t>(source.extents().cx), static_cast<std::uint32_t>(source.extents().cy) };
                    auto const* const bytes = static_cast<std::uint8_t const*>(source.cpixels());
                    cursor.pixels = std::make_shared<std::vector<std::uint8_t> const>(bytes, bytes + std::size_t{ cursor.extents.cx } * cursor.extents.cy * 4u);
                    // (the tip, at (3, 29) of the SVG's 32 x 32)
                    cursor.hotspot = basic_point<std::uint32_t>{ 
                        std::min(cursor.extents.cx - 1u, static_cast<std::uint32_t>(std::round(3.0 * dpiScale))),
                        std::min(cursor.extents.cy - 1u, static_cast<std::uint32_t>(std::round(29.0 * dpiScale))) };
                    cursor.dpiScale = dpiScale;
                    made = cursor;
                }
                iBrushCursor.emplace(made, dpiScale);
            }
            return iBrushCursor->first;
        }
        // brush mode (the Brush button): a click in the view puts a brush (see place_brush)
        bool brush_mode() const
        {
            return iAddBrush.is_checked();
        }
        // (the chosen brush's button checked, its icon glowing and its name bold and glowing)
        void choose_brush(scene_template_detail::brush_shape aShape)
        {
            iBrushShape = aShape;
            for (std::size_t i = 0u; i < iBrushButtons.size(); ++i)
            {
                auto& button = *iBrushButtons[i];
                bool const chosen = scene_template_detail::brush_shapes()[i].shape == aShape;
                button.set_checked(chosen);
                if (i < iBrushIcons.size())
                    button.set_image(chosen ? iBrushIcons[i].second : iBrushIcons[i].first);
                brush_label_look(button, chosen);
            }
        }
        // (a brush's name: bold and glowing if chosen, else not (but with a glow that isn't seen, so that it is the same size: see 
        // size_brush_buttons))
        void brush_label_look(push_button& aButton, bool aChosen)
        {
            auto& text = aButton.label().text_widget();
            text.set_font(optional_font{});
            if (aChosen)
                text.set_font(text.font().with_style(text.font().style() | font_style::Bold));
            text.set_text_format(text_format{ text.text_color(), 
                text_effect{ text_effect_type::Glow, aChosen ? BrushGlowColor : BrushGlowColor.with_alpha(0.0), 4.0_dip } });
        }
        // (the brushes' buttons all one fixed size, so that choosing one doesn't move the others: their names wrapped to the widest 
        // word of any of them (bold, as a chosen one's), with room for two lines (so that every row is as high, a name wrapped or not),
        // the size the largest is when chosen; their icons at the top)
        void size_brush_buttons()
        {
            if (iBrushButtons.empty())
                return;
            auto const& regular = iBrushButtons[0]->label().text_widget().font();
            auto const bold = regular.with_style(regular.style() | font_style::Bold);
            graphics_context gc{ *iBrushButtons[0], graphics_context::type::Unattached };
            dimension longestWord = 0.0;
            for (auto const& shape : scene_template_detail::brush_shapes())
            {
                std::istringstream words{ translate(string{ shape.title }).to_std_string() };
                for (std::string word; words >> word;)
                    longestWord = std::max(longestWord, gc.text_extent(string{ word }, bold).cx);
            }
            text_effect const glow{ text_effect_type::Glow, BrushGlowColor, 4.0_dip };
            dimension const textWidth = std::ceil(longestWord + glow.outset() * 2.0 + 4.0_dip);
            size largest;
            for (auto& button : iBrushButtons)
            {
                button->label().text_widget().set_maximum_size(size{ textWidth, size::max_dimension() });
                button->label().text_widget().set_size_hint(size_hint{ string{ "Wg\nWg" } });
                brush_label_look(*button, true);
                largest = largest.max(button->minimum_size());
            }
            for (auto& button : iBrushButtons)
            {
                button->set_fixed_size(largest.ceil());
                button->layout().set_alignment(alignment::Center | alignment::Top);
            }
        }
        // (a brush's icon, plain and glowing: the same size, the glow's margin around both)
        std::pair<texture, texture> brush_icons(neogfx::image const& aIcon) const
        {
            texture const source{ aIcon };
            auto const dpiScale = dpi_scale_factor();
            size const iconExtents = aIcon.extents() / aIcon.dpi_scale_factor() * dpiScale;
            scalar const glow = 3.0 * dpiScale;
            auto const margin = std::ceil(blur_filter{ rect{}, glow }.outset());
            auto const make = [&](bool aGlow)
            {
                texture result{ iconExtents + size{ margin * 2.0 }, dpiScale, texture_sampling::Multisample };
                graphics_context gc{ result };
                scoped_render_target srt{ gc };
                rect const all{ point{}, result.extents() };
                rect const target{ point{ margin, margin }, iconExtents };
                if (aGlow)
                {
                    scoped_filter sf{ gc, blur_filter{ all, glow, gain{ 2.0 } } };
                    sf.front_buffer().draw_texture(target, source, BrushGlowColor, shader_effect::ColorizeAlpha);
                }
                gc.draw_texture(target, source);
                return result;
            };
            return std::make_pair(make(false), make(true));
        }
        // (brush mode: a brush where the view is clicked, its base on top of what is there (a mesh's bounds), else on the ground, 
        // on the grid)
        void place_brush(point const& aPosition)
        {
            auto const ray = iViewport.ray(aPosition);
            if (!ray)
                return;
            std::optional<vec3> at;
            if (auto const hit = pick_nearest(aPosition, true))
            {
                at = ray->first + ray->second.normalized() * hit->first;
                auto const world = world_of(hit->second);
                auto const& node = iModel->node(hit->second);
                auto const bounds = node.has_mesh() ? scene_editing::mesh_bounds(*iModel, node.mesh()) : std::nullopt;
                if (world && bounds)
                {
                    std::optional<scalar> top;
                    for (int corner = 0; corner < 8; ++corner)
                    {
                        auto const y = scene_editing::transform_point(*world, vec3{ (corner & 1) ? bounds->second.x : bounds->first.x,
                            (corner & 2) ? bounds->second.y : bounds->first.y, (corner & 4) ? bounds->second.z : bounds->first.z }).y;
                        top = top ? std::max(*top, y) : y;
                    }
                    at->y = *top;
                }
            }
            else if (ray->second.y < -1e-9)
            {
                auto const t = -ray->first.y / ray->second.y;
                if (t > 0.0 && t < 1000.0)
                    at = ray->first + ray->second * t;
            }
            if (!at)
                return;
            add_brush(iBrushShape, vec3{ scene_editing::snapped(at->x, grid()), snapping() ? scene_editing::snapped(at->y, grid()) : at->y,
                scene_editing::snapped(at->z, grid()) });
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
        // nodes referring to models (.gltf or .glb files: see game::model_component), chosen in a dialog, side by side at the 
        // focus of the view, made the selection
        void add_models()
        {
            auto const folder = std::filesystem::path{ iPath }.parent_path();
            auto const files = open_file_dialog(*this, file_dialog_spec{ "Add Model", folder.string() + "/", { "*.gltf", "*.glb" }, "Models (glTF)" }, true);
            if (!files || files->empty())
                return;
            // (the models read (see update_display), then the view built)
            opening_progress progress{ progress_parent() };
            begin_change();
            auto at = new_node_position();
            std::vector<node_index> added;
            for (auto const& file : *files)
            {
                // (relative to the scene's file, if it can be)
                std::filesystem::path const path{ file };
                std::error_code ec;
                auto const relative = std::filesystem::relative(path, folder, ec);
                auto const uri = (ec || relative.empty() ? path : relative).generic_string();
                auto const n = iModel->add_node(unique_name(path.stem().string()), at, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, new_node_parent());
                iModel->node(n).set_extensions(scene_template_detail::components("\"model\":{\"uri\":" + game::to_json_string(uri) + "}"));
                attach_root(n);
                added.push_back(n);
                at.x += std::max(grid(), 1.0) * 4.0;
            }
            end_change(true);
            // (solid: by the model's own colliders, if it has them (read by end_change: see update_display), else (as a brush 
            // is) by its meshes, as boxes (see game_scene::level))
            for (auto const n : added)
                if (!model_has_colliders(n))
                    iModel->node(n).set_extensions(string{ game::with_scene_component(iModel->node(n).extensions().to_std_string(), "collider", true) });
            select(added.back(), added, true);
            progress.build(iViewport, 0.3);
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
        // (beside: the copies a grid square (or a metre) along x; else where the originals are)
        void duplicate(bool aBeside = true)
        {
            if (!iSelection)
                return;
            auto const revision = iModel->revision();
            begin_change();
            // (each of the selection's, the primary's copy the primary)
            std::optional<node_index> primary;
            std::vector<node_index> copies;
            for (auto n : selection_roots())
            {
                auto const parent = parent_of(n);
                auto const copy = copy_node(n, parent ? *parent : scene_graph::invalid_index);
                if (!parent)
                    attach_root(copy);
                // (beside it)
                if (aBeside)
                {
                    auto trs = scene_editing::node_trs(iModel->node(copy));
                    trs.translation.x += std::max(grid(), 1.0);
                    iModel->node(copy).set_trs(trs);
                }
                copies.push_back(copy);
                if (is_self_or_descendant(*iSelection, n))
                    primary = copy;
            }
            end_nodes_added(revision, copies);
            select(primary, copies, true);
        }
        void remove_selection()
        {
            if (!iSelection)
                return;
            auto const revision = iModel->revision();
            // (all the nodes removed, as they are numbered now: see end_nodes_removed)
            auto remaining = selection_roots();
            std::vector<node_index> removedAll;
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (std::any_of(remaining.begin(), remaining.end(), [&](node_index aRoot) { return is_self_or_descendant(n, aRoot); }))
                    removedAll.push_back(n);
            begin_change();
            // (one at a time: removing a node (and its descendants) renumbers the nodes after them)
            while (!remaining.empty())
            {
                auto const node = remaining.back();
                remaining.pop_back();
                std::vector<node_index> removed;
                for (node_index n = 0u; n < iModel->node_count(); ++n)
                    if (is_self_or_descendant(n, node))
                        removed.push_back(n);
                iModel->remove_node(node);
                for (auto& n : remaining)
                    n -= static_cast<node_index>(std::count_if(removed.begin(), removed.end(), [&](node_index r) { return r < n; }));
            }
            iSelection = std::nullopt;
            iSelected.clear();
            end_nodes_removed(revision, removedAll);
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
        // the scene as last saved (its file), as a change (so it can be undone)
        void revert()
        {
            if (!iModified || !std::filesystem::exists(iPath))
                return;
            try
            {
                neogfx::file::gltf file{ iPath };
                scene_graph::scene_graph_3d saved{ scene_graph::scene_graph_model{ file.model() } };
                for (auto const& warning : file.warnings())
                    status_bar().set_message(string{ warning });
                if (saved.active_scene() == scene_graph::invalid_index)
                    saved.add_scene("scene", {});
                iUndo_.push_back(*iModel);
                if (iUndo_.size() > MaxUndo)
                    iUndo_.erase(iUndo_.begin());
                iRedo_.clear();
                *iModel = std::move(saved);
                restored();
                // (as saved: not changed)
                iModified = false;
                update_title();
                status_bar().set_message(string{ "Reverted to " + iPath });
            }
            catch (std::exception const& e)
            {
                service<i_surface_manager>().display_error_message("Revert Scene"_t, string{ e.what() });
            }
        }
        void frame_selection()
        {
            if (auto const bounds = selection_bounds())
                iViewport.frame((bounds->first + bounds->second) / 2.0, std::max((bounds->second - bounds->first).magnitude() / 2.0, 1.0));
        }
        // the selection's (else the scene's) bounds, world
        std::optional<std::pair<vec3, vec3>> selection_bounds() const
        {
            std::optional<std::pair<vec3, vec3>> bounds;
            for_each_selection_point([&](vec3 const& aPoint)
            {
                if (!bounds)
                    bounds.emplace(aPoint, aPoint);
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    bounds->first[a] = std::min(bounds->first[a], aPoint[a]);
                    bounds->second[a] = std::max(bounds->second[a], aPoint[a]);
                }
            });
            return bounds;
        }
        // the selection's (else the scene's) extent along a (world) direction: its points' least and greatest distances along it
        std::optional<std::pair<scalar, scalar>> selection_span(vec3 const& aDirection) const
        {
            std::optional<std::pair<scalar, scalar>> span;
            for_each_selection_point([&](vec3 const& aPoint)
            {
                auto const distance = aPoint.dot(aDirection);
                if (!span)
                    span.emplace(distance, distance);
                span->first = std::min(span->first, distance);
                span->second = std::max(span->second, distance);
            });
            return span;
        }
        // (the selection's (else the scene's) points, world: its meshes' (and the models' it refers to) bounds' corners, else its 
        // nodes' positions)
        void for_each_selection_point(std::function<void(vec3 const&)> const& include) const
        {
            auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
            for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
            {
                if (!world[n] || (!iSelected.empty() &&
                    std::none_of(iSelected.begin(), iSelected.end(), [&](node_index s) { return is_self_or_descendant(n, s); })))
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
            // (the models referred to)
            for_each_model_mesh([&](node_index aOwner, mat44 const& aWorld, std::pair<vec3, vec3> const& aBounds)
            {
                if (!iSelected.empty() && std::none_of(iSelected.begin(), iSelected.end(), [&](node_index s) { return is_self_or_descendant(aOwner, s); }))
                    return;
                for (int corner = 0; corner < 8; ++corner)
                    include(scene_editing::transform_point(aWorld, vec3{ (corner & 1) ? aBounds.second.x : aBounds.first.x,
                        (corner & 2) ? aBounds.second.y : aBounds.first.y, (corner & 4) ? aBounds.second.z : aBounds.first.z }));
            });
        }
    private:
        // the scene's file, else a new scene (empty: the New Scene command writes its template first)
        void load()
        {
            // (its file read and the scene set up (the editor isn't drawable until it is), then its view built)
            std::optional<opening_progress> progress;
            std::shared_ptr<scene_graph::scene_graph_3d> model;
            if (std::filesystem::exists(iPath))
            {
                progress.emplace(progress_parent());
                try
                {
                    neogfx::file::gltf file{ iPath };
                    model = std::make_shared<scene_graph::scene_graph_3d>(scene_graph::scene_graph_model{ file.model() });
                    for (auto const& warning : file.warnings())
                        status_bar().set_message(string{ warning });
                }
                catch (std::exception const& e)
                {
                    progress = std::nullopt;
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
            iDisplay = nullptr;
            update_display(true);
            iViewport.set_lighting(true);
            apply_editor_component();
            restore_camera();
            apply_perspective();
            rebuild_hierarchy();
            select(std::nullopt);
            update_title();
            if (progress)
                progress->build(iViewport, 0.3);
        }
        // (the window a progress bar (see opening_progress) is shown over: the one the editor is in, if it is in one)
        i_window& progress_parent()
        {
            return has_parent_window() ? parent_window() : static_cast<i_window&>(*this);
        }
        void save_panel_widths()
        {
            if (scene_editor_ide())
                return;
            editor_panels::save(iPanels, "scene", { iHierarchy.extents().cx, iViewport.extents().cx, iInspector.extents().cx });
        }
        // the camera, as it was when this scene's editor was last closed (for each scene, kept as the panes' widths are), in place
        // of the scene's editor component's
        std::string camera_key() const
        {
            return editor_panels::key("scene-camera", iPath);
        }
        // (the camera in a perspective: see apply_perspective)
        std::string camera_key(std::string const& aPerspective) const
        {
            return editor_panels::key("scene-camera-" + aPerspective, iPath);
        }
        void save_camera()
        {
            editor_panels::save(iPanels, camera_key(), iViewport.camera_state(), false);
            if (!iCameraPerspective.empty())
                editor_panels::save(iPanels, camera_key(iCameraPerspective), iViewport.camera_state(), false);
        }
        // the camera mode button: showing the camera's mode
        void update_camera_mode()
        {
            // (walk as fly, chase as orbit)
            auto const mode = iViewport.mode();
            auto const perspective = perspective_mode().value_or(scene_viewport::camera_mode::Orbit);
            auto const player = [](scene_viewport::camera_mode aMode) { return aMode == scene_viewport::camera_mode::Walk || aMode == scene_viewport::camera_mode::Chase; };
            iResetPlayer.enable(player(mode) || player(perspective));
            bool const fly = mode == scene_viewport::camera_mode::Fly || mode == scene_viewport::camera_mode::Walk;
            iCameraMode.set_image(string{ fly ? 
                ":/neogfx/DesignStudio/default_nel/resources/scene_editor/fly.svg" : 
                ":/neogfx/DesignStudio/default_nel/resources/scene_editor/orbit.svg" });
            iCameraMode.set_text(mode == scene_viewport::camera_mode::Walk ? "1PV"_t : mode == scene_viewport::camera_mode::Chase ? "3PV"_t : 
                mode == scene_viewport::camera_mode::Isometric ? "Isometric"_t : fly ? "Fly"_t : "Orbit"_t);
            iCameraMode.set_tool_tip_text(mode == scene_viewport::camera_mode::Walk ? "First person view camera (click to fly)"_t : 
                mode == scene_viewport::camera_mode::Chase ? "Third person view camera (click to fly)"_t : 
                mode == scene_viewport::camera_mode::Isometric ? "Isometric camera (Q/E: turn the view; click to fly)"_t : 
                fly ? (perspective == scene_viewport::camera_mode::Walk ? "Fly camera (click for first person view)"_t :
                    perspective == scene_viewport::camera_mode::Chase ? "Fly camera (click for third person view)"_t :
                    perspective == scene_viewport::camera_mode::Isometric ? "Fly camera (click for isometric)"_t : "Fly camera (click to orbit)"_t) :
                "Orbit camera (click to fly)"_t);
        }
        // the camera mode of the IDE's perspective (see apply_perspective), if it has one
        std::optional<scene_viewport::camera_mode> perspective_mode() const
        {
            if (iCameraPerspective == "3D_FPS_game")
                return scene_viewport::camera_mode::Walk;
            if (iCameraPerspective == "3D_top_down_game")
                return scene_viewport::camera_mode::Chase;
            if (iCameraPerspective == "2.5D_game")
                return scene_viewport::camera_mode::Isometric;
            if (iCameraPerspective == "3D_game")
                return scene_viewport::camera_mode::Orbit;
            return {};
        }
        // the IDE's perspective: 3D 1PV Game: the camera in first person view (walk); 3D 3PV Game: in third person view (chase);
        // 2.5D Game: isometric; 3D Game: orbit (the default)
        // (the camera is remembered for each perspective (for each scene, between sessions): as it was when the perspective was last 
        // left, else as the perspective's mode puts it)
        void apply_perspective()
        {
            auto const ide = scene_editor_ide();
            if (!ide)
                return;
            auto const perspective = ide->perspective().to_std_string();
            if (perspective == iCameraPerspective)
                return;
            if (!iCameraPerspective.empty())
                editor_panels::save(iPanels, camera_key(iCameraPerspective), iViewport.camera_state(), false);
            iCameraPerspective = perspective;
            auto const mode = perspective_mode();
            // (as it was left; unless in another mode than the perspective's, flying aside (e.g. orbiting in 3PV, as the camera button 
            // once allowed): then the perspective's, the player reset)
            if (iViewport.set_camera_state(editor_panels::load(iPanels, camera_key(perspective))) && 
                (!mode || iViewport.mode() == *mode || iViewport.mode() == scene_viewport::camera_mode::Fly))
            {
                update_camera_mode();
                return;
            }
            if (!mode)
            {
                update_camera_mode();
                return;
            }
            iViewport.set_mode(*mode);
            update_camera_mode();
            // (1PV and 3PV, the first time: the player on the ground (see reset_player))
            reset_player();
        }
        void restore_camera()
        {
            if (iViewport.set_camera_state(editor_panels::load(iPanels, camera_key())))
                update_camera_mode();
        }
        // 1PV and 3PV: the player put back where it starts: at the scene's first spawn point (on what is below it), facing its way, 
        // else on the ground where the view is looking
        void reset_player()
        {
            // (from another camera (e.g. flying): the perspective's, if 1PV or 3PV)
            auto const mode = iViewport.mode();
            if (mode != scene_viewport::camera_mode::Walk && mode != scene_viewport::camera_mode::Chase)
            {
                auto const perspective = perspective_mode();
                if (perspective != scene_viewport::camera_mode::Walk && perspective != scene_viewport::camera_mode::Chase)
                    return;
                iViewport.set_mode(*perspective);
                update_camera_mode();
            }
            for (node_index n : game::nodes_with_scene_component(*iModel, "spawn_point"))
            {
                auto const world = world_of(n);
                if (!world)
                    continue;
                auto const forward = scene_editing::transform_direction(*world, vec3{ 0.0, 0.0, -1.0 });
                iViewport.place_player(scene_editing::translation_of(*world), std::atan2(-forward.x, -forward.z));
                return;
            }
            auto const focus = iViewport.focus();
            iViewport.place_player(vec3{ focus.x, 0.0, focus.z });
        }
        // the scene's "editor" component (on its first root node)
        std::optional<game::scene_component> editor_component() const
        {
            if (!iModel || iModel->scene_count() == 0u)
                return {};
            auto const& scene = iModel->scene(iModel->active_scene());
            if (!scene.nodes().empty() && scene.nodes()[0] < iModel->node_count())
                return game::find_scene_component(iModel->node(scene.nodes()[0]), "editor");
            return {};
        }
        // the grid's size: the scene's (its "editor" component's "grid" (metres)), if it has one, else the default (a setting)
        void update_grid()
        {
            iSceneGrid = std::nullopt;
            if (auto const editor = editor_component())
                if (auto const sceneGrid = editor->number("grid", std::numeric_limits<double>::quiet_NaN()); std::isfinite(sceneGrid) && sceneGrid > 0.0)
                    iSceneGrid = sceneGrid;
            iGrid = iSceneGrid ? *iSceneGrid : iGridSize != nullptr ? iGridSize->value<double>(true) : 1.0;
            iViewport.set_grid(grid());
            iViewport.update();
        }
        // the cascaded shadows' spacing (see scene_graph_canvas::shadow_cascade_uniformity): the scene's (its "editor" component's 
        // "shadow_cascade_uniformity", 0 (logarithmic) to 1 (uniform)), if it has one, else 0.5 (for a camera looking at a scene 
        // from a distance; a scene kilometres across may want less, its nearest shadows being coarser the more)
        void update_shadows()
        {
            scalar uniformity = 0.5;
            if (auto const editor = editor_component())
                if (auto const sceneUniformity = editor->number("shadow_cascade_uniformity", std::numeric_limits<double>::quiet_NaN()); std::isfinite(sceneUniformity))
                    uniformity = std::clamp(sceneUniformity, 0.0, 1.0);
            iViewport.set_shadow_cascade_uniformity(uniformity);
        }
        // the shadows button: showing the shadows' algorithm (or off) and what a click changes them to
        void update_shadows_button()
        {
            auto const algorithm = iViewport.shadow_algorithm();
            bool const on = iViewport.shadows();
            iShadows.set_image(string{ !on ? ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_off.svg" :
                algorithm == game::scene_shadow_algorithm::Cascaded ? ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_cascaded.svg" :
                algorithm == game::scene_shadow_algorithm::Camera ? ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_camera.svg" :
                ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_scene.svg" });
            iShadows.set_tool_tip_text(!on ? "Shadows off (click for cascaded shadows)"_t :
                algorithm == game::scene_shadow_algorithm::Cascaded ? 
                    "Cascaded shadows: shadow maps over slices of the view, the finest nearest the camera (click for camera shadows)"_t :
                algorithm == game::scene_shadow_algorithm::Camera ? 
                    "Camera shadows: one shadow map following the camera (click for scene shadows)"_t :
                "Scene shadows: one shadow map covering the whole scene (click for no shadows)"_t);
        }
        // the scene's "editor" component (on its first root node): the camera and grid to start with
        void apply_editor_component()
        {
            auto const editor = editor_component();
            update_grid();
            update_shadows();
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
                    update_camera_mode();
                    return;
                }
                iViewport.set_fly(vec3{ 0.0, 1.7, 15.0 }, 0.0, -0.1);
                update_camera_mode();
            }
            else
            {
                auto const pitch = editor ? to_rad(editor->number("pitch", 35.0)) : to_rad(35.0);
                iViewport.set_orbit(vec3{}, 30.0, std::numbers::pi / 4.0, pitch);
                frame_selection();
                update_camera_mode();
            }
        }
        void init_toolbar()
        {
            // (its icons in the toolbars' icon size (a setting))
            ref_ptr<i_settings> settings{ iElement.library().application() };
            auto& iconSize = settings->setting("environment.toolbars.icon_size"_s);
            auto icon_size_changed = [this, &iconSize]()
            {
                switch (iconSize.value<toolbar_icon_size>(true))
                {
                case toolbar_icon_size::Size8x8:
                    iToolbar.set_button_image_extents(size{ 8.0_dip, 8.0_dip });
                    break;
                case toolbar_icon_size::Size16x16:
                    iToolbar.set_button_image_extents(size{ 16.0_dip, 16.0_dip });
                    break;
                case toolbar_icon_size::Size24x24:
                default:
                    iToolbar.set_button_image_extents(size{ 24.0_dip, 24.0_dip });
                    break;
                case toolbar_icon_size::Size32x32:
                    iToolbar.set_button_image_extents(size{ 32.0_dip, 32.0_dip });
                    break;
                case toolbar_icon_size::Size48x48:
                    iToolbar.set_button_image_extents(size{ 48.0_dip, 48.0_dip });
                    break;
                case toolbar_icon_size::Size64x64:
                    iToolbar.set_button_image_extents(size{ 64.0_dip, 64.0_dip });
                    break;
                }
                update_mode_icons();
            };
            iSink += iconSize.changing(icon_size_changed);
            iSink += iconSize.changed(icon_size_changed);
            icon_size_changed();
            // (the grid's size (shown, and snapped to): the scene's, else the default (a setting): see update_grid)
            iGridSize = &settings->setting("scene_editor.general.grid_size"_s);
            iSink += iGridSize->changed([this]() { update_grid(); });
            update_grid();
            // (the physics engine that the player (1PV and 3PV) is kept out of the scene's colliders by: a setting)
            auto& physicsEngine = settings->setting("scene_editor.general.physics_engine"_s);
            auto physics_engine_changed = [this, &physicsEngine]()
            {
                iViewport.set_physics_engine(physicsEngine.value<physics_engine>(true));
            };
            iSink += physicsEngine.changed(physics_engine_changed);
            physics_engine_changed();
            for (auto* toolAction : { &iSelectTool, &iMoveTool, &iRotateTool, &iScaleTool })
                toolAction->set_checkable(true);
            iMoveTool.set_checked(true);
            iSnap.set_checkable(true);
            iSnap.set_checked(true);
            iShowGrid.set_checkable(true);
            iShowGrid.set_checked(true);
            // (the keys that do the same)
            iSave.set_tool_tip_text("Save (Ctrl+S)"_t);
            iUndo.set_tool_tip_text("Undo (Ctrl+Z)"_t);
            iRedo.set_tool_tip_text("Redo (Ctrl+Y)"_t);
            iRevert.set_tool_tip_text("Revert to the scene as last saved (undoable)"_t);
            iSelectTool.set_tool_tip_text("Select (1)"_t);
            iMoveTool.set_tool_tip_text("Move (2)"_t);
            iRotateTool.set_tool_tip_text("Rotate (3)"_t);
            iScaleTool.set_tool_tip_text("Scale (4)"_t);
            iSnap.set_tool_tip_text("Snap to the grid (and to 15 degrees, and to tenths of a scale)"_t);
            iShowGrid.set_tool_tip_text("Show the grid (G)"_t);
            iFrame.set_tool_tip_text("Frame the selection (F)"_t);
            iResetPlayer.set_tool_tip_text("Reset player: back to the perspective's camera (1PV or 3PV), the player put at the scene's first spawn point (else where the view is looking), on the ground"_t);
            iPaint.set_tool_tip_text("Paint mode: the selection becomes the paintbrush; drag over surfaces to paint copies of it there, upright, spaced so as not to overlap, turned at random (Esc: leave paint mode)"_t);
            iAddBrush.set_tool_tip_text("Brush mode: click in the scene to put a brush (a shape with a collider) there; its shape is chosen in the Toolbox (Esc: leave brush mode)"_t);
            iAddSpawn.set_tool_tip_text("Add a spawn point"_t);
            iAddLight.set_tool_tip_text("Add a point light"_t);
            iAddEmpty.set_tool_tip_text("Add an empty node"_t);
            iAddModel.set_tool_tip_text("Add a model (a node referring to a .gltf or .glb file)"_t);
            iDuplicate.set_checkable(true);
            iDuplicate.set_tool_tip_text("Clone mode: dragging a gizmo handle clones the selection (the copies dragged), as Alt+drag does; Ctrl+D duplicates at once"_t);
            iDelete.set_tool_tip_text("Delete (Delete)"_t);
            iCollapseAll.set_tool_tip_text("Collapse the hierarchy"_t);
            iExpandAll.set_tool_tip_text("Expand the hierarchy"_t);
            iToolbar.add_action(iCollapseAll);
            iToolbar.add_action(iExpandAll);
            iToolbar.add_separator();
            iToolbar.add_action(iSave);
            iToolbar.add_separator();
            iToolbar.add_action(iUndo);
            iToolbar.add_action(iRedo);
            iToolbar.add_action(iRevert);
            iToolbar.add_separator();
            iToolbar.add_action(iSelectTool);
            iToolbar.add_action(iMoveTool);
            iToolbar.add_action(iRotateTool);
            iToolbar.add_action(iScaleTool);
            iToolbar.add_action(iSnap);
            iToolbar.add_action(iShowGrid);
            iToolbar.add_action(iShadows);
            iToolbar.add_separator();
            iToolbar.add_action(iCameraMode);
            iToolbar.add_action(iFrame);
            iToolbar.add_action(iResetPlayer);
            iToolbar.add_separator();
            iToolbar.add_action(iAddBrush);
            iToolbar.add_action(iPaint);
            iToolbar.add_action(iModeling);
            iToolbar.add_action(iAddSpawn);
            iToolbar.add_action(iAddLight);
            iToolbar.add_action(iAddEmpty);
            iToolbar.add_action(iAddModel);
            iToolbar.add_separator();
            iToolbar.add_action(iDuplicate);
            iToolbar.add_action(iDelete);
            iSink += iSave.triggered([this]() { save(); });
            iSink += iUndo.triggered([this]() { undo(); });
            iSink += iRedo.triggered([this]() { redo(); });
            iSink += iRevert.triggered([this]() { revert(); });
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
            iSink += iShowGrid.triggered([this]() { iViewport.show_grid(iShowGrid.is_checked()); });
            iSink += iShadows.triggered([this]()
            {
                // (cascaded, camera, scene, off, and round again)
                if (!iViewport.shadows())
                {
                    iViewport.set_shadows(true);
                    iViewport.set_shadow_algorithm(game::scene_shadow_algorithm::Cascaded);
                }
                else if (iViewport.shadow_algorithm() == game::scene_shadow_algorithm::Cascaded)
                    iViewport.set_shadow_algorithm(game::scene_shadow_algorithm::Camera);
                else if (iViewport.shadow_algorithm() == game::scene_shadow_algorithm::Camera)
                    iViewport.set_shadow_algorithm(game::scene_shadow_algorithm::Scene);
                else
                    iViewport.set_shadows(false);
                update_shadows_button();
                iViewport.update();
            });
            update_shadows_button();
            iSink += iCameraMode.triggered([this]()
            {
                // (fly, and back to the perspective's camera (orbit if it has none): 1PV, 3PV, isometric or orbit)
                iViewport.set_mode(iViewport.mode() == scene_viewport::camera_mode::Fly ? 
                    perspective_mode().value_or(scene_viewport::camera_mode::Orbit) : scene_viewport::camera_mode::Fly);
                update_camera_mode();
                iViewport.set_focus();
            });
            update_camera_mode();
            iSink += iFrame.triggered([this]() { frame_selection(); });
            iSink += iResetPlayer.triggered([this]() { reset_player(); iViewport.set_focus(); });
            // (brush mode; its shapes (in the Toolbox: see i_ide::scene_toolbox_layout))
            iAddBrush.set_checkable(true);
            // (the brushes in the Toolbox while in brush mode: see update_toolbox)
            iSink += iAddBrush.checked([this]() { iPaint.set_checked(false); iModeling.set_checked(false); update_toolbox(); });
            // (modeling mode: the selected node's mesh edited; its tools in the Toolbox (see modeling_panel))
            iModeling.set_checkable(true);
            iModeling.set_tool_tip_text("Model: edit the selected node's mesh (its vertices, edges and faces, with the tools in the Toolbox) (Esc: done)"_t);
            iSink += iModeling.checked([this]() { start_modeling(); });
            iSink += iModeling.unchecked([this]() { stop_modeling(); });
            // (paint mode: the selection the paintbrush; its settings in the Toolbox)
            iPaint.set_checkable(true);
            iPaintLayout.set_padding(neogfx::padding{ 4.0_dip });
            iPaintLayout.set_spacing(size{ 4.0_dip });
            iPaintGrid.set_spacing(size{ 8.0_dip, 4.0_dip });
            iPaintScaleRow.set_spacing(size{ 4.0_dip });
            iPaintSpacing.set_minimum(0.1);
            iPaintSpacing.set_maximum(20.0);
            iPaintSpacing.set_step(0.1);
            iPaintSpacing.set_value(1.0);
            for (auto* box : { &iPaintScaleLeast, &iPaintScaleMost })
            {
                box->set_minimum(0.01);
                box->set_maximum(100.0);
                box->set_step(0.1);
                box->set_value(1.0);
            }
            iPaintTurn.set_checked(true);
            for (i_widget* control : std::initializer_list<i_widget*>{ &iPaintTurn, &iPaintAlign })
                control->set_focus_policy(focus_policy::NoFocus);
            iPaintPanel.hide();
            iSink += iPaint.checked([this]() { iModeling.set_checked(false); start_painting(); update_toolbox(); });
            iSink += iPaint.unchecked([this]() { if (iStroke) end_stroke(); stop_glow(iPaint); update_toolbox(); iViewport.update(); });
            iSink += iAddBrush.unchecked([this]() { stop_glow(iAddBrush); update_toolbox(); });
            iBrushesLayout.set_padding(neogfx::padding{ 4.0_dip });
            iBrushesLayout.set_spacing(size{ 2.0_dip });
            for (auto const& shape : scene_template_detail::brush_shapes())
            {
                // (its icon: rendered (128 pixels, see resources/scene_editor/README.md) at a DPI scale of 4: 32 dip)
                neogfx::image const icon{ string{ std::string{ ":/neogfx/DesignStudio/default_nel/resources/scene_editor/brush_" } + shape.name + ".png" }, 4.0 };
                auto& button = *iBrushButtons.emplace_back(std::make_unique<push_button>(iBrushesLayout, translate(string{ shape.title }),
                    icon, push_button_style::Toolbar));
                button.set_checkable();
                // (its icon plain, or glowing if chosen (see choose_brush): sized in pixels, as made)
                auto const& icons = iBrushIcons.emplace_back(brush_icons(icon));
                button.set_image(icons.first);
                {
                    scoped_units su{ button.image_widget(), units::Pixels };
                    button.image_widget().set_fixed_size(icons.first.extents());
                }
                // (its name centred below its icon)
                button.label().layout().set_alignment(alignment::Center | alignment::VCenter);
                button.label().text_widget().set_alignment(alignment::Center | alignment::VCenter);
                button.label().set_placement(label_placement::ImageTextVertical);
                button.set_focus_policy(focus_policy::NoFocus);
                iSink += button.clicked([this, aShape = shape.shape]()
                {
                    choose_brush(aShape);
                    iAddBrush.set_checked(true);
                });
            }
            size_brush_buttons();
            choose_brush(iBrushShape);
            iSink += iAddSpawn.triggered([this]() { add_marker("spawn point", "\"spawn_point\":{}"); });
            iSink += iAddLight.triggered([this]() { add_light(); });
            iSink += iAddEmpty.triggered([this]() { add_marker("node", {}); });
            iSink += iAddModel.triggered([this]() { add_models(); });
            iSink += iDelete.triggered([this]() { remove_selection(); });
            iSink += iCollapseAll.triggered([this]() { collapse_hierarchy(); });
            iSink += iExpandAll.triggered([this]() { expand_hierarchy(); });
            update_actions();
            // (the modes' icons with room for their glows; the glows pulsing, unless turned off (a setting: the app's))
            update_mode_icons();
            iPulseModeIcons = &settings->setting("environment.toolbars.pulse_mode_icons"_s);
            iSink += iPulseModeIcons->changed([this]() { iToolbar.update(); });
        }
        void init_inspector()
        {
            // (in its pane beside the view; not in the IDE's Scene tab, where it scrolls: a fixed minimum size there (its height 
            // too) would squeeze it to the tab's height, cutting it off, rather than it being as tall as it needs to be)
            if (!scene_editor_ide())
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
            // (all the same width, whatever their ranges and steps)
            for (auto* boxes : { &iTranslation, &iRotation, &iScale })
                for (auto& box : *boxes)
                    box.set_text_box_size_hint(size_hint{ string{ "-000.000" } }); // (narrower than they might hold: room for the inspector's scrollbar)
            // a vertical axis colour bar to the left of each box's text box: x red, y green and z blue
            {
                color const x{ 230, 64, 64 };
                color const y{ 96, 196, 64 };
                color const z{ 64, 128, 240 };
                auto add_axis_bar = [](inspector_spin_box& aBox, color const& aColor)
                {
                    auto bar = make_ref<widget<>>();
                    bar->set_background_color(aColor);
                    bar->set_size_policy(size_constraint::Minimum, size_constraint::Expanding);
                    bar->set_minimum_size(size{ 2.0_dip, 0.0 });
                    bar->set_maximum_width(2.0_dip);
                    bar->set_ignore_mouse_events(true);
                    aBox.text_box().parent_layout().add_at(0, bar);
                };
                for (auto* boxes : { &iTranslation, &iRotation, &iScale })
                {
                    add_axis_bar((*boxes)[0], x);
                    add_axis_bar((*boxes)[1], y);
                    add_axis_bar((*boxes)[2], z);
                }
            }
            iLightIntensity.set_minimum(0.0);
            iLightIntensity.set_maximum(1e6);
            iLightIntensity.set_step(1.0);
            // (the material inspector (its node in the inspector tree): the selection's material's (glTF's PBR) factors; changing one changes the 
            // material (so every mesh that uses it), undoably)
            iMaterialGrid.set_spacing(size{ 8.0_dip, 4.0_dip });
            // (the controls (the second column) take the column's full width)
            iMaterialGrid.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
            for (i_widget* control : std::initializer_list<i_widget*>{ &iBaseColor, &iMetallic, &iRoughness, &iEmissive, &iDoubleSided })
                control->set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
            // (clicking them leaves the focus with the editor (as its inspector's buttons): see set_buttons_no_focus)
            iBaseColor.set_focus_policy(focus_policy::NoFocus);
            iEmissive.set_focus_policy(focus_policy::NoFocus);
            iDoubleSided.set_focus_policy(focus_policy::NoFocus);
            for (auto* box : { &iMetallic, &iRoughness })
            {
                box->set_minimum(0.0);
                box->set_maximum(1.0);
                box->set_step(0.05);
            }
            // (aField: which of the material's factors: changes to the same one, one after another (e.g. as a colour dialog's 
            // selection changes), are one change (to undo))
            auto const edit_material = [this](int aField, auto aEdit)
            {
                if (iUpdatingInspector)
                    return;
                // (all elements': every one of their materials)
                auto const materials = selected_materials();
                if (materials.empty())
                    return;
                auto const material = materials[0];
                int const field = iAllSlots ? aField + 100 : aField;
                bool const continuing = iLastMaterialEdit == std::make_pair(material, field) && iChanges == iLastMaterialEditChange && 
                    iUndo_.size() == iLastMaterialEditUndo && !iUndo_.empty() && iRedo_.empty();
                if (!continuing)
                    begin_change();
                for (auto m : materials)
                    aEdit(iModel->material(m));
                if (!iDrag && !iStroke)
                    iInChange = false;
                iLastMaterialEdit = std::make_pair(material, field);
                iLastMaterialEditUndo = iUndo_.size();
                iLastMaterialEditChange = iChanges;
                for (auto m : materials)
                    material_changed(m);
            };
            iSink += iBaseColor.ColorChanged([this, edit_material]()
            {
                edit_material(0, [this](scene_graph::material& aMaterial)
                {
                    // (glTF's colour factors are linear; its alpha: blended if less than 1 (unless masked))
                    auto const color = iBaseColor.color();
                    auto const linear = color.to_linear();
                    aMaterial.pbr_metallic_roughness().set_base_color_factor(
                        vec4{ linear.red<scalar>(), linear.green<scalar>(), linear.blue<scalar>(), color.alpha<scalar>() });
                    if (aMaterial.alpha_mode() != scene_graph::alpha_mode::Mask)
                        aMaterial.set_alpha_mode(color.alpha() != 0xFF ? scene_graph::alpha_mode::Blend : scene_graph::alpha_mode::Opaque);
                });
            });
            iSink += iMetallic.ValueChanged([this, edit_material]()
            {
                edit_material(1, [this](scene_graph::material& aMaterial) { aMaterial.pbr_metallic_roughness().set_metallic_factor(iMetallic.value()); });
            });
            iSink += iRoughness.ValueChanged([this, edit_material]()
            {
                edit_material(2, [this](scene_graph::material& aMaterial) { aMaterial.pbr_metallic_roughness().set_roughness_factor(iRoughness.value()); });
            });
            iSink += iEmissive.ColorChanged([this, edit_material]()
            {
                edit_material(3, [this](scene_graph::material& aMaterial)
                {
                    auto const linear = iEmissive.color().to_linear();
                    aMaterial.set_emissive_factor(vec3{ linear.red<scalar>(), linear.green<scalar>(), linear.blue<scalar>() });
                });
            });
            iSink += iDoubleSided.Toggled([this, edit_material]()
            {
                edit_material(4, [this](scene_graph::material& aMaterial) { aMaterial.set_double_sided(iDoubleSided.is_checked()); });
            });
            iMakeUnique.set_focus_policy(focus_policy::NoFocus);
            iMakeUniqueMesh.set_focus_policy(focus_policy::NoFocus);
            iMakeUniqueMesh.set_checked(true);
            iMakeUniqueRow.add_spacer();
            iSink += iMakeUnique.Clicked([this]() { make_materials_unique(); });
            iMakeMeshUnique.set_focus_policy(focus_policy::NoFocus);
            iMakeVerticesUnique.set_focus_policy(focus_policy::NoFocus);
            iMakeVerticesUnique.set_checked(true);
            iSink += iMakeVerticesUnique.Toggled([this]() { update_make_unique(); });
            iMakeMeshUniqueRow.add_spacer();
            iSink += iMakeMeshUnique.Clicked([this]() { make_mesh_unique(); });
            iSink += iMakeUniqueMesh.Toggled([this]() { update_make_unique(); });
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
                auto const before = scene_editing::node_trs(iModel->node(*iSelection));
                vec3 const eulerBefore = scene_editing::to_euler(before.rotation);
                scene_graph::i_node::trs_transform trs;
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    trs.translation[a] = iTranslation[a].value();
                    trs.scale[a] = iScale[a].value();
                }
                vec3 const euler{ to_rad(iRotation[0].value()), to_rad(iRotation[1].value()), to_rad(iRotation[2].value()) };
                trs.rotation = scene_editing::from_euler(euler);
                iModel->node(*iSelection).set_trs(trs);
                // the rest of the selection: the same change (moved, turned (about their own origins) and scaled by as much)
                for (auto n : selection_roots())
                {
                    if (n == *iSelection)
                        continue;
                    auto other = scene_editing::node_trs(iModel->node(n));
                    other.translation = other.translation + (trs.translation - before.translation);
                    other.rotation = scene_editing::from_euler(scene_editing::to_euler(other.rotation) + (euler - eulerBefore));
                    for (std::uint32_t a = 0u; a < 3u; ++a)
                        if (trs.scale[a] != before.scale[a])
                            other.scale[a] = std::abs(before.scale[a]) > 1e-9 ? other.scale[a] * trs.scale[a] / before.scale[a] : trs.scale[a];
                    iModel->node(n).set_trs(other);
                }
                end_change(false);
            };
            // (a locked box's step: the other locked boxes of its row stepped as much)
            auto box_changed = [this, transform_changed](std::array<inspector_spin_box, 3>& aRow, std::uint32_t aAxis)
            {
                if (iUpdatingInspector || !iSelection)
                    return;
                auto const row = &aRow == &iTranslation ? 0u : &aRow == &iRotation ? 1u : 2u;
                auto const step = aRow[aAxis].value() - iShownTransform[row][aAxis];
                if (aRow[aAxis].wheel_locked() && aRow[aAxis].stepping() && step != 0.0)
                    for (std::uint32_t a = 0u; a < 3u; ++a)
                        if (a != aAxis && aRow[a].wheel_locked())
                            aRow[a].set_value(aRow[a].value() + step, false);
                transform_changed();
                remember_transform_boxes();
            };
            for (auto* boxes : { &iTranslation, &iRotation, &iScale })
                for (std::uint32_t a = 0u; a < 3u; ++a)
                    iSink += (*boxes)[a].ValueChanged([box_changed, boxes, a]() { box_changed(*boxes, a); });
            iSink += iLightIntensity.ValueChanged([this]()
            {
                if (iUpdatingInspector || !iSelection || !iModel->node(*iSelection).has_light())
                    return;
                begin_change();
                iModel->light(iModel->node(*iSelection).light()).set_intensity(iLightIntensity.value());
                end_change(false);
            });
            // (the selection's "collider" game components: see game_scene::level)
            iSink += iColliderMesh.Toggled([this]()
            {
                if (iUpdatingInspector || iSelected.empty())
                    return;
                begin_change();
                bool const collider = iColliderMesh.is_checked();
                for (auto const n : iSelected)
                    iModel->node(n).set_extensions(string{ game::with_scene_component(iModel->node(n).extensions().to_std_string(), "collider", collider) });
                end_change(false);
                update_inspector();
                update_selection_info();
            });
            // (the selection's models' own colliders: see game::model_component)
            iSink += iColliderModel.Toggled([this]()
            {
                if (iUpdatingInspector || iSelected.empty())
                    return;
                begin_change();
                bool const colliders = iColliderModel.is_checked();
                for (auto const n : iSelected)
                {
                    auto const reference = game::find_scene_component(iModel->node(n), game::model_component);
                    if (!reference || !model_has_colliders(n))
                        continue;
                    auto const properties = "{\"uri\":" + game::to_json_string(reference->text("uri")) + (colliders ? "" : ",\"colliders\":false") + "}";
                    auto extensions = game::with_scene_component(iModel->node(n).extensions().to_std_string(), game::model_component, false);
                    iModel->node(n).set_extensions(string{ game::with_scene_component(extensions, game::model_component, true, properties) });
                }
                // (structural: the models are read again, with or without their colliders)
                end_change(true);
                update_inspector();
            });
            iSink += iApplyComponents.Clicked([this]() { apply_components(); });
        }
        void init_hierarchy()
        {
            iHierarchy.set_minimum_size(size{ 128.0_dip, 0.0 });
            iHierarchyModel.set_column_name(0u, "Node"_t);
            iHierarchyModel.set_column_name(1u, string{});
            iHierarchyModel.set_column_name(2u, string{});
            iHierarchyPresentationModel.Hidden = [this](node_index aNode) { return hidden(aNode); };
            iHierarchyPresentationModel.Locked = [this](node_index aNode) { return locked(aNode); };
            iHierarchy.OnToggleClicked = [this](item_presentation_model_index const& aIndex)
            {
                toggle_flag(iHierarchyModel.item(iHierarchyPresentationModel.to_item_model_index(aIndex)), 
                    aIndex.column() == 1u ? HiddenInEditor : LockedInEditor);
            };
            iHierarchyPresentationModel.set_item_model(iHierarchyModel);
            iHierarchyPresentationModel.set_column_read_only(0u);
            iHierarchy.set_presentation_model(iHierarchyPresentationModel);
            // (several: Ctrl+click)
            iHierarchy.selection_model().set_mode(item_selection_mode::ExtendedSelection);
            iSink += iHierarchy.selection_model().selection_changed([this](item_selection const&, item_selection const&)
            {
                if (iUpdatingHierarchy)
                    return;
                auto const& selectionModel = iHierarchy.selection_model();
                std::vector<node_index> selected;
                for (std::uint32_t row = 0u; row < iHierarchyPresentationModel.rows(); ++row)
                {
                    item_presentation_model_index const index{ row, 0u };
                    if (selectionModel.is_selected(index))
                        selected.push_back(iHierarchyModel.item(iHierarchyPresentationModel.to_item_model_index(index)));
                }
                // (the primary: the current row (the one clicked), if selected)
                std::optional<node_index> primary;
                if (selectionModel.has_current_index() && selectionModel.is_selected(selectionModel.current_index()))
                    primary = iHierarchyModel.item(iHierarchyPresentationModel.to_item_model_index(selectionModel.current_index()));
                select(primary, selected, false);
            });
        }
        void init_viewport()
        {
            iViewport.set_minimum_size(size{ 240.0_dip, 160.0_dip });
            iViewport.set_size_policy(size_constraint::Expanding);
            iViewport.OnLeftPressed = [this](point const& aPosition, key_modifier aModifiers) { left_pressed(aPosition, aModifiers); };
            iViewport.OnLeftDragged = [this](point const& aPosition) { left_dragged(aPosition); };
            iViewport.OnLeftReleased = [this](point const&) { left_released(); };
            iViewport.OnKey = [this](key_code_e aKey, key_modifier aModifiers) { return key(aKey, aModifiers); };
            iViewport.OnCameraChanged = [this]() { update_camera_info(); };
            iSink += iViewport.Painted([this](i_graphics_context& aGc) { paint_overlay(aGc); });
            // (assets dragged from the asset toolbox dropped into the scene: see drop_asset)
            iViewport.enable_drag_drop_target();
            iSink += iViewport.object_acceptable([this](i_drag_drop_object const& aObject, optional_point const& aPosition, drop_operation& aOperation)
            {
                if (dragged_asset() && aPosition)
                    if (auto const asset = dragged_asset()(aObject))
                        if (can_drop_asset(*asset, *aPosition))
                            aOperation = drop_operation::Copy;
            });
            iSink += iViewport.object_dropped([this](i_drag_drop_object const& aObject, optional_point const& aPosition)
            {
                if (dragged_asset() && aPosition)
                    if (auto const asset = dragged_asset()(aObject))
                        drop_asset(*asset, *aPosition);
            });
        }
    private:
        // undo: the scene as it was before a change (a change made by dragging or typing is one change until it ends)
        void begin_change()
        {
            if (iInChange)
                return;
            iInChange = true;
            ++iChanges;
            iUndo_.push_back(*iModel);
            if (iUndo_.size() > MaxUndo)
                iUndo_.erase(iUndo_.begin());
            iRedo_.clear();
        }
        void end_change(bool aStructural)
        {
            if (!iDrag && !iStroke && !iModelingDrag)
                iInChange = false;
            modified();
            update_display(aStructural);
            if (aStructural)
                rebuild_hierarchy();
            update_actions();
            iViewport.update();
            notify_assets_changed();
        }
        // (the active editor's assets (see asset_toolbox) changed)
        void notify_assets_changed()
        {
            if (active() == this && scene_assets_changed())
                scene_assets_changed()();
        }
        // (a change that only added nodes (aRoots and their descendants, appended; aRevision: the model's before): as end_change, but
        // only they made in the view (unless it shows a copy of the model, with its models resolved: then all, see update_display) and 
        // added to the hierarchy, not all made again)
        void end_nodes_added(std::uint64_t aRevision, std::vector<node_index> const& aRoots)
        {
            if (!iDrag && !iStroke)
                iInChange = false;
            modified();
            update_display(true);
            if (iDisplay == iModel)
                iViewport.nodes_added(aRevision);
            for (auto root : aRoots)
                add_to_hierarchy(root);
            update_actions();
            iViewport.update();
        }
        // (a change that only removed nodes (aRemoved: as they were numbered, ascending; the others renumbered, in order; aRevision: 
        // the model's before): as end_change, but only their entities destroyed in the view (unless it shows a copy of the model, with
        // its models resolved: then all made again, see update_display) and their rows removed from the hierarchy (the others' 
        // renumbered), not all made again)
        void end_nodes_removed(std::uint64_t aRevision, std::vector<node_index> const& aRemoved)
        {
            if (!iDrag && !iStroke)
                iInChange = false;
            modified();
            update_display(true);
            if (iDisplay == iModel)
                iViewport.nodes_removed(aRevision, aRemoved);
            remove_from_hierarchy(aRemoved);
            update_actions();
            iViewport.update();
        }
        void restored()
        {
            notify_assets_changed();
            if (iModelingState)
            {
                auto const node = iModelingState->node();
                if (node < iModel->node_count() && iModel->node(node).has_mesh() && iModel->node(node).mesh() == iModelingState->mesh_index() &&
                    iModelingState->mesh_index() < iModel->mesh_count())
                    iModelingState->reload(*iModel);
                else
                    iModeling.set_checked(false);
            }
            if (iSelection && *iSelection >= iModel->node_count())
                iSelection = std::nullopt;
            std::erase_if(iSelected, [&](node_index n) { return n >= iModel->node_count(); });
            update_display(true);
            iViewport.rebuild();
            rebuild_hierarchy();
            modified();
            update_actions();
            select(iSelection, iSelected, true);
        }
        // The viewport's graph: the scene itself or, if it refers to models (see game::model_component), a copy with them; made 
        // again when the scene's structure (or its components, e.g. a reference) changes, else kept in step: its nodes' 
        // transformations and lights copied.
        void update_display(bool aStructural)
        {
            if (aStructural || !iDisplay)
            {
                std::shared_ptr<scene_graph::scene_graph_3d> display = iModel;
                iDisplayFirst = iModel->node_count();
                iDisplayOwners.clear();
                iModelsWithColliders.clear();
                if (!game::nodes_with_scene_component(*iModel, game::model_component).empty())
                {
                    display = std::make_shared<scene_graph::scene_graph_3d>(*iModel);
                    std::vector<std::string> warnings;
                    iDisplayOwners = game::resolve_model_references(*display, std::filesystem::path{ iPath }.parent_path(), &warnings, &iModelCache, 
                        &iModelsWithColliders);
                    if (!warnings.empty())
                        status_bar().set_message(string{ warnings.back() });
                }
                if (display != iDisplay)
                {
                    iDisplay = display;
                    iViewport.set_graph(std::static_pointer_cast<scene_graph::i_scene_graph>(iDisplay));
                }
                update_hidden();
                return;
            }
            if (iDisplay == iModel)
                return;
            for (node_index n = 0u; n < iModel->node_count() && n < iDisplayFirst; ++n)
                iDisplay->node(n).set_trs(scene_editing::node_trs(iModel->node(n)));
            for (scene_graph::index l = 0u; l < iModel->light_count() && l < iDisplay->light_count(); ++l)
                iDisplay->light(l).set_intensity(iModel->light(l).intensity());
        }
        // does a node refer to a model with colliders of its own (as last read: see update_display)?
        bool model_has_colliders(node_index aNode) const
        {
            return std::find(iModelsWithColliders.begin(), iModelsWithColliders.end(), aNode) != iModelsWithColliders.end();
        }
        // the meshes the models referred to are shown with (see update_display): each's referring node, world transformation 
        // and (local) bounds
        void for_each_model_mesh(std::function<void(node_index, mat44 const&, std::pair<vec3, vec3> const&)> const& aFunction) const
        {
            if (!iDisplay || iDisplay == iModel || iDisplayOwners.empty())
                return;
            auto const world = scene_graph::world_transformations(*iDisplay, iDisplay->active_scene());
            for (std::size_t i = 0u; i < iDisplayOwners.size(); ++i)
            {
                auto const n = static_cast<node_index>(iDisplayFirst + i);
                if (n >= world.size() || !world[n] || !iDisplay->node(n).has_mesh())
                    continue;
                if (auto const bounds = scene_editing::mesh_bounds(*iDisplay, iDisplay->node(n).mesh()))
                    aFunction(iDisplayOwners[i], *world[n], *bounds);
            }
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
            set_title_text(string{ std::filesystem::path{ iPath }.filename().string() + (iModified ? " *" : "") });
            // (Object Explorer shows it changed)
            iElement.project().set_element_modified(iElement, iModified);
            // (revert: to a saved scene that has changed)
            iRevert.enable(iModified && std::filesystem::exists(iPath));
        }
        void update_actions()
        {
            iUndo.enable(!iUndo_.empty());
            iRedo.enable(!iRedo_.empty());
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
                    iHierarchyModel.insert_cell_data(item, 1u, string{});
                    iHierarchyModel.insert_cell_data(item, 2u, string{});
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
                    iHierarchyModel.insert_cell_data(item, 1u, string{});
                    iHierarchyModel.insert_cell_data(item, 2u, string{});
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
        void collapse_hierarchy()
        {
            // (from the last row up: collapsing a row moves the rows after it; the selection stays (shown again by Expand All))
            iUpdatingHierarchy = true;
            iHierarchy.selection_model().clear_current_index();
            iHierarchy.selection_model().clear_selection();
            for (auto row = iHierarchyPresentationModel.rows(); row-- > 0u;)
                iHierarchyPresentationModel.collapse(item_presentation_model_index{ row, 0u });
            iUpdatingHierarchy = false;
        }
        void expand_hierarchy()
        {
            for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
                iHierarchyPresentationModel.expand_to(item_model_index{ row });
            update_hierarchy_selection();
        }
        // (a node (and its descendants) added to the hierarchy: under its parent's row (its last child), else last; shown expanded)
        void add_to_hierarchy(node_index aNode)
        {
            if (aNode >= iModel->node_count())
                return;
            iUpdatingHierarchy = true;
            std::function<void(i_item_model::const_iterator, node_index)> add = [&](i_item_model::const_iterator aParent, node_index aChild)
            {
                if (aChild >= iModel->node_count())
                    return;
                auto const& node = iModel->node(aChild);
                auto const name = string{ node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(aChild) };
                auto const item = iHierarchyModel.append_item(aParent, aChild, name);
                iHierarchyModel.insert_cell_data(item, 1u, string{});
                    iHierarchyModel.insert_cell_data(item, 2u, string{});
                for (auto child : node.children())
                    add(item, child);
            };
            auto const& node = iModel->node(aNode);
            auto const name = string{ node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(aNode) };
            std::optional<i_item_model::iterator> item;
            if (auto const parent = parent_of(aNode))
            {
                for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
                    if (iHierarchyModel.item(item_model_index{ row }) == *parent)
                    {
                        item = iHierarchyModel.append_item(iHierarchyModel.index_to_iterator(item_model_index{ row }), aNode, name);
                        break;
                    }
            }
            else
                item = iHierarchyModel.insert_item(iHierarchyModel.send(), aNode, name);
            if (item)
            {
                iHierarchyModel.insert_cell_data(*item, 1u, string{});
                iHierarchyModel.insert_cell_data(*item, 2u, string{});
                for (auto child : node.children())
                    add(*item, child);
                for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
                    if (is_self_or_descendant(iHierarchyModel.item(item_model_index{ row }), aNode))
                        iHierarchyPresentationModel.expand_to(item_model_index{ row });
            }
            iUpdatingHierarchy = false;
            if (!item)
                rebuild_hierarchy();
        }
        // (removed nodes' rows removed from the hierarchy (aRemoved: as they were numbered, ascending), the others' renumbered)
        void remove_from_hierarchy(std::vector<node_index> const& aRemoved)
        {
            iUpdatingHierarchy = true;
            // (last first: a row's children (after it) removed before it)
            for (std::uint32_t row = iHierarchyModel.rows(); row-- > 0u;)
                if (std::binary_search(aRemoved.begin(), aRemoved.end(), iHierarchyModel.item(item_model_index{ row })))
                    iHierarchyModel.erase(item_model_index{ row });
            for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
            {
                auto& node = iHierarchyModel.item(item_model_index{ row });
                auto const shift = static_cast<node_index>(std::lower_bound(aRemoved.begin(), aRemoved.end(), node) - aRemoved.begin());
                if (shift == 0u)
                    continue;
                node -= shift;
                // (an unnamed node's row: named by its index (see rebuild_hierarchy))
                if (node < iModel->node_count() && !iModel->node(node).name().has_value())
                    iHierarchyModel.update_cell_data(item_model_index{ row }, string{ "node " + std::to_string(node) });
            }
            iUpdatingHierarchy = false;
        }
        void update_hierarchy_selection()
        {
            iUpdatingHierarchy = true;
            // the selection's rows selected (highlighted), the primary's current (which scrolls it into view), as clicks on them make them
            iHierarchy.selection_model().clear_selection();
            // (shown first: expanding moves the rows after)
            for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
                if (selected(iHierarchyModel.item(item_model_index{ row })))
                    iHierarchyPresentationModel.expand_to(item_model_index{ row });
            std::optional<item_presentation_model_index> current;
            for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
            {
                auto const n = iHierarchyModel.item(item_model_index{ row });
                if (!selected(n))
                    continue;
                auto const index = iHierarchyPresentationModel.from_item_model_index(item_model_index{ row });
                iHierarchy.selection_model().select(index, item_selection_operation::Select);
                if (iSelection && n == *iSelection)
                    current = index;
            }
            if (current)
                iHierarchy.selection_model().set_current_index(*current);
            else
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
            iColliderMesh.enable(selected);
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
                iRotation[0].set_value(to_deg(euler.x), false);
                iRotation[1].set_value(to_deg(euler.y), false);
                iRotation[2].set_value(to_deg(euler.z), false);
                remember_transform_boxes();
                bool const light = node.has_light() && node.light() < iModel->light_count();
                iLightIntensity.enable(light);
                iLightIntensity.set_value(light ? iModel->light(node.light()).intensity() : 0.0, false);
                iComponents.set_text(string{ pretty_json(node.extensions().to_std_string()) });
                iColliderMesh.set_checked(game::find_scene_component(node, "collider").has_value());
                // (a model's own colliders: only if it has some)
                auto const reference = game::find_scene_component(node, game::model_component);
                bool const modelColliders = reference && model_has_colliders(*iSelection);
                iColliderModel.enable(modelColliders);
                iColliderModel.set_checked(modelColliders && reference->boolean("colliders", true));
            }
            else
            {
                iName.set_text(string{});
                for (auto* boxes : { &iTranslation, &iRotation, &iScale })
                    for (auto& box : *boxes)
                        box.text_box().set_text(string{});
                iLightIntensity.enable(false);
                iComponents.set_text(string{});
                iColliderMesh.set_checked(false);
                iColliderModel.enable(false);
                iColliderModel.set_checked(false);
            }
            update_material_inspector();
            update_actions();
            iUpdatingInspector = false;
            update_toolbox();
        }
        // the selection's mesh, if it has one
        std::optional<scene_graph::index> selected_mesh() const
        {
            if (!iSelection || *iSelection >= iModel->node_count())
                return {};
            auto const& node = iModel->node(*iSelection);
            if (!node.has_mesh() || node.mesh() >= iModel->mesh_count())
                return {};
            return node.mesh();
        }
        // the selection's materials: its mesh's current element's (see iSlot), if it has one, or (all elements: see iAllSlots) all its 
        // elements' (each once)
        std::vector<scene_graph::index> selected_materials() const
        {
            std::vector<scene_graph::index> result;
            auto const mesh = selected_mesh();
            if (!mesh)
                return result;
            auto const& m = iModel->mesh(*mesh);
            for (std::uint32_t e = 0u; e < m.primitive_count(); ++e)
                if ((iAllSlots || e == iSlot) && m.primitive(e).has_material() && m.primitive(e).material() < iModel->material_count() &&
                    std::find(result.begin(), result.end(), m.primitive(e).material()) == result.end())
                    result.push_back(m.primitive(e).material());
            return result;
        }
        // the selection's material (the first of its materials (see selected_materials): its factors shown), if any
        std::optional<scene_graph::index> selected_material() const
        {
            auto const materials = selected_materials();
            if (materials.empty())
                return {};
            return materials[0];
        }
        // (an element of the selection's mesh (or, std::nullopt, all of them) given another material (or none): undoably; n.b. the 
        // mesh's, so every node's that uses it)
        void assign_material(std::optional<std::uint32_t> aElement, scene_graph::index aMaterial)
        {
            auto const mesh = selected_mesh();
            if (!mesh || (aElement && *aElement >= iModel->mesh(*mesh).primitive_count()))
                return;
            auto& primitives = iModel->mesh(*mesh).primitives();
            if (std::all_of(primitives.begin(), primitives.end(), [&](auto const& p) { return (aElement && &p != &primitives[*aElement]) || p.material() == aMaterial; }))
                return;
            begin_change();
            for (std::uint32_t e = 0u; e < primitives.size(); ++e)
                if (!aElement || e == *aElement)
                    primitives[e].set_material(aMaterial);
            iAllSlots = !aElement;
            if (aElement)
                iSlot = *aElement;
            end_change(true);
            update_inspector();
        }
        // the selection's mesh's materials that other meshes use too
        std::vector<scene_graph::index> shared_materials() const
        {
            std::vector<scene_graph::index> result;
            auto const mesh = selected_mesh();
            if (!mesh)
                return result;
            for (std::uint32_t e = 0u; e < iModel->mesh(*mesh).primitive_count(); ++e)
            {
                auto const& primitive = iModel->mesh(*mesh).primitive(e);
                if (!primitive.has_material() || primitive.material() >= iModel->material_count() ||
                    std::find(result.begin(), result.end(), primitive.material()) != result.end())
                    continue;
                bool shared = false;
                for (scene_graph::index other = 0u; other < iModel->mesh_count() && !shared; ++other)
                    if (other != *mesh)
                        for (std::uint32_t p = 0u; p < iModel->mesh(other).primitive_count() && !shared; ++p)
                            shared = iModel->mesh(other).primitive(p).has_material() && iModel->mesh(other).primitive(p).material() == primitive.material();
                if (shared)
                    result.push_back(primitive.material());
            }
            return result;
        }
        // whether other nodes use the selection's mesh too
        bool mesh_shared() const
        {
            auto const mesh = selected_mesh();
            if (!mesh)
                return false;
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (n != *iSelection && iModel->node(n).has_mesh() && iModel->node(n).mesh() == *mesh)
                    return true;
            return false;
        }
        // (the selection given a copy of its mesh (its geometry (accessors) shared), named as it with " (unique)": within a change)
        void copy_mesh()
        {
            scene_graph::mesh copy = iModel->mesh(*selected_mesh());
            copy.set_name((copy.name().has_value() ? copy.name().value().to_std_string() : "Mesh " + std::to_string(*selected_mesh())) + " (unique)");
            iModel->node(*iSelection).set_mesh(iModel->add(copy));
        }
        // the accessors of a mesh's primitives (their attributes', indices' and morph targets')
        std::vector<scene_graph::index> mesh_accessors(scene_graph::index aMesh) const
        {
            std::vector<scene_graph::index> result;
            auto const add = [&](scene_graph::index aAccessor)
            {
                if (aAccessor != scene_graph::invalid_index && aAccessor < iModel->accessor_count() && std::find(result.begin(), result.end(), aAccessor) == result.end())
                    result.push_back(aAccessor);
            };
            auto const add_attributes = [&](scene_graph::attributes const& aAttributes)
            {
                for (std::uint32_t a = 0u; a < static_cast<std::uint32_t>(scene_graph::vertex_attribute::COUNT); ++a)
                    add(aAttributes.attribute(static_cast<scene_graph::vertex_attribute>(a)));
            };
            auto const& mesh = iModel->mesh(aMesh);
            for (std::uint32_t p = 0u; p < mesh.primitive_count(); ++p)
            {
                auto const& primitive = mesh.primitive(p);
                if (primitive.has_indices())
                    add(primitive.indices());
                add_attributes(primitive.attributes());
                for (std::uint32_t t = 0u; t < primitive.morph_target_count(); ++t)
                    add_attributes(primitive.morph_target(t));
            }
            return result;
        }
        // whether other meshes use the selection's mesh's geometry (its accessors or their buffer views) too
        bool geometry_shared() const
        {
            auto const mesh = selected_mesh();
            if (!mesh)
                return false;
            auto const mine = mesh_accessors(*mesh);
            auto const view_of = [&](scene_graph::index aAccessor)
            {
                auto const& accessor = iModel->accessor(aAccessor);
                return accessor.has_buffer_view() ? accessor.buffer_view() : scene_graph::invalid_index;
            };
            std::set<scene_graph::index> myViews;
            for (auto a : mine)
                if (view_of(a) != scene_graph::invalid_index)
                    myViews.insert(view_of(a));
            for (scene_graph::index other = 0u; other < iModel->mesh_count(); ++other)
                if (other != *mesh)
                    for (auto a : mesh_accessors(other))
                        if (std::find(mine.begin(), mine.end(), a) != mine.end() || myViews.contains(view_of(a)))
                            return true;
            return false;
        }
        // (the selection's mesh given its own geometry: a copy of each of its accessors, each referring to a copy of its buffer view 
        // (its data copied; views shared by its accessors (e.g. interleaved) copied once); an accessor whose data isn't here (e.g. 
        // its buffer not loaded) shared still: within a change; n.b. sparse accessors' indices and values shared still)
        void copy_geometry()
        {
            auto const mesh = *selected_mesh();
            std::map<scene_graph::index, scene_graph::index> accessors;
            std::map<scene_graph::index, scene_graph::index> views;
            for (auto a : mesh_accessors(mesh))
            {
                scene_graph::accessor copy = iModel->accessor(a);
                if (copy.has_buffer_view())
                {
                    auto existing = views.find(copy.buffer_view());
                    if (existing == views.end() && copy.buffer_view() < iModel->buffer_view_count())
                    {
                        auto const& view = std::as_const(*iModel).buffer_view(copy.buffer_view());
                        auto const& buffers = std::as_const(*iModel);
                        if (view.buffer() < iModel->buffer_count() && view.byte_offset() + view.byte_length() <= buffers.buffer(view.buffer()).byte_length())
                        {
                            // (n.b. a copy of the data first: adding a view may move the buffer's; read (const) so as not to make a 
                            // shared buffer's data its own (see scene_graph::buffer))
                            auto const* data = static_cast<std::byte const*>(buffers.buffer(view.buffer()).data()) + view.byte_offset();
                            std::vector<std::byte> const bytes{ data, data + view.byte_length() };
                            existing = views.emplace(copy.buffer_view(), iModel->add_buffer_view(bytes.data(), bytes.size(), view.target(), view.byte_stride())).first;
                        }
                    }
                    if (existing == views.end())
                        continue;
                    copy.set_buffer_view(existing->second);
                }
                accessors[a] = iModel->add(copy);
            }
            auto const remap = [&](scene_graph::index aAccessor)
            {
                auto const copy = accessors.find(aAccessor);
                return copy != accessors.end() ? copy->second : aAccessor;
            };
            auto const remap_attributes = [&](scene_graph::attributes& aAttributes)
            {
                for (std::uint32_t a = 0u; a < static_cast<std::uint32_t>(scene_graph::vertex_attribute::COUNT); ++a)
                {
                    auto const attribute = static_cast<scene_graph::vertex_attribute>(a);
                    if (aAttributes.has_attribute(attribute))
                        aAttributes.set_attribute(attribute, remap(aAttributes.attribute(attribute)));
                }
            };
            for (auto& primitive : iModel->mesh(mesh).primitives())
            {
                if (primitive.has_indices())
                    primitive.set_indices(remap(primitive.indices()));
                remap_attributes(primitive.attributes());
                for (auto& target : primitive.morph_targets())
                    remap_attributes(target);
            }
        }
        // (Geometry's Make unique: the selection's mesh made its own (a copy, if other nodes use it; its materials still shared) and,
        // with Vertices checked, its geometry too (see copy_geometry): undoably)
        void make_mesh_unique()
        {
            bool const copyMesh = mesh_shared();
            bool const copyVertices = iMakeVerticesUnique.is_checked() && geometry_shared();
            if (!copyMesh && !copyVertices)
                return;
            begin_change();
            if (copyMesh)
                copy_mesh();
            if (iMakeVerticesUnique.is_checked() && geometry_shared())
                copy_geometry();
            end_change(true);
            update_inspector();
        }
        // (Make unique: enabled if it would copy anything; its Mesh check box if the mesh is shared)
        void update_make_unique()
        {
            bool const meshShared = mesh_shared();
            bool const geometryShared = geometry_shared();
            iMakeVerticesUnique.enable(geometryShared);
            iMakeMeshUnique.enable(meshShared || (geometryShared && iMakeVerticesUnique.is_checked()));
            iMakeUniqueMesh.enable(meshShared);
            iMakeUnique.enable(!shared_materials().empty() || (meshShared && iMakeUniqueMesh.is_checked()));
        }
        // (the selection's mesh's materials made its own: a copy of each that other meshes use too, its elements given the copies 
        // (elements sharing one sharing its copy); with Mesh checked, first the mesh made the selection's own (a copy, if other 
        // nodes use it; its geometry (accessors) shared): undoably)
        void make_materials_unique()
        {
            if (!selected_mesh())
                return;
            bool const copyMesh = iMakeUniqueMesh.is_checked() && mesh_shared();
            if (!copyMesh && shared_materials().empty())
                return;
            begin_change();
            if (copyMesh)
                copy_mesh();
            auto const mesh = selected_mesh();
            auto const shared = shared_materials();
            std::map<scene_graph::index, scene_graph::index> copies;
            for (auto original : shared)
            {
                scene_graph::material copy = iModel->material(original);
                copy.set_name((copy.name().has_value() ? copy.name().value().to_std_string() : "Material " + std::to_string(original)) + " (unique)");
                auto const index = iModel->add_material(color::White);
                iModel->material(index) = copy;
                copies[original] = index;
            }
            for (auto& primitive : iModel->mesh(*mesh).primitives())
                if (auto const copy = copies.find(primitive.material()); copy != copies.end())
                    primitive.set_material(copy->second);
            end_change(true);
            update_inspector();
        }
        // the material slots' rows: made again if the selection's mesh (or its number of elements) changed; then their materials 
        // (n.b. while iUpdatingInspector: their buttons and lists set, not changed)
        void update_material_slots()
        {
            auto const mesh = selected_mesh();
            std::optional<std::pair<node_index, scene_graph::index>> slotsMesh;
            std::uint32_t elements = 0u;
            if (mesh)
            {
                slotsMesh.emplace(*iSelection, *mesh);
                elements = iModel->mesh(*mesh).primitive_count();
            }
            if (slotsMesh != iSlotsMesh || elements != iSlotButtons.size())
            {
                iSlotSink.clear();
                iHoveredSlot = std::nullopt;
                iSlotButtons.clear();
                iSlotMaterials.clear();
                iMaterialSlots.remove_all();
                iMaterialSlots.set_dimensions(elements + 1u, 2u);
                iSlotsMesh = slotsMesh;
                iSlotNames.clear();
                // (the current element: the first with a material)
                iSlot = 0u;
                iAllSlots = false;
                for (std::uint32_t e = 0u; e < elements; ++e)
                    if (iModel->mesh(*mesh).primitive(e).has_material())
                    {
                        iSlot = e;
                        break;
                    }
                // (the rows: first all elements' (e AllSlots), then each element's)
                for (std::uint32_t row = 0u; row < (elements > 0u ? elements + 1u : 0u); ++row)
                {
                    std::uint32_t const e = row == 0u ? AllSlots : row - 1u;
                    auto& button = *iSlotButtons.emplace_back(std::make_unique<radio_button>(iMaterialSlots, 
                        e == AllSlots ? string{ "All elements"_t } : string{ "Element " + std::to_string(e) }));
                    auto& list = *iSlotMaterials.emplace_back(std::make_unique<drop_list>(iMaterialSlots));
                    button.set_focus_policy(focus_policy::NoFocus);
                    list.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
                    iSlotSink += button.On([this, e]()
                    {
                        if (iUpdatingInspector)
                            return;
                        iAllSlots = e == AllSlots;
                        if (e != AllSlots)
                            iSlot = e;
                        iUpdatingInspector = true;
                        update_material_inspector();
                        iUpdatingInspector = false;
                    });
                    iSlotSink += button.MouseEntered([this, e](point const&)
                    {
                        iHoveredSlot = e;
                        iViewport.update();
                    });
                    iSlotSink += button.MouseLeft([this, e]()
                    {
                        if (iHoveredSlot == e)
                            iHoveredSlot = std::nullopt;
                        iViewport.update();
                    });
                    iSlotSink += list.SelectionChanged([this, e](optional_item_model_index const& aSelection)
                    {
                        // (n.b. all elements': "(several)", its last item, assigns nothing)
                        if (iUpdatingInspector || !aSelection || aSelection->row() >= iSlotNames.size())
                            return;
                        assign_material(e == AllSlots ? std::optional<std::uint32_t>{} : std::optional<std::uint32_t>{ e }, 
                            aSelection->row() == 0u ? scene_graph::invalid_index : static_cast<scene_graph::index>(aSelection->row() - 1u));
                    });
                }
            }
            if (!mesh)
                return;
            std::vector<std::string> names{ string{ "(none)"_t }.to_std_string() };
            for (scene_graph::index m = 0u; m < iModel->material_count(); ++m)
                names.push_back(iModel->material(m).name().has_value() ? iModel->material(m).name().value().to_std_string() : "Material " + std::to_string(m));
            if (names != iSlotNames)
            {
                iSlotNames = names;
                for (auto& list : iSlotMaterials)
                {
                    list->model().clear();
                    for (std::uint32_t row = 0u; row < names.size(); ++row)
                        list->model().insert_item(item_model_index{ row }, string{ names[row] });
                    if (list == iSlotMaterials[0])
                        list->model().insert_item(item_model_index{ static_cast<std::uint32_t>(names.size()) }, string{ "(several)"_t });
                }
            }
            // (an element's list's row: its material's (or "(none)"'s))
            auto const material_row = [&](std::uint32_t aElement) -> std::uint32_t
            {
                auto const& primitive = iModel->mesh(*mesh).primitive(aElement);
                return primitive.has_material() && primitive.material() < iModel->material_count() ? 
                    static_cast<std::uint32_t>(primitive.material()) + 1u : 0u;
            };
            for (std::uint32_t r = 0u; r < iSlotButtons.size(); ++r)
            {
                bool const on = r == 0u ? iAllSlots : !iAllSlots && r - 1u == iSlot;
                if (on && !iSlotButtons[r]->is_on())
                    iSlotButtons[r]->set_on();
                std::uint32_t row = 0u;
                if (r == 0u)
                {
                    row = material_row(0u);
                    for (std::uint32_t e = 1u; e < elements; ++e)
                        if (material_row(e) != row)
                            row = static_cast<std::uint32_t>(names.size()); // ("(several)")
                }
                else
                    row = material_row(r - 1u);
                auto& list = *iSlotMaterials[r];
                if (!list.has_selection() || list.selection().row() != row)
                {
                    list.selection_model().set_current_index(list.presentation_model().from_item_model_index(item_model_index{ row }));
                    list.accept_selection();
                }
            }
        }
        // (a material changed: not structural (no rebuild, a copy of the scene or the hierarchy made again), so quick enough to show 
        // as a colour dialog's selection changes: the displayed scene (a copy, if it has models) given it, and the viewport's entities 
        // of the meshes that use it made again)
        void material_changed(scene_graph::index aMaterial)
        {
            if (iDisplay && iDisplay != iModel && aMaterial < iDisplay->material_count())
                iDisplay->material(aMaterial) = iModel->material(aMaterial);
            modified();
            update_actions();
            iViewport.material_changed(aMaterial);
        }
        // (n.b. while iUpdatingInspector: its boxes set, not changed)
        void update_material_inspector()
        {
            update_material_slots();
            iMaterial.show(selected_mesh().has_value());
            update_make_unique();
            // (the current element's material's factors: none (disabled) if it has none)
            auto const material = selected_material();
            for (i_widget* factor : std::initializer_list<i_widget*>{ &iMaterialName, &iBaseColorLabel, &iBaseColor, &iMetallicLabel, &iMetallic, 
                &iRoughnessLabel, &iRoughness, &iEmissiveLabel, &iEmissive, &iDoubleSidedLabel, &iDoubleSided })
                factor->enable(material.has_value());
            std::string const element = iAllSlots ? string{ "All elements"_t }.to_std_string() : "Element " + std::to_string(iSlot);
            if (!material)
            {
                iMaterialName.set_text(string{ element + ": " + string{ "(none)"_t }.to_std_string() });
                return;
            }
            auto const& m = iModel->material(*material);
            iMaterialName.set_text(string{ element + ": " + (selected_materials().size() > 1u ? string{ "(several)"_t }.to_std_string() :
                m.name().has_value() ? m.name().value().to_std_string() : "Material " + std::to_string(*material)) });
            auto const& base = m.pbr_metallic_roughness().base_color_factor();
            iBaseColor.set_color(color::from_linear(linear_color{ vec4{ base[0], base[1], base[2], 1.0 } }).with_alpha(std::clamp(base[3], 0.0, 1.0)));
            iMetallic.set_value(m.pbr_metallic_roughness().metallic_factor(), false);
            iRoughness.set_value(m.pbr_metallic_roughness().roughness_factor(), false);
            auto const& emissive = m.emissive_factor();
            iEmissive.set_color(color::from_linear(linear_color{ vec4{ emissive[0], emissive[1], emissive[2], 1.0 } }));
            iDoubleSided.set_checked(m.double_sided());
        }
        // the Toolbox (with an IDE, while this is the active editor (its panels are shown)): the brushes in brush mode, else the 
        // IDE's own (see main_window_ex::update_scene_toolbox)
        void update_toolbox()
        {
            iViewport.set_cursor(brush_mode() || paint_mode() ? brush_cursor() : std::nullopt);
            auto const ide = scene_editor_ide();
            if (!ide || !iHierarchy.visible())
                return;
            iBrushes.show(brush_mode());
            iPaintPanel.show(paint_mode());
            if (iModelingPanel)
                iModelingPanel->show(modeling());
            ide->update_scene_toolbox();
        }
        // ---- modeling mode ----
        bool modeling() const
        {
            return iModelingState.has_value();
        }
        modeling_view modeling_view_of() const
        {
            return modeling_view{
                [this](vec3 const& aPoint) { return iViewport.project(aPoint); },
                [this](point const& aPosition) { return iViewport.ray(aPosition); },
                [this]() { return iViewport.eye(); } };
        }
        // (modeling begun: the selected node's mesh read; none (no node with a mesh selected): not begun)
        void start_modeling()
        {
            if (iModelingState)
                return;
            auto const fail = [this](std::string const& aMessage)
            {
                status_bar().set_message(string{ aMessage });
                iModeling.set_checked(false);
            };
            if (!iSelection || !iModel->node(*iSelection).has_mesh() || iModel->node(*iSelection).mesh() >= iModel->mesh_count())
                return fail("Model: select a node with a mesh first");
            if (locked(*iSelection))
                return fail("Model: the node is locked");
            auto const world = world_of(*iSelection);
            if (!world)
                return fail("Model: the node isn't in the scene");
            iAddBrush.set_checked(false);
            iPaint.set_checked(false);
            // (the mesh read, then its edges found (see mesh_modeling::feature_edges), not as it is first drawn)
            opening_progress progress{ progress_parent() };
            iModelingState.emplace(*iModel, *iSelection, iModel->node(*iSelection).mesh(), *world);
            iModelingState->set_mode(mesh_element_mode::Face);
            iModelingPanel->set_mode(mesh_element_mode::Face);
            update_modeling_nodes();
            update_toolbox();
            progress.set(0.5);
            iModelingState->feature_edges();
            progress.set(1.0);
            iViewport.update();
        }
        void stop_modeling()
        {
            if (!iModelingState)
                return;
            if (iModelingState->has_lattice())
                modeling_tool("lattice_apply");
            iModelingState = std::nullopt;
            iModelingDrag = std::nullopt;
            if (iModelingPanel->sculpt->is_checked())
                iModelingPanel->sculpt->set_checked(false);
            update_toolbox();
            iViewport.update();
        }
        // (the other nodes with meshes: for Boolean and Merge with)
        void update_modeling_nodes()
        {
            std::vector<std::pair<scene_graph::index, std::string>> nodes;
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (iModelingState && n != iModelingState->node() && iModel->node(n).has_mesh())
                    nodes.emplace_back(n, iModel->node(n).name().has_value() ? iModel->node(n).name().value().to_std_string() : "node " + std::to_string(n));
            iModelingPanel->set_other_nodes(nodes);
        }
        // (the mesh's geometry changed: the view's made again)
        void modeling_geometry_changed()
        {
            iPickGeometry = std::nullopt;
            update_display(true);
            if (iDisplay == iModel)
                iViewport.rebuild();
            iViewport.update();
        }
        // (during a drag or a sculpting stroke: only the edited mesh's vertices moved, the scene not touched, so only that mesh's 
        // entities made again (not the whole scene, and its textures kept); the rest (colliders, a scene shown with models resolved) 
        // when it ends (see modeling_released))
        void modeling_positions_changed()
        {
            if (iDisplay != iModel)
            {
                modeling_geometry_changed();
                return;
            }
            iPickGeometry = std::nullopt;
            iViewport.mesh_changed(iModelingState->mesh_index());
        }
        std::optional<std::pair<vec3, std::array<vec3, 3>>> modeling_gizmo() const
        {
            if (iModelingPanel->sculpt->is_checked() || iTool == tool::Select)
                return {};
            auto const center = iModelingState->has_lattice() ? iModelingState->lattice_selection_center() : iModelingState->selection_center();
            if (!center)
                return {};
            return std::make_pair(*center, std::array<vec3, 3>{ vec3{ 1.0, 0.0, 0.0 }, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, 0.0, 1.0 } });
        }
        void modeling_pressed(point const& aPosition, key_modifier aModifiers)
        {
            auto& m = *iModelingState;
            bool const toggle = (aModifiers & (key_modifier::CTRL | key_modifier::SHIFT)) != key_modifier::None;
            if (iModelingPanel->sculpt->is_checked())
            {
                modeling_drag d;
                d.sculpt = true;
                d.startMouse = aPosition;
                iModelingDrag = d;
                sculpt_at(aPosition);
                return;
            }
            auto const handle = gizmo_handle_at(aPosition);
            if (handle >= 0 && iTool != tool::Select)
            {
                auto const g = *modeling_gizmo();
                modeling_drag d;
                d.axis = handle;
                d.origin = g.first;
                d.direction = handle < 3 ? g.second[handle] : vec3{};
                d.startMouse = aPosition;
                if (iTool == tool::Rotate)
                    d.rotation = begin_rotate(handle, g, aPosition);
                if (auto const ray = iViewport.ray(aPosition))
                    d.startParameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second).value_or(0.0);
                m.begin_transform();
                iModelingDrag = d;
                return;
            }
            if (m.has_lattice())
                m.pick_lattice_point(modeling_view_of(), aPosition, toggle);
            else
                m.pick(modeling_view_of(), aPosition, toggle);
            iViewport.update();
        }
        void modeling_dragged(point const& aPosition)
        {
            if (!iModelingDrag)
                return;
            auto& d = *iModelingDrag;
            auto& m = *iModelingState;
            if (d.sculpt)
            {
                sculpt_at(aPosition);
                return;
            }
            mat44 transformation = mat44::identity();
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
                    if (snapping())
                        amount = scene_editing::snapped(amount, grid());
                    for (std::uint32_t r = 0u; r < 3u; ++r)
                        transformation[3][r] = d.direction[r] * amount;
                }
                else
                {
                    auto const from = std::abs(d.startParameter) > 1e-6 ? d.startParameter : gizmo_length(d.origin);
                    auto factor = *parameter / from;
                    if (snapping())
                        factor = scene_editing::snapped(factor, 0.1);
                    // (about the origin, along the axis: I + (f - 1) a a^T)
                    for (std::uint32_t c = 0u; c < 3u; ++c)
                        for (std::uint32_t r = 0u; r < 3u; ++r)
                            transformation[c][r] = (c == r ? 1.0 : 0.0) + (factor - 1.0) * d.direction[r] * d.direction[c];
                    for (std::uint32_t r = 0u; r < 3u; ++r)
                    {
                        scalar moved = 0.0;
                        for (std::uint32_t c = 0u; c < 3u; ++c)
                            moved += transformation[c][r] * d.origin[c];
                        transformation[3][r] = d.origin[r] - moved;
                    }
                }
            }
            else if (iTool == tool::Rotate)
            {
                if (!d.rotation)
                    return;
                auto const [a, angle] = rotate_dragged(*d.rotation, aPosition, d.origin);
                // (about the axis through the origin: Rodrigues' formula)
                auto const c = std::cos(angle), sn = std::sin(angle), t = 1.0 - c;
                scalar const R[3][3] = {
                    { t * a.x * a.x + c,       t * a.x * a.y - sn * a.z, t * a.x * a.z + sn * a.y },
                    { t * a.x * a.y + sn * a.z, t * a.y * a.y + c,       t * a.y * a.z - sn * a.x },
                    { t * a.x * a.z - sn * a.y, t * a.y * a.z + sn * a.x, t * a.z * a.z + c } };
                for (std::uint32_t row = 0u; row < 3u; ++row)
                    for (std::uint32_t col = 0u; col < 3u; ++col)
                        transformation[col][row] = R[row][col];
                for (std::uint32_t row = 0u; row < 3u; ++row)
                    transformation[3][row] = d.origin[row] - (R[row][0] * d.origin.x + R[row][1] * d.origin.y + R[row][2] * d.origin.z);
            }
            else
                return;
            if (!d.changed)
            {
                begin_change();
                d.changed = true;
            }
            m.transform(transformation);
            store_modeling_positions(m);
        }
        // (the moved vertices written to the scene: if only their positions changed, without touching it (see 
        // modeling_positions_changed); else (its topology changed) all of it stored, as usual)
        void store_modeling_positions(mesh_modeling& aState)
        {
            auto const revision = iModel->revision();
            aState.store_positions(*iModel, iDisplay != iModel);
            if (iModel->revision() == revision)
                modeling_positions_changed();
            else
                modeling_geometry_changed();
        }
        void modeling_released()
        {
            if (!iModelingDrag)
                return;
            bool const changed = iModelingDrag->changed;
            bool const sculpted = iModelingDrag->sculpt;
            iModelingDrag = std::nullopt;
            if (!changed)
                return;
            auto& m = *iModelingState;
            if (sculpted)
                me::recompute_normals(m.mesh(), to_rad(60.0));
            else
                m.end_transform();
            m.store(*iModel);
            end_change(false);
            modeling_geometry_changed();
        }
        // a dab of the sculpting brush where the mouse is (on the mesh)
        void sculpt_at(point const& aPosition)
        {
            auto& d = *iModelingDrag;
            auto& m = *iModelingState;
            auto& panel = *iModelingPanel;
            me::sculpt_stroke stroke;
            stroke.brush = static_cast<me::sculpt_brush>(modeling_panel::row_of(*panel.sculptBrush));
            stroke.radius = panel.sculptRadius->value();
            stroke.strength = panel.sculptStrength->value();
            stroke.symmetry = panel.sculptSymmetry->is_checked();
            vec3 delta{};
            vec3 at, normal;
            if (stroke.brush == me::sculpt_brush::Grab)
            {
                // (grabbed where first pressed; then moved across the view, in the plane facing it)
                auto const ray = iViewport.ray(aPosition);
                if (!ray)
                    return;
                if (!d.grabbed)
                {
                    auto const hit = m.pick_face(modeling_view_of(), aPosition);
                    if (!hit)
                        return;
                    d.grabbed = m.to_world(hit->second);
                    return;
                }
                auto const facing = (iViewport.eye() - *d.grabbed).normalized();
                auto const denominator = ray->second.dot(facing);
                if (std::abs(denominator) < 1e-12)
                    return;
                auto const now = ray->first + ray->second * ((*d.grabbed - ray->first).dot(facing) / denominator);
                delta = m.to_local_direction(now - *d.grabbed);
                at = m.to_local(*d.grabbed);
                normal = m.to_local_direction(facing);
                d.grabbed = now;
            }
            else
            {
                auto const hit = m.pick_face(modeling_view_of(), aPosition);
                if (!hit)
                    return;
                at = hit->second;
                normal = m.mesh().face_normal(hit->first);
            }
            if (!d.changed)
            {
                begin_change();
                d.changed = true;
            }
            me::sculpt(m.mesh(), m.topology(), stroke, at, normal, delta);
            store_modeling_positions(m);
        }
        bool modeling_key(key_code_e aKey, key_modifier aModifiers)
        {
            bool const ctrl = (aModifiers & key_modifier::CTRL) != key_modifier::None;
            auto const mode = [this](mesh_element_mode aMode)
            {
                iModelingPanel->set_mode(aMode);
                iModelingState->set_mode(aMode);
                iViewport.update();
                return true;
            };
            if (ctrl && aKey == KeyCode_a)
            {
                modeling_tool("select_all");
                return true;
            }
            if (ctrl)
                return false;
            switch (aKey)
            {
            case KeyCode_1:
                return mode(mesh_element_mode::Vertex);
            case KeyCode_2:
                return mode(mesh_element_mode::Edge);
            case KeyCode_3:
                return mode(mesh_element_mode::Face);
            case KeyCode_DELETE:
                modeling_tool("delete");
                return true;
            case KeyCode_ESCAPE:
                if (iModelingState->has_selection())
                    modeling_tool("select_none");
                else
                    iModeling.set_checked(false);
                return true;
            default:
                return false;
            }
        }
        // A tool of the Modeling panel used (see modeling_panel): one change (undone at once); the selection (where the tool makes 
        // new faces) made them
        void modeling_tool(std::string const& aTool)
        {
            if (!iModelingState)
                return;
            auto& m = *iModelingState;
            auto& poly = m.mesh();
            auto& panel = *iModelingPanel;
            if (aTool == "select_all" || aTool == "select_none")
            {
                aTool == "select_all" ? m.select_all() : m.clear_selection();
                iViewport.update();
                return;
            }
            if (aTool == "done")
            {
                iModeling.set_checked(false);
                return;
            }
            if (aTool == "sculpt_on" || aTool == "sculpt_off")
            {
                iViewport.update();
                return;
            }
            auto const faces = m.selected_faces();
            auto const anyFaces = std::find(faces.begin(), faces.end(), true) != faces.end();
            auto const facesOrAll = anyFaces ? faces : std::vector<bool>{};
            auto const edges = m.selected_edges();
            auto const vertices = m.selected_vertices();
            auto const axis_of = [](drop_list const& aList) { return modeling_panel::row_of(aList); };
            auto const center = [&]()
            {
                if (!vertices.empty())
                {
                    vec3 sum{};
                    for (auto const v : vertices)
                        sum += poly.position(v);
                    return sum / static_cast<scalar>(vertices.size());
                }
                auto const bounds = poly.bounds();
                return bounds.empty() ? vec3{} : bounds.center();
            };
            auto const need = [this](bool aOk, std::string const& aMessage)
            {
                if (!aOk)
                    status_bar().set_message(string{ aMessage });
                return aOk;
            };
            std::optional<std::vector<bool>> newSelection;
            bool structural = false;
            begin_change();
            try
            {
                if (aTool == "extrude")
                {
                    if (need(anyFaces, "Extrude: select faces"))
                        newSelection = me::extrude_faces(poly, faces, panel.extrudeDistance->value(), 
                            panel.extrudeShell->is_checked() ? me::extrude_direction::VertexNormals : me::extrude_direction::Normal);
                }
                else if (aTool == "inset")
                {
                    if (need(anyFaces, "Inset: select faces"))
                        newSelection = me::inset_faces(poly, faces, panel.insetDistance->value(), panel.insetIndividual->is_checked());
                }
                else if (aTool == "bevel")
                {
                    if (m.mode() == mesh_element_mode::Face)
                    {
                        if (need(anyFaces, "Bevel: select faces or edges"))
                            me::bevel_faces(poly, faces, panel.bevelDistance->value());
                    }
                    else if (need(!edges.empty(), "Bevel: select edges"))
                        newSelection = me::bevel_edges(poly, edges, panel.bevelDistance->value());
                }
                else if (aTool == "bridge")
                {
                    if (need(me::edge_chains(edges).size() == 2u, "Bridge: select two chains of edges"))
                        newSelection = me::bridge_edges(poly, edges);
                }
                else if (aTool == "fill")
                    newSelection = me::fill_holes(poly, edges);
                else if (aTool == "flip")
                    me::flip_faces(poly, anyFaces ? faces : std::vector<bool>(poly.faces.size(), true));
                else if (aTool == "weld")
                {
                    if (need(vertices.size() >= 2u, "Weld: select two or more vertices"))
                        me::weld_vertices(poly, vertices);
                }
                else if (aTool == "weld_distance")
                    status_bar().set_message(string{ "Welded " + std::to_string(me::weld_by_distance(poly, panel.weldDistance->value(), vertices)) + " vertices" });
                else if (aTool == "delete")
                {
                    if (m.mode() == mesh_element_mode::Face)
                        me::delete_faces(poly, faces);
                    else if (m.mode() == mesh_element_mode::Edge)
                        me::dissolve_edges(poly, edges);
                    else
                        me::delete_vertices(poly, vertices);
                }
                else if (aTool == "dissolve")
                    me::dissolve_edges(poly, edges);
                else if (aTool == "merge_groups")
                {
                    if (need(anyFaces, "Join faces: select faces"))
                        me::merge_groups(poly, faces);
                }
                else if (aTool == "cut")
                {
                    vec3 normal{};
                    normal[axis_of(*panel.cutAxis)] = 1.0;
                    me::cut_faces(poly, facesOrAll, me::plane3{ center(), normal });
                }
                else if (aTool == "subdivide")
                    me::subdivide_faces(poly, facesOrAll, panel.subdivideSmooth->is_checked());
                else if (aTool == "hard" || aTool == "soft")
                {
                    if (need(!edges.empty(), "Select edges"))
                        me::set_hard_edges(poly, edges, aTool == "hard", to_rad(panel.normalsAngle->value()));
                }
                else if (aTool == "smooth")
                    me::smooth(poly, vertices, panel.smoothStrength->value(), static_cast<std::uint32_t>(panel.smoothIterations->value()), panel.smoothVolume->is_checked());
                else if (aTool == "lattice")
                {
                    auto const r = static_cast<std::uint32_t>(panel.latticeResolution->value());
                    m.begin_lattice({ r, r, r });
                    status_bar().set_message(string{ "Lattice: click its points, drag them with the gizmo; then Apply (or Cancel)" });
                }
                else if (aTool == "lattice_apply" || aTool == "lattice_cancel")
                    m.end_lattice(aTool == "lattice_apply");
                else if (aTool == "bend" || aTool == "twist" || aTool == "taper")
                {
                    auto const axis = axis_of(*panel.warpAxis);
                    auto const amount = panel.warpAmount->value();
                    if (aTool == "taper")
                        me::warp(poly, vertices, me::warp_kind::Taper, axis, amount / 100.0);
                    else
                        me::warp(poly, vertices, aTool == "bend" ? me::warp_kind::Bend : me::warp_kind::Twist, axis, to_rad(amount), (axis + 2u) % 3u);
                }
                else if (aTool == "displace")
                    me::displace(poly, vertices, panel.displaceAmount->value(), panel.displaceFrequency->value(), static_cast<std::uint32_t>(panel.displaceSeed->value()));
                else if (aTool == "boolean" || aTool == "merge")
                {
                    auto const other = panel.other_node();
                    if (need(other.has_value(), "Choose the other node"))
                    {
                        auto const otherWorld = world_of(*other);
                        auto const otherMesh = me::from_scene(*iModel, iModel->node(*other).mesh());
                        auto const toThis = scene_editing::inverse(m.world());
                        if (otherWorld && toThis)
                        {
                            auto const transformation = *toThis * *otherWorld;
                            if (aTool == "merge")
                                me::append_mesh(poly, otherMesh, transformation);
                            else
                                poly = me::boolean(poly, otherMesh, static_cast<me::boolean_operation>(modeling_panel::row_of(*panel.booleanOperation)), transformation);
                            if (panel.removeOther->is_checked())
                            {
                                // (the other node removed: the nodes after it renumbered, so the state made again for this one's new number)
                                auto const node = m.node();
                                auto const meshIndex = m.mesh_index();
                                auto const world = m.world();
                                auto result = poly;
                                iModel->remove_node(*other);
                                structural = true;
                                auto const renumbered = node > *other ? node - 1u : node;
                                iModelingState.emplace(*iModel, renumbered, meshIndex, world);
                                iModelingState->mesh() = std::move(result);
                                iSelection = renumbered;
                                iSelected = { renumbered };
                            }
                        }
                    }
                }
                else if (aTool == "separate" || aTool == "separate_parts")
                {
                    std::vector<std::vector<bool>> parts;
                    if (aTool == "separate")
                    {
                        if (need(anyFaces, "Separate: select faces"))
                            parts.push_back(faces);
                    }
                    else
                    {
                        parts = me::connected_parts(poly);
                        if (!parts.empty())
                            parts.erase(parts.begin());
                    }
                    if (!parts.empty())
                    {
                        std::vector<bool> taken(poly.faces.size(), false);
                        auto const trs = scene_editing::node_trs(iModel->node(m.node()));
                        auto const parent = parent_of(m.node());
                        auto const baseName = iModel->node(m.node()).name().has_value() ? iModel->node(m.node()).name().value().to_std_string() : std::string{ "part" };
                        for (auto const& part : parts)
                        {
                            auto const newMesh = me::add_to_scene(me::extract_faces(poly, part), *iModel, unique_name(baseName + " part"));
                            auto const n = iModel->add_node(unique_name(baseName + " part"), trs, parent ? *parent : scene_graph::invalid_index, newMesh);
                            if (!parent)
                                attach_root(n);
                            for (std::size_t f = 0u; f < part.size(); ++f)
                                taken[f] = taken[f] || part[f];
                        }
                        me::delete_faces(poly, taken);
                        structural = true;
                    }
                }
                else if (aTool == "remesh")
                    poly = me::voxel_remesh(poly, panel.remeshCell->value(), static_cast<std::uint32_t>(panel.remeshSmoothing->value()));
                else if (aTool == "simplify")
                    me::simplify(poly, static_cast<std::size_t>(poly.faces.size() * panel.simplifyPercent->value() / 100.0));
                else if (aTool == "mirror")
                    me::mirror(poly, facesOrAll, axis_of(*panel.mirrorAxis), 0.0, true, panel.mirrorWeld->is_checked());
                else if (aTool == "plane_cut")
                {
                    vec3 normal{};
                    normal[axis_of(*panel.planeCutAxis)] = 1.0;
                    me::plane_cut(poly, me::plane3{ center(), normal }, static_cast<me::plane_cut_keep>(modeling_panel::row_of(*panel.planeCutKeep)), panel.planeCutFill->is_checked());
                }
                else if (aTool == "project_uv")
                {
                    auto const scale = panel.uvScale->value();
                    me::project_uvs(poly, static_cast<me::uv_projection>(modeling_panel::row_of(*panel.uvProjection)), axis_of(*panel.uvAxis), vec2{ scale, scale }, vec2{}, facesOrAll);
                }
                else if (aTool == "unwrap")
                    status_bar().set_message(string{ std::to_string(me::unwrap_uvs(poly, to_rad(panel.unwrapAngle->value()), true, 0.01, facesOrAll)) + " charts" });
                else if (aTool == "normals")
                    me::recompute_normals(poly, to_rad(panel.normalsAngle->value()), facesOrAll);
                else if (aTool == "hard_by_angle")
                    me::hard_edges_by_angle(poly, to_rad(panel.normalsAngle->value()));
                else if (aTool == "tangents")
                    me::recompute_tangents(poly);
            }
            catch (std::exception const& e)
            {
                status_bar().set_message(string{ aTool + ": " + e.what() });
            }
            m.store(*iModel);
            if (newSelection)
                m.select_faces(*newSelection);
            end_change(structural);
            modeling_geometry_changed();
            if (structural)
                update_modeling_nodes();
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
            iRotation[0].set_value(to_deg(euler.x), false);
            iRotation[1].set_value(to_deg(euler.y), false);
            iRotation[2].set_value(to_deg(euler.z), false);
            remember_transform_boxes();
            iUpdatingInspector = false;
        }
        void remember_transform_boxes()
        {
            std::uint32_t row = 0u;
            for (auto* boxes : { &iTranslation, &iRotation, &iScale })
            {
                for (std::uint32_t a = 0u; a < 3u; ++a)
                    iShownTransform[row][a] = (*boxes)[a].value();
                ++row;
            }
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
            // (structural: a component may refer to a model (see update_display))
            end_change(true);
            status_bar().set_message("Game components applied"_t);
            // (the scene's "editor" component's grid and shadows, if they were changed)
            update_grid();
            update_shadows();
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
            if (iSelected.size() > 1u)
                info += " (+" + std::to_string(iSelected.size() - 1u) + " selected)";
            iSelectionInfo->set_text(string{ info });
        }
        void update_camera_info()
        {
            if (!iCameraInfo)
                return;
            auto const eye = iViewport.eye();
            std::ostringstream text;
            text.precision(1);
            auto const mode = iViewport.mode();
            text << std::fixed << (mode == scene_viewport::camera_mode::Fly ? "Fly" : mode == scene_viewport::camera_mode::Walk ? "1PV" : 
                mode == scene_viewport::camera_mode::Chase ? "3PV" : mode == scene_viewport::camera_mode::Isometric ? "Isometric" : "Orbit") << "  (" << eye.x << ", " << eye.y << ", " << eye.z << ")";
            iCameraInfo->set_text(string{ text.str() });
        }
    private:
        // the view: picking, gizmos and keys
        std::optional<node_index> pick(point const& aPosition) const
        {
            if (auto const hit = pick_nearest(aPosition))
                return hit->second;
            return {};
        }
        // (the node picked, and how far along the ray it is)
        // (aLocked: locked nodes picked too (e.g. to place on), else not (as selecting))
        std::optional<std::pair<scalar, node_index>> pick_nearest(point const& aPosition, bool aLocked = false) const
        {
            auto const ray = iViewport.ray(aPosition);
            if (!ray)
                return {};
            auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
            std::optional<std::pair<scalar, node_index>> nearest;
            for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
            {
                // (n.b. not a hidden one, nor a locked one unless aLocked: see toggle_flag)
                if (!world[n] || hidden(n) || (!aLocked && locked(n)))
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
            // (the models referred to: picking their referring nodes)
            for_each_model_mesh([&](node_index aOwner, mat44 const& aWorld, std::pair<vec3, vec3> const& aBounds)
            {
                if (hidden(aOwner) || (!aLocked && locked(aOwner)))
                    return;
                auto const inverse = scene_editing::inverse(aWorld);
                if (!inverse)
                    return;
                auto const localOrigin = scene_editing::transform_point(*inverse, ray->first);
                auto const localDirection = scene_editing::transform_direction(*inverse, ray->second);
                if (auto const t = scene_editing::ray_box(localOrigin, localDirection, aBounds.first, aBounds.second))
                {
                    auto const distance = (scene_editing::transform_point(aWorld, localOrigin + localDirection * *t) - ray->first).magnitude();
                    if (!nearest || distance < nearest->first)
                        nearest.emplace(distance, aOwner);
                }
            });
            return nearest;
        }
        // a node drawn (and picked) as a marker: no mesh and no children (e.g. a spawn point or a light)
        // (the hierarchy's toggles: visibility (its eyes) and locks (its padlocks): a node hidden or locked in the editor has its 
        // "hidden_in_editor" or "locked_in_editor" flag (a game component in its glTF extras, not its extensions: not the game's), so
        // that it is saved with the scene, undone, and kept as nodes are renumbered; and so are its descendants (a model's too): hidden,
        // not drawn in the view (nor picked there); locked, not picked there (but placed on: see place_brush) and with no gizmo (so not
        // moved there), though selected and changed in the hierarchy and inspector; see update_hidden)
        static constexpr char const* HiddenInEditor = "hidden_in_editor";
        static constexpr char const* LockedInEditor = "locked_in_editor";
        bool flag(node_index aNode, char const* aFlag) const
        {
            if (aNode >= iModel->node_count())
                return false;
            auto const extras = iModel->node(aNode).extras().to_std_string();
            return game::with_scene_component(extras, aFlag, false) != extras;
        }
        // whether a node is hidden or locked (its own flag, or an ancestor's): of the displayed scene (a model's nodes after the scene's)
        bool hidden(node_index aNode) const
        {
            return aNode < iHiddenNodes.size() && iHiddenNodes[aNode];
        }
        bool locked(node_index aNode) const
        {
            return aNode < iLockedNodes.size() && iLockedNodes[aNode];
        }
        // (the nodes flagged, or with a flagged ancestor)
        std::vector<bool> flagged(char const* aFlag) const
        {
            auto const& display = iDisplay ? *iDisplay : *iModel;
            std::vector<node_index> parents(display.node_count(), scene_graph::invalid_index);
            for (node_index n = 0u; n < display.node_count(); ++n)
                for (auto child : display.node(n).children())
                    if (child < parents.size())
                        parents[child] = n;
            std::vector<std::optional<bool>> known(display.node_count());
            std::function<bool(node_index)> is_flagged = [&](node_index aNode) -> bool
            {
                if (known[aNode])
                    return *known[aNode];
                // (n.b. a model's nodes (after the scene's) have no flags of their own)
                known[aNode] = (aNode < iModel->node_count() && aNode < iDisplayFirst && flag(aNode, aFlag)) || 
                    (parents[aNode] != scene_graph::invalid_index && is_flagged(parents[aNode]));
                return *known[aNode];
            };
            std::vector<bool> result(display.node_count(), false);
            for (node_index n = 0u; n < display.node_count(); ++n)
                result[n] = is_flagged(n);
            return result;
        }
        void update_hidden()
        {
            auto hiddenNodes = flagged(HiddenInEditor);
            auto lockedNodes = flagged(LockedInEditor);
            if (hiddenNodes != iHiddenNodes || lockedNodes != iLockedNodes)
            {
                iHiddenNodes = std::move(hiddenNodes);
                iLockedNodes = std::move(lockedNodes);
                iViewport.set_hidden_nodes(iHiddenNodes);
                iHierarchy.update();
                iViewport.update();
            }
        }
        // (a toggle clicked: the node (the selection, if it is in it) and its descendants flagged, or not if it is: undoably)
        void toggle_flag(node_index aNode, char const* aFlag)
        {
            if (aNode >= iModel->node_count())
                return;
            bool const set = !(aFlag == HiddenInEditor ? hidden(aNode) : locked(aNode));
            std::vector<node_index> targets = selected(aNode) ? iSelected : std::vector<node_index>{ aNode };
            begin_change();
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (std::any_of(targets.begin(), targets.end(), [&](node_index aTarget) { return is_self_or_descendant(n, aTarget); }))
                    iModel->node(n).set_extras(string{ game::with_scene_component(iModel->node(n).extras().to_std_string(), aFlag, set) });
            end_change(false);
            update_hidden();
            update_actions();
            iViewport.update();
        }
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
            if (iModelingState)
                return modeling_gizmo();
            // (none if any of the selection is locked: it isn't moved in the view, see toggle_flag)
            if (!iSelection || iTool == tool::Select || paint_mode() || std::any_of(iSelected.begin(), iSelected.end(), [&](node_index n) { return locked(n); }))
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
            if (iTool == tool::Rotate)
                return rotation_handle_at(aPosition, *g);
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
        // ---- the rotation gizmo: a ring about each of its axes (in their colours; their halves away from the camera faint), a ring 
        // about the view's direction around them, and within them (off the rings) a sphere that turns the selection freely, as a 
        // trackball; a ring's angle is the mouse's around the gizmo's centre (so the selection turns with it), or along the ring's 
        // tangent if it is edge on; snapped to 15 degrees ----
        // (a ring about an axis: points around it (world), the last the first)
        static std::vector<vec3> ring_points(vec3 const& aOrigin, vec3 const& aAxis, scalar aRadius, std::uint32_t aSegments = 64u)
        {
            auto const helper = std::abs(aAxis.x) < 0.9 ? vec3{ 1.0, 0.0, 0.0 } : vec3{ 0.0, 1.0, 0.0 };
            auto const u = aAxis.cross(helper).normalized();
            auto const v = aAxis.cross(u).normalized();
            std::vector<vec3> result;
            for (std::uint32_t s = 0u; s <= aSegments; ++s)
            {
                auto const t = 2.0 * std::numbers::pi * s / aSegments;
                result.push_back(aOrigin + (u * std::cos(t) + v * std::sin(t)) * aRadius);
            }
            return result;
        }
        // (the camera's axes (world, unit): 0 right, 1 up, 2 back)
        vec3 camera_axis(std::uint32_t aAxis) const
        {
            auto const camera = iViewport.camera_world();
            return vec3{ camera[aAxis][0], camera[aAxis][1], camera[aAxis][2] }.normalized();
        }
        // (a sphere's radius on the screen)
        std::optional<scalar> screen_radius(vec3 const& aCentre, scalar aRadius) const
        {
            auto const centre = iViewport.project(aCentre);
            auto const edge = iViewport.project(aCentre + camera_axis(0u) * aRadius);
            if (!centre || !edge)
                return {};
            return (*edge - *centre).magnitude();
        }
        // (a node's own axes (world, unit))
        std::array<vec3, 3> world_axes(node_index aNode) const
        {
            std::array<vec3, 3> axes{ vec3{ 1.0, 0.0, 0.0 }, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, 0.0, 1.0 } };
            if (auto const world = world_of(aNode))
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    auto const axis = scene_editing::transform_direction(*world, axes[a]);
                    if (axis.magnitude() > 1e-9)
                        axes[a] = axis.normalized();
                }
            return axes;
        }
        // (a world axis in the space of a node whose own axes are those given)
        static vec3 local_axis(std::array<vec3, 3> const& aAxes, vec3 const& aWorldAxis)
        {
            vec3 const local{ aWorldAxis.dot(aAxes[0]), aWorldAxis.dot(aAxes[1]), aWorldAxis.dot(aAxes[2]) };
            return local.magnitude() > 1e-9 ? local.normalized() : vec3{ 0.0, 1.0, 0.0 };
        }
        // (which of the rotation gizmo's handles is at a position: an axis's ring (0-2; its near half before its far), the view ring, 
        // within the rings (FreeRotation), else none (-1))
        int rotation_handle_at(point const& aPosition, std::pair<vec3, std::array<vec3, 3>> const& aGizmo) const
        {
            auto const& origin = aGizmo.first;
            auto const radius = gizmo_length(origin);
            auto const centre = iViewport.project(origin);
            auto const screenRadius = screen_radius(origin, radius);
            if (!centre || !screenRadius)
                return -1;
            auto const toEye = iViewport.eye() - origin;
            scalar const reach = 8.0_dip;
            int nearest = -1;
            scalar nearestDistance = reach;
            for (int a = 0; a < 3; ++a)
            {
                auto const points = ring_points(origin, aGizmo.second[a], radius);
                for (std::size_t s = 1u; s < points.size(); ++s)
                {
                    auto const from = iViewport.project(points[s - 1u]);
                    auto const to = iViewport.project(points[s]);
                    if (!from || !to)
                        continue;
                    bool const nearSide = ((points[s - 1u] + points[s]) * 0.5 - origin).dot(toEye) >= 0.0;
                    auto const distance = scene_editing::distance_to_segment(aPosition, *from, *to) + (nearSide ? 0.0 : reach / 2.0);
                    if (distance < nearestDistance)
                    {
                        nearest = a;
                        nearestDistance = distance;
                    }
                }
            }
            if (nearest >= 0)
                return nearest;
            auto const fromCentre = (aPosition - *centre).magnitude();
            if (std::abs(fromCentre - *screenRadius * ViewRingScale) < reach)
                return ViewRing;
            if (fromCentre < *screenRadius)
                return FreeRotation;
            return -1;
        }
        // (a drag of the rotation gizmo begun)
        rotate_drag begin_rotate(int aHandle, std::pair<vec3, std::array<vec3, 3>> const& aGizmo, point const& aPosition) const
        {
            auto const& origin = aGizmo.first;
            auto const radius = gizmo_length(origin);
            auto const toEye = (iViewport.eye() - origin).normalized();
            rotate_drag r;
            r.handle = aHandle;
            r.startMouse = aPosition;
            r.centre = iViewport.project(origin).value_or(aPosition);
            r.radius = std::max(screen_radius(origin, radius).value_or(1.0), 1.0);
            r.right = camera_axis(0u);
            r.up = camera_axis(1u);
            r.axis = aHandle == ViewRing ? toEye : aHandle >= 0 && aHandle < 3 ? aGizmo.second[aHandle] : vec3{};
            r.lastAngle = std::atan2(aPosition.y - r.centre.y, aPosition.x - r.centre.x);
            if (aHandle >= 0 && aHandle < 3 && std::abs(r.axis.dot(toEye)) < 0.2)
            {
                // (edge on: the way the ring turns, on the screen, at the point on it nearest where it was grabbed)
                r.around = false;
                std::optional<vec3> grabbed;
                scalar nearest = std::numeric_limits<scalar>::max();
                for (auto const& p : ring_points(origin, r.axis, radius))
                    if (auto const onScreen = iViewport.project(p))
                        if (auto const distance = (*onScreen - aPosition).magnitude(); distance < nearest)
                        {
                            nearest = distance;
                            grabbed = p;
                        }
                if (grabbed)
                {
                    auto const from = iViewport.project(*grabbed);
                    auto const to = iViewport.project(*grabbed + r.axis.cross(*grabbed - origin) * 0.01);
                    if (from && to && (*to - *from).magnitude() > 1e-9)
                    {
                        auto const way = *to - *from;
                        r.tangent = vec2{ way.x, way.y } / way.magnitude();
                    }
                }
            }
            return r;
        }
        // (a drag of the rotation gizmo: the axis (world, unit) and angle turned through since it began)
        std::pair<vec3, scalar> rotate_dragged(rotate_drag& aDrag, point const& aPosition, vec3 const& aOrigin) const
        {
            if (aDrag.handle == FreeRotation)
            {
                // (a trackball: across, about the camera's up; up and down, about its right (a drag of the sphere's radius about a radian))
                auto const k = 1.0 / aDrag.radius;
                auto const q = scene_graph::scene_graph_3d::multiply(
                    scene_graph::scene_graph_3d::axis_angle(aDrag.up, (aPosition.x - aDrag.startMouse.x) * k),
                    scene_graph::scene_graph_3d::axis_angle(aDrag.right, (aPosition.y - aDrag.startMouse.y) * k));
                auto const w = std::clamp<scalar>(q[3], -1.0, 1.0);
                auto const s = std::sqrt(1.0 - w * w);
                if (s < 1e-9)
                    return { aDrag.up, 0.0 };
                return { vec3{ q[0], q[1], q[2] } / s, 2.0 * std::acos(w) };
            }
            if (aDrag.around)
            {
                // (n.b. the screen's y is down: the mouse turning anticlockwise (as seen) about an axis towards the camera, positive)
                auto const angle = std::atan2(aPosition.y - aDrag.centre.y, aPosition.x - aDrag.centre.x);
                auto delta = angle - aDrag.lastAngle;
                if (delta > std::numbers::pi)
                    delta -= 2.0 * std::numbers::pi;
                else if (delta < -std::numbers::pi)
                    delta += 2.0 * std::numbers::pi;
                aDrag.lastAngle = angle;
                aDrag.angle += aDrag.axis.dot(iViewport.eye() - aOrigin) >= 0.0 ? -delta : delta;
            }
            else
                aDrag.angle = ((aPosition.x - aDrag.startMouse.x) * aDrag.tangent.x + (aPosition.y - aDrag.startMouse.y) * aDrag.tangent.y) / aDrag.radius;
            auto angle = aDrag.angle;
            if (snapping())
                angle = scene_editing::snapped(angle, to_rad(15.0));
            return { aDrag.axis, angle };
        }
        void left_pressed(point const& aPosition, key_modifier aModifiers)
        {
            iViewport.set_focus();
            if (iModelingState)
            {
                modeling_pressed(aPosition, aModifiers);
                return;
            }
            auto const handle = gizmo_handle_at(aPosition);
            if (handle >= 0)
            {
                // (Alt, or clone mode (the Duplicate button): the selection cloned (see clone_selection) once the handle is dragged (a
                // click clones nothing), and the copies (then the selection) dragged: one change, undone at once)
                bool const clone = (aModifiers & key_modifier::ALT) != key_modifier::None || iDuplicate.is_checked();
                auto const g = *gizmo();
                drag d;
                d.clone = clone;
                // (and Shift: copies painted: see drag_paint)
                d.paint = clone && iTool == tool::Move && (aModifiers & key_modifier::SHIFT) != key_modifier::None;
                d.axis = handle;
                capture_starts(d);
                d.origin = g.first;
                d.direction = handle < 3 ? g.second[handle] : vec3{};
                d.startMouse = aPosition;
                if (iTool == tool::Rotate)
                {
                    d.rotation = begin_rotate(handle, g, aPosition);
                    d.primaryAxes = g.second;
                    for (auto n : iSelected)
                        d.startAxes.push_back(world_axes(n));
                }
                if (iTool == tool::Move)
                    if (auto const span = selection_span(d.direction))
                        d.span = std::make_pair(span->first - d.origin.dot(d.direction), span->second - d.origin.dot(d.direction));
                if (auto const ray = iViewport.ray(aPosition))
                    d.startParameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second).value_or(0.0);
                iDrag = d;
                return;
            }
            if (paint_mode())
            {
                begin_stroke((aModifiers & key_modifier::SHIFT) != key_modifier::None);
                paint_at(aPosition);
                return;
            }
            // (Ctrl or Shift: the picked node added to the selection (made its primary), or taken out of it if already in it)
            auto const picked = pick(aPosition);
            if ((aModifiers & (key_modifier::CTRL | key_modifier::SHIFT)) != key_modifier::None)
            {
                if (!picked)
                    return;
                auto selection = iSelected;
                if (selected(*picked))
                {
                    std::erase(selection, *picked);
                    select(selection.empty() ? std::nullopt : std::optional<node_index>{ selection.back() }, selection, true);
                }
                else
                {
                    selection.push_back(*picked);
                    select(picked, selection, true);
                }
                return;
            }
            if (brush_mode())
            {
                place_brush(aPosition);
                return;
            }
            select(picked);
        }
        void left_dragged(point const& aPosition)
        {
            if (iModelingState)
            {
                modeling_dragged(aPosition);
                return;
            }
            if (iStroke)
            {
                paint_at(aPosition);
                return;
            }
            if (!iDrag || !iSelection)
                return;
            auto& d = *iDrag;
            // (a clone's click (Alt+click) not a drag (and no copies made), unless the mouse moves more than a little)
            if (d.paint)
            {
                if (!d.moved && (aPosition - d.startMouse).magnitude() < 4.0_dip)
                    return;
                d.moved = true;
                drag_paint(d, aPosition);
                return;
            }
            if (d.clone && !d.moved)
            {
                if ((aPosition - d.startMouse).magnitude() < 4.0_dip)
                    return;
                d.moved = true;
                clone_selection(d);
                if (!iSelection)
                    return;
            }
            auto trs = d.start;
            // (the rest of the selection's: from their starts)
            std::function<scene_graph::i_node::trs_transform(node_index, std::size_t)> others;
            if (iTool == tool::Move || iTool == tool::Scale)
            {
                auto const ray = iViewport.ray(aPosition);
                if (!ray)
                    return;
                auto const parameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second);
                if (!parameter)
                    return;
                // (a world position to a node's parent's space)
                auto const to_parent = [&](node_index aNode, vec3 const& aWorldPosition)
                {
                    auto const parent = parent_of(aNode);
                    auto const parentWorld = parent ? world_of(*parent) : std::nullopt;
                    auto const inverseParent = parentWorld ? scene_editing::inverse(*parentWorld) : std::nullopt;
                    return inverseParent ? scene_editing::transform_point(*inverseParent, aWorldPosition) : aWorldPosition;
                };
                if (iTool == tool::Move)
                {
                    auto amount = *parameter - d.startParameter;
                    // (snapped: the axis's coordinate on the grid; a clone's (see clone_selection), by whole steps of the selection's 
                    // length along the axis (at least one), so that the copies are beside the originals: no gap, no overlap)
                    auto worldPosition = d.origin + d.direction * amount;
                    if (snapping() && d.clone && d.step)
                    {
                        auto const length = d.direction.magnitude();
                        auto steps = std::round(amount * length / *d.step);
                        if (steps == 0.0)
                            steps = amount < 0.0 ? -1.0 : 1.0;
                        worldPosition = d.origin + d.direction.normalized() * (steps * *d.step);
                    }
                    else if (snapping())
                    {
                        // (whichever is put on the grid nearest where it would be: its origin, or the selection's near or far side along 
                        // the axis (so a selection whose size isn't a multiple of the grid's (e.g. resized while not snapping) can have its 
                        // sides on the grid))
                        auto& at = worldPosition[static_cast<std::uint32_t>(d.axis)];
                        auto best = scene_editing::snapped(at, grid());
                        if (d.span)
                            for (auto const side : { d.span->first, d.span->second })
                            {
                                auto const candidate = scene_editing::snapped(at + side, grid()) - side;
                                if (std::abs(candidate - at) < std::abs(best - at))
                                    best = candidate;
                            }
                        at = best;
                    }
                    // (to the parent's space)
                    trs.translation = to_parent(*iSelection, worldPosition);
                    // (the rest of the selection moved as far)
                    others = [&d, to_parent, moved = worldPosition - d.origin](node_index aNode, std::size_t aIndex)
                    {
                        auto other = d.starts[aIndex];
                        other.translation = to_parent(aNode, d.startPositions[aIndex] + moved);
                        return other;
                    };
                }
                else
                {
                    // (the handle's length: the ratio of the distances along it from the origin)
                    auto const from = std::abs(d.startParameter) > 1e-6 ? d.startParameter : gizmo_length(d.origin);
                    auto factor = std::max(*parameter / from, 0.001);
                    auto const scaled = [this, factor](scalar aStart)
                    {
                        auto value = aStart * factor;
                        if (snapping())
                            value = std::max(scene_editing::snapped(value, 0.1), 0.1);
                        return std::max(value, 0.001);
                    };
                    trs.scale[static_cast<std::uint32_t>(d.axis)] = scaled(d.start.scale[static_cast<std::uint32_t>(d.axis)]);
                    // (the rest of the selection scaled as much, along their own axes)
                    others = [&d, scaled](node_index, std::size_t aIndex)
                    {
                        auto other = d.starts[aIndex];
                        other.scale[static_cast<std::uint32_t>(d.axis)] = scaled(other.scale[static_cast<std::uint32_t>(d.axis)]);
                        return other;
                    };
                }
            }
            else if (iTool == tool::Rotate)
            {
                if (!d.rotation)
                    return;
                // (turned about the axis (world) through its own origin: the axis in its own space (its axes as it began))
                auto const [worldAxis, angle] = rotate_dragged(*d.rotation, aPosition, d.origin);
                trs.rotation = scene_graph::scene_graph_3d::multiply(d.start.rotation, 
                    scene_graph::scene_graph_3d::axis_angle(local_axis(d.primaryAxes, worldAxis), angle));
                // (the rest of the selection turned as far, about their own origins)
                others = [&d, worldAxis, angle](node_index, std::size_t aIndex)
                {
                    auto other = d.starts[aIndex];
                    if (aIndex < d.startAxes.size())
                        other.rotation = scene_graph::scene_graph_3d::multiply(other.rotation, 
                            scene_graph::scene_graph_3d::axis_angle(local_axis(d.startAxes[aIndex], worldAxis), angle));
                    return other;
                };
            }
            if (!d.changed)
            {
                begin_change();
                d.changed = true;
            }
            // (n.b. the nodes whose ancestors are selected move with them)
            auto const roots = selection_roots();
            auto const is_root = [&](node_index aNode) { return std::find(roots.begin(), roots.end(), aNode) != roots.end(); };
            if (is_root(*iSelection))
                iModel->node(*iSelection).set_trs(trs);
            if (others)
                for (std::size_t i = 0u; i < iSelected.size() && i < d.starts.size(); ++i)
                    if (iSelected[i] != *iSelection && is_root(iSelected[i]))
                        iModel->node(iSelected[i]).set_trs(others(iSelected[i], i));
            update_inspector_transform();
            update_display(false);
            iViewport.update();
        }
        void left_released()
        {
            if (iModelingState)
            {
                modeling_released();
                return;
            }
            if (iStroke)
            {
                end_stroke();
                return;
            }
            if (!iDrag)
                return;
            bool const changed = iDrag->changed;
            iDrag = std::nullopt;
            if (changed)
                end_change(false);
        }
        // (a drag's starts: the primary's transformation, and the selection's (local and world positions))
        void capture_starts(drag& aDrag) const
        {
            aDrag.start = scene_editing::node_trs(iModel->node(*iSelection));
            aDrag.starts.clear();
            aDrag.startPositions.clear();
            for (auto n : iSelected)
            {
                aDrag.starts.push_back(scene_editing::node_trs(iModel->node(n)));
                auto const world = world_of(n);
                aDrag.startPositions.push_back(world ? scene_editing::translation_of(*world) : vec3{});
            }
        }
        // (a clone's drag begun: the selection duplicated where it is (the copies the selection) as the 
        // drag's change begins, and the drag's starts the copies')
        // (Alt+Shift+drag on a gizmo handle (Move): copies of the selection painted along the handle's axis, each beside the one before
        // (by whole lengths of the selection along the axis: no gap, no overlap): as it is dragged, every place between the originals 
        // and the mouse (at least one length on) not yet painted given a copy, which stays (dragged back, none taken away; dragged past 
        // the originals, painted the other way too); the copy where the mouse is selected; one change, undone at once)
        void drag_paint(drag& aDrag, point const& aPosition)
        {
            if (!aDrag.painting)
            {
                // (the paint's start: the originals, and their length along the axis)
                aDrag.painting = true;
                aDrag.paintPrimary = iSelection;
                aDrag.paintOriginals = iSelected;
                if (auto const span = selection_span(aDrag.direction.normalized()); span && span->second - span->first > 1e-6)
                    aDrag.step = span->second - span->first;
                begin_change();
                aDrag.changed = true;
            }
            if (!aDrag.step || aDrag.paintOriginals.empty())
                return;
            auto const ray = iViewport.ray(aPosition);
            if (!ray)
                return;
            auto const parameter = scene_editing::line_parameter(aDrag.origin, aDrag.direction, ray->first, ray->second);
            if (!parameter)
                return;
            auto const amount = (*parameter - aDrag.startParameter) * aDrag.direction.magnitude();
            int at = static_cast<int>(std::lround(amount / *aDrag.step));
            if (at == 0)
                at = amount < 0.0 ? -1 : 1;
            // (every place from the originals to the mouse painted: a copy of the originals, as many lengths on)
            for (int place = (at > 0 ? 1 : -1); ; place += (at > 0 ? 1 : -1))
            {
                if (!aDrag.painted.contains(place))
                {
                    select(aDrag.paintPrimary, aDrag.paintOriginals, true);
                    duplicate(false);
                    if (!iSelection)
                        return;
                    move_selection(aDrag.direction.normalized() * (*aDrag.step * static_cast<scalar>(place)));
                    aDrag.painted[place] = iSelected;
                }
                if (place == at)
                    break;
            }
            // (the copy where the mouse is selected)
            auto const& current = aDrag.painted[at];
            if (iSelected != current)
                select(current.front(), current, true);
            update_display(false);
            iViewport.update();
        }
        // (the selection (its roots) moved by a world offset: within a change)
        void move_selection(vec3 const& aOffset)
        {
            for (auto n : selection_roots())
            {
                auto const world = world_of(n);
                if (!world)
                    continue;
                auto const position = scene_editing::translation_of(*world) + aOffset;
                auto const parent = parent_of(n);
                auto const parentWorld = parent ? world_of(*parent) : std::nullopt;
                auto const inverseParent = parentWorld ? scene_editing::inverse(*parentWorld) : std::nullopt;
                auto trs = scene_editing::node_trs(iModel->node(n));
                trs.translation = inverseParent ? scene_editing::transform_point(*inverseParent, position) : position;
                iModel->node(n).set_trs(trs);
            }
        }
        void clone_selection(drag& aDrag)
        {
            begin_change();
            aDrag.changed = true;
            duplicate(false);
            if (iSelection)
            {
                capture_starts(aDrag);
                if (auto const span = selection_span(aDrag.direction.normalized()); span && span->second - span->first > 1e-6)
                    aDrag.step = span->second - span->first;
            }
        }
        bool key(key_code_e aKey, key_modifier aModifiers)
        {
            if (iModelingState && modeling_key(aKey, aModifiers))
                return true;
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
            case KeyCode_g:
                iShowGrid.set_checked(!iShowGrid.is_checked());
                iViewport.show_grid(iShowGrid.is_checked());
                return true;
            case KeyCode_DELETE:
                remove_selection();
                return true;
            case KeyCode_ESCAPE:
                // (brush or paint mode left, else the selection cleared)
                if (brush_mode())
                    iAddBrush.set_checked(false);
                else if (paint_mode())
                    iPaint.set_checked(false);
                else
                    select(std::nullopt);
                return true;
            default:
                return false;
            }
        }
    private:
        // the overlay: selection, markers and gizmo, drawn over the scene (the grid is drawn with it: see scene_viewport) (n.b. the canvas's logical coordinates are y up)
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
            auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
            color const selectionColor = color::Orange;
            // markers: nodes without meshes (spawn points by team, lights, monster spawns, others)
            for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
            {
                if (!world[n] || !is_marker(n) || hidden(n))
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
                bool const selected = this->selected(n);
                aGc.draw_circle(to_gc(*at), selected ? 7.0_dip : 5.0_dip, pen{ selected ? selectionColor : markerColor, 2.0 }, brush{ markerColor.with_alpha(0.5) });
                // (facing: -z; a directional light (e.g. the sun), shining along it: its ray down to the ground)
                auto const facing = scene_editing::transform_direction(*world[n], vec3{ 0.0, 0.0, -1.0 }).normalized();
                bool const directional = node.has_light() && node.light() < iModel->light_count() &&
                    iModel->light(node.light()).type() == scene_graph::light_type::Directional;
                auto const reach = directional ? (facing.y < -1e-3 && position.y > 0.0 ? position.y / -facing.y : 10.0) : 0.8;
                world_line(position, position + facing * reach, pen{ selected ? selectionColor : markerColor, directional ? 1.5 : 2.0 });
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
            // the selection's boxes (a selected node referring to a model: one around the model, in the world's axes)
            std::map<node_index, std::pair<vec3, vec3>> modelBounds;
            for_each_model_mesh([&](node_index aOwner, mat44 const& aWorld, std::pair<vec3, vec3> const& aBounds)
            {
                if (!std::any_of(iSelected.begin(), iSelected.end(), [&](node_index s) { return is_self_or_descendant(aOwner, s); }))
                    return;
                for (int corner = 0; corner < 8; ++corner)
                {
                    auto const point = scene_editing::transform_point(aWorld, vec3{ (corner & 1) ? aBounds.second.x : aBounds.first.x,
                        (corner & 2) ? aBounds.second.y : aBounds.first.y, (corner & 4) ? aBounds.second.z : aBounds.first.z });
                    auto [existing, added] = modelBounds.try_emplace(aOwner, point, point);
                    for (std::uint32_t a = 0u; a < 3u; ++a)
                    {
                        existing->second.first[a] = std::min(existing->second.first[a], point[a]);
                        existing->second.second[a] = std::max(existing->second.second[a], point[a]);
                    }
                }
            });
            for (auto const& [owner, box] : modelBounds)
            {
                vec3 corners[8];
                for (int c = 0; c < 8; ++c)
                    corners[c] = vec3{ (c & 1) ? box.second.x : box.first.x, (c & 2) ? box.second.y : box.first.y, (c & 4) ? box.second.z : box.first.z };
                static constexpr int sEdges[12][2] = { {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7} };
                for (auto const& edge : sEdges)
                    world_line(corners[edge[0]], corners[edge[1]], pen{ selectionColor, 2.0 });
            }
            for (auto const s : iSelected)
            {
                if (s >= world.size() || !world[s] || !iModel->node(s).has_mesh())
                    continue;
                if (auto const bounds = scene_editing::mesh_bounds(*iModel, iModel->node(s).mesh()))
                {
                    vec3 corners[8];
                    for (int c = 0; c < 8; ++c)
                        corners[c] = scene_editing::transform_point(*world[s], vec3{ (c & 1) ? bounds->second.x : bounds->first.x,
                            (c & 2) ? bounds->second.y : bounds->first.y, (c & 4) ? bounds->second.z : bounds->first.z });
                    static constexpr int sEdges[12][2] = { {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7} };
                    for (auto const& edge : sEdges)
                        world_line(corners[edge[0]], corners[edge[1]], pen{ selectionColor, 2.0 });
                }
            }
            // the hovered material slot's element's faces (their edges), highlighted
            if (iHoveredSlot && iSelection && *iSelection < world.size() && world[*iSelection])
                if (auto const mesh = selected_mesh(); mesh && (*iHoveredSlot == AllSlots || *iHoveredSlot < iModel->mesh(*mesh).primitive_count()))
                for (std::uint32_t e = 0u; e < iModel->mesh(*mesh).primitive_count(); ++e)
                {
                    if (*iHoveredSlot != AllSlots && e != *iHoveredSlot)
                        continue;
                    game::mesh faces;
                    if (scene_graph::to_ecs_mesh(*iModel, iModel->mesh(*mesh).primitive(e), faces) && faces.faces.size() <= 5000u)
                    {
                        pen const highlight{ color::Yellow, 1.5 };
                        auto const vertex = [&](std::uint32_t aIndex) { return scene_editing::transform_point(*world[*iSelection], faces.vertices[aIndex].as<scalar>()); };
                        for (auto const& face : faces.faces)
                            if (face[0] < faces.vertices.size() && face[1] < faces.vertices.size() && face[2] < faces.vertices.size())
                                for (int edge = 0; edge < 3; ++edge)
                                    world_line(vertex(face[edge]), vertex(face[(edge + 1) % 3]), highlight);
                    }
                }
            // the mesh being modelled
            if (iModelingState)
                iModelingState->paint(aGc, modeling_view_of(), to_gc);
            // the gizmo
            // (an arrow's head: a cone, its tip at aTip pointing along aAxis (world), its sides facing the camera shaded by how far they 
            // face it, its base (if seen) darker; drawn far parts first)
            auto const cone = [&](vec3 const& aTip, vec3 const& aAxis, scalar aLength, scalar aRadius, color const& aColor)
            {
                auto const tip = iViewport.project(aTip);
                if (!tip)
                    return;
                auto const base = aTip - aAxis * aLength;
                auto const helper = std::abs(aAxis.x) < 0.9 ? vec3{ 1.0, 0.0, 0.0 } : vec3{ 0.0, 1.0, 0.0 };
                auto const u = aAxis.cross(helper).normalized();
                auto const v = aAxis.cross(u).normalized();
                auto const eye = iViewport.eye();
                std::uint32_t constexpr segments = 16u;
                std::vector<vec3> rim;
                std::vector<std::optional<point>> rimOnScreen;
                for (std::uint32_t s = 0u; s <= segments; ++s)
                {
                    auto const t = 2.0 * std::numbers::pi * s / segments;
                    rim.push_back(base + (u * std::cos(t) + v * std::sin(t)) * aRadius);
                    rimOnScreen.push_back(iViewport.project(rim.back()));
                }
                auto const shade = [&](scalar aLight) { return aColor.darker(static_cast<std::uint8_t>(std::clamp((1.0 - aLight) * 160.0, 0.0, 255.0))); };
                auto const sides = [&]()
                {
                    for (std::uint32_t s = 0u; s < segments; ++s)
                    {
                        if (!rimOnScreen[s] || !rimOnScreen[s + 1u])
                            continue;
                        auto const radial = ((rim[s] + rim[s + 1u]) * 0.5 - base).normalized();
                        auto const normal = (radial * aLength + aAxis * aRadius).normalized();
                        auto const toEye = (eye - (rim[s] + rim[s + 1u] + aTip) * (1.0 / 3.0)).normalized();
                        auto const facing = normal.dot(toEye);
                        if (facing > 0.0)
                            aGc.fill_triangle(to_gc(*tip), to_gc(*rimOnScreen[s]), to_gc(*rimOnScreen[s + 1u]), brush{ shade(0.45 + 0.55 * facing) });
                    }
                };
                bool const baseSeen = (-aAxis).dot(eye - base) > 0.0;
                if (baseSeen)
                    sides();
                if (baseSeen)
                    if (auto const centre = iViewport.project(base))
                        for (std::uint32_t s = 0u; s < segments; ++s)
                            if (rimOnScreen[s] && rimOnScreen[s + 1u])
                                aGc.fill_triangle(to_gc(*centre), to_gc(*rimOnScreen[s]), to_gc(*rimOnScreen[s + 1u]), brush{ shade(0.3) });
                if (!baseSeen)
                    sides();
            };
            // (an axis: a line ending in a cone (an arrow))
            auto const arrow = [&](vec3 const& aOrigin, vec3 const& aAxis, scalar aLength, color const& aColor, scalar aWidth)
            {
                auto const head = aLength * 0.2;
                world_line(aOrigin, aOrigin + aAxis * (aLength - head), pen{ aColor, aWidth });
                cone(aOrigin + aAxis * aLength, aAxis, head, aLength * 0.06, aColor);
            };
            if (auto const g = gizmo(); g && iTool == tool::Rotate)
            {
                // (the rotation gizmo: the axes' rings (their far halves faint), the sphere's outline (turned freely within it) and the 
                // view ring around it; the one dragged yellow)
                auto const radius = gizmo_length(g->first);
                auto const toEye = iViewport.eye() - g->first;
                color const axisColors[3] = { color::Red, color::LimeGreen, color::DodgerBlue };
                int const active = iDrag ? iDrag->axis : iModelingDrag ? iModelingDrag->axis : -1;
                // (the axes too (as arrows, only shown: the rings are what is dragged))
                for (int a = 0; a < 3; ++a)
                    arrow(g->first, g->second[a], radius * 0.85, axisColors[a].with_alpha(0.8), 1.5);
                for (int a = 0; a < 3; ++a)
                {
                    auto const ringColor = active == a ? color::Yellow : axisColors[a];
                    auto const points = ring_points(g->first, g->second[a], radius);
                    for (std::size_t s = 1u; s < points.size(); ++s)
                    {
                        bool const nearSide = ((points[s - 1u] + points[s]) * 0.5 - g->first).dot(toEye) >= 0.0;
                        world_line(points[s - 1u], points[s], nearSide ? pen{ ringColor, 2.5 } : pen{ ringColor.with_alpha(0.3), 1.5 });
                    }
                }
                if (auto const centre = iViewport.project(g->first))
                    if (auto const screenRadius = screen_radius(g->first, radius))
                    {
                        aGc.draw_circle(to_gc(*centre), *screenRadius, pen{ active == FreeRotation ? color::Yellow : color::White.with_alpha(0.35), 1.0 });
                        aGc.draw_circle(to_gc(*centre), *screenRadius * ViewRingScale, pen{ active == ViewRing ? color::Yellow : color::White.with_alpha(0.8), 2.0 });
                    }
            }
            else if (auto const g = gizmo())
            {
                auto const length = gizmo_length(g->first);
                color const axisColors[3] = { color::Red, color::LimeGreen, color::DodgerBlue };
                for (int a = 0; a < 3; ++a)
                {
                    bool const active = (iDrag && iDrag->axis == a) || (iModelingDrag && iModelingDrag->axis == a);
                    auto const axisColor = active ? color::Yellow : axisColors[a];
                    auto const end = g->first + g->second[a] * length;
                    if (iTool == tool::Scale)
                    {
                        world_line(g->first, end, pen{ axisColor, 3.0 });
                        if (auto const tip = iViewport.project(end))
                            aGc.draw_rect(rect{ to_gc(*tip) - point{ 4.0, 4.0 }, size{ 8.0, 8.0 } }, pen{ axisColor, 1.0 }, brush{ axisColor });
                    }
                    else
                        arrow(g->first, g->second[a], length, axisColor, 3.0);
                }
            }
        }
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
