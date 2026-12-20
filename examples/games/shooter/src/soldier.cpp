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

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <numbers>
#include <utility>
#include <vector>

namespace shooter
{
    namespace sg = neogfx::scene_graph;
    using neogfx::vec4;
    using neogfx::color;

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

        // where a two bone limb's middle joint is, from its root aRoot reaching for aEnd, bending towards aPole
        vec3 two_bone(vec3 const& aRoot, vec3 const& aEnd, scalar aFirst, scalar aSecond, vec3 const& aPole)
        {
            auto const toEnd = aEnd - aRoot;
            auto const distance = std::clamp(toEnd.magnitude(), std::abs(aFirst - aSecond) + 1e-4, aFirst + aSecond - 1e-4);
            auto const along = unit3(toEnd);
            auto const cosine = std::clamp((aFirst * aFirst + distance * distance - aSecond * aSecond) / (2.0 * aFirst * distance), -1.0, 1.0);
            auto const bend = unit3(aPole - along * dot3(aPole, along));
            return aRoot + along * (aFirst * cosine) + bend * (aFirst * std::sqrt(1.0 - cosine * cosine));
        }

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
                p[joint::ForearmL] = two_bone(p[joint::UpperArmL], p[joint::HandL], UpperArmLength, ForearmLength, vec3{ -0.3, -1.0, 0.0 });
                p[joint::UpperArmR] = vec3{ 0.18, 1.44, 0.03 };
                p[joint::HandR] = vec3{ 0.13, 1.30, -0.24 };
                p[joint::ForearmR] = two_bone(p[joint::UpperArmR], p[joint::HandR], UpperArmLength, ForearmLength, vec3{ 1.0, -0.6, 0.6 });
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
        auto const kneel = std::clamp(aPose.crouch, 0.0, 1.0);
        auto const air = std::clamp(aPose.airborne, 0.0, 1.0);
        auto const sprint = std::clamp(aPose.sprint, 0.0, 1.0);
        auto const aim = std::clamp(aPose.aim, -0.9, 0.9) * (1.0 - sprint);
        // walking: the thighs swing in turn (in the direction of travel), the leg swinging forwards lifts its knee (its thigh up, its
        // foot clearing the ground), and the hips dip as the legs part (so that the feet stay on the ground)
        auto const step = std::clamp(aPose.gait, 0.0, 1.6) * (1.0 - 0.6 * kneel) * (1.0 - air);
        auto const swing = 0.5 * step * std::sin(aPose.stride);
        auto const liftL = 0.75 * step * std::max(std::cos(aPose.stride), 0.0);
        auto const liftR = 0.75 * step * std::max(-std::cos(aPose.stride), 0.0);
        auto const kneelDrop = 0.40 * kneel;
        vec3 const hips{ 0.0, -kneelDrop - (ThighLength + ShinLength) * (1.0 - std::cos(swing)), 0.05 * kneel };
        // the legs: standing, both reach straight down; kneeling (on the right knee, its toes tucked under), the left foot is planted
        // in front (n.b. the walk's dip isn't reached for: the swung legs reach the ground with it)
        auto const drop = p[joint::ThighL].y - kneelDrop - p[joint::FootL].y;
        auto const [standThigh, standKnee] = leg_reach(drop, hips.z);
        auto const [plantThigh, plantKnee] = leg_reach(drop, hips.z + 0.36 * kneel);
        scalar const thighL = plantThigh + swing * aPose.forward + 0.5 * liftL + 0.35 * air;
        scalar const shinL = -plantKnee - liftL - 0.7 * air;
        scalar const thighR = mix(standThigh, -0.1, kneel) - swing * aPose.forward + 0.5 * liftR + 0.35 * air;
        scalar const shinR = mix(-standKnee, -1.7, kneel) - liftR - 0.7 * air;
        rotation[joint::ThighL] = sg::scene_graph_3d::multiply(about_z(swing * aPose.sideways), about_x(thighL));
        rotation[joint::ShinL] = about_x(shinL);
        rotation[joint::FootL] = about_x(-(thighL + shinL) * (1.0 - 0.6 * air));
        rotation[joint::ThighR] = sg::scene_graph_3d::multiply(about_z(-swing * aPose.sideways), about_x(thighR));
        rotation[joint::ShinR] = about_x(shinR);
        rotation[joint::FootR] = about_x(mix(-(thighR + shinR) * (1.0 - 0.6 * air), 0.25, kneel));
        // the torso: leaning forwards kneeling and sprinting (the chest making up for it, so the rifle stays level), pitched with
        // the aim; sprinting, the rifle lowered and the head up
        rotation[joint::Spine] = about_x(-0.22 * kneel - 0.12 * sprint + 0.4 * aim);
        rotation[joint::Chest] = sg::scene_graph_3d::multiply(about_y(0.06 * step * std::sin(aPose.stride)), about_x(0.22 * kneel + 0.12 * sprint - 0.65 * sprint + 0.6 * aim));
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
}
