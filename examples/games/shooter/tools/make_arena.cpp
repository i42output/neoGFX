/*
neogfx C++ App/Game Engine - Examples - Games - Shooter - arena generator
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

// Writes the shooter's team deathmatch arena (assets/arena.gltf) from code, until it is edited in Design Studio:
//
//   make_arena [<output .gltf or .glb>]
//
// Everything solid has a "collider" game component and the team bases have "spawn_point"s (see
// neogames::scene::level); the root node carries the "game_mode", the scene editor's settings ("editor": its fly camera and
// half metre grid) and the "sky" (assets/sky.hdr: midday; see neogames::scene::sky). Metres, y up; red's base is at -z, blue's at +z.

#include <cmath>
#include <iostream>
#include <map>
#include <numbers>
#include <string>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>
#include <game_scene/level.hpp>

namespace sg = neogfx::scene_graph;
using neogfx::vec3;
using neogfx::vec4;
using neogfx::scalar;

namespace
{
    // a quaternion (x, y, z, w) for a rotation of aAngle radians about a unit axis
    vec4 rotation(vec3 const& aAxis, scalar aAngle)
    {
        auto const s = std::sin(aAngle / 2.0);
        return vec4{ aAxis.x * s, aAxis.y * s, aAxis.z * s, std::cos(aAngle / 2.0) };
    }

    vec4 const Identity{ 0.0, 0.0, 0.0, 1.0 };
    vec3 const One{ 1.0, 1.0, 1.0 };

    class arena_builder
    {
    public:
        arena_builder(sg::scene_graph_3d& aGraph) : iGraph{ aGraph }
        {
            iRoot = iGraph.add_node("arena", vec3{}, Identity, One);
            iGraph.node(iRoot).set_extensions(neolib::string{
                R"({"NEOGFX_game":{"components":{"game_mode":{"mode":"team_deathmatch","teams":["red","blue"],"score_limit":50,"time_limit":600},"editor":{"camera":"fly","grid":0.5},"sky":{"hdr":"sky.hdr"}}}})" });
        }
    public:
        sg::index root() const
        {
            return iRoot;
        }
        // a solid box of the given size whose base centre is at aBase
        sg::index solid(std::string const& aName, vec3 const& aSize, vec3 const& aBase, neogfx::color const& aColor, scalar aYaw = 0.0)
        {
            auto const mesh = box_mesh(aSize, aColor);
            auto const n = iGraph.add_node(aName, vec3{ aBase.x, aBase.y + aSize.y / 2.0, aBase.z }, rotation(vec3{ 0.0, 1.0, 0.0 }, aYaw), One, iRoot, mesh);
            iGraph.node(n).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"collider":{}}}})" });
            return n;
        }
        // facing -z at yaw 0
        void spawn(std::string const& aTeam, int aNumber, vec3 const& aPosition, scalar aYaw)
        {
            auto const n = iGraph.add_node(aTeam + " spawn " + std::to_string(aNumber), aPosition, rotation(vec3{ 0.0, 1.0, 0.0 }, aYaw), One, iRoot);
            iGraph.node(n).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"spawn_point":{"team":")" + aTeam + R"("}}}})" });
        }
        void light(std::string const& aName, sg::light_type aType, vec3 const& aColor, scalar aIntensity, std::optional<scalar> const& aRange,
            vec3 const& aPosition, vec4 const& aRotation = Identity)
        {
            sg::light newLight{ aType, aColor, aIntensity, aRange };
            newLight.set_name(aName);
            auto const l = iGraph.add(newLight);
            auto const n = iGraph.add_node(aName, aPosition, aRotation, One, iRoot);
            iGraph.node(n).set_light(l);
        }
    private:
        // boxes of the same size and colour share a mesh
        sg::index box_mesh(vec3 const& aSize, neogfx::color const& aColor)
        {
            auto const key = std::to_string(aSize.x) + "," + std::to_string(aSize.y) + "," + std::to_string(aSize.z) + "," + aColor.to_hex_string();
            auto existing = iMeshes.find(key);
            if (existing != iMeshes.end())
                return existing->second;
            auto const mesh = iGraph.add_box(aSize, aColor, "box " + std::to_string(iMeshes.size()));
            iMeshes.emplace(key, mesh);
            return mesh;
        }
    private:
        sg::scene_graph_3d& iGraph;
        sg::index iRoot;
        std::map<std::string, sg::index> iMeshes;
    };
}

int main(int argc, char* argv[])
{
    std::string const output = argc > 1 ? argv[1] : "arena.gltf";
    try
    {
        auto model = std::make_shared<sg::scene_graph_3d>();
        arena_builder a{ *model };

        neogfx::color const sand{ 194, 178, 128 };
        neogfx::color const stone{ 128, 124, 118 };
        neogfx::color const darkStone{ 92, 88, 84 };
        neogfx::color const wood{ 133, 94, 66 };
        neogfx::color const red{ 150, 52, 44 };
        neogfx::color const blue{ 52, 78, 150 };

        scalar const Half = 24.0;       // the play area is 48 x 48
        scalar const WallHeight = 5.0;

        // ground and boundary
        a.solid("ground", vec3{ 2.0 * Half + 2.0, 1.0, 2.0 * Half + 2.0 }, vec3{ 0.0, -1.0, 0.0 }, sand);
        a.solid("north wall", vec3{ 2.0 * Half + 2.0, WallHeight, 1.0 }, vec3{ 0.0, 0.0, -Half - 0.5 }, darkStone);
        a.solid("south wall", vec3{ 2.0 * Half + 2.0, WallHeight, 1.0 }, vec3{ 0.0, 0.0, Half + 0.5 }, darkStone);
        a.solid("west wall", vec3{ 1.0, WallHeight, 2.0 * Half }, vec3{ -Half - 0.5, 0.0, 0.0 }, darkStone);
        a.solid("east wall", vec3{ 1.0, WallHeight, 2.0 * Half }, vec3{ Half + 0.5, 0.0, 0.0 }, darkStone);

        // the central tower, 3 m up, reached by stairs (0.3 m risers: within a player's step height) from east and west
        scalar const TowerHeight = 3.0;
        a.solid("tower", vec3{ 6.0, TowerHeight, 6.0 }, vec3{ 0.0, 0.0, 0.0 }, stone);
        for (int step = 1; step <= 10; ++step)
        {
            scalar const height = 0.3 * step;
            scalar const x = 3.0 + 0.45 * (10 - step) + 0.225;
            a.solid("east stair " + std::to_string(step), vec3{ 0.45, height, 2.0 }, vec3{ x, 0.0, 0.0 }, stone);
            a.solid("west stair " + std::to_string(step), vec3{ 0.45, height, 2.0 }, vec3{ -x, 0.0, 0.0 }, stone);
        }
        // a parapet on the tower's north and south edges (cover from either base)
        a.solid("tower parapet north", vec3{ 6.0, 1.0, 0.3 }, vec3{ 0.0, TowerHeight, -2.85 }, darkStone);
        a.solid("tower parapet south", vec3{ 6.0, 1.0, 0.3 }, vec3{ 0.0, TowerHeight, 2.85 }, darkStone);

        // the flanks: long walls with a gap in the middle
        for (scalar side : { -1.0, 1.0 })
        {
            auto const name = std::string{ side < 0.0 ? "west" : "east" };
            a.solid(name + " flank wall north", vec3{ 1.0, 2.5, 8.0 }, vec3{ side * 11.0, 0.0, -7.0 }, stone);
            a.solid(name + " flank wall south", vec3{ 1.0, 2.5, 8.0 }, vec3{ side * 11.0, 0.0, 7.0 }, stone);
            // low cover in the outer lanes
            a.solid(name + " lane cover", vec3{ 3.0, 1.1, 1.0 }, vec3{ side * 18.0, 0.0, 0.0 }, darkStone);
        }

        // crates, symmetric about the centre
        struct crate { scalar x; scalar z; scalar size; scalar yaw; };
        crate const crates[] =
        {
            { 5.8, -9.0, 1.2, 0.1 }, { 7.1, -9.3, 1.2, -0.1 },
            { -5.0, -13.0, 1.5, 0.4 }, { 16.0, -12.0, 1.2, 0.0 }, { -16.5, -8.0, 1.2, 0.3 },
            { 3.0, -16.0, 1.2, -0.3 }
        };
        int crateNumber = 0;
        for (auto const& c : crates)
            for (scalar mirror : { 1.0, -1.0 })
                a.solid("crate " + std::to_string(++crateNumber), vec3{ c.size, c.size, c.size }, vec3{ c.x * mirror, 0.0, c.z * mirror }, wood, c.yaw);
        // a crate stacked on the first pair of each group
        a.solid("crate " + std::to_string(++crateNumber), vec3{ 1.2, 1.2, 1.2 }, vec3{ 6.45, 1.2, -9.15 }, wood, 0.5);
        a.solid("crate " + std::to_string(++crateNumber), vec3{ 1.2, 1.2, 1.2 }, vec3{ -6.45, 1.2, 9.15 }, wood, 0.5);

        // the team bases: a shelter at the back with a low wall in front, and four spawns facing the other base
        for (scalar side : { -1.0, 1.0 })
        {
            bool const isRed = side < 0.0;
            auto const team = std::string{ isRed ? "red" : "blue" };
            auto const& color = isRed ? red : blue;
            scalar const z = side * 19.0;
            a.solid(team + " base roof", vec3{ 14.0, 0.4, 5.0 }, vec3{ 0.0, 3.2, side * 21.5 }, color);
            a.solid(team + " base pillar west", vec3{ 0.6, 3.2, 0.6 }, vec3{ -6.7, 0.0, side * 19.3 }, darkStone);
            a.solid(team + " base pillar east", vec3{ 0.6, 3.2, 0.6 }, vec3{ 6.7, 0.0, side * 19.3 }, darkStone);
            a.solid(team + " base wall west", vec3{ 4.0, 1.2, 0.6 }, vec3{ -5.0, 0.0, z + side * -2.5 }, color);
            a.solid(team + " base wall east", vec3{ 4.0, 1.2, 0.6 }, vec3{ 5.0, 0.0, z + side * -2.5 }, color);
            // red faces +z (yaw pi), blue faces -z (yaw 0)
            scalar const yaw = isRed ? std::numbers::pi : 0.0;
            int number = 0;
            for (scalar x : { -6.0, -2.0, 2.0, 6.0 })
                a.spawn(team, ++number, vec3{ x, 0.0, side * 21.5 }, yaw);
            a.light(team + " base light", sg::light_type::Point,
                isRed ? vec3{ 1.0, 0.45, 0.35 } : vec3{ 0.4, 0.55, 1.0 }, 60.0, 16.0, vec3{ 0.0, 2.8, side * 20.5 });
        }

        // the sun: where the sky's is (53 degrees up); a directional light shines along its node's -z, so the node's +z points at it.
        // (Where a directional light is doesn't matter, but in the editor it is seen there: 40 m from the arena's middle, towards
        // the sun.)
        vec3 const towardsSun = vec3{ -0.399, 0.799, 0.450 }.normalized();
        a.light("sun", sg::light_type::Directional, vec3{ 1.0, 1.0, 1.0 }, 2.8, std::nullopt, towardsSun * 40.0,
            sg::scene_graph_3d::look_at(vec3{}, -towardsSun));
        a.light("tower beacon", sg::light_type::Point, vec3{ 1.0, 0.8, 0.5 }, 40.0, 12.0, vec3{ 0.0, TowerHeight + 2.0, 0.0 });

        model->add_scene("arena", { a.root() });
        neogfx::file::gltf::write(*model, output);

        // check it loads as a level
        neogames::scene::level level{ output };
        for (auto const& warning : level.warnings())
            std::cerr << "warning: " << warning << std::endl;
        auto const& bounds = level.bounds();
        std::cout << output << ": " << level.solids().size() << " solids, "
            << level.spawn_points("red").size() << " red and " << level.spawn_points("blue").size() << " blue spawn points, bounds ("
            << bounds.min.x << ", " << bounds.min.y << ", " << bounds.min.z << ")-(" << bounds.max.x << ", " << bounds.max.y << ", " << bounds.max.z << ")" << std::endl;
        for (auto const& s : level.spawn_points())
        {
            vec3 const body{ 0.4, 1.8, 0.4 };
            neogames::scene::box const b{ vec3{ s.position.x - body.x, s.position.y, s.position.z - body.z },
                vec3{ s.position.x + body.x, s.position.y + body.y, s.position.z + body.z }, {} };
            if (!level.clear(b))
            {
                std::cerr << "error: a " << s.team << " spawn point is blocked" << std::endl;
                return EXIT_FAILURE;
            }
        }
        return EXIT_SUCCESS;
    }
    catch (std::exception const& e)
    {
        std::cerr << "make_arena: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
}
