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

#include <shooter/soldier.hpp>

#include <neogfx/support/file/gfx/gltf.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace shooter
{
    namespace sg = neogfx::scene_graph;
    using neogfx::vec4;
    using neogfx::color;
    // (quaternions (x, y, z, w), and two bone inverse kinematics: see neogfx::scene_graph::scene_graph_3d)
    using sg3d = neogfx::scene_graph::scene_graph_3d;

    namespace
    {
        using joint = soldier_rig::joint;
        constexpr std::size_t JointCount = soldier_rig::JointCount;
        constexpr std::size_t NoParent = ~std::size_t{};
        constexpr std::array<std::size_t, JointCount> Parent =
        {
            NoParent, joint::Hips, joint::Spine, joint::Chest, joint::Neck,
            joint::Chest, joint::UpperArmL, joint::ForearmL,
            joint::Chest, joint::UpperArmR, joint::ForearmR,
            joint::Hips, joint::ThighL, joint::ShinL,
            joint::Hips, joint::ThighR, joint::ShinR
        };
        char const* const JointName[JointCount] =
        {
            "hips", "spine", "chest", "neck", "head",
            "upper arm L", "forearm L", "hand L",
            "upper arm R", "forearm R", "hand R",
            "thigh L", "shin L", "foot L",
            "thigh R", "shin R", "foot R"
        };
        vec4 const Identity{ 0.0, 0.0, 0.0, 1.0 };
        vec3 const One{ 1.0, 1.0, 1.0 };

        constexpr scalar UpperArmLength = 0.30;
        constexpr scalar ForearmLength = 0.28;
        constexpr scalar ThighLength = 0.42;
        constexpr scalar ShinLength = 0.43;
        // the rifle's butt, in the soldier's space (bind pose), and where its hands hold it
        vec3 const RifleOrigin{ 0.12, 1.40, 0.0 };
        vec3 const GripR{ 0.12, 1.325, -0.31 };     // the pistol grip
        vec3 const GripL{ 0.12, 1.365, -0.56 };     // under the handguard

        scalar dot3(vec3 const& a, vec3 const& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
        vec3 cross3(vec3 const& a, vec3 const& b) { return vec3{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
        vec3 unit3(vec3 const& a) { auto const m = a.magnitude(); return m > 1e-12 ? a / m : vec3{ 0.0, 1.0, 0.0 }; }
        scalar spow(scalar aValue, scalar aPower) { return std::copysign(std::pow(std::abs(aValue), aPower), aValue); }

        // the joints' positions in the bind pose (the soldier's space: its feet at the origin, facing -z): standing, holding the rifle
        std::array<vec3, JointCount> const& bind_positions()
        {
            static std::array<vec3, JointCount> const sPositions = []()
            {
                std::array<vec3, JointCount> p;
                p[joint::Hips] = vec3{ 0.0, 0.98, 0.0 };
                p[joint::Spine] = vec3{ 0.0, 1.10, 0.0 };
                p[joint::Chest] = vec3{ 0.0, 1.28, 0.0 };
                p[joint::Neck] = vec3{ 0.0, 1.48, 0.0 };
                p[joint::Head] = vec3{ 0.0, 1.57, 0.0 };
                // (the left shoulder a little forward, the right back: a shooter's stance)
                p[joint::UpperArmL] = vec3{ -0.17, 1.44, -0.04 };
                p[joint::HandL] = vec3{ 0.10, 1.355, -0.50 };
                p[joint::ForearmL] = sg3d::two_bone(p[joint::UpperArmL], p[joint::HandL], UpperArmLength, ForearmLength, vec3{ -0.3, -1.0, 0.0 });
                p[joint::UpperArmR] = vec3{ 0.18, 1.44, 0.03 };
                p[joint::HandR] = vec3{ 0.13, 1.30, -0.24 };
                p[joint::ForearmR] = sg3d::two_bone(p[joint::UpperArmR], p[joint::HandR], UpperArmLength, ForearmLength, vec3{ 1.0, -0.6, 0.6 });
                for (scalar side : { -1.0, 1.0 })
                {
                    std::size_t const base = side < 0.0 ? joint::ThighL : joint::ThighR;
                    p[base] = vec3{ side * 0.10, 0.93, 0.0 };
                    p[base + 1] = vec3{ side * 0.10, 0.93 - ThighLength, 0.0 };
                    p[base + 2] = vec3{ side * 0.10, 0.93 - ThighLength - ShinLength, 0.0 };
                }
                return p;
            }();
            return sPositions;
        }

        // how a part's vertices are weighted: to aJoint, and (a share of) its parent: a fixed share, or (for a limb) half at its
        // start blending to none aBlend along it
        struct binding
        {
            std::size_t joint = 0u;
            scalar share = 0.0;
            scalar blend = 0.0;
        };

        // the triangles of a mesh's primitive (one per material), being made
        struct primitive_data
        {
            std::vector<neogfx::vec3f> positions;
            std::vector<neogfx::vec3f> normals;
            std::vector<neogfx::vec2f> texCoords;
            std::vector<std::uint16_t> joints;
            std::vector<neogfx::vec4f> weights;
            std::vector<std::uint32_t> indices;
        };
        using mesh_data = std::map<sg::index, primitive_data>; // by material

        // a grid of vertices, aRows by aColumns (the columns wrapping round), each from aVertex(row, column) (its position,
        // normal and how far along the part it is, for its weights), as triangles facing outwards (by their normals)
        template <typename VertexFunction>
        void add_grid(primitive_data& aData, std::uint32_t aRows, std::uint32_t aColumns, binding const& aBinding, VertexFunction aVertex)
        {
            auto const first = static_cast<std::uint32_t>(aData.positions.size());
            for (std::uint32_t r = 0u; r < aRows; ++r)
                for (std::uint32_t c = 0u; c < aColumns; ++c)
                {
                    auto const [position, normal, along] = aVertex(r, c);
                    aData.positions.push_back(position.template as<float>());
                    aData.normals.push_back(unit3(normal).template as<float>());
                    aData.texCoords.push_back(neogfx::vec2f{ static_cast<float>(c) / aColumns, static_cast<float>(r) / (aRows - 1u) });
                    auto const parent = Parent[aBinding.joint];
                    scalar share = aBinding.blend > 0.0 ? 0.5 * std::clamp(1.0 - along / aBinding.blend, 0.0, 1.0) : aBinding.share;
                    if (parent == NoParent)
                        share = 0.0;
                    aData.joints.insert(aData.joints.end(), { static_cast<std::uint16_t>(aBinding.joint),
                        static_cast<std::uint16_t>(share > 0.0 ? parent : 0u), 0u, 0u });
                    aData.weights.push_back(neogfx::vec4f{ static_cast<float>(1.0 - share), static_cast<float>(share), 0.0f, 0.0f });
                }
            auto vertex = [&](std::uint32_t r, std::uint32_t c) { return first + r * aColumns + c % aColumns; };
            auto triangle = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c)
            {
                auto const& pa = aData.positions[a];
                auto const& pb = aData.positions[b];
                auto const& pc = aData.positions[c];
                auto const face = cross3((pb - pa).as<scalar>(), (pc - pa).as<scalar>());
                auto const normal = (aData.normals[a] + aData.normals[b] + aData.normals[c]).as<scalar>();
                if (face.magnitude() < 1e-12)
                    return; // (degenerate: at a pole)
                if (dot3(face, normal) >= 0.0)
                    aData.indices.insert(aData.indices.end(), { a, b, c });
                else
                    aData.indices.insert(aData.indices.end(), { a, c, b });
            };
            for (std::uint32_t r = 0u; r + 1u < aRows; ++r)
                for (std::uint32_t c = 0u; c < aColumns; ++c)
                {
                    triangle(vertex(r, c), vertex(r, c + 1u), vertex(r + 1u, c + 1u));
                    triangle(vertex(r, c), vertex(r + 1u, c + 1u), vertex(r + 1u, c));
                }
        }

        struct grid_vertex
        {
            vec3 position;
            vec3 normal;
            scalar along;
        };

        // a superellipsoid (aRoundness 1: an ellipsoid; towards 0: a box with rounded edges) with the given radii (axis aligned), from
        // latitude aFrom to aTo (radians: -pi/2 its bottom, pi/2 its top)
        void superellipsoid(primitive_data& aData, vec3 const& aCentre, vec3 const& aRadii, scalar aRoundness, binding const& aBinding,
            scalar aFrom = -std::numbers::pi / 2.0, scalar aTo = std::numbers::pi / 2.0, std::uint32_t aRows = 11u, std::uint32_t aColumns = 16u)
        {
            auto const e = aRoundness;
            add_grid(aData, aRows, aColumns, aBinding, [&](std::uint32_t r, std::uint32_t c)
            {
                auto const eta = aFrom + (aTo - aFrom) * r / (aRows - 1u);
                auto const omega = 2.0 * std::numbers::pi * c / aColumns;
                vec3 const position{
                    aRadii.x * spow(std::cos(eta), e) * spow(std::cos(omega), e),
                    aRadii.y * spow(std::sin(eta), e),
                    aRadii.z * spow(std::cos(eta), e) * spow(std::sin(omega), e) };
                vec3 normal{
                    spow(std::cos(eta), 2.0 - e) * spow(std::cos(omega), 2.0 - e) / aRadii.x,
                    spow(std::sin(eta), 2.0 - e) / aRadii.y,
                    spow(std::cos(eta), 2.0 - e) * spow(std::sin(omega), 2.0 - e) / aRadii.z };
                if (normal.magnitude() < 1e-9)
                    normal = vec3{ 0.0, eta > 0.0 ? 1.0 : -1.0, 0.0 };
                return grid_vertex{ aCentre + position, normal, 0.0 };
            });
        }

        // a capsule tapering from radius aFromRadius at aFrom to aToRadius at aTo (a limb: see binding)
        void capsule(primitive_data& aData, vec3 const& aFrom, vec3 const& aTo, scalar aFromRadius, scalar aToRadius, binding const& aBinding,
            std::uint32_t aColumns = 12u)
        {
            auto const axis = unit3(aTo - aFrom);
            auto const length = (aTo - aFrom).magnitude();
            auto const v = unit3(cross3(axis, std::abs(axis.y) < 0.9 ? vec3{ 0.0, 1.0, 0.0 } : vec3{ 1.0, 0.0, 0.0 }));
            auto const w = cross3(axis, v);
            constexpr std::uint32_t CapRings = 4u;
            constexpr std::uint32_t BodyRings = 6u;
            auto const slope = (aToRadius - aFromRadius) / std::max(length, 1e-6);
            add_grid(aData, CapRings + BodyRings + CapRings, aColumns, aBinding, [&](std::uint32_t r, std::uint32_t c)
            {
                auto const theta = 2.0 * std::numbers::pi * c / aColumns;
                auto const radial = v * std::cos(theta) + w * std::sin(theta);
                if (r < CapRings)
                {
                    // (the start's cap, from its pole)
                    auto const phi = -std::numbers::pi / 2.0 + (std::numbers::pi / 2.0) * r / CapRings;
                    return grid_vertex{ aFrom + axis * (aFromRadius * std::sin(phi)) + radial * (aFromRadius * std::cos(phi)),
                        axis * std::sin(phi) + radial * std::cos(phi), 0.0 };
                }
                if (r < CapRings + BodyRings)
                {
                    auto const t = static_cast<scalar>(r - CapRings) / (BodyRings - 1u);
                    return grid_vertex{ aFrom + axis * (length * t) + radial * (aFromRadius + (aToRadius - aFromRadius) * t),
                        radial - axis * slope, t };
                }
                // (the end's cap, to its pole)
                auto const phi = (std::numbers::pi / 2.0) * (r - CapRings - BodyRings + 1u) / CapRings;
                return grid_vertex{ aTo + axis * (aToRadius * std::sin(phi)) + radial * (aToRadius * std::cos(phi)),
                    axis * std::sin(phi) + radial * std::cos(phi), 1.0 };
            });
        }

        // a wire of radius aRadius along a path in the xz plane (at y 0; its turns smooth, its points not doubled), its ends rounded (or, too
        // far away to see, open)
        void wire(primitive_data& aData, std::vector<vec3> const& aPath, scalar aRadius, std::uint32_t aColumns = 10u, bool aRoundEnds = true)
        {
            auto const count = static_cast<std::uint32_t>(aPath.size());
            add_grid(aData, count, aColumns, {}, [&](std::uint32_t r, std::uint32_t c)
            {
                auto const tangent = unit3(aPath[std::min(r + 1u, count - 1u)] - aPath[r > 0u ? r - 1u : 0u]);
                auto const side = unit3(cross3(tangent, vec3{ 0.0, 1.0, 0.0 }));
                auto const theta = 2.0 * std::numbers::pi * c / aColumns;
                auto const radial = side * std::cos(theta) + vec3{ 0.0, std::sin(theta), 0.0 };
                return grid_vertex{ aPath[r] + radial * aRadius, radial, 0.0 };
            });
            if (!aRoundEnds)
                return;
            for (auto const& end : { aPath.front(), aPath.back() })
                superellipsoid(aData, end, vec3{ aRadius, aRadius, aRadius }, 1.0, {}, -std::numbers::pi / 2.0, std::numbers::pi / 2.0, 7u, aColumns);
        }

        sg::index add_material(sg::scene_graph_3d& aGraph, color const& aColor, scalar aRoughness, scalar aMetallic, std::string const& aName,
            bool aDoubleSided = false, vec3 const& aEmissive = vec3{})
        {
            auto const m = aGraph.add_material(aColor, aDoubleSided, aName);
            aGraph.material(m).pbr_metallic_roughness().set_roughness_factor(aRoughness);
            aGraph.material(m).pbr_metallic_roughness().set_metallic_factor(aMetallic);
            aGraph.material(m).set_emissive_factor(aEmissive);
            return m;
        }

        // a mesh of the primitives made (skinned: with JOINTS_0 and WEIGHTS_0)
        sg::index add_mesh(sg::scene_graph_3d& aGraph, mesh_data const& aData, std::string const& aName, bool aSkinned)
        {
            sg::mesh newMesh;
            newMesh.set_name(aName);
            auto const meshIndex = aGraph.add(newMesh);
            for (auto const& [material, data] : aData)
            {
                if (data.indices.empty())
                    continue;
                sg::mesh_primitive primitive;
                primitive.attributes().set_attribute(sg::vertex_attribute::POSITION, aGraph.add_positions(data.positions));
                primitive.attributes().set_attribute(sg::vertex_attribute::NORMAL, aGraph.add_normals(data.normals));
                primitive.attributes().set_attribute(sg::vertex_attribute::TEXCOORD_0, aGraph.add_tex_coords(data.texCoords));
                if (aSkinned)
                {
                    sg::accessor joints;
                    joints.set_buffer_view(aGraph.add_buffer_view(data.joints.data(), data.joints.size() * sizeof(std::uint16_t), sg::buffer_view_target::ARRAY_BUFFER));
                    joints.set_component_type(sg::accessor_component_type::UNSIGNED_SHORT);
                    joints.set_type(sg::accessor_type::VEC4);
                    joints.set_count(data.joints.size() / 4u);
                    primitive.attributes().set_attribute(sg::vertex_attribute::JOINTS_0, aGraph.add(joints));
                    // (VEC4 floats, as colours are)
                    primitive.attributes().set_attribute(sg::vertex_attribute::WEIGHTS_0, aGraph.add_colors(data.weights));
                }
                primitive.set_indices(aGraph.add_indices(data.indices));
                primitive.set_material(material);
                aGraph.mesh(meshIndex).primitives().push_back(primitive);
            }
            aGraph.touch();
            return meshIndex;
        }

        // the body: its parts in the bind pose, each weighted to its joint: a cyborg, metal throughout (polished anodised armour plates
        // over a dark steel frame, mirror chrome servos at its joints and hydraulic pistons on its legs, a brushed steel faceplate
        // behind a glowing visor); n.b. a metal's base colour is what it reflects: too dark, and it's a black mirror
        sg::index add_body(sg::scene_graph_3d& aGraph, bool aRed)
        {
            auto const& p = bind_positions();
            std::string const team = aRed ? "red" : "blue";
            auto const half = std::numbers::pi / 2.0;
            // (told apart at a glance by hue: red's armour anodised dark red, blue's anodised dark navy, alike in tone (both dark
            // against the sand and stone of the arena); and by their glow (visor, crest, chest core, arm rings, power pack and forearm
            // strips), in the team's colour, which shows in shadow)
            auto const armour = add_material(aGraph, aRed ? color{ 0x7A, 0x2A, 0x26 } : color{ 0x3A, 0x4C, 0x70 }, 0.22, 0.9, "cyborg armour " + team);
            auto const frame = add_material(aGraph, color{ 0x4A, 0x4C, 0x52 }, 0.32, 0.9, "cyborg frame " + team);
            auto const servo = add_material(aGraph, color{ 0xD0, 0xD4, 0xDA }, 0.12, 1.0, "cyborg servos " + team);
            auto const face = add_material(aGraph, color{ 0xA0, 0xA4, 0xAA }, 0.28, 0.9, "cyborg face " + team);
            auto const glow = add_material(aGraph, aRed ? color{ 0xFF, 0x30, 0x20 } : color{ 0x30, 0x80, 0xFF }, 0.5, 0.0, "cyborg glow " + team,
                false, aRed ? vec3{ 1.0, 0.16, 0.08 } : vec3{ 0.15, 0.45, 1.0 });
            mesh_data m;
            auto part = [&](sg::index aMaterial, vec3 const& aCentre, vec3 const& aRadii, scalar aRoundness, binding const& aBinding)
            {
                superellipsoid(m[aMaterial], aCentre, aRadii, aRoundness, aBinding, -half, half, 9u, 14u);
            };
            // head: faceplate, visor slit, cranium (with a crest), the back of the skull, jaw, audio sensors, an antenna
            superellipsoid(m[face], vec3{ 0.0, 1.605, -0.01 }, vec3{ 0.074, 0.1, 0.088 }, 0.8, { joint::Head });
            part(glow, vec3{ 0.0, 1.628, -0.084 }, vec3{ 0.068, 0.011, 0.022 }, 0.5, { joint::Head });
            superellipsoid(m[armour], vec3{ 0.0, 1.655, 0.01 }, vec3{ 0.104, 0.11, 0.12 }, 0.7, { joint::Head }, 0.0, half, 8u, 20u);
            part(armour, vec3{ 0.0, 1.62, 0.045 }, vec3{ 0.086, 0.09, 0.07 }, 0.7, { joint::Head });
            capsule(m[glow], vec3{ 0.0, 1.758, -0.05 }, vec3{ 0.0, 1.742, 0.09 }, 0.008, 0.008, { joint::Head }, 8u);
            part(armour, vec3{ 0.0, 1.555, -0.058 }, vec3{ 0.056, 0.03, 0.04 }, 0.6, { joint::Head });
            for (scalar side : { -1.0, 1.0 })
            {
                capsule(m[servo], vec3{ side * 0.065, 1.615, 0.005 }, vec3{ side * 0.098, 1.615, 0.005 }, 0.024, 0.022, { joint::Head }, 12u);
                part(glow, vec3{ side * 0.121, 1.615, 0.005 }, vec3{ 0.004, 0.012, 0.012 }, 1.0, { joint::Head });
            }
            capsule(m[servo], vec3{ 0.05, 1.70, 0.06 }, vec3{ 0.07, 1.82, 0.095 }, 0.004, 0.003, { joint::Head }, 6u);
            // neck: frame with servo rings
            capsule(m[frame], vec3{ 0.0, 1.45, 0.0 }, vec3{ 0.0, 1.56, -0.005 }, 0.042, 0.04, { joint::Neck, 0.0, 0.4 });
            for (scalar y : { 1.49, 1.53 })
                part(servo, vec3{ 0.0, y, -0.002 }, vec3{ 0.048, 0.008, 0.048 }, 1.0, { joint::Neck });
            // torso: the frame; armour over the chest and pelvis, banded over the abdomen; a glowing core in the chest; a power pack
            // (with glowing strips) on the back
            part(frame, vec3{ 0.0, 1.30, 0.0 }, vec3{ 0.15, 0.15, 0.095 }, 0.8, { joint::Chest });
            part(frame, vec3{ 0.0, 1.15, 0.0 }, vec3{ 0.12, 0.11, 0.08 }, 0.8, { joint::Spine });
            part(frame, vec3{ 0.0, 0.96, 0.0 }, vec3{ 0.15, 0.10, 0.10 }, 0.8, { joint::Hips });
            part(armour, vec3{ 0.0, 1.33, -0.01 }, vec3{ 0.175, 0.13, 0.115 }, 0.45, { joint::Chest });
            part(armour, vec3{ 0.0, 1.45, 0.0 }, vec3{ 0.12, 0.03, 0.09 }, 0.6, { joint::Chest });
            part(armour, vec3{ 0.0, 1.20, 0.0 }, vec3{ 0.135, 0.022, 0.094 }, 0.5, { joint::Spine, 0.3 });
            part(armour, vec3{ 0.0, 1.15, 0.0 }, vec3{ 0.13, 0.022, 0.092 }, 0.5, { joint::Spine });
            part(armour, vec3{ 0.0, 1.10, 0.0 }, vec3{ 0.128, 0.022, 0.09 }, 0.5, { joint::Spine });
            part(armour, vec3{ 0.0, 0.98, 0.0 }, vec3{ 0.165, 0.07, 0.112 }, 0.5, { joint::Hips });
            part(servo, vec3{ 0.0, 1.36, -0.12 }, vec3{ 0.05, 0.05, 0.008 }, 1.0, { joint::Chest });
            part(glow, vec3{ 0.0, 1.36, -0.126 }, vec3{ 0.035, 0.035, 0.008 }, 1.0, { joint::Chest });
            part(armour, vec3{ 0.0, 1.31, 0.13 }, vec3{ 0.12, 0.13, 0.05 }, 0.4, { joint::Chest });
            for (scalar side : { -1.0, 1.0 })
                capsule(m[glow], vec3{ side * 0.06, 1.22, 0.179 }, vec3{ side * 0.06, 1.40, 0.179 }, 0.008, 0.008, { joint::Chest }, 8u);
            // arms: servos at the shoulders (under pauldrons) and elbows, the frame sheathed in armour, a glowing ring on each upper
            // arm and a glowing strip along each forearm, mechanical hands
            for (bool left : { true, false })
            {
                std::size_t const upper = left ? joint::UpperArmL : joint::UpperArmR;
                auto const shoulder = p[upper];
                auto const elbow = p[upper + 1];
                auto const wrist = p[upper + 2];
                auto const grip = left ? GripL : GripR;
                auto along = [](vec3 const& aFrom, vec3 const& aTo, scalar aT) { return aFrom + (aTo - aFrom) * aT; };
                part(servo, shoulder, vec3{ 0.05, 0.05, 0.05 }, 1.0, { upper, 0.5 });
                part(armour, shoulder + vec3{ left ? -0.01 : 0.01, 0.025, 0.0 }, vec3{ 0.08, 0.065, 0.08 }, 0.6, { upper, 0.35 });
                capsule(m[frame], shoulder, elbow, 0.04, 0.035, { upper, 0.0, 0.3 });
                capsule(m[armour], along(shoulder, elbow, 0.2), along(shoulder, elbow, 0.75), 0.05, 0.045, { upper });
                capsule(m[glow], along(shoulder, elbow, 0.42), along(shoulder, elbow, 0.5), 0.052, 0.051, { upper });
                part(servo, elbow, vec3{ 0.042, 0.042, 0.042 }, 1.0, { upper + 1, 0.5 });
                capsule(m[frame], elbow, wrist, 0.035, 0.03, { upper + 1, 0.0, 0.3 });
                capsule(m[armour], along(elbow, wrist, 0.12), along(elbow, wrist, 0.8), 0.045, 0.04, { upper + 1 });
                auto const outward = unit3(cross3(unit3(wrist - elbow), vec3{ 0.0, 1.0, 0.0 })) * (left ? -1.0 : 1.0);
                capsule(m[glow], along(elbow, wrist, 0.25) + outward * 0.043, along(elbow, wrist, 0.7) + outward * 0.039, 0.007, 0.007, { upper + 1 }, 8u);
                capsule(m[servo], wrist - unit3(wrist - elbow) * 0.02, wrist + unit3(grip - wrist) * 0.02, 0.03, 0.03, { upper + 2 });
                superellipsoid(m[frame], grip, vec3{ 0.034, 0.044, 0.048 }, 0.6, { upper + 2 });
                part(armour, grip + vec3{ 0.0, 0.025, 0.0 }, vec3{ 0.03, 0.012, 0.04 }, 0.5, { upper + 2 });
            }
            // legs: servos at the hips, knees and ankles, the frame sheathed in armour, hydraulic pistons along the thighs and calves,
            // armoured feet
            for (bool left : { true, false })
            {
                std::size_t const thigh = left ? joint::ThighL : joint::ThighR;
                scalar const side = left ? -1.0 : 1.0;
                auto const hip = p[thigh];
                auto const knee = p[thigh + 1];
                auto const ankle = p[thigh + 2];
                auto along = [](vec3 const& aFrom, vec3 const& aTo, scalar aT) { return aFrom + (aTo - aFrom) * aT; };
                part(servo, hip, vec3{ 0.068, 0.068, 0.068 }, 1.0, { thigh, 0.5 });
                capsule(m[frame], hip + vec3{ 0.0, 0.02, 0.0 }, knee, 0.07, 0.055, { thigh, 0.0, 0.25 });
                capsule(m[armour], along(hip, knee, 0.12), along(hip, knee, 0.78), 0.09, 0.07, { thigh });
                capsule(m[servo], hip + vec3{ side * 0.09, -0.06, 0.0 }, knee + vec3{ side * 0.07, 0.06, 0.0 }, 0.012, 0.012, { thigh }, 8u);
                part(servo, knee, vec3{ 0.055, 0.055, 0.055 }, 1.0, { thigh + 1, 0.5 });
                part(armour, knee + vec3{ 0.0, -0.005, -0.05 }, vec3{ 0.05, 0.06, 0.03 }, 0.6, { thigh + 1 });
                capsule(m[frame], knee, ankle + vec3{ 0.0, 0.04, 0.0 }, 0.055, 0.045, { thigh + 1, 0.0, 0.25 });
                part(armour, along(knee, ankle, 0.45) + vec3{ 0.0, 0.0, -0.03 }, vec3{ 0.055, 0.16, 0.04 }, 0.5, { thigh + 1 });
                capsule(m[servo], knee + vec3{ 0.0, -0.06, 0.05 }, ankle + vec3{ 0.0, 0.07, 0.05 }, 0.01, 0.01, { thigh + 1 }, 8u);
                part(servo, ankle, vec3{ 0.045, 0.045, 0.045 }, 1.0, { thigh + 2, 0.5 });
                part(armour, vec3{ ankle.x, 0.05, -0.05 }, vec3{ 0.05, 0.05, 0.13 }, 0.45, { thigh + 2 });
                part(frame, vec3{ ankle.x, 0.02, -0.05 }, vec3{ 0.052, 0.02, 0.135 }, 0.4, { thigh + 2 });
            }
            return add_mesh(aGraph, m, "cyborg " + team, true);
        }

        // the rifle's parts, in its space (its butt at the origin, its barrel along -z)
        void rifle_parts(mesh_data& aMesh, sg::index aMetal, sg::index aPolymer)
        {
            binding const rigid{};
            auto const half = std::numbers::pi / 2.0;
            auto box = [&](sg::index aMaterial, vec3 const& aCentre, vec3 const& aRadii, scalar aRoundness = 0.3)
            {
                superellipsoid(aMesh[aMaterial], aCentre, aRadii, aRoundness, rigid, -half, half, 9u, 16u);
            };
            box(aPolymer, vec3{ 0.0, -0.025, -0.12 }, vec3{ 0.022, 0.045, 0.12 }, 0.4);         // stock
            capsule(aMesh[aMetal], vec3{ 0.0, 0.0, -0.02 }, vec3{ 0.0, 0.0, -0.26 }, 0.015, 0.015, rigid, 10u); // buffer tube
            box(aMetal, vec3{ 0.0, 0.0, -0.40 }, vec3{ 0.025, 0.038, 0.16 });                  // receiver
            box(aPolymer, vec3{ 0.0, -0.075, -0.31 }, vec3{ 0.017, 0.055, 0.023 }, 0.5);       // pistol grip
            box(aMetal, vec3{ 0.0, -0.105, -0.44 }, vec3{ 0.014, 0.075, 0.035 });              // magazine
            box(aPolymer, vec3{ 0.0, 0.0, -0.70 }, vec3{ 0.03, 0.033, 0.15 }, 0.35);           // handguard
            box(aMetal, vec3{ 0.0, 0.045, -0.55 }, vec3{ 0.012, 0.008, 0.30 });                // top rail
            capsule(aMesh[aMetal], vec3{ 0.0, 0.005, -0.84 }, vec3{ 0.0, 0.005, -1.02 }, 0.009, 0.009, rigid, 10u); // barrel
            capsule(aMesh[aMetal], vec3{ 0.0, 0.005, -1.01 }, vec3{ 0.0, 0.005, -1.065 }, 0.014, 0.014, rigid, 10u); // muzzle device
            box(aMetal, vec3{ 0.0, 0.03, -0.82 }, vec3{ 0.012, 0.012, 0.015 });                // gas block
            box(aMetal, vec3{ 0.0, 0.06, -0.82 }, vec3{ 0.0035, 0.023, 0.004 }, 0.6);          // front sight post (its top at SightHeight)
            for (scalar side : { -1.0, 1.0 })
                box(aMetal, vec3{ side * 0.009, 0.075, -0.30 }, vec3{ 0.0028, 0.008, 0.006 }, 0.6); // rear sight's ears
        }
    }

    soldier_assets add_soldier_assets(sg::scene_graph_3d& aGraph)
    {
        soldier_assets assets;
        assets.body[0] = add_body(aGraph, true);
        assets.body[1] = add_body(aGraph, false);
        auto const metal = add_material(aGraph, color{ 0x3A, 0x3B, 0x3E }, 0.4, 0.75, "rifle metal");
        auto const polymer = add_material(aGraph, color{ 0x26, 0x26, 0x24 }, 0.65, 0.0, "rifle polymer");
        {
            mesh_data rifle;
            rifle_parts(rifle, metal, polymer);
            assets.rifle = add_mesh(aGraph, rifle, "rifle", false);
        }
        {
            // (a bright core and two crossed petals)
            auto const flash = add_material(aGraph, color{ 0xFF, 0xD0, 0x80 }, 1.0, 0.0, "muzzle flash", true, vec3{ 1.0, 0.75, 0.35 });
            mesh_data m;
            superellipsoid(m[flash], vec3{ 0.0, 0.0, -0.07 }, vec3{ 0.028, 0.028, 0.08 }, 1.0, {});
            superellipsoid(m[flash], vec3{ 0.0, 0.0, -0.05 }, vec3{ 0.07, 0.006, 0.05 }, 1.0, {});
            superellipsoid(m[flash], vec3{ 0.0, 0.0, -0.05 }, vec3{ 0.006, 0.07, 0.05 }, 1.0, {});
            assets.flash = add_mesh(aGraph, m, "muzzle flash", false);
            // (a plasma rifle's: blue-white, a ball more than petals)
            auto const plasma = add_material(aGraph, color{ 0xB8, 0xE4, 0xFF }, 1.0, 0.0, "plasma muzzle flash", true, vec3{ 0.35, 0.75, 1.0 });
            mesh_data p;
            superellipsoid(p[plasma], vec3{ 0.0, 0.0, -0.05 }, vec3{ 0.045, 0.045, 0.06 }, 1.0, {});
            superellipsoid(p[plasma], vec3{ 0.0, 0.0, -0.04 }, vec3{ 0.08, 0.005, 0.03 }, 1.0, {});
            superellipsoid(p[plasma], vec3{ 0.0, 0.0, -0.04 }, vec3{ 0.005, 0.08, 0.03 }, 1.0, {});
            assets.plasmaFlash = add_mesh(aGraph, p, "plasma muzzle flash", false);
        }
        {
            // the player's forearms and mechanical hands (red's: the player's team), holding the rifle (in its space)
            auto const armour = add_material(aGraph, color{ 0x7A, 0x2A, 0x26 }, 0.22, 0.9, "view armour");
            auto const frame = add_material(aGraph, color{ 0x4A, 0x4C, 0x52 }, 0.32, 0.9, "view frame");
            auto const servo = add_material(aGraph, color{ 0xD0, 0xD4, 0xDA }, 0.12, 1.0, "view servos");
            auto const glow = add_material(aGraph, color{ 0xFF, 0x30, 0x20 }, 0.5, 0.0, "view glow", false, vec3{ 1.0, 0.16, 0.08 });
            mesh_data m;
            binding const rigid{};
            // (right: on the pistol grip; left: under the handguard)
            superellipsoid(m[frame], vec3{ 0.0, -0.075, -0.31 }, vec3{ 0.034, 0.044, 0.048 }, 0.6, rigid);
            superellipsoid(m[armour], vec3{ 0.0, -0.05, -0.31 }, vec3{ 0.03, 0.012, 0.04 }, 0.5, rigid);
            capsule(m[servo], vec3{ 0.004, -0.085, -0.27 }, vec3{ 0.02, -0.11, -0.22 }, 0.03, 0.031, rigid);
            capsule(m[frame], vec3{ 0.02, -0.11, -0.22 }, vec3{ 0.13, -0.27, 0.10 }, 0.031, 0.036, rigid);
            capsule(m[armour], vec3{ 0.035, -0.13, -0.18 }, vec3{ 0.11, -0.24, 0.04 }, 0.042, 0.046, rigid);
            capsule(m[glow], vec3{ 0.075, -0.15, -0.16 }, vec3{ 0.15, -0.255, 0.04 }, 0.007, 0.007, rigid, 8u);
            superellipsoid(m[frame], vec3{ 0.0, -0.04, -0.56 }, vec3{ 0.038, 0.032, 0.052 }, 0.6, rigid);
            superellipsoid(m[armour], vec3{ -0.012, -0.03, -0.555 }, vec3{ 0.032, 0.012, 0.04 }, 0.5, rigid);
            capsule(m[servo], vec3{ -0.01, -0.05, -0.53 }, vec3{ -0.03, -0.07, -0.48 }, 0.03, 0.031, rigid);
            capsule(m[frame], vec3{ -0.03, -0.07, -0.48 }, vec3{ -0.18, -0.25, -0.20 }, 0.031, 0.036, rigid);
            capsule(m[armour], vec3{ -0.045, -0.09, -0.45 }, vec3{ -0.16, -0.225, -0.24 }, 0.042, 0.046, rigid);
            capsule(m[glow], vec3{ -0.09, -0.09, -0.44 }, vec3{ -0.2, -0.215, -0.25 }, 0.007, 0.007, rigid, 8u);
            assets.viewArms = add_mesh(aGraph, m, "view arms", false);
        }
        {
            // a dark hole with a lighter ring of chipped surface round it
            auto const hole = add_material(aGraph, color{ 0x14, 0x12, 0x10 }, 1.0, 0.0, "bullet hole");
            auto const chipped = add_material(aGraph, color{ 0xA8, 0xA0, 0x94 }, 1.0, 0.0, "bullet hole chipping");
            mesh_data m;
            superellipsoid(m[hole], vec3{ 0.0, 0.0, 0.0015 }, vec3{ 0.012, 0.012, 0.0015 }, 1.0, {}, -std::numbers::pi / 2.0, std::numbers::pi / 2.0, 5u, 10u);
            superellipsoid(m[chipped], vec3{ 0.0, 0.0, 0.0005 }, vec3{ 0.03, 0.026, 0.0012 }, 1.0, {}, -std::numbers::pi / 2.0, std::numbers::pi / 2.0, 5u, 10u);
            assets.bulletHole = add_mesh(aGraph, m, "bullet hole", false);
        }
        {
            // the skeleton's inverse bind matrices: the joints are unrotated in the bind pose, so each just undoes its position
            // (column major)
            auto const& p = bind_positions();
            std::vector<float> matrices;
            for (auto const& position : p)
                matrices.insert(matrices.end(), {
                    1.0f, 0.0f, 0.0f, 0.0f,
                    0.0f, 1.0f, 0.0f, 0.0f,
                    0.0f, 0.0f, 1.0f, 0.0f,
                    static_cast<float>(-position.x), static_cast<float>(-position.y), static_cast<float>(-position.z), 1.0f });
            sg::accessor inverseBind;
            inverseBind.set_buffer_view(aGraph.add_buffer_view(matrices.data(), matrices.size() * sizeof(float)));
            inverseBind.set_component_type(sg::accessor_component_type::FLOAT);
            inverseBind.set_type(sg::accessor_type::MAT4);
            inverseBind.set_count(JointCount);
            assets.inverseBindMatrices = aGraph.add(inverseBind);
        }
        return assets;
    }

    std::vector<sg::index> add_paper_clips(sg::scene_graph_3d& aGraph, bool aFar)
    {
        // the classic shape (a Gem): a wire bent back on itself three times (round the big loop's end, the other end, then the small
        // loop's), in units of its width: its legs along x, its loops' ends at x 0 (and a little in from it) and x 4; then scaled up
        // (comically: as long as a leg) and centred
        constexpr scalar Width = 0.22;          // metres
        constexpr scalar Thickness = 0.06;      // (the wire's radius, in widths: a real one's)
        std::vector<vec3> path;
        auto const leg = [&](scalar aFromX, scalar aToX, scalar aY)
        {
            path.push_back(vec3{ aFromX, 0.0, aY });
            path.push_back(vec3{ aToX, 0.0, aY });
        };
        auto const bend = [&](scalar aX, scalar aY, scalar aRadius, scalar aFrom, scalar aTo)
        {
            // (between the legs it joins: their ends are already on the path)
            int const steps = aFar ? 6 : 12;
            for (int step = 1; step < steps; ++step)
            {
                auto const angle = aFrom + (aTo - aFrom) * step / steps;
                path.push_back(vec3{ aX + aRadius * std::cos(angle), 0.0, aY + aRadius * std::sin(angle) });
            }
        };
        auto const half = std::numbers::pi / 2.0;
        leg(2.6, 0.5, -0.5);
        bend(0.5, 0.0, 0.5, -half, -3.0 * half);
        leg(0.5, 3.6, 0.5);
        bend(3.6, 0.09375, 0.40625, half, -half);
        leg(3.6, 0.9, -0.3125);
        bend(0.9, -0.0625, 0.25, -half, -3.0 * half);
        leg(0.9, 2.9, 0.1875);
        for (auto& point : path)
            point = vec3{ (point.x - 2.0) * Width, 0.0, point.z * Width };
        // (bare steel, and coated in coloured vinyl)
        std::vector<sg::index> clips;
        auto const add = [&](color const& aColor, scalar aRoughness, scalar aMetallic, std::string const& aName)
        {
            mesh_data m;
            wire(m[add_material(aGraph, aColor, aRoughness, aMetallic, aName)], path, Thickness * Width, aFar ? 4u : 10u, !aFar);
            clips.push_back(add_mesh(aGraph, m, aName, false));
        };
        add(color{ 0xD4, 0xD8, 0xDE }, 0.18, 1.0, "paper clip steel");
        add(color{ 0xD8, 0x30, 0x28 }, 0.4, 0.0, "paper clip red");
        add(color{ 0x28, 0x64, 0xD8 }, 0.4, 0.0, "paper clip blue");
        add(color{ 0xF0, 0xC0, 0x20 }, 0.4, 0.0, "paper clip yellow");
        add(color{ 0x30, 0xB0, 0x48 }, 0.4, 0.0, "paper clip green");
        add(color{ 0xF0, 0x70, 0xB0 }, 0.4, 0.0, "paper clip pink");
        add(color{ 0xF0, 0x80, 0x20 }, 0.4, 0.0, "paper clip orange");
        add(color{ 0x1E, 0x1E, 0x20 }, 0.4, 0.0, "paper clip black");
        add(color{ 0xF2, 0xF2, 0xEE }, 0.4, 0.0, "paper clip white");
        return clips;
    }

    soldier_rig add_soldier(sg::scene_graph_3d& aGraph, soldier_assets const& aAssets, std::string const& aName, bool aRed)
    {
        auto const& p = bind_positions();
        soldier_rig rig;
        rig.root = aGraph.add_node(aName, vec3{}, Identity, One);
        for (std::size_t j = 0u; j < JointCount; ++j)
        {
            auto const parent = Parent[j];
            rig.joints[j] = aGraph.add_node(aName + " " + JointName[j], parent == NoParent ? p[j] : p[j] - p[parent], Identity, One,
                parent == NoParent ? rig.root : rig.joints[parent]);
        }
        rig.body = aGraph.add_node(aName + " body", vec3{}, Identity, One, rig.root, aAssets.body[aRed ? 0 : 1]);
        sg::skin skin;
        skin.set_name(aName + " skin");
        skin.set_inverse_bind_matrices(aAssets.inverseBindMatrices);
        skin.set_skeleton(rig.joints[joint::Hips]);
        for (auto j : rig.joints)
            skin.joints().push_back(j);
        aGraph.node(rig.body).set_skin(aGraph.add(skin));
        rig.rifle = aGraph.add_node(aName + " rifle", RifleOrigin - p[joint::Chest], Identity, One, rig.joints[joint::Chest], aAssets.rifle);
        rig.flash = aGraph.add_node(aName + " muzzle flash", vec3{ 0.0, soldier_assets::MuzzleY, soldier_assets::MuzzleZ }, Identity, One, rig.rifle, aAssets.flash);
        aGraph.touch();
        return rig;
    }

    namespace
    {
        // a leg reaching from its hip to its ankle (aDrop below, aForward in front; in the soldier's space): its thigh's swing
        // forwards and its knee's bend (radians)
        std::pair<scalar, scalar> leg_reach(scalar aDrop, scalar aForward)
        {
            auto const distance = std::clamp(std::hypot(aDrop, aForward), 0.05, ThighLength + ShinLength - 1e-4);
            auto const towards = std::atan2(aForward, aDrop);
            auto const atHip = std::acos(std::clamp((ThighLength * ThighLength + distance * distance - ShinLength * ShinLength) / (2.0 * ThighLength * distance), -1.0, 1.0));
            auto const atKnee = std::acos(std::clamp((ThighLength * ThighLength + ShinLength * ShinLength - distance * distance) / (2.0 * ThighLength * ShinLength), -1.0, 1.0));
            return { towards + atHip, std::numbers::pi - atKnee };
        }

        vec4 about_x(scalar aAngle) { return sg::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, aAngle); }
        vec4 about_y(scalar aAngle) { return sg::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, aAngle); }
        vec4 about_z(scalar aAngle) { return sg::scene_graph_3d::axis_angle(vec3{ 0.0, 0.0, 1.0 }, aAngle); }
        scalar mix(scalar a, scalar b, scalar t) { return a + (b - a) * t; }
    }

    void pose_soldier(sg::scene_graph_3d& aGraph, soldier_rig const& aRig, soldier_pose const& aPose)
    {
        // (rotations about x: positive swings a limb forwards (-z) and tips the torso back (its rifle up))
        auto const& p = bind_positions();
        std::array<vec4, JointCount> rotation;
        rotation.fill(Identity);
        auto const crouch = std::clamp(aPose.crouch, 0.0, 1.0);
        auto const air = std::clamp(aPose.airborne, 0.0, 1.0);
        auto const sprint = std::clamp(aPose.sprint, 0.0, 1.0);
        auto const aim = std::clamp(aPose.aim, -0.9, 0.9) * (1.0 - sprint);
        // crouched: still, on its right knee (kneeling); moving, low on both feet (crouch-walking)
        auto const moving = std::clamp((aPose.speed - 0.15) / 0.5, 0.0, 1.0);
        auto const kneel = crouch * (1.0 - moving * moving * (3.0 - 2.0 * moving));
        auto const low = crouch - kneel;
        // walking: the thighs swing in turn (forwards and backwards in the way its steps go: its hips turned towards the way it is
        // going, its legs about them the rest of the way, and backwards if it is going backwards (see neogames::scene::turn_legs)), as far as its
        // feet on the ground keep pace with it (its steps as long as they are at its speed: see neogames::scene::step_length); the leg swinging
        // forwards lifts its knee (its thigh up, its foot clearing the ground), and the hips dip as the legs part (so that the feet
        // stay on the ground)
        auto const step = std::clamp(aPose.gait, 0.0, 1.6) * (1.0 - 0.6 * kneel) * (1.0 - air);
        auto const turn = aPose.hips + aPose.steps;
        auto const along = std::clamp(aPose.forward * std::cos(turn) + aPose.sideways * std::sin(turn), -1.0, 1.0);
        auto const kneelDrop = 0.40 * kneel + 0.24 * low;
        auto const drop = p[joint::ThighL].y - kneelDrop - p[joint::FootL].y;
        auto const stride = std::asin(std::clamp(neogames::scene::step_length(aPose.speed, crouch) / (2.0 * drop), 0.0, std::sin(0.72)));
        // (its legs' swing: on the ground, going back steadily, as the ground goes by: see neogames::scene::stride_swing)
        auto const reach = stride * along * (1.0 - air) * (1.0 - kneel);
        auto const swingL = reach * neogames::scene::stride_swing(aPose.stride + std::numbers::pi / 2.0);
        auto const swingR = reach * neogames::scene::stride_swing(aPose.stride + 3.0 * std::numbers::pi / 2.0);
        auto const liftL = 0.75 * step * std::max(std::cos(aPose.stride), 0.0);
        auto const liftR = 0.75 * step * std::max(-std::cos(aPose.stride), 0.0);
        auto const planted = std::cos(aPose.stride) <= 0.0 ? swingL : swingR;
        vec3 const hips{ 0.0, -kneelDrop - drop * (1.0 - std::cos(planted)), 0.05 * kneel + 0.04 * low };
        // the legs: standing, both reach straight down; kneeling (on the right knee, its toes tucked under), the left foot is planted
        // in front (n.b. the walk's dip isn't reached for: the swung legs reach the ground with it); its feet kept flat, pointing
        // between its hips' way and its steps'
        auto const [standThigh, standKnee] = leg_reach(drop, hips.z);
        auto const [plantThigh, plantKnee] = leg_reach(drop, hips.z + 0.36 * kneel);
        scalar const thighL = plantThigh + swingL + 0.5 * liftL + 0.35 * air;
        scalar const shinL = -plantKnee - liftL - 0.7 * air;
        scalar const thighR = mix(standThigh, -0.1, kneel) + swingR + 0.5 * liftR + 0.35 * air;
        scalar const shinR = mix(-standKnee, -1.7, kneel) - liftR - 0.7 * air;
        rotation[joint::Hips] = about_y(-aPose.hips);
        rotation[joint::ThighL] = sg::scene_graph_3d::multiply(about_y(-aPose.steps), about_x(thighL));
        rotation[joint::ShinL] = about_x(shinL);
        rotation[joint::FootL] = sg::scene_graph_3d::multiply(about_x(-(thighL + shinL) * (1.0 - 0.6 * air)), about_y(0.5 * aPose.steps));
        rotation[joint::ThighR] = sg::scene_graph_3d::multiply(about_y(-aPose.steps), about_x(thighR));
        rotation[joint::ShinR] = about_x(shinR);
        rotation[joint::FootR] = sg::scene_graph_3d::multiply(about_x(mix(-(thighR + shinR) * (1.0 - 0.6 * air), 0.25, kneel)), about_y(0.5 * aPose.steps));
        // the torso: facing its way (its waist twisting back from its hips), leaning forwards crouched and sprinting (the chest
        // making up for it, so the rifle stays level), pitched with the aim; sprinting, the rifle lowered and the head up
        rotation[joint::Spine] = sg::scene_graph_3d::multiply(about_y(aPose.hips), about_x(-0.22 * crouch - 0.12 * sprint + 0.4 * aim));
        rotation[joint::Chest] = sg::scene_graph_3d::multiply(about_y(0.06 * step * std::abs(along) * std::sin(aPose.stride)), about_x(0.22 * crouch + 0.12 * sprint - 0.65 * sprint + 0.6 * aim));
        rotation[joint::Neck] = about_x(0.45 * sprint);
        for (std::size_t j = 0u; j < JointCount; ++j)
        {
            auto const parent = Parent[j];
            auto const translation = parent == NoParent ? p[j] + hips : p[j] - p[parent];
            aGraph.node(aRig.joints[j]).set_trs(sg::i_node::trs_transform{ translation, rotation[j] });
        }
        // the root: where its feet are, facing its way; the dead fall over backwards
        auto const fallen = std::clamp(aPose.fallen, 0.0, 1.0);
        auto const angle = std::sin(fallen * std::numbers::pi / 2.0) * std::numbers::pi / 2.0;
        auto const facing = sg::scene_graph_3d::multiply(about_y(aPose.yaw), about_x(angle));
        aGraph.node(aRig.root).set_trs(sg::i_node::trs_transform{ aPose.feet + vec3{ 0.0, 0.12 * std::sin(angle), 0.0 }, facing });
    }

    namespace
    {

        // a soldier's joints (and, last, its rifle) where they are and how they're turned in its space, as posed
        struct placement
        {
            vec3 position;
            vec4 rotation;
        };

        std::array<placement, JointCount + 1u> placed(sg::scene_graph_3d const& aGraph, soldier_rig const& aRig)
        {
            std::array<placement, JointCount + 1u> result;
            auto const place = [&](std::size_t aParent, sg::index aNode) -> placement
            {
                auto const& trs = aGraph.node(aNode).trs();
                if (aParent == NoParent)
                    return { trs.translation, trs.rotation };
                auto const& parent = result[aParent];
                return { parent.position + sg3d::rotate(parent.rotation, trs.translation), sg3d::multiply(parent.rotation, trs.rotation) };
            };
            for (std::size_t j = 0u; j < JointCount; ++j)
                result[j] = place(Parent[j], aRig.joints[j]);
            result[JointCount] = place(joint::Chest, aRig.rifle);
            return result;
        }

        // where a soldier's hands hold its rifle (their wrists, in the rifle's space): right, on its pistol grip; left, under its
        // handguard, as far forward as it reaches
        vec3 const WristR{ 0.01, -0.10, -0.24 };
        scalar const WristLFurthest = -0.66;
        scalar const WristLNearest = -0.42;
        vec3 wrist_l(scalar aZ) { return vec3{ -0.02, -0.10, aZ }; }

        // a CT model's animation as a clip (see ct_assets::clip): its joints' rotations and its hips' position (each, if it has
        // no keyframes, its bind pose's), sampled 60 times a second over its keyframes (looped: its last as its first; see
        // neogfx::scene_graph::animation_player::sample), and its pace and its left heel's strike found from its left foot
        std::optional<ct_assets::clip> read_clip(sg::scene_graph_3d& aGraph, ct_assets const& aAssets, sg::index aAnimation)
        {
            auto const& joints = aAssets.joints;
            auto const root = aAssets.order.front();
            auto const units = aAssets.armature.scale.x;
            // (its channels' joints: its joints' rotations, and its root's (its hips') translation)
            sg::animation_player player{ aGraph, aAnimation };
            auto const duration = player.duration();
            std::vector<sg::animation_player::sampled_channel> sampled;
            player.sample(0.0, sampled);
            std::vector<std::optional<std::size_t>> jointOf(sampled.size());
            bool hasHips = false;
            for (std::size_t c = 0u; c < sampled.size(); ++c)
            {
                auto const joint = std::find_if(joints.begin(), joints.end(), [&](ct_assets::joint const& j) { return j.node == sampled[c].node; });
                if (joint == joints.end())
                    continue;
                auto const j = static_cast<std::size_t>(std::distance(joints.begin(), joint));
                if (sampled[c].path == sg::animation_path::Rotation && sampled[c].value.size() == 4u)
                    jointOf[c] = j;
                else if (sampled[c].path == sg::animation_path::Translation && sampled[c].value.size() == 3u && j == root)
                {
                    jointOf[c] = j;
                    hasHips = true;
                }
            }
            if (duration < 0.1 || !hasHips)
                return {};
            ct_assets::clip clip;
            clip.duration = duration;
            auto const frames = std::max<std::size_t>(static_cast<std::size_t>(std::lround(duration * 60.0)), 2u);
            for (std::size_t f = 0u; f < frames; ++f)
            {
                auto const time = duration * static_cast<scalar>(f) / static_cast<scalar>(frames);
                player.sample(time, sampled);
                auto& rotations = clip.rotations.emplace_back();
                for (auto const& joint : joints)
                    rotations.push_back(joint.bind.rotation);
                vec3 hips{};
                for (std::size_t c = 0u; c < sampled.size(); ++c)
                {
                    if (!jointOf[c])
                        continue;
                    auto const& v = sampled[c].value;
                    if (sampled[c].path == sg::animation_path::Rotation)
                        rotations[*jointOf[c]] = vec4{ v[0], v[1], v[2], v[3] };
                    else
                        hips = vec3{ v[0], v[1], v[2] };
                }
                clip.hips.push_back(hips * units);
            }
            // its left ankle (in a soldier's space: facing -z), frame by frame: on the ground (within 3 cm of its lowest), going back
            // as fast as the clip would go forwards; furthest forward, its heel striking
            std::vector<std::size_t> chain;
            for (auto j = aAssets.role[ct_assets::FootL]; j != NoParent; j = joints[j].parent)
                chain.insert(chain.begin(), j);
            if (chain.front() != root)
                return {};
            std::vector<vec3> ankle;
            for (std::size_t f = 0u; f < frames; ++f)
            {
                auto position = clip.hips[f];
                auto rotation = clip.rotations[f][root];
                for (std::size_t c = 1u; c < chain.size(); ++c)
                {
                    position = position + sg3d::rotate(rotation, joints[chain[c]].bind.translation * units);
                    rotation = sg3d::multiply(rotation, clip.rotations[f][chain[c]]);
                }
                ankle.push_back(sg3d::rotate(aAssets.armature.rotation, position));
            }
            auto const lowest = std::min_element(ankle.begin(), ankle.end(), [](vec3 const& a, vec3 const& b) { return a.y < b.y; })->y;
            auto const step = duration / static_cast<scalar>(frames);
            scalar pace = 0.0;
            std::size_t planted = 0u;
            for (std::size_t f = 0u; f < frames; ++f)
                if (ankle[f].y < lowest + 0.03)
                {
                    pace += (ankle[(f + 1u) % frames].z - ankle[(f + frames - 1u) % frames].z) / (2.0 * step);
                    ++planted;
                }
            clip.speed = pace / static_cast<scalar>(std::max<std::size_t>(planted, 1u));
            if (clip.speed < 0.2)
                return {};
            clip.plant = static_cast<scalar>(std::distance(ankle.begin(), std::min_element(ankle.begin(), ankle.end(),
                [](vec3 const& a, vec3 const& b) { return a.z < b.z; }))) / static_cast<scalar>(frames);
            // (and on the ground: its hips lowered as far as its ankle, at its lowest, is over the bind pose's (standing), less 2 cm
            // (its heel and toes, rolling, go below a flat foot's))
            auto const drop = std::max(lowest - joints[aAssets.role[ct_assets::FootL]].bindPosition.y - 0.02, 0.0);
            auto const down = sg3d::rotate(sg3d::conjugate(aAssets.armature.rotation), vec3{ 0.0, drop, 0.0 });
            for (auto& h : clip.hips)
                h = h - down;
            return clip;
        }

        // a clip's pose at a point in its cycle (0 .. 1, from its left heel striking)
        void sample(ct_assets::clip const& aClip, scalar aCycle, std::vector<vec4>& aRotations, vec3& aHips)
        {
            auto const frames = aClip.hips.size();
            auto const at = (aCycle + aClip.plant - std::floor(aCycle + aClip.plant)) * static_cast<scalar>(frames);
            auto const frame = std::min(static_cast<std::size_t>(at), frames - 1u);
            auto const next = (frame + 1u) % frames;
            auto const t = at - static_cast<scalar>(frame);
            aRotations.resize(aClip.rotations[frame].size());
            for (std::size_t j = 0u; j < aRotations.size(); ++j)
                aRotations[j] = sg3d::nlerp(aClip.rotations[frame][j], aClip.rotations[next][j], t);
            aHips = aClip.hips[frame] * (1.0 - t) + aClip.hips[next] * t;
        }

        // how much of a running clip a CT's gait is (the rest, walking): by its speed, between theirs
        scalar running_mix(ct_assets const& aAssets, scalar aSpeed)
        {
            if (!aAssets.walking)
                return 1.0;
            if (!aAssets.running)
                return 0.0;
            auto const span = aAssets.running->speed - aAssets.walking->speed;
            return span > 0.1 ? std::clamp((aSpeed - aAssets.walking->speed) / span, 0.0, 1.0) : 1.0;
        }

        // how much a CT's hips and legs are its clips' (the rest, its soldier's): on its feet, alive, standing and moving
        scalar clip_weight(ct_assets const& aAssets, bool aAlive, soldier_pose const& aPose, ct_gait const& aGait)
        {
            if (!aAlive || (!aAssets.walking && !aAssets.running))
                return 0.0;
            auto const moving = std::clamp((aGait.speed - 0.15) / 0.6, 0.0, 1.0);
            return moving * moving * (3.0 - 2.0 * moving) * (1.0 - std::clamp(aPose.crouch, 0.0, 1.0)) * (1.0 - std::clamp(aPose.airborne, 0.0, 1.0));
        }

        // a CT's limb (its upper and lower bones and its end) reaching for a point, its middle joint bending towards another: each
        // bone turned to point at the next joint, bending as it does in the bind pose (its rotations, in a soldier's space)
        void reach_limb(ct_assets const& aAssets, std::vector<vec3> const& aPosition, std::vector<std::optional<vec4>>& aReached,
            std::size_t aUpper, std::size_t aLower, std::size_t aEnd, vec3 const& aTarget, vec3 const& aPole)
        {
            auto const& joints = aAssets.joints;
            auto const units = aAssets.armature.scale.x;
            auto const local = [&](std::size_t aJoint) { return joints[aJoint].bind.translation * units; };
            auto const& start = aPosition[aUpper];
            auto const upper = local(aLower).magnitude();
            auto const lower = local(aEnd).magnitude();
            auto const middle = sg3d::two_bone(start, aTarget, upper, lower, aPole - start);
            auto const end = middle + unit3(aTarget - middle) * lower;
            auto bend = cross3(middle - start, end - middle);
            if (bend.magnitude() < 1e-6)
                bend = cross3(aTarget - start, aPole - start);
            auto bindBend = cross3(joints[aLower].bindPosition - joints[aUpper].bindPosition, joints[aEnd].bindPosition - joints[aLower].bindPosition);
            if (bindBend.magnitude() < 1e-9)
                bindBend = sg3d::rotate(joints[aUpper].bindRotation, vec3{ 1.0, 0.0, 0.0 });
            aReached[aUpper] = sg3d::align(local(aLower), sg3d::rotate(sg3d::conjugate(joints[aUpper].bindRotation), bindBend), middle - start, bend);
            aReached[aLower] = sg3d::align(local(aEnd), sg3d::rotate(sg3d::conjugate(joints[aLower].bindRotation), bindBend), end - middle, bend);
        }
    }

    std::optional<ct_assets> add_ct_assets(sg::scene_graph_3d& aGraph, std::string const& aCharacterFile, std::string const& aRifleFile,
        ct_assets const* aRifleOf)
    {
        std::error_code ec;
        if (!std::filesystem::exists(aCharacterFile, ec) || (aRifleOf == nullptr && !std::filesystem::exists(aRifleFile, ec)))
            return {};
        ct_assets assets;
        try
        {
            // (each model under a node of its own, in no scene: a template, not drawn)
            auto const name = std::filesystem::path{ aCharacterFile }.stem().string();
            auto const characterTemplate = aGraph.add_node(name + " model", vec3{}, Identity, One);
            auto const firstAnimation = aGraph.animation_count();
            aGraph.append(neogfx::file::gltf{ aCharacterFile }.model(), characterTemplate);
            auto const lastAnimation = aGraph.animation_count();
            // (the rifle another's (one already loaded: not loaded again), or its own)
            auto const rifleTemplate = aRifleOf != nullptr ? sg::invalid_index : aGraph.add_node(name + " rifle model", vec3{}, Identity, One);
            if (aRifleOf == nullptr)
                aGraph.append(neogfx::file::gltf{ aRifleFile }.model(), rifleTemplate);
            // (a template's nodes, and their parents)
            std::map<sg::index, sg::index> parents;
            std::vector<sg::index> nodes;
            std::function<void(sg::index)> const walk = [&](sg::index aNode)
            {
                nodes.push_back(aNode);
                for (auto child : aGraph.node(aNode).children())
                {
                    parents[child] = aNode;
                    walk(child);
                }
            };
            walk(characterTemplate);
            // the character: its skinned mesh, its skin's joints (Mixamo's: "mixamorig:Hips" and so on) and what they hang from
            auto const body = std::find_if(nodes.begin(), nodes.end(), [&](sg::index aNode) { return aGraph.node(aNode).has_mesh() && aGraph.node(aNode).has_skin(); });
            if (body == nodes.end())
                return {};
            assets.body = aGraph.node(*body).mesh();
            auto const& skin = aGraph.skin(aGraph.node(*body).skin());
            if (!skin.has_inverse_bind_matrices() || skin.joints().empty())
                return {};
            assets.inverseBindMatrices = skin.inverse_bind_matrices();
            std::vector<sg::index> const skinJoints{ skin.joints().begin(), skin.joints().end() };
            auto const jointOf = [&](sg::index aNode) -> std::size_t
            {
                auto const existing = std::find(skinJoints.begin(), skinJoints.end(), aNode);
                return existing == skinJoints.end() ? NoParent : static_cast<std::size_t>(std::distance(skinJoints.begin(), existing));
            };
            std::size_t root = NoParent;
            for (std::size_t j = 0u; j < skinJoints.size(); ++j)
            {
                auto const parent = parents.contains(skinJoints[j]) ? jointOf(parents.at(skinJoints[j])) : NoParent;
                assets.joints.push_back(ct_assets::joint{ parent, skinJoints[j], aGraph.node(skinJoints[j]).trs() });
                if (parent == NoParent)
                {
                    if (root != NoParent)
                        return {};
                    root = j;
                }
            }
            if (root == NoParent || !parents.contains(skinJoints[root]))
                return {};
            // (parents first)
            std::function<void(std::size_t)> const order = [&](std::size_t aJoint)
            {
                assets.order.push_back(aJoint);
                for (std::size_t j = 0u; j < assets.joints.size(); ++j)
                    if (assets.joints[j].parent == aJoint)
                        order(j);
            };
            order(root);
            if (assets.order.size() != assets.joints.size())
                return {};
            // (its roles, by name)
            char const* const RoleName[ct_assets::RoleCount] =
            {
                "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head",
                "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
                "RightShoulder", "RightArm", "RightForeArm", "RightHand",
                "LeftUpLeg", "LeftLeg", "LeftFoot",
                "RightUpLeg", "RightLeg", "RightFoot"
            };
            for (std::size_t r = 0u; r < ct_assets::RoleCount; ++r)
            {
                assets.role[r] = NoParent;
                for (std::size_t j = 0u; j < assets.joints.size(); ++j)
                {
                    auto const& name = aGraph.node(assets.joints[j].node).name();
                    if (!name.has_value())
                        continue;
                    auto const full = name.value().to_std_string();
                    auto const colon = full.rfind(':');
                    if ((colon == std::string::npos ? full : full.substr(colon + 1u)) == RoleName[r])
                        assets.role[r] = j;
                }
                if (assets.role[r] == NoParent)
                    return {};
            }
            // its fingers (Mixamo's: e.g. LeftHandIndex1 to 3, from the knuckle), and how far each bends round a grip (a model
            // made with its fingers straight holds its rifle in its fingers' bind pose: open handed)
            {
                char const* const Side[2] = { "LeftHand", "RightHand" };
                char const* const Finger[5] = { "Thumb", "Index", "Middle", "Ring", "Pinky" };
                scalar const Bend[5][3] =
                {
                    { 0.0, 0.35, 0.35 },        // (the thumb: round the grip, a little)
                    { 0.85, 1.20, 0.75 },
                    { 0.90, 1.25, 0.75 },
                    { 0.95, 1.25, 0.75 },
                    { 1.00, 1.20, 0.70 }
                };
                auto const named = [&](std::string const& aName) -> std::size_t
                {
                    for (std::size_t j = 0u; j < assets.joints.size(); ++j)
                    {
                        auto const& name = aGraph.node(assets.joints[j].node).name();
                        if (!name.has_value())
                            continue;
                        auto const full = name.value().to_std_string();
                        auto const colon = full.rfind(':');
                        if ((colon == std::string::npos ? full : full.substr(colon + 1u)) == aName)
                            return j;
                    }
                    return NoParent;
                };
                for (std::size_t side = 0u; side < 2u; ++side)
                {
                    for (std::size_t f = 0u; f < 5u; ++f)
                        for (std::size_t k = 0u; k < 3u; ++k)
                        {
                            auto const j = named(std::string{ Side[side] } + Finger[f] + std::to_string(k + 1u));
                            auto const next = named(std::string{ Side[side] } + Finger[f] + std::to_string(k + 2u));
                            if (j == NoParent)
                                continue;
                            // (its last joint has no next, as a rule: it points on the way it was pointed to)
                            assets.joints[j].grip = Bend[f][k];
                            assets.joints[j].hand = side;
                            assets.joints[j].next = next != NoParent && assets.joints[next].parent == j ? next : j;
                        }
                    assets.palm[side] = { named(std::string{ Side[side] } + "Index1"), named(std::string{ Side[side] } + "Middle1"),
                        named(std::string{ Side[side] } + "Pinky1") };
                }
            }
            // the skeleton's parent (its units: e.g. centimetres scaled to metres), turned to face -z (as a soldier does), and so
            // the joints' bind pose in a soldier's space
            auto const& armature = aGraph.node(parents.at(skinJoints[root])).trs();
            assets.armature = sg::i_node::trs_transform{ vec3{}, sg3d::multiply(about_y(std::numbers::pi), armature.rotation), armature.scale };
            auto const units = armature.scale.x;
            for (auto j : assets.order)
            {
                auto& joint = assets.joints[j];
                if (joint.parent == NoParent)
                {
                    joint.bindRotation = sg3d::multiply(assets.armature.rotation, joint.bind.rotation);
                    joint.bindPosition = sg3d::rotate(assets.armature.rotation, joint.bind.translation * units);
                }
                else
                {
                    auto const& parent = assets.joints[joint.parent];
                    joint.bindRotation = sg3d::multiply(parent.bindRotation, joint.bind.rotation);
                    joint.bindPosition = parent.bindPosition + sg3d::rotate(parent.bindRotation, joint.bind.translation * units);
                }
            }
            // its clips (by name: "Walking", "Running" and so on)
            for (auto a = firstAnimation; a < lastAnimation; ++a)
            {
                auto const& name = aGraph.animation(a).name();
                if (!name.has_value())
                    continue;
                auto lower = name.value().to_std_string();
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                auto& clip = lower.find("walk") != std::string::npos ? assets.walking : lower.find("run") != std::string::npos ? assets.running : assets.walking;
                if (clip || (lower.find("walk") == std::string::npos && lower.find("run") == std::string::npos))
                    continue;
                clip = read_clip(aGraph, assets, a);
            }

            if (aRifleOf != nullptr)
            {
                assets.rifle = aRifleOf->rifle;
                assets.rifleTransform = aRifleOf->rifleTransform;
                assets.rifleVertices = aRifleOf->rifleVertices;
                assets.sightHeight = aRifleOf->sightHeight;
            }
            else
            {
                // the rifle: its mesh, and its vertices (as its model places them)
                nodes.clear();
                parents.clear();
                walk(rifleTemplate);
                auto const rifle = std::find_if(nodes.begin(), nodes.end(), [&](sg::index aNode) { return aGraph.node(aNode).has_mesh() && !aGraph.node(aNode).has_skin(); });
                if (rifle == nodes.end())
                    return {};
                assets.rifle = aGraph.node(*rifle).mesh();
                std::vector<placement> chain;
                for (auto node = *rifle; node != rifleTemplate; node = parents.at(node))
                    chain.push_back(placement{ aGraph.node(node).trs().translation, aGraph.node(node).trs().rotation });
                auto vertices = sg::mesh_positions(aGraph, assets.rifle);
                for (auto& vertex : vertices)
                    for (auto const& link : chain)
                        vertex = link.position + sg3d::rotate(link.rotation, vertex);
                if (vertices.empty())
                    return {};
                // its barrel along its longer horizontal axis, y up; its muzzle the end that is the slimmer (its stock's is the deeper):
                // scaled and turned so that its muzzle and butt are a soldier's rifle's (see soldier_assets)
                vec3 low = vertices[0];
                vec3 high = vertices[0];
                for (auto const& v : vertices)
                    for (std::size_t a = 0u; a < 3u; ++a)
                    {
                        low[a] = std::min(low[a], v[a]);
                        high[a] = std::max(high[a], v[a]);
                    }
                std::size_t const along = (high.x - low.x) >= (high.z - low.z) ? 0u : 2u;
                auto const length = high[along] - low[along];
                auto const end = [&](bool aLow)
                {
                    // (an end's slice: its extent up and across, and its middle)
                    vec3 from{ 1e9, 1e9, 1e9 };
                    vec3 to{ -1e9, -1e9, -1e9 };
                    for (auto const& v : vertices)
                        if (aLow ? v[along] <= low[along] + 0.03 * length : v[along] >= high[along] - 0.03 * length)
                            for (std::size_t a = 0u; a < 3u; ++a)
                            {
                                from[a] = std::min(from[a], v[a]);
                                to[a] = std::max(to[a], v[a]);
                            }
                    return std::pair{ to.y - from.y, (from + to) / 2.0 };
                };
                auto const [lowDepth, lowMiddle] = end(true);
                auto const [highDepth, highMiddle] = end(false);
                bool const muzzleLow = lowDepth <= highDepth;
                auto muzzle = muzzleLow ? lowMiddle : highMiddle;
                muzzle[along] = muzzleLow ? low[along] : high[along];
                vec3 towardsMuzzle{};
                towardsMuzzle[along] = muzzleLow ? -1.0 : 1.0;
                auto const scale = std::abs(soldier_assets::MuzzleZ) / length;
                auto const turn = sg3d::align(towardsMuzzle, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, 0.0, -1.0 }, vec3{ 0.0, 1.0, 0.0 });
                vec3 const gameMuzzle{ 0.0, soldier_assets::MuzzleY, soldier_assets::MuzzleZ };
                auto const translation = gameMuzzle - sg3d::rotate(turn, muzzle * scale);
                // (the transformation of the rifle's mesh: its nodes' (in its model), then this)
                placement ofMesh{ vec3{}, Identity };
                for (auto const& link : chain)
                    ofMesh = placement{ link.position + sg3d::rotate(link.rotation, ofMesh.position), sg3d::multiply(link.rotation, ofMesh.rotation) };
                assets.rifleTransform = sg::i_node::trs_transform{ translation + sg3d::rotate(turn, ofMesh.position * scale), sg3d::multiply(turn, ofMesh.rotation),
                    vec3{ scale, scale, scale } };
                scalar top = -1e9;
                for (auto const& v : vertices)
                {
                    assets.rifleVertices.push_back(translation + sg3d::rotate(turn, v * scale));
                    top = std::max(top, assets.rifleVertices.back().y);
                }
                // (its sight line: just over its top (e.g. over an optic's housing))
                assets.sightHeight = top + 0.012;
            }
        }
        catch (std::exception const&)
        {
            return {};
        }

        // the player's sleeves and gloves (first person), holding the rifle (in its space): right, on its pistol grip; left, under
        // its handguard
        {
            auto const sleeve = add_material(aGraph, color{ 0x2A, 0x30, 0x48 }, 0.85, 0.0, "CT view sleeves");
            auto const glove = add_material(aGraph, color{ 0x1E, 0x1E, 0x20 }, 0.7, 0.0, "CT view gloves");
            mesh_data m;
            binding const rigid{};
            superellipsoid(m[glove], vec3{ 0.0, -0.08, -0.31 }, vec3{ 0.036, 0.05, 0.05 }, 0.55, rigid);
            capsule(m[glove], vec3{ 0.004, -0.095, -0.27 }, vec3{ 0.02, -0.12, -0.22 }, 0.031, 0.034, rigid);
            capsule(m[sleeve], vec3{ 0.02, -0.12, -0.22 }, vec3{ 0.14, -0.28, 0.10 }, 0.042, 0.05, rigid);
            superellipsoid(m[glove], vec3{ 0.0, -0.075, -0.62 }, vec3{ 0.04, 0.034, 0.055 }, 0.55, rigid);
            capsule(m[glove], vec3{ -0.01, -0.085, -0.59 }, vec3{ -0.035, -0.11, -0.54 }, 0.031, 0.034, rigid);
            capsule(m[sleeve], vec3{ -0.035, -0.11, -0.54 }, vec3{ -0.2, -0.27, -0.2 }, 0.042, 0.05, rigid);
            assets.viewArms = add_mesh(aGraph, m, "CT view arms", false);
        }
        aGraph.touch();
        return assets;
    }

    ct_rig add_ct(sg::scene_graph_3d& aGraph, ct_assets const& aAssets, soldier_rig const& aSoldier, std::string const& aName)
    {
        ct_rig rig;
        rig.armature = aGraph.add_node(aName + " CT", aAssets.armature, aSoldier.root);
        rig.joints.resize(aAssets.joints.size());
        for (auto j : aAssets.order)
        {
            auto const& joint = aAssets.joints[j];
            rig.joints[j] = aGraph.add_node(aName + " CT joint " + std::to_string(j), joint.bind,
                joint.parent == NoParent ? rig.armature : rig.joints[joint.parent]);
        }
        rig.body = aGraph.add_node(aName + " CT body", sg::i_node::trs_transform{}, rig.armature, aAssets.body);
        sg::skin skin;
        skin.set_name(aName + " CT skin");
        skin.set_inverse_bind_matrices(aAssets.inverseBindMatrices);
        skin.set_skeleton(rig.joints[aAssets.order.front()]);
        for (auto j : rig.joints)
            skin.joints().push_back(j);
        aGraph.node(rig.body).set_skin(aGraph.add(skin));
        rig.rifle = aGraph.add_node(aName + " CT rifle", aAssets.rifleTransform, aSoldier.rifle, aAssets.rifle);
        aGraph.touch();
        return rig;
    }

    void advance_ct(ct_assets const& aAssets, ct_gait& aGait, scalar aSpeed, bool aOnItsFeet, scalar aDelta)
    {
        aGait.speed = aSpeed;
        scalar const direction = aGait.backwards ? -1.0 : 1.0;
        if (!aOnItsFeet || (!aAssets.walking && !aAssets.running))
            return;
        // (its cycle: a cycle's length on the ground (the walking clip's and the running clip's, mixed by its speed) at a time)
        auto const length = [](std::optional<ct_assets::clip> const& aClip) { return aClip ? aClip->speed * aClip->duration : 0.0; };
        auto const run = running_mix(aAssets, aSpeed);
        auto const cycle = length(aAssets.walking) * (1.0 - run) + length(aAssets.running) * run;
        aGait.cycle += direction * aSpeed * aDelta / std::max(cycle, 0.1);
        aGait.cycle -= std::floor(aGait.cycle);
    }

    void pose_ct(sg::scene_graph_3d& aGraph, ct_assets const& aAssets, ct_rig const& aRig, soldier_rig const& aSoldier, bool aAlive,
        soldier_pose const& aPose, ct_gait const& aGait)
    {
        // (everything in the soldier's space, where its joints turn from its bind pose, in which they aren't turned at all)
        auto const& p = bind_positions();
        auto soldier = placed(aGraph, aSoldier);
        auto const& joints = aAssets.joints;
        auto const& role = aAssets.role;
        auto const units = aAssets.armature.scale.x;
        auto const root = aAssets.order.front();
        // moving on its feet, its hips and legs (and its toes) its clips' (its hips turned towards the way it is going, its waist
        // twisting back, up its spine, to its facing, and its steps turned the rest of the way), and the soldier's hips moved with
        // its own (so its upper body, and the rifle, with them)
        auto const clipped = clip_weight(aAssets, aAlive, aPose, aGait);
        std::vector<bool> lower(joints.size(), false);
        std::vector<vec4> clipRotation;
        if (clipped > 0.0)
        {
            for (auto j : aAssets.order)
                lower[j] = j == root || j == role[ct_assets::UpLegL] || j == role[ct_assets::UpLegR] || (joints[j].parent != NoParent &&
                    joints[j].parent != root && lower[joints[j].parent]);
            auto const run = running_mix(aAssets, aGait.speed);
            std::vector<vec4> turns;
            vec3 hips;
            sample(run < 1.0 ? *aAssets.walking : *aAssets.running, aGait.cycle, turns, hips);
            if (run > 0.0 && run < 1.0)
            {
                std::vector<vec4> runningTurns;
                vec3 runningHips;
                sample(*aAssets.running, aGait.cycle, runningTurns, runningHips);
                for (std::size_t j = 0u; j < turns.size(); ++j)
                    turns[j] = sg3d::nlerp(turns[j], runningTurns[j], run);
                hips = hips * (1.0 - run) + runningHips * run;
            }
            auto const legs = sg3d::multiply(about_y(-aGait.hips), aAssets.armature.rotation);
            clipRotation.resize(joints.size());
            // (its steps turned the rest of the way: each leg turned about its hip, its foot turned back halfway (its toes pointing
            // between its hips' way and its steps'))
            auto const warp = about_y(-aGait.steps);
            auto const unwarp = about_y(0.5 * aGait.steps);
            for (auto j : aAssets.order)
            {
                clipRotation[j] = sg3d::multiply(joints[j].parent == NoParent ? legs : clipRotation[joints[j].parent], turns[j]);
                if (j == role[ct_assets::UpLegL] || j == role[ct_assets::UpLegR])
                    clipRotation[j] = sg3d::multiply(warp, clipRotation[j]);
                else if (j == role[ct_assets::FootL] || j == role[ct_assets::FootR])
                    clipRotation[j] = sg3d::multiply(unwarp, clipRotation[j]);
            }
            auto const ownHips = joints[root].bindPosition + (soldier[joint::Hips].position - p[joint::Hips]);
            auto const clipHips = sg3d::rotate(legs, hips);
            auto hipsTransform = aGraph.node(aSoldier.joints[joint::Hips]).trs();
            hipsTransform.translation = hipsTransform.translation + (clipHips - ownHips) * clipped;
            aGraph.node(aSoldier.joints[joint::Hips]).set_trs(hipsTransform);
            soldier = placed(aGraph, aSoldier);
        }
        auto const twist = [&](scalar aShare) { return about_y(-aGait.hips * clipped * aShare); };
        std::vector<vec4> rotation(joints.size(), Identity);
        std::vector<vec3> position(joints.size());
        std::vector<std::optional<vec4>> reached(joints.size());
        auto const turned = [&](std::size_t aJoint, vec4 const& aTurn) { return sg3d::multiply(aTurn, joints[aJoint].bindRotation); };
        auto const local = [&](std::size_t aJoint) { return joints[aJoint].bind.translation * units; };
        // a limb (its upper and lower bones and its end) reaching for a point, its middle joint bending towards another: each bone
        // turned to point at the next joint, bending as it does in the bind pose
        auto const reach = [&](std::size_t aUpper, std::size_t aLower, std::size_t aEnd, vec3 const& aTarget, vec3 const& aPole)
        {
            reach_limb(aAssets, position, reached, aUpper, aLower, aEnd, aTarget, aPole);
        };
        // its hands' targets: alive, its rifle's grips (the left as far forward as it reaches); dead, the soldier's hands
        auto const& rifle = soldier[JointCount];
        auto const onRifle = [&](vec3 const& aPoint) { return rifle.position + sg3d::rotate(rifle.rotation, aPoint); };
        // (how far forward on its rifle its left hand reaches: see WristLFurthest)
        scalar leftReach = WristLNearest;
        // a hand's way (turned so): the way its fingers point, and the way its palm faces (anatomically, from its fingers and its
        // thumb's side: turned one way on the left hand, the other on the right); none, if it has no fingers
        auto const hand_way = [&](std::size_t aSide, vec4 const& aRotation) -> std::optional<std::pair<vec3, vec3>>
        {
            auto const& palm = aAssets.palm[aSide];
            if (palm[0] == NoParent || palm[1] == NoParent || palm[2] == NoParent)
                return {};
            auto const forward = sg3d::rotate(aRotation, local(palm[1]));
            auto const across = sg3d::rotate(aRotation, local(palm[0]) - local(palm[2]));
            auto const facing = forward.cross(across) * (aSide == 0u ? 1.0 : -1.0);
            if (forward.magnitude() <= 1e-9 || facing.magnitude() <= 1e-9)
                return {};
            return std::make_pair(forward / forward.magnitude(), facing / facing.magnitude());
        };
        auto const ankle = [&](std::size_t aFoot, std::size_t aSoldierFoot)
        {
            // (its ankle is higher than the soldier's: as far above the soldier's, in the foot's own up)
            return soldier[aSoldierFoot].position + sg3d::rotate(soldier[aSoldierFoot].rotation, vec3{ 0.0, joints[aFoot].bindPosition.y - p[aSoldierFoot].y, 0.0 });
        };
        for (auto j : aAssets.order)
        {
            auto const& joint = joints[j];
            auto const parentRotation = joint.parent == NoParent ? aAssets.armature.rotation : rotation[joint.parent];
            if (joint.parent == NoParent)
                position[j] = joint.bindPosition;
            else
                position[j] = position[joint.parent] + sg3d::rotate(rotation[joint.parent], local(j));
            rotation[j] = sg3d::multiply(parentRotation, joint.bind.rotation);
            if (j == role[ct_assets::Hips])
            {
                position[j] = joint.bindPosition + (soldier[joint::Hips].position - p[joint::Hips]);
                rotation[j] = turned(j, soldier[joint::Hips].rotation);
            }
            else if (j == role[ct_assets::Spine])
                rotation[j] = turned(j, sg3d::multiply(twist(0.6), soldier[joint::Spine].rotation));
            else if (j == role[ct_assets::Spine1])
                rotation[j] = turned(j, sg3d::multiply(twist(0.3), sg3d::nlerp(soldier[joint::Spine].rotation, soldier[joint::Chest].rotation, 0.5)));
            else if (j == role[ct_assets::Spine2] || j == role[ct_assets::ShoulderL] || j == role[ct_assets::ShoulderR])
                rotation[j] = turned(j, soldier[joint::Chest].rotation);
            else if (j == role[ct_assets::Neck])
                rotation[j] = turned(j, soldier[joint::Neck].rotation);
            else if (j == role[ct_assets::Head])
                rotation[j] = turned(j, soldier[joint::Head].rotation);
            else if (j == role[ct_assets::FootL])
                rotation[j] = turned(j, soldier[joint::FootL].rotation);
            else if (j == role[ct_assets::FootR])
                rotation[j] = turned(j, soldier[joint::FootR].rotation);
            else if (j == role[ct_assets::ArmL])
            {
                vec3 target = soldier[joint::HandL].position;
                if (aAlive)
                {
                    auto const span = local(role[ct_assets::ForeArmL]).magnitude() + local(role[ct_assets::HandL]).magnitude() - 0.005;
                    for (scalar z = WristLFurthest; z <= WristLNearest + 1e-9; z += 0.02)
                    {
                        target = onRifle(wrist_l(z));
                        leftReach = z;
                        if ((target - position[j]).magnitude() <= span)
                            break;
                    }
                }
                reach(j, role[ct_assets::ForeArmL], role[ct_assets::HandL], target, soldier[joint::ForearmL].position);
            }
            else if (j == role[ct_assets::ArmR])
                reach(j, role[ct_assets::ForeArmR], role[ct_assets::HandR], aAlive ? onRifle(WristR) : soldier[joint::HandR].position,
                    soldier[joint::ForearmR].position);
            else if (j == role[ct_assets::UpLegL])
                reach(j, role[ct_assets::LegL], role[ct_assets::FootL], ankle(role[ct_assets::FootL], joint::FootL), soldier[joint::ShinL].position);
            else if (j == role[ct_assets::UpLegR])
                reach(j, role[ct_assets::LegR], role[ct_assets::FootR], ankle(role[ct_assets::FootR], joint::FootR), soldier[joint::ShinR].position);
            if (reached[j])
                rotation[j] = *reached[j];
            if (lower[j])
                rotation[j] = sg3d::nlerp(rotation[j], clipRotation[j], clipped);
            // its hands, holding its rifle: turned to hold its grips (the right's palm against its pistol grip, its fingers round the
            // front; the left's under its handguard, its fingers round the right side), and its fingers bent towards their palms,
            // as far as they bend round a grip (as their bind pose bends them, or more)
            if (aAlive && (j == role[ct_assets::HandL] || j == role[ct_assets::HandR]))
            {
                auto const side = j == role[ct_assets::HandL] ? 0u : 1u;
                if (auto const way = hand_way(side, rotation[j]))
                {
                    // (in its rifle's space: x to the soldier's right, y up, -z forward; the left, reaching only as far as its
                    // magazine (a short arm), holding it there: from the left, its fingers round its front)
                    auto const turn = [&](vec3 const& aForward, vec3 const& aPalm)
                    {
                        return sg3d::normalized(sg3d::multiply(sg3d::align(way->first, way->second,
                            sg3d::rotate(rifle.rotation, aForward), sg3d::rotate(rifle.rotation, aPalm)), rotation[j]));
                    };
                    if (side == 1u)
                        rotation[j] = turn(vec3{ -0.3, -0.45, -0.85 }, vec3{ -1.0, 0.0, 0.0 });
                    else
                    {
                        auto const under = turn(vec3{ 0.55, 0.15, -0.8 }, vec3{ 0.35, 0.94, 0.0 });
                        auto const magazine = turn(vec3{ 0.25, -0.35, -0.9 }, vec3{ 1.0, 0.0, 0.0 });
                        auto const forward = std::clamp((leftReach - WristLNearest) / (WristLFurthest - WristLNearest), 0.0, 1.0);
                        rotation[j] = sg3d::nlerp(magazine, under, forward);
                    }
                }
            }
            if (aAlive && joint.grip > 0.0 && joint.next != NoParent)
            {
                auto const hand = role[joint.hand == 0u ? ct_assets::HandL : ct_assets::HandR];
                if (auto const way = hand_way(joint.hand, rotation[hand]))
                {
                    auto const facing = way->second;
                    auto const along = sg3d::rotate(rotation[j], local(joint.next));    // (its last: local(j), the way it was pointed to)
                    auto const into = sg3d::rotate(parentRotation, local(j));
                    auto const axis = along.cross(facing);
                    if (axis.magnitude() > 1e-9 && along.magnitude() > 1e-9 && into.magnitude() > 1e-9)
                    {
                        auto const unitAxis = axis / axis.magnitude();
                        auto const bent = std::atan2(into.cross(along).dot(unitAxis), into.dot(along));
                        if (joint.grip > bent)
                            rotation[j] = sg3d::normalized(sg3d::multiply(sg::scene_graph_3d::axis_angle(unitAxis, joint.grip - bent), rotation[j]));
                    }
                }
            }
            // (its local transformation: its bind pose's but turned (and, its hips, moved))
            auto transform = joint.bind;
            transform.rotation = sg3d::normalized(sg3d::multiply(sg3d::conjugate(parentRotation), rotation[j]));
            if (joint.parent == NoParent)
                transform.translation = sg3d::rotate(sg3d::conjugate(aAssets.armature.rotation), position[j]) / units;
            aGraph.node(aRig.joints[j]).set_trs(transform);
        }
    }

    namespace
    {
        // a ragdoll's bone: its node, and in the bind pose where it starts, how it's turned, its capsule's ends, the way it points,
        // how thick and how heavy (kg)
        ragdoll_bone_spec bone_spec(sg::index aNode, vec3 const& aStart, vec4 const& aRotation, vec3 const& aFrom, vec3 const& aTo, vec3 const& aAim,
            scalar aRadius, scalar aMass)
        {
            return ragdoll_bone_spec{ aNode, aStart, aRotation, aFrom, aTo, aAim, aRadius, aMass };
        }

        // a ragdoll's bones in a soldier's space (as it died: its root's), from the world
        std::array<bone_pose, BoneCount> in_soldier_space(sg::i_node::trs_transform const& aOrigin, std::array<bone_pose, BoneCount> const& aBones)
        {
            std::array<bone_pose, BoneCount> result;
            auto const inverse = sg3d::conjugate(aOrigin.rotation);
            for (std::size_t b = 0u; b < BoneCount; ++b)
                result[b] = bone_pose{ sg3d::rotate(inverse, aBones[b].position - aOrigin.translation), sg3d::normalized(sg3d::multiply(inverse, aBones[b].rotation)) };
            return result;
        }
    }

    ragdoll_skeleton soldier_skeleton(soldier_rig const& aSoldier)
    {
        // (its bind pose's joints aren't turned at all; its pelvis across its hips, its torso from its spine to its neck, its head,
        // its limbs (its forearms to just past its hands), its feet from heel to toe, on the ground)
        auto const& p = bind_positions();
        vec4 const none = Identity;
        auto const node = [&](std::size_t aJoint) { return aSoldier.joints[aJoint]; };
        ragdoll_skeleton result;
        result.metal = true;
        auto& b = result.bones;
        vec3 const up{ 0.0, 1.0, 0.0 };
        b[Pelvis] = bone_spec(node(joint::Hips), p[joint::Hips], none, p[joint::ThighL] + vec3{ 0.0, 0.02, 0.0 }, p[joint::ThighR] + vec3{ 0.0, 0.02, 0.0 },
            p[joint::Spine] - p[joint::Hips], 0.11, 11.0);
        b[Torso] = bone_spec(node(joint::Spine), p[joint::Spine], none, p[joint::Spine] + up * 0.08, p[joint::Neck] - up * 0.06,
            p[joint::Neck] - p[joint::Spine], 0.15, 24.0);
        b[Skull] = bone_spec(node(joint::Head), p[joint::Head], none, p[joint::Head] + up * 0.05, p[joint::Head] + up * 0.17, up, 0.1, 5.0);
        for (bool left : { true, false })
        {
            auto const upper = left ? joint::UpperArmL : joint::UpperArmR;
            auto const fore = left ? joint::ForearmL : joint::ForearmR;
            auto const hand = left ? joint::HandL : joint::HandR;
            auto const thigh = left ? joint::ThighL : joint::ThighR;
            auto const shin = left ? joint::ShinL : joint::ShinR;
            auto const foot = left ? joint::FootL : joint::FootR;
            b[left ? UpperArmLeft : UpperArmRight] = bone_spec(node(upper), p[upper], none, p[upper], p[fore], p[fore] - p[upper], 0.06, 2.5);
            b[left ? ForearmLeft : ForearmRight] = bone_spec(node(fore), p[fore], none, p[fore], p[hand] + unit3(p[hand] - p[fore]) * 0.08,
                p[hand] - p[fore], 0.05, 2.0);
            b[left ? ThighLeft : ThighRight] = bone_spec(node(thigh), p[thigh], none, p[thigh], p[shin], p[shin] - p[thigh], 0.075, 9.0);
            b[left ? ShinLeft : ShinRight] = bone_spec(node(shin), p[shin], none, p[shin], p[foot] + up * 0.03, p[foot] - p[shin], 0.055, 4.5);
            vec3 const sole{ p[foot].x, 0.045, p[foot].z };
            b[left ? FootLeft : FootRight] = bone_spec(node(foot), p[foot], none, sole + vec3{ 0.0, 0.0, 0.06 }, sole + vec3{ 0.0, 0.0, -0.16 },
                vec3{ 0.0, 0.0, -1.0 }, 0.045, 1.2);
        }
        return result;
    }

    ragdoll_skeleton ct_skeleton(ct_assets const& aAssets, ct_rig const& aRig)
    {
        // (its bones' nodes its joints, turned in its bind pose as its model has them; its pelvis across its hips, its torso from its
        // spine to its neck, its head to its top, its limbs, its feet from heel to toe, on the ground)
        auto const& joints = aAssets.joints;
        auto const& role = aAssets.role;
        auto const at = [&](std::size_t aRole) { return joints[role[aRole]].bindPosition; };
        auto const turned = [&](std::size_t aRole) { return joints[role[aRole]].bindRotation; };
        auto const node = [&](std::size_t aRole) { return aRig.joints[role[aRole]]; };
        // (a joint's child furthest along a way, in the bind pose: the top of its head, its toes)
        auto const furthest = [&](std::size_t aRole, vec3 const& aWay)
        {
            auto const j = role[aRole];
            vec3 result = joints[j].bindPosition;
            for (auto const& child : joints)
                if (child.parent == j && dot3(child.bindPosition - joints[j].bindPosition, aWay) > dot3(result - joints[j].bindPosition, aWay))
                    result = child.bindPosition;
            return result;
        };
        vec3 const up{ 0.0, 1.0, 0.0 };
        ragdoll_skeleton result;
        result.metal = false;
        auto& b = result.bones;
        b[Pelvis] = bone_spec(node(ct_assets::Hips), at(ct_assets::Hips), turned(ct_assets::Hips), at(ct_assets::UpLegL) + up * 0.02, at(ct_assets::UpLegR) + up * 0.02,
            at(ct_assets::Spine) - at(ct_assets::Hips), 0.12, 11.0);
        b[Torso] = bone_spec(node(ct_assets::Spine), at(ct_assets::Spine), turned(ct_assets::Spine), at(ct_assets::Spine) + up * 0.08, at(ct_assets::Neck) - up * 0.05,
            at(ct_assets::Neck) - at(ct_assets::Spine), 0.15, 24.0);
        auto const top = furthest(ct_assets::Head, up);
        b[Skull] = bone_spec(node(ct_assets::Head), at(ct_assets::Head), turned(ct_assets::Head), at(ct_assets::Head) + up * 0.05,
            at(ct_assets::Head) + (top - at(ct_assets::Head)) * 0.6, top - at(ct_assets::Head), 0.1, 5.0);
        for (bool left : { true, false })
        {
            auto const arm = left ? ct_assets::ArmL : ct_assets::ArmR;
            auto const fore = left ? ct_assets::ForeArmL : ct_assets::ForeArmR;
            auto const hand = left ? ct_assets::HandL : ct_assets::HandR;
            auto const thigh = left ? ct_assets::UpLegL : ct_assets::UpLegR;
            auto const shin = left ? ct_assets::LegL : ct_assets::LegR;
            auto const foot = left ? ct_assets::FootL : ct_assets::FootR;
            b[left ? UpperArmLeft : UpperArmRight] = bone_spec(node(arm), at(arm), turned(arm), at(arm), at(fore), at(fore) - at(arm), 0.055, 2.5);
            b[left ? ForearmLeft : ForearmRight] = bone_spec(node(fore), at(fore), turned(fore), at(fore), at(hand) + unit3(at(hand) - at(fore)) * 0.08,
                at(hand) - at(fore), 0.045, 2.0);
            b[left ? ThighLeft : ThighRight] = bone_spec(node(thigh), at(thigh), turned(thigh), at(thigh), at(shin), at(shin) - at(thigh), 0.075, 9.0);
            b[left ? ShinLeft : ShinRight] = bone_spec(node(shin), at(shin), turned(shin), at(shin), at(foot), at(foot) - at(shin), 0.055, 4.5);
            auto const toes = furthest(foot, vec3{ 0.0, 0.0, -1.0 });
            vec3 const heel{ at(foot).x, 0.045, at(foot).z + 0.06 };
            vec3 const tip{ toes.x, 0.045, toes.z - 0.05 };
            b[left ? FootLeft : FootRight] = bone_spec(node(foot), at(foot), turned(foot), heel, tip, tip - heel, 0.045, 1.2);
        }
        return result;
    }

    void pose_soldier_ragdoll(sg::scene_graph_3d& aGraph, soldier_rig const& aSoldier, sg::i_node::trs_transform const& aOrigin,
        std::array<bone_pose, BoneCount> const& aBones)
    {
        // (its root as it died; each joint turned as its bone is (its bind pose's joints aren't turned): its chest as its torso,
        // its neck half way to its head, its hands as their forearms)
        auto const& p = bind_positions();
        auto const bones = in_soldier_space(aOrigin, aBones);
        aGraph.node(aSoldier.root).set_trs(aOrigin);
        std::array<vec4, JointCount> rotation;
        rotation[joint::Hips] = bones[Pelvis].rotation;
        rotation[joint::Spine] = bones[Torso].rotation;
        rotation[joint::Chest] = bones[Torso].rotation;
        rotation[joint::Neck] = sg3d::nlerp(bones[Torso].rotation, bones[Skull].rotation, 0.5);
        rotation[joint::Head] = bones[Skull].rotation;
        rotation[joint::UpperArmL] = bones[UpperArmLeft].rotation;
        rotation[joint::ForearmL] = bones[ForearmLeft].rotation;
        rotation[joint::HandL] = bones[ForearmLeft].rotation;
        rotation[joint::UpperArmR] = bones[UpperArmRight].rotation;
        rotation[joint::ForearmR] = bones[ForearmRight].rotation;
        rotation[joint::HandR] = bones[ForearmRight].rotation;
        rotation[joint::ThighL] = bones[ThighLeft].rotation;
        rotation[joint::ShinL] = bones[ShinLeft].rotation;
        rotation[joint::FootL] = bones[FootLeft].rotation;
        rotation[joint::ThighR] = bones[ThighRight].rotation;
        rotation[joint::ShinR] = bones[ShinRight].rotation;
        rotation[joint::FootR] = bones[FootRight].rotation;
        for (std::size_t j = 0u; j < JointCount; ++j)
        {
            auto const parent = Parent[j];
            auto const translation = parent == NoParent ? bones[Pelvis].position : p[j] - p[parent];
            auto const local = parent == NoParent ? rotation[j] : sg3d::normalized(sg3d::multiply(sg3d::conjugate(rotation[parent]), rotation[j]));
            aGraph.node(aSoldier.joints[j]).set_trs(sg::i_node::trs_transform{ translation, local });
        }
    }

    void pose_ct_ragdoll(sg::scene_graph_3d& aGraph, ct_assets const& aAssets, ct_rig const& aRig, soldier_rig const& aSoldier,
        sg::i_node::trs_transform const& aOrigin, std::array<bone_pose, BoneCount> const& aBones)
    {
        // (its soldier's root as it died; each joint a bone's turned as the bone is, the rest as in the bind pose (from their parents);
        // its hips where its pelvis is)
        auto const bones = in_soldier_space(aOrigin, aBones);
        aGraph.node(aSoldier.root).set_trs(aOrigin);
        auto const& joints = aAssets.joints;
        auto const& role = aAssets.role;
        auto const units = aAssets.armature.scale.x;
        std::vector<vec4> rotation(joints.size());
        auto const driven = [&](std::size_t aJoint) -> std::optional<vec4>
        {
            static constexpr std::pair<std::size_t, ragdoll_bone> sDriven[] =
            {
                { ct_assets::Hips, Pelvis }, { ct_assets::Spine, Torso }, { ct_assets::Head, Skull },
                { ct_assets::ArmL, UpperArmLeft }, { ct_assets::ForeArmL, ForearmLeft }, { ct_assets::ArmR, UpperArmRight }, { ct_assets::ForeArmR, ForearmRight },
                { ct_assets::UpLegL, ThighLeft }, { ct_assets::LegL, ShinLeft }, { ct_assets::FootL, FootLeft },
                { ct_assets::UpLegR, ThighRight }, { ct_assets::LegR, ShinRight }, { ct_assets::FootR, FootRight }
            };
            for (auto const& [r, bone] : sDriven)
                if (role[r] == aJoint)
                    return bones[bone].rotation;
            return {};
        };
        for (auto j : aAssets.order)
        {
            auto const& joint = joints[j];
            auto const parentRotation = joint.parent == NoParent ? aAssets.armature.rotation : rotation[joint.parent];
            rotation[j] = driven(j).value_or(sg3d::multiply(parentRotation, joint.bind.rotation));
            auto transform = joint.bind;
            transform.rotation = sg3d::normalized(sg3d::multiply(sg3d::conjugate(parentRotation), rotation[j]));
            if (joint.parent == NoParent)
                transform.translation = sg3d::rotate(sg3d::conjugate(aAssets.armature.rotation), bones[Pelvis].position) / units;
            aGraph.node(aRig.joints[j]).set_trs(transform);
        }
    }
}
