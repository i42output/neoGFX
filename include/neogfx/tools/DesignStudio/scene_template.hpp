// scene_template.hpp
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

#include <neogfx/tools/DesignStudio/DesignStudio.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <tuple>
#include <vector>

#include <neogfx/gfx/scene_graph.hpp>

namespace neogfx::DesignStudio
{
    // The starting content of a new scene (a glTF file; see the scene editor), by the kind of game it is for. A scene's root node
    // carries its game components (NEOGFX_game: see neogfx/game/scene_components.hpp) including the scene editor's own, "editor":
    // { "camera": "fly" | "orbit", "grid": <metres> }, the camera and grid the editor starts with.
    //
    //   Empty     a ground and a sun
    //   FPS       a team deathmatch blockout: ground, cover, red and blue spawn points; the editor's fly camera at eye height
    //   TopDown   a zone: ground, a player spawn point and monster spawns; the editor's camera looking down at it
    enum class scene_template
    {
        Empty,
        FPS,
        TopDown
    };

    namespace scene_template_detail
    {
        // a node's components (aComponents: the members of "components", e.g. "\"collider\":{}")
        inline neolib::string components(std::string const& aComponents)
        {
            return neolib::string{ "{\"NEOGFX_game\":{\"components\":{" + aComponents + "}}}" };
        }

        // the scene editor's brushes are scaled unit boxes, one mesh per colour (see scene_editor::brush_mesh)
        inline scene_graph::index brush_mesh(scene_graph::scene_graph_3d& aScene, color const& aColor)
        {
            auto const name = "brush " + aColor.to_hex_string();
            for (scene_graph::index m = 0u; m < aScene.mesh_count(); ++m)
                if (aScene.mesh(m).name().has_value() && aScene.mesh(m).name().value().to_std_string() == name)
                    return m;
            return aScene.add_box(vec3{ 1.0, 1.0, 1.0 }, aColor, name);
        }

        // A brush's shape: the shapes of other editors' brushes, primitives and shapes (Valve Hammer's primitives: block, wedge,
        // cylinder, spike, sphere, arch, torus; Unreal Engine's geometry brushes: box, cone, cylinder, linear, curved and spiral 
        // stairs, sphere, sheet; Unity ProBuilder's shapes: cube, stair, curved stair, prism, cylinder, plane, door, pipe, cone, arch,
        // sphere, torus; and a capsule, as Unity's primitives; and a pyramid, a (hexagonal) prism, a frustum, a dome, and walls: a 
        // wall, a doorway, a window and a corner, of the same height and thickness). Each fits a unit box centred on its node's origin (its base at y -0.5): the node's scale is its size. (n.b. 
        // in the order of brush_shapes)
        enum class brush_shape
        {
            Box,
            Wedge,
            Pyramid,
            Prism,
            Cylinder,
            Cone,
            Frustum,
            Sphere,
            Dome,
            Capsule,
            Torus,
            Pipe,
            Arch,
            Wall,
            Doorway,
            Window,
            Corner,
            Stairs,
            CurvedStairs,
            SpiralStairs,
            Plane
        };

        struct brush_shape_info
        {
            brush_shape shape;
            char const* name;   ///< (a new brush's name, its mesh's and its icon's: see scene_editor)
            char const* title;  ///< (its button's text)
            vec3 size;          ///< (a new brush's, metres)
            bool convex;        ///< (its collider its convex hull, else its triangles (for a brush, as it doesn't move))
        };

        inline std::array<brush_shape_info, 21> const& brush_shapes()
        {
            static std::array<brush_shape_info, 21> const sShapes
            { {
                { brush_shape::Box, "box", "Box", vec3{ 2.0, 2.0, 2.0 }, true },
                { brush_shape::Wedge, "wedge", "Wedge", vec3{ 2.0, 2.0, 2.0 }, true },
                { brush_shape::Pyramid, "pyramid", "Pyramid", vec3{ 2.0, 2.0, 2.0 }, true },
                { brush_shape::Prism, "prism", "Prism", vec3{ 2.0, 2.0, 2.0 }, true },
                { brush_shape::Cylinder, "cylinder", "Cylinder", vec3{ 2.0, 2.0, 2.0 }, true },
                { brush_shape::Cone, "cone", "Cone", vec3{ 2.0, 2.0, 2.0 }, true },
                { brush_shape::Frustum, "frustum", "Frustum", vec3{ 2.0, 2.0, 2.0 }, true },
                { brush_shape::Sphere, "sphere", "Sphere", vec3{ 2.0, 2.0, 2.0 }, true },
                { brush_shape::Dome, "dome", "Dome", vec3{ 2.0, 1.0, 2.0 }, true },
                { brush_shape::Capsule, "capsule", "Capsule", vec3{ 1.0, 2.0, 1.0 }, true },
                { brush_shape::Torus, "torus", "Torus", vec3{ 2.0, 0.5, 2.0 }, false },
                { brush_shape::Pipe, "pipe", "Pipe", vec3{ 2.0, 2.0, 2.0 }, false },
                { brush_shape::Arch, "arch", "Arch", vec3{ 4.0, 2.0, 1.0 }, false },
                { brush_shape::Wall, "wall", "Wall", vec3{ 4.0, 3.0, 0.5 }, true },
                { brush_shape::Doorway, "doorway", "Doorway", vec3{ 4.0, 3.0, 0.5 }, false },
                { brush_shape::Window, "window", "Window", vec3{ 4.0, 3.0, 0.5 }, false },
                { brush_shape::Corner, "corner", "Corner", vec3{ 4.0, 3.0, 4.0 }, false },
                { brush_shape::Stairs, "stairs", "Stairs", vec3{ 2.0, 2.0, 4.0 }, false },
                { brush_shape::CurvedStairs, "curved_stairs", "Curved Stairs", vec3{ 4.0, 2.0, 4.0 }, false },
                { brush_shape::SpiralStairs, "spiral_stairs", "Spiral Stairs", vec3{ 4.0, 4.0, 4.0 }, false },
                { brush_shape::Plane, "plane", "Plane", vec3{ 4.0, 1.0, 4.0 }, false }
            } };
            return sShapes;
        }

        inline brush_shape_info const& brush_shape_of(brush_shape aShape)
        {
            return brush_shapes()[static_cast<std::size_t>(aShape)];
        }

        // A brush's triangles (three positions each; counter-clockwise seen from outside), in parts that are each closed (but for 
        // a plane's), with their smoothing groups (0: flat; else smooth with the others of the group that share a position).
        struct brush_geometry
        {
            std::vector<vec3> positions;
            std::vector<std::uint32_t> groups;
            std::vector<std::uint32_t> parts;
            std::uint32_t part = 0u;
            bool closed = true;

            void triangle(vec3 const& a, vec3 const& b, vec3 const& c, std::uint32_t aGroup = 0u)
            {
                positions.insert(positions.end(), { a, b, c });
                groups.push_back(aGroup);
                parts.push_back(part);
            }
            void quad(vec3 const& a, vec3 const& b, vec3 const& c, vec3 const& d, std::uint32_t aGroup = 0u)
            {
                triangle(a, b, c, aGroup);
                triangle(a, c, d, aGroup);
            }
            // (the part's triangles turned outwards if they were made inwards: its volume, as they wind, negative)
            void end_part()
            {
                scalar volume = 0.0;
                for (std::size_t t = 0u; t < parts.size(); ++t)
                    if (parts[t] == part)
                        volume += positions[t * 3u].dot(positions[t * 3u + 1u].cross(positions[t * 3u + 2u]));
                if (volume < 0.0)
                    for (std::size_t t = 0u; t < parts.size(); ++t)
                        if (parts[t] == part)
                            std::swap(positions[t * 3u + 1u], positions[t * 3u + 2u]);
                ++part;
            }
            // a profile ((radius, y) points, joined in turn, and back to the first if aLoop) turned about y in aSegments, each of
            // its spans with its own group (aGroups); a point on the axis (radius 0) a pole
            void lathe(std::vector<std::pair<scalar, scalar>> const& aProfile, std::vector<std::uint32_t> const& aGroups, std::uint32_t aSegments, bool aLoop = false)
            {
                auto const at = [](std::pair<scalar, scalar> const& aPoint, scalar aAngle)
                {
                    return vec3{ aPoint.first * std::cos(aAngle), aPoint.second, aPoint.first * std::sin(aAngle) };
                };
                auto const spans = aLoop ? aProfile.size() : aProfile.size() - 1u;
                for (std::size_t j = 0u; j < spans; ++j)
                {
                    auto const& p0 = aProfile[j];
                    auto const& p1 = aProfile[(j + 1u) % aProfile.size()];
                    auto const group = aGroups[j];
                    for (std::uint32_t k = 0u; k < aSegments; ++k)
                    {
                        auto const a0 = 2.0 * std::numbers::pi * k / aSegments;
                        auto const a1 = 2.0 * std::numbers::pi * (k + 1u) / aSegments;
                        if (p0.first <= 1e-9)
                            triangle(at(p0, a0), at(p1, a1), at(p1, a0), group);
                        else if (p1.first <= 1e-9)
                            triangle(at(p0, a0), at(p0, a1), at(p1, a0), group);
                        else
                            quad(at(p0, a0), at(p0, a1), at(p1, a1), at(p1, a0), group);
                    }
                }
            }
            // a solid of eight corners (aCorner(i): bit 0 one way, bit 1 another and bit 2 a third: a deformed box)
            void hexahedron(std::function<vec3(std::uint32_t)> const& aCorner)
            {
                static std::array<std::array<std::uint32_t, 4>, 6> const sFaces
                { {
                    { 0u, 2u, 3u, 1u }, { 4u, 5u, 7u, 6u }, { 0u, 1u, 5u, 4u }, { 2u, 6u, 7u, 3u }, { 0u, 4u, 6u, 2u }, { 1u, 3u, 7u, 5u }
                } };
                for (auto const& face : sFaces)
                    quad(aCorner(face[0]), aCorner(face[1]), aCorner(face[2]), aCorner(face[3]));
            }
            // cells of a grid (aU by aV: their bounds) that are filled, extruded (aAt(u, v, t), t -0.5 and 0.5): the faces between 
            // filled cells and empty ones (or the grid's edge) as the cells' (so no vertex is on another face's edge)
            void extrude_cells(std::vector<scalar> const& aU, std::vector<scalar> const& aV, std::function<bool(std::size_t, std::size_t)> const& aFilled,
                std::function<vec3(scalar, scalar, scalar)> const& aAt)
            {
                auto const filled = [&](std::ptrdiff_t i, std::ptrdiff_t j)
                {
                    return i >= 0 && j >= 0 && static_cast<std::size_t>(i) + 1u < aU.size() && static_cast<std::size_t>(j) + 1u < aV.size() && 
                        aFilled(static_cast<std::size_t>(i), static_cast<std::size_t>(j));
                };
                for (std::size_t i = 0u; i + 1u < aU.size(); ++i)
                    for (std::size_t j = 0u; j + 1u < aV.size(); ++j)
                    {
                        if (!filled(static_cast<std::ptrdiff_t>(i), static_cast<std::ptrdiff_t>(j)))
                            continue;
                        // (the cell's corners counter-clockwise in (u, v))
                        std::array<std::pair<scalar, scalar>, 4> const corners{ { { aU[i], aV[j] }, { aU[i + 1u], aV[j] }, { aU[i + 1u], aV[j + 1u] }, { aU[i], aV[j + 1u] } } };
                        quad(aAt(corners[0].first, corners[0].second, 0.5), aAt(corners[1].first, corners[1].second, 0.5),
                            aAt(corners[2].first, corners[2].second, 0.5), aAt(corners[3].first, corners[3].second, 0.5));
                        quad(aAt(corners[3].first, corners[3].second, -0.5), aAt(corners[2].first, corners[2].second, -0.5),
                            aAt(corners[1].first, corners[1].second, -0.5), aAt(corners[0].first, corners[0].second, -0.5));
                        // (its edges, in turn, and the cells beyond them)
                        std::array<std::pair<std::ptrdiff_t, std::ptrdiff_t>, 4> const beyond{ { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } } };
                        for (std::size_t e = 0u; e < 4u; ++e)
                        {
                            if (filled(static_cast<std::ptrdiff_t>(i) + beyond[e].first, static_cast<std::ptrdiff_t>(j) + beyond[e].second))
                                continue;
                            auto const& a = corners[e];
                            auto const& b = corners[(e + 1u) % 4u];
                            quad(aAt(a.first, a.second, 0.5), aAt(a.first, a.second, -0.5), aAt(b.first, b.second, -0.5), aAt(b.first, b.second, 0.5));
                        }
                    }
            }
        };

        inline brush_geometry brush_triangles(brush_shape aShape)
        {
            using std::numbers::pi;
            brush_geometry g;
            std::uint32_t const segments = 24u;
            switch (aShape)
            {
            case brush_shape::Box:
                g.extrude_cells({ -0.5, 0.5 }, { -0.5, 0.5 }, [](std::size_t, std::size_t) { return true; }, 
                    [](scalar u, scalar v, scalar t) { return vec3{ u, v, t }; });
                g.end_part();
                break;
            case brush_shape::Wedge:
                // (a triangular prism: its slope up from +z to -z)
                {
                    std::array<vec3, 3> const profile{ vec3{ 0.0, -0.5, 0.5 }, vec3{ 0.0, -0.5, -0.5 }, vec3{ 0.0, 0.5, -0.5 } };
                    auto const at = [&](std::size_t i, scalar x) { return vec3{ x, profile[i].y, profile[i].z }; };
                    g.triangle(at(0u, 0.5), at(1u, 0.5), at(2u, 0.5));
                    g.triangle(at(0u, -0.5), at(2u, -0.5), at(1u, -0.5));
                    for (std::size_t i = 0u; i < 3u; ++i)
                        g.quad(at(i, 0.5), at(i, -0.5), at((i + 1u) % 3u, -0.5), at((i + 1u) % 3u, 0.5));
                    g.end_part();
                }
                break;
            case brush_shape::Pyramid:
                // (a square base, its apex above its centre)
                {
                    vec3 const apex{ 0.0, 0.5, 0.0 };
                    std::array<vec3, 4> const base{ vec3{ -0.5, -0.5, -0.5 }, vec3{ 0.5, -0.5, -0.5 }, vec3{ 0.5, -0.5, 0.5 }, vec3{ -0.5, -0.5, 0.5 } };
                    g.quad(base[0], base[1], base[2], base[3]);
                    for (std::size_t i = 0u; i < 4u; ++i)
                        g.triangle(base[(i + 1u) % 4u], base[i], apex);
                    g.end_part();
                }
                break;
            case brush_shape::Prism:
                // (hexagonal: flat sides)
                g.lathe({ { 0.0, 0.5 }, { 0.5, 0.5 }, { 0.5, -0.5 }, { 0.0, -0.5 } }, { 0u, 0u, 0u }, 6u);
                g.end_part();
                break;
            case brush_shape::Cylinder:
                g.lathe({ { 0.0, 0.5 }, { 0.5, 0.5 }, { 0.5, -0.5 }, { 0.0, -0.5 } }, { 0u, 1u, 0u }, segments);
                g.end_part();
                break;
            case brush_shape::Frustum:
                // (a cone cut off half way up)
                g.lathe({ { 0.0, 0.5 }, { 0.25, 0.5 }, { 0.5, -0.5 }, { 0.0, -0.5 } }, { 0u, 1u, 0u }, segments);
                g.end_part();
                break;
            case brush_shape::Dome:
                // (a hemisphere: at its size, a metre high on a two metre base)
                {
                    std::vector<std::pair<scalar, scalar>> profile;
                    std::uint32_t const rings = 8u;
                    for (std::uint32_t r = 0u; r <= rings; ++r)
                    {
                        auto const v = (pi / 2.0) * r / rings;
                        profile.emplace_back(0.5 * std::sin(v), -0.5 + std::cos(v));
                    }
                    profile.emplace_back(0.0, -0.5);
                    std::vector<std::uint32_t> groups(profile.size() - 1u, 1u);
                    groups.back() = 0u;
                    g.lathe(profile, groups, segments);
                    g.end_part();
                }
                break;
            case brush_shape::Cone:
                g.lathe({ { 0.0, 0.5 }, { 0.5, -0.5 }, { 0.0, -0.5 } }, { 1u, 0u }, segments);
                g.end_part();
                break;
            case brush_shape::Sphere:
            case brush_shape::Capsule:
                // (a capsule: hemispheres half as high (a sphere's at its size: a metre across, two high) apart by its middle)
                {
                    std::vector<std::pair<scalar, scalar>> profile;
                    std::uint32_t const rings = 12u;
                    bool const capsule = (aShape == brush_shape::Capsule);
                    for (std::uint32_t r = 0u; r <= rings; ++r)
                    {
                        auto const v = pi * r / rings;
                        if (capsule)
                        {
                            auto const centre = (r * 2u <= rings) ? 0.25 : -0.25;
                            profile.emplace_back(0.5 * std::sin(v), centre + 0.25 * std::cos(v));
                            if (r * 2u == rings)
                                profile.emplace_back(0.5, -0.25);
                        }
                        else
                            profile.emplace_back(0.5 * std::sin(v), 0.5 * std::cos(v));
                    }
                    g.lathe(profile, std::vector<std::uint32_t>(profile.size() - 1u, 1u), segments);
                    g.end_part();
                }
                break;
            case brush_shape::Torus:
                // (its tube a quarter of its width across, and its height)
                {
                    std::vector<std::pair<scalar, scalar>> profile;
                    std::uint32_t const sides = 16u;
                    for (std::uint32_t s = 0u; s < sides; ++s)
                    {
                        auto const v = 2.0 * pi * s / sides;
                        profile.emplace_back(0.375 + 0.125 * std::cos(v), 0.5 * std::sin(v));
                    }
                    g.lathe(profile, std::vector<std::uint32_t>(profile.size(), 1u), segments, true);
                    g.end_part();
                }
                break;
            case brush_shape::Pipe:
                // (its wall a tenth of its width thick)
                g.lathe({ { 0.4, 0.5 }, { 0.5, 0.5 }, { 0.5, -0.5 }, { 0.4, -0.5 } }, { 0u, 1u, 0u, 2u }, segments, true);
                g.end_part();
                break;
            case brush_shape::Arch:
                // (a half round arch, its span three fifths of its width, its height its own; along x, its faces along z)
                {
                    std::uint32_t const steps = 16u;
                    auto const outer = [&](std::uint32_t k, scalar z) { auto const a = pi * k / steps; return vec3{ 0.5 * std::cos(a), -0.5 + std::sin(a), z }; };
                    auto const inner = [&](std::uint32_t k, scalar z) { auto const a = pi * k / steps; return vec3{ 0.3 * std::cos(a), -0.5 + 0.6 * std::sin(a), z }; };
                    for (std::uint32_t k = 0u; k < steps; ++k)
                    {
                        g.quad(outer(k, 0.5), outer(k + 1u, 0.5), inner(k + 1u, 0.5), inner(k, 0.5));
                        g.quad(inner(k, -0.5), inner(k + 1u, -0.5), outer(k + 1u, -0.5), outer(k, -0.5));
                        g.quad(outer(k, -0.5), outer(k + 1u, -0.5), outer(k + 1u, 0.5), outer(k, 0.5), 1u);
                        g.quad(inner(k, 0.5), inner(k + 1u, 0.5), inner(k + 1u, -0.5), inner(k, -0.5), 2u);
                    }
                    g.quad(inner(0u, 0.5), inner(0u, -0.5), outer(0u, -0.5), outer(0u, 0.5));
                    g.quad(outer(steps, 0.5), outer(steps, -0.5), inner(steps, -0.5), inner(steps, 0.5));
                    g.end_part();
                }
                break;
            case brush_shape::Wall:
                // (a box: at its size, a wall as high and thick as the doorway, window and corner)
                g.extrude_cells({ -0.5, 0.5 }, { -0.5, 0.5 }, [](std::size_t, std::size_t) { return true; }, 
                    [](scalar u, scalar v, scalar t) { return vec3{ u, v, t }; });
                g.end_part();
                break;
            case brush_shape::Doorway:
                // (a wall with a doorway half its width wide and three quarters of its height high)
                g.extrude_cells({ -0.5, -0.25, 0.25, 0.5 }, { -0.5, 0.25, 0.5 }, [](std::size_t i, std::size_t j) { return !(i == 1u && j == 0u); },
                    [](scalar u, scalar v, scalar t) { return vec3{ u, v, t }; });
                g.end_part();
                break;
            case brush_shape::Window:
                // (a wall with a window half its width wide and half its height high, its sill two fifths of its height up)
                g.extrude_cells({ -0.5, -0.25, 0.25, 0.5 }, { -0.5, -0.1, 0.4, 0.5 }, [](std::size_t i, std::size_t j) { return !(i == 1u && j == 1u); },
                    [](scalar u, scalar v, scalar t) { return vec3{ u, v, t }; });
                g.end_part();
                break;
            case brush_shape::Corner:
                // (two walls meeting at a corner (-x, +z), each an eighth of its width thick)
                g.extrude_cells({ -0.5, -0.375, 0.5 }, { -0.5, 0.375, 0.5 }, [](std::size_t i, std::size_t j) { return i == 0u || j == 1u; },
                    [](scalar u, scalar v, scalar t) { return vec3{ u, t, v }; });
                g.end_part();
                break;
            case brush_shape::Stairs:
                // (eight steps up from +z to -z, solid to the ground)
                {
                    std::size_t const steps = 8u;
                    std::vector<scalar> z, y;
                    for (std::size_t i = 0u; i <= steps; ++i)
                    {
                        z.push_back(-0.5 + static_cast<scalar>(i) / steps);
                        y.push_back(-0.5 + static_cast<scalar>(i) / steps);
                    }
                    g.extrude_cells(z, y, [&](std::size_t i, std::size_t j) { return j < steps - i; },
                        [](scalar u, scalar v, scalar t) { return vec3{ t, v, u }; });
                    g.end_part();
                }
                break;
            case brush_shape::CurvedStairs:
                // (eight steps a quarter turn round a corner (-x, +z), from its outside (inside two fifths of the way in), solid to
                // the ground)
                {
                    std::uint32_t const steps = 8u;
                    for (std::uint32_t i = 0u; i < steps; ++i)
                    {
                        g.hexahedron([&](std::uint32_t c)
                        {
                            auto const radius = (c & 1u) ? 1.0 : 0.4;
                            auto const angle = (pi / 2.0) * ((c & 2u) ? i + 1u : i) / steps;
                            auto const y = (c & 4u) ? -0.5 + static_cast<scalar>(i + 1u) / steps : -0.5;
                            return vec3{ -0.5 + radius * std::cos(angle), y, 0.5 - radius * std::sin(angle) };
                        });
                        g.end_part();
                    }
                }
                break;
            case brush_shape::SpiralStairs:
                // (sixteen steps a whole turn round a newel post, each two steps deep (its underside sloping))
                {
                    std::uint32_t const steps = 16u;
                    for (std::uint32_t i = 0u; i < steps; ++i)
                    {
                        auto const top = -0.5 + static_cast<scalar>(i + 1u) / steps;
                        auto const bottom = std::max(-0.5, top - 2.0 / steps);
                        g.hexahedron([&](std::uint32_t c)
                        {
                            auto const radius = (c & 1u) ? 0.5 : 0.1;
                            auto const angle = 2.0 * pi * ((c & 2u) ? i + 1u : i) / steps;
                            return vec3{ radius * std::cos(angle), (c & 4u) ? top : bottom, radius * std::sin(angle) };
                        });
                        g.end_part();
                    }
                    g.lathe({ { 0.0, 0.5 }, { 0.1, 0.5 }, { 0.1, -0.5 }, { 0.0, -0.5 } }, { 0u, 1u, 0u }, 12u);
                    g.end_part();
                }
                break;
            case brush_shape::Plane:
                // (on the ground, facing up)
                g.closed = false;
                g.quad(vec3{ -0.5, -0.5, 0.5 }, vec3{ 0.5, -0.5, 0.5 }, vec3{ 0.5, -0.5, -0.5 }, vec3{ -0.5, -0.5, -0.5 });
                break;
            }
            return g;
        }

        // a brush's mesh (one for each shape and colour, shared: see brush_mesh's)
        inline scene_graph::index brush_mesh(scene_graph::scene_graph_3d& aScene, brush_shape aShape, color const& aColor)
        {
            if (aShape == brush_shape::Box)
                return brush_mesh(aScene, aColor);
            auto const name = std::string{ "brush " } + brush_shape_of(aShape).name + " " + aColor.to_hex_string();
            for (scene_graph::index m = 0u; m < aScene.mesh_count(); ++m)
                if (aScene.mesh(m).name().has_value() && aScene.mesh(m).name().value().to_std_string() == name)
                    return m;
            auto const geometry = brush_triangles(aShape);
            auto const triangles = geometry.groups.size();
            // (normals: a flat triangle's its own; a smooth one's, at each corner, the sum of its group's there (larger ones count for
            // more))
            std::vector<vec3> faceNormals(triangles);
            std::map<std::tuple<std::uint32_t, std::int64_t, std::int64_t, std::int64_t>, vec3> smooth;
            auto const key = [&](std::size_t t, vec3 const& aPosition)
            {
                auto const q = [](scalar aValue) { return static_cast<std::int64_t>(std::llround(aValue * 1e5)); };
                return std::make_tuple(geometry.groups[t], q(aPosition.x), q(aPosition.y), q(aPosition.z));
            };
            for (std::size_t t = 0u; t < triangles; ++t)
            {
                auto const& a = geometry.positions[t * 3u];
                faceNormals[t] = (geometry.positions[t * 3u + 1u] - a).cross(geometry.positions[t * 3u + 2u] - a);
                if (geometry.groups[t] != 0u)
                    for (std::size_t c = 0u; c < 3u; ++c)
                        smooth[key(t, geometry.positions[t * 3u + c])] += faceNormals[t];
            }
            std::vector<vec3f> positions;
            std::vector<vec3f> normals;
            std::vector<vec2f> texCoords;
            std::vector<std::uint32_t> indices;
            for (std::size_t t = 0u; t < triangles; ++t)
            {
                auto const flat = faceNormals[t].magnitude() > 0.0 ? faceNormals[t].normalized() : vec3{ 0.0, 1.0, 0.0 };
                // (texture coordinates: projected along the face's main axis)
                auto const axis = std::abs(flat.x) >= std::abs(flat.y) && std::abs(flat.x) >= std::abs(flat.z) ? 0u : std::abs(flat.y) >= std::abs(flat.z) ? 1u : 2u;
                for (std::size_t c = 0u; c < 3u; ++c)
                {
                    auto const& position = geometry.positions[t * 3u + c];
                    auto normal = flat;
                    if (geometry.groups[t] != 0u)
                        if (auto const& sum = smooth[key(t, position)]; sum.magnitude() > 0.0)
                            normal = sum.normalized();
                    indices.push_back(static_cast<std::uint32_t>(positions.size()));
                    positions.push_back(position.as<float>());
                    normals.push_back(normal.as<float>());
                    texCoords.push_back(axis == 0u ? vec2f{ static_cast<float>(position.z + 0.5), static_cast<float>(0.5 - position.y) } :
                        axis == 1u ? vec2f{ static_cast<float>(position.x + 0.5), static_cast<float>(position.z + 0.5) } :
                        vec2f{ static_cast<float>(position.x + 0.5), static_cast<float>(0.5 - position.y) });
                }
            }
            scene_graph::mesh newMesh;
            newMesh.set_name(name);
            auto const mesh = aScene.add(newMesh);
            scene_graph::mesh_primitive primitive;
            primitive.attributes().set_attribute(scene_graph::vertex_attribute::POSITION, aScene.add_positions(positions));
            primitive.attributes().set_attribute(scene_graph::vertex_attribute::NORMAL, aScene.add_normals(normals));
            primitive.attributes().set_attribute(scene_graph::vertex_attribute::TEXCOORD_0, aScene.add_tex_coords(texCoords));
            primitive.set_indices(aScene.add_indices(indices));
            primitive.set_material(aScene.add_material(aColor, !geometry.closed));
            aScene.mesh(mesh).primitives().push_back(primitive);
            aScene.touch();
            return mesh;
        }

        // a brush's collider component (a box's bounds its mesh; a convex shape's its convex hull; others' their triangles)
        inline std::string brush_collider(brush_shape aShape)
        {
            if (aShape == brush_shape::Box)
                return "\"collider\":{}";
            return brush_shape_of(aShape).convex ? "\"collider\":{\"shape\":\"convex\"}" : "\"collider\":{\"shape\":\"mesh\"}";
        }

        // a solid box (a brush with a collider) of aSize whose base is centred on aBase
        inline scene_graph::index brush(scene_graph::scene_graph_3d& aScene, scene_graph::index aParent, std::string const& aName,
            vec3 const& aSize, vec3 const& aBase, color const& aColor)
        {
            auto const n = aScene.add_node(aName, vec3{ aBase.x, aBase.y + aSize.y / 2.0, aBase.z }, vec4{ 0.0, 0.0, 0.0, 1.0 }, aSize,
                aParent, brush_mesh(aScene, aColor));
            aScene.node(n).set_extensions(components("\"collider\":{}"));
            return n;
        }

        // a node facing aYaw (radians about +y; 0 faces -z)
        inline scene_graph::index marker(scene_graph::scene_graph_3d& aScene, scene_graph::index aParent, std::string const& aName,
            vec3 const& aPosition, scalar aYaw, std::string const& aComponents)
        {
            auto const n = aScene.add_node(aName, aPosition, scene_graph::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, aYaw),
                vec3{ 1.0, 1.0, 1.0 }, aParent);
            aScene.node(n).set_extensions(components(aComponents));
            return n;
        }

        inline void sun(scene_graph::scene_graph_3d& aScene, scene_graph::index aParent)
        {
            scene_graph::light sunLight{ scene_graph::light_type::Directional, vec3{ 1.0, 0.96, 0.88 }, 3.0 };
            sunLight.set_name("sun");
            auto const light = aScene.add(sunLight);
            // (a directional light shines along its node's -z: the node's +z points at the sun, up and to one side)
            auto const rotation = scene_graph::scene_graph_3d::multiply(
                scene_graph::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, std::numbers::pi / 6.0),
                scene_graph::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, -std::numbers::pi * 55.0 / 180.0));
            auto const n = aScene.add_node("sun", vec3{ 0.0, 30.0, 0.0 }, rotation, vec3{ 1.0, 1.0, 1.0 }, aParent);
            aScene.node(n).set_light(light);
        }
    }

    inline std::shared_ptr<scene_graph::scene_graph_3d> make_scene(scene_template aTemplate, std::string const& aName = "scene")
    {
        using namespace scene_template_detail;
        auto result = std::make_shared<scene_graph::scene_graph_3d>();
        auto& s = *result;
        color const ground{ 120, 132, 104 };
        color const stone{ 128, 124, 118 };
        color const wood{ 133, 94, 66 };
        auto const root = s.add_node(aName, vec3{});
        switch (aTemplate)
        {
        case scene_template::Empty:
            s.node(root).set_extensions(components("\"editor\":{\"camera\":\"orbit\",\"grid\":1}"));
            brush(s, root, "ground", vec3{ 32.0, 1.0, 32.0 }, vec3{ 0.0, -1.0, 0.0 }, ground);
            break;
        case scene_template::FPS:
            s.node(root).set_extensions(components(
                "\"editor\":{\"camera\":\"fly\",\"grid\":0.5},"
                "\"game_mode\":{\"mode\":\"team_deathmatch\",\"teams\":[\"red\",\"blue\"],\"score_limit\":50,\"time_limit\":600}"));
            brush(s, root, "ground", vec3{ 40.0, 1.0, 40.0 }, vec3{ 0.0, -1.0, 0.0 }, color{ 194, 178, 128 });
            brush(s, root, "cover centre", vec3{ 4.0, 1.2, 1.0 }, vec3{ 0.0, 0.0, 0.0 }, stone);
            brush(s, root, "cover west", vec3{ 1.0, 2.5, 6.0 }, vec3{ -8.0, 0.0, 0.0 }, stone);
            brush(s, root, "cover east", vec3{ 1.0, 2.5, 6.0 }, vec3{ 8.0, 0.0, 0.0 }, stone);
            brush(s, root, "crate 1", vec3{ 1.2, 1.2, 1.2 }, vec3{ 4.0, 0.0, -7.0 }, wood);
            brush(s, root, "crate 2", vec3{ 1.2, 1.2, 1.2 }, vec3{ -4.0, 0.0, 7.0 }, wood);
            for (int i = 0; i < 2; ++i)
            {
                scalar const x = i == 0 ? -3.0 : 3.0;
                // red at -z facing +z, blue at +z facing -z
                marker(s, root, "red spawn " + std::to_string(i + 1), vec3{ x, 0.0, -16.0 }, std::numbers::pi, "\"spawn_point\":{\"team\":\"red\"}");
                marker(s, root, "blue spawn " + std::to_string(i + 1), vec3{ x, 0.0, 16.0 }, 0.0, "\"spawn_point\":{\"team\":\"blue\"}");
            }
            break;
        case scene_template::TopDown:
            s.node(root).set_extensions(components("\"editor\":{\"camera\":\"orbit\",\"grid\":1,\"pitch\":55}"));
            brush(s, root, "ground", vec3{ 64.0, 1.0, 64.0 }, vec3{ 0.0, -1.0, 0.0 }, ground);
            brush(s, root, "rock 1", vec3{ 3.0, 1.5, 2.0 }, vec3{ 8.0, 0.0, -6.0 }, stone);
            brush(s, root, "rock 2", vec3{ 2.0, 1.0, 2.5 }, vec3{ -10.0, 0.0, 4.0 }, stone);
            marker(s, root, "player spawn", vec3{ 0.0, 0.0, 0.0 }, 0.0, "\"spawn_point\":{}");
            marker(s, root, "wolves", vec3{ 14.0, 0.0, 12.0 }, 0.0, "\"monster_spawn\":{\"monster\":\"wolf\",\"count\":3,\"radius\":5,\"respawn\":30}");
            marker(s, root, "bandits", vec3{ -16.0, 0.0, -14.0 }, 0.0, "\"monster_spawn\":{\"monster\":\"bandit\",\"count\":2,\"radius\":4,\"respawn\":60}");
            break;
        }
        sun(s, root);
        s.add_scene(aName, { root });
        return result;
    }
}
