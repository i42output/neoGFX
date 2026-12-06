/*
neogfx C++ App/Game Engine - Examples - Games - Fantasy MMO - zone generator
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

// Writes the fantasy MMO's zone (assets/zone.gltf) from code; it is then edited in Design Studio (the fantasy_mmo project):
//
//   fantasy_mmo_make_zone [<output .gltf or .glb>]
//
// A 96 m square zone seen from above (a "3D top-down game"): a walled town (a safe zone: no PvP), a road east to a lake, a forest to
// the north east, ruins to the north west and a meadow to the south east. Game components (see neogames::scene::level and
// neogfx/game/scene_components.hpp):
//
//   collider         on everything solid (walls, houses, tree trunks, rocks) and on the lake (an invisible box: it can't be walked on)
//   spawn_point      where players appear (in the town)
//   monster_spawn    { "monster", "count", "radius", "respawn" (seconds), "level" }: where monsters live
//   safe_zone        { "extents": [x, y, z] }: a box (centred on its node) where players can't fight each other
//   zone             on the root: the zone's name and rules ("pvp": "outside_safe_zones")
//   editor           on the root: the scene editor's camera and grid
//   sky              on the root: the sky (assets/sky.hdr: morning; see neogames::scene::sky), the sun shining from where its sun is
//
// Brushes are scaled unit boxes, one mesh per colour (as the scene editor makes them). Metres, y up; north is -z.

#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <numbers>
#include <string>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>
#include <neogfx/game/scene_components.hpp>
#include <game_scene/level.hpp>

namespace sg = neogfx::scene_graph;
using neogfx::vec3;
using neogfx::vec4;
using neogfx::scalar;

namespace
{
    vec4 const Identity{ 0.0, 0.0, 0.0, 1.0 };

    vec4 yaw(scalar aAngle)
    {
        return sg::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, aAngle);
    }

    // (deterministic: the zone is the same each time it is made)
    class lcg
    {
    public:
        explicit lcg(std::uint32_t aSeed) : iState{ aSeed } {}
        scalar next(scalar aMin, scalar aMax)
        {
            iState = iState * 1664525u + 1013904223u;
            return aMin + (aMax - aMin) * (static_cast<scalar>(iState >> 8) / static_cast<scalar>(1u << 24));
        }
    private:
        std::uint32_t iState;
    };

    class zone_builder
    {
    public:
        explicit zone_builder(sg::scene_graph_3d& aGraph, std::string const& aName, std::string const& aComponents) : iGraph{ aGraph }
        {
            iRoot = iGraph.add_node(aName, vec3{});
            set_components(iRoot, aComponents);
        }
    public:
        sg::index root() const
        {
            return iRoot;
        }
        // a group of nodes (e.g. the town), at aPosition
        sg::index group(std::string const& aName, vec3 const& aPosition, sg::index aParent = sg::invalid_index)
        {
            return iGraph.add_node(aName, aPosition, Identity, vec3{ 1.0, 1.0, 1.0 }, parent(aParent));
        }
        // a box of aSize whose base is centred on aBase (relative to aParent), solid unless aSolid is false
        sg::index brush(std::string const& aName, vec3 const& aSize, vec3 const& aBase, neogfx::color const& aColor, scalar aYaw = 0.0,
            sg::index aParent = sg::invalid_index, bool aSolid = true)
        {
            auto const n = iGraph.add_node(aName, vec3{ aBase.x, aBase.y + aSize.y / 2.0, aBase.z }, yaw(aYaw), aSize, parent(aParent), mesh(aColor));
            if (aSolid)
                set_components(n, "\"collider\":{}");
            return n;
        }
        // a node with only components (e.g. a spawn point), facing aYaw (0: -z, north)
        sg::index marker(std::string const& aName, vec3 const& aPosition, std::string const& aComponents, scalar aYaw = 0.0, sg::index aParent = sg::invalid_index)
        {
            auto const n = iGraph.add_node(aName, aPosition, yaw(aYaw), vec3{ 1.0, 1.0, 1.0 }, parent(aParent));
            set_components(n, aComponents);
            return n;
        }
        void light(std::string const& aName, sg::light_type aType, vec3 const& aColor, scalar aIntensity, std::optional<scalar> const& aRange,
            vec3 const& aPosition, vec4 const& aRotation = Identity, sg::index aParent = sg::invalid_index)
        {
            sg::light newLight{ aType, aColor, aIntensity, aRange };
            newLight.set_name(aName);
            auto const l = iGraph.add(newLight);
            auto const n = iGraph.add_node(aName, aPosition, aRotation, vec3{ 1.0, 1.0, 1.0 }, parent(aParent));
            iGraph.node(n).set_light(l);
        }
    private:
        sg::index parent(sg::index aParent) const
        {
            return aParent != sg::invalid_index ? aParent : iRoot;
        }
        void set_components(sg::index aNode, std::string const& aComponents)
        {
            iGraph.node(aNode).set_extensions(neolib::string{ "{\"NEOGFX_game\":{\"components\":{" + aComponents + "}}}" });
        }
        sg::index mesh(neogfx::color const& aColor)
        {
            auto const name = "brush " + aColor.to_hex_string();
            auto existing = iMeshes.find(name);
            if (existing != iMeshes.end())
                return existing->second;
            auto const m = iGraph.add_box(vec3{ 1.0, 1.0, 1.0 }, aColor, name);
            iMeshes.emplace(name, m);
            return m;
        }
    private:
        sg::scene_graph_3d& iGraph;
        sg::index iRoot;
        std::map<std::string, sg::index> iMeshes;
    };
}

int main(int argc, char* argv[])
{
    std::string const output = argc > 1 ? argv[1] : "zone.gltf";
    try
    {
        auto model = std::make_shared<sg::scene_graph_3d>();
        zone_builder z{ *model, "Greywater Vale",
            "\"zone\":{\"name\":\"Greywater Vale\",\"pvp\":\"outside_safe_zones\",\"level_range\":[1,8]},"
            "\"editor\":{\"camera\":\"orbit\",\"grid\":1,\"pitch\":55},"
            "\"sky\":{\"hdr\":\"sky.hdr\"}" };

        neogfx::color const grass{ 104, 128, 76 };
        neogfx::color const dirt{ 138, 112, 80 };
        neogfx::color const cliff{ 96, 92, 88 };
        neogfx::color const stone{ 140, 136, 128 };
        neogfx::color const oldStone{ 110, 112, 104 };
        neogfx::color const timber{ 120, 84, 56 };
        neogfx::color const roof{ 150, 64, 48 };
        neogfx::color const trunk{ 92, 66, 44 };
        neogfx::color const leaves{ 52, 96, 50 };
        neogfx::color const water{ 60, 110, 160 };

        scalar const Half = 48.0;

        // the ground and the cliffs around the zone
        z.brush("ground", vec3{ 2.0 * Half + 4.0, 1.0, 2.0 * Half + 4.0 }, vec3{ 0.0, -1.0, 0.0 }, grass);
        z.brush("cliff north", vec3{ 2.0 * Half + 4.0, 4.0, 2.0 }, vec3{ 0.0, 0.0, -Half - 1.0 }, cliff);
        z.brush("cliff south", vec3{ 2.0 * Half + 4.0, 4.0, 2.0 }, vec3{ 0.0, 0.0, Half + 1.0 }, cliff);
        z.brush("cliff west", vec3{ 2.0, 4.0, 2.0 * Half }, vec3{ -Half - 1.0, 0.0, 0.0 }, cliff);
        z.brush("cliff east", vec3{ 2.0, 4.0, 2.0 * Half }, vec3{ Half + 1.0, 0.0, 0.0 }, cliff);

        // the town (south west): a palisade with gates north and east, houses, a well, the players' spawn points; a safe zone
        {
            vec3 const centre{ -24.0, 0.0, 24.0 };
            auto const town = z.group("town", centre);
            scalar const half = 12.0;
            scalar const gate = 2.0;   // half the gates' width
            scalar const height = 2.5;
            // (west and south walls whole; north and east with a gate in the middle)
            z.brush("palisade west", vec3{ 0.6, height, 2.0 * half }, vec3{ -half, 0.0, 0.0 }, timber, 0.0, town);
            z.brush("palisade south", vec3{ 2.0 * half, height, 0.6 }, vec3{ 0.0, 0.0, half }, timber, 0.0, town);
            z.brush("palisade north west", vec3{ half - gate, height, 0.6 }, vec3{ -(half + gate) / 2.0, 0.0, -half }, timber, 0.0, town);
            z.brush("palisade north east", vec3{ half - gate, height, 0.6 }, vec3{ (half + gate) / 2.0, 0.0, -half }, timber, 0.0, town);
            z.brush("palisade east north", vec3{ 0.6, height, half - gate }, vec3{ half, 0.0, -(half + gate) / 2.0 }, timber, 0.0, town);
            z.brush("palisade east south", vec3{ 0.6, height, half - gate }, vec3{ half, 0.0, (half + gate) / 2.0 }, timber, 0.0, town);
            // houses (walls and a roof each)
            struct house { std::string name; scalar x; scalar z; scalar w; scalar d; };
            house const houses[] = { { "inn", -6.0, 6.0, 6.0, 4.5 }, { "smithy", 6.0, 6.5, 4.5, 4.0 }, { "chapel", -6.5, -6.0, 4.0, 6.0 }, { "store", 6.0, -6.0, 5.0, 4.0 } };
            for (auto const& h : houses)
            {
                z.brush(h.name, vec3{ h.w, 2.6, h.d }, vec3{ h.x, 0.0, h.z }, stone, 0.0, town);
                z.brush(h.name + " roof", vec3{ h.w + 0.6, 0.8, h.d + 0.6 }, vec3{ h.x, 2.6, h.z }, roof, 0.0, town);
            }
            z.brush("well", vec3{ 1.6, 0.8, 1.6 }, vec3{ 0.0, 0.0, 0.0 }, stone, 0.0, town);
            // the players' spawn points around the well, facing out
            for (int i = 0; i < 4; ++i)
            {
                scalar const angle = i * std::numbers::pi / 2.0 + std::numbers::pi / 4.0;
                z.marker("player spawn " + std::to_string(i + 1), vec3{ std::sin(angle) * 3.0, 0.0, std::cos(angle) * 3.0 },
                    "\"spawn_point\":{}", angle + std::numbers::pi, town);
            }
            z.marker("town safe zone", vec3{ 0.0, 3.0, 0.0 }, "\"safe_zone\":{\"extents\":[24,6,24]}", 0.0, town);
            // torches at the gates
            z.light("north gate torch", sg::light_type::Point, vec3{ 1.0, 0.65, 0.35 }, 25.0, 9.0, vec3{ 0.0, 2.8, -half - 0.8 }, Identity, town);
            z.light("east gate torch", sg::light_type::Point, vec3{ 1.0, 0.65, 0.35 }, 25.0, 9.0, vec3{ half + 0.8, 2.8, 0.0 }, Identity, town);
        }

        // the road: from the east gate to the lake, and from the north gate towards the ruins (not solid)
        z.brush("east road", vec3{ 30.0, 0.02, 3.0 }, vec3{ 3.0, 0.0, 24.0 }, dirt, 0.0, sg::invalid_index, false);
        z.brush("north road", vec3{ 3.0, 0.02, 30.0 }, vec3{ -24.0, 0.0, -3.0 }, dirt, 0.0, sg::invalid_index, false);

        // the lake (east): its water isn't solid, an invisible box keeps players out of it; bandits by it
        {
            vec3 const centre{ 26.0, 0.0, 22.0 };
            auto const lake = z.group("lake", centre);
            z.brush("water", vec3{ 16.0, 0.03, 12.0 }, vec3{ 0.0, 0.0, 0.0 }, water, 0.0, lake, false);
            z.marker("lake shore", vec3{ 0.0, 1.0, 0.0 }, "\"collider\":{\"extents\":[16,2,12]}", 0.0, lake);
            z.brush("rock 1", vec3{ 2.0, 1.2, 1.6 }, vec3{ -9.5, 0.0, -5.0 }, cliff, 0.4, lake);
            z.brush("rock 2", vec3{ 1.4, 0.8, 1.4 }, vec3{ 9.2, 0.0, 4.0 }, cliff, 0.9, lake);
            z.marker("bandit camp", vec3{ 0.0, 0.0, -10.0 }, "\"monster_spawn\":{\"monster\":\"bandit\",\"count\":3,\"radius\":4,\"respawn\":60,\"level\":4}", 0.0, lake);
        }

        // the forest (north east): trees (a solid trunk and its leaves), wolves in it
        {
            auto const forest = z.group("forest", vec3{ 24.0, 0.0, -24.0 });
            lcg r{ 1234u };
            std::vector<std::pair<scalar, scalar>> placed;
            int number = 0;
            for (int attempt = 0; attempt < 400 && number < 36; ++attempt)
            {
                scalar const x = r.next(-18.0, 18.0);
                scalar const zPos = r.next(-18.0, 18.0);
                bool tooClose = std::hypot(x, zPos) < 4.0; // (a clearing in the middle)
                for (auto const& p : placed)
                    tooClose = tooClose || std::hypot(p.first - x, p.second - zPos) < 3.5;
                if (tooClose)
                    continue;
                placed.emplace_back(x, zPos);
                auto const name = "tree " + std::to_string(++number);
                auto const tree = z.group(name, vec3{ x, 0.0, zPos }, forest);
                scalar const height = r.next(2.6, 3.6);
                z.brush(name + " trunk", vec3{ 0.6, height, 0.6 }, vec3{}, trunk, 0.0, tree);
                scalar const crown = r.next(2.6, 3.6);
                z.brush(name + " leaves", vec3{ crown, crown * 0.9, crown }, vec3{ 0.0, height - 0.4, 0.0 }, leaves, r.next(0.0, 1.5), tree, false);
            }
            z.marker("wolf den", vec3{ 0.0, 0.0, 0.0 }, "\"monster_spawn\":{\"monster\":\"wolf\",\"count\":4,\"radius\":6,\"respawn\":30,\"level\":2}", 0.0, forest);
            z.marker("old wolf", vec3{ 12.0, 0.0, -12.0 }, "\"monster_spawn\":{\"monster\":\"dire_wolf\",\"count\":1,\"radius\":3,\"respawn\":180,\"level\":5}", 0.0, forest);
        }

        // the ruins (north west): broken walls and pillars, skeletons, an eerie light
        {
            auto const ruins = z.group("ruins", vec3{ -24.0, 0.0, -26.0 });
            z.brush("ruin wall north", vec3{ 14.0, 2.4, 1.0 }, vec3{ 0.0, 0.0, -7.0 }, oldStone, 0.0, ruins);
            z.brush("ruin wall west", vec3{ 1.0, 1.8, 9.0 }, vec3{ -7.0, 0.0, -2.0 }, oldStone, 0.0, ruins);
            z.brush("ruin wall east broken", vec3{ 1.0, 1.0, 5.0 }, vec3{ 7.0, 0.0, -4.5 }, oldStone, 0.0, ruins);
            z.brush("ruin wall south broken", vec3{ 5.0, 0.8, 1.0 }, vec3{ -4.5, 0.0, 7.0 }, oldStone, 0.0, ruins);
            for (int i = 0; i < 4; ++i)
            {
                scalar const x = i < 2 ? -3.0 : 3.0;
                scalar const zPos = (i % 2 == 0) ? -3.0 : 3.0;
                z.brush("pillar " + std::to_string(i + 1), vec3{ 0.9, i == 2 ? 1.2 : 3.2, 0.9 }, vec3{ x, 0.0, zPos }, stone, 0.0, ruins);
            }
            z.brush("altar", vec3{ 2.0, 0.9, 1.2 }, vec3{ 0.0, 0.0, -4.5 }, stone, 0.0, ruins);
            z.marker("crypt", vec3{ 0.0, 0.0, 0.0 }, "\"monster_spawn\":{\"monster\":\"skeleton\",\"count\":5,\"radius\":5,\"respawn\":45,\"level\":6}", 0.0, ruins);
            z.marker("crypt lord", vec3{ 0.0, 0.0, -5.5 }, "\"monster_spawn\":{\"monster\":\"skeleton_lord\",\"count\":1,\"radius\":1,\"respawn\":300,\"level\":8}", 0.0, ruins);
            z.light("altar glow", sg::light_type::Point, vec3{ 0.6, 0.4, 1.0 }, 30.0, 10.0, vec3{ 0.0, 1.6, -4.5 }, Identity, ruins);
        }

        // the meadow (south east): boulders and boars
        {
            auto const meadow = z.group("meadow", vec3{ 22.0, 0.0, -2.0 });
            z.brush("boulder 1", vec3{ 2.5, 1.6, 2.0 }, vec3{ -4.0, 0.0, 3.0 }, cliff, 0.3, meadow);
            z.brush("boulder 2", vec3{ 1.6, 1.0, 1.8 }, vec3{ 5.0, 0.0, -2.0 }, cliff, 1.1, meadow);
            z.marker("boar field", vec3{ 0.0, 0.0, 0.0 }, "\"monster_spawn\":{\"monster\":\"boar\",\"count\":4,\"radius\":7,\"respawn\":30,\"level\":1}", 0.0, meadow);
        }

        // the sun: low in the morning sky (where the sky's is: 15 degrees up), its light warm; a directional light shines along its
        // node's -z, so the node's +z points at it
        vec3 const towardsSun = vec3{ 0.823, 0.259, 0.506 }.normalized();
        z.light("sun", sg::light_type::Directional, vec3{ 1.0, 0.853, 0.573 }, 2.25, std::nullopt, vec3{ 0.0, 40.0, 0.0 },
            sg::scene_graph_3d::look_at(vec3{}, -towardsSun));

        model->add_scene("Greywater Vale", { z.root() });
        neogfx::file::gltf::write(*model, output);

        // check it loads as a level: the players' spawn points are clear, each in the safe zone
        neogames::scene::level level{ output };
        for (auto const& warning : level.warnings())
            std::cerr << "warning: " << warning << std::endl;
        auto const monsters = neogfx::game::nodes_with_scene_component(level.model(), "monster_spawn");
        std::cout << output << ": " << level.solids().size() << " solids, " << level.spawn_points().size() << " player spawn points, "
            << monsters.size() << " monster spawns" << std::endl;
        for (auto const& s : level.spawn_points())
        {
            neogames::scene::box const body{ s.position - vec3{ 0.4, 0.0, 0.4 }, s.position + vec3{ 0.4, 1.8, 0.4 }, {} };
            if (!level.clear(body))
            {
                std::cerr << "error: a player spawn point is blocked" << std::endl;
                return EXIT_FAILURE;
            }
        }
        return EXIT_SUCCESS;
    }
    catch (std::exception const& e)
    {
        std::cerr << "fantasy_mmo_make_zone: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
}
