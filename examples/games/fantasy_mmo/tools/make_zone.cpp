/*
neogfx C++ App/Game Engine - Examples - Games - Fantasy MMO - world (zones) generator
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

// Writes the fantasy MMO's world (assets/zone.gltf) from code; it is then edited in Design Studio (the fantasy_mmo project):
//
//   fantasy_mmo_make_zone [<output .gltf or .glb>]
//
// The world is seen from above (a "3D top-down game") and is made of zones side by side, each a root node of the scene (its contents
// placed relative to it, so a zone moves as one) with a zone component; a road through a pass in the cliffs joins them:
//
//   Greywater Vale   (levels 1 to 8; centred on the origin) a walled town (a safe zone: no PvP; where heroes start), a road east to
//                    a lake, a forest to the north east, ruins to the north west, a meadow to the south east and the pass east
//   Ashen Barrows    (levels 6 to 10; to the east) a camp (a safe zone, with spawn points: heroes who die in the zone come back
//                    there), a dead wood, a ruined watchtower, a field of barrows, standing stones and the Barrow King's great barrow
//
// Game components (see neogames::scene::level and neogfx/game/scene_components.hpp):
//
//   collider         on everything solid (walls, houses, tree trunks, rocks) and on the lake (an invisible box: it can't be walked on)
//   spawn_point      where players appear
//   monster_spawn    { "monster", "count", "radius", "respawn" (seconds), "level" }: where monsters live
//   safe_zone        { "extents": [x, y, z] }: a box (centred on its node) where players can't fight each other
//   zone             on each zone's root: its name, its rules ("pvp": "outside_safe_zones"), its levels and its extents (a box 
//                    centred on the root: where it is)
//   editor           on the first zone's root: the scene editor's camera and grid
//   sky              on the first zone's root: the world's sky (assets/sky.hdr: morning; see neogames::scene::sky), the sun (also 
//                    the first zone's) shining from where its sun is
//
// Brushes are scaled unit boxes, one mesh per colour (as the scene editor makes them), shared by the zones. Metres, y up; north is -z.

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

    // the meshes of the brushes (a box for each colour), shared by the zones
    using brush_meshes = std::map<std::string, sg::index>;

    class zone_builder
    {
    public:
        zone_builder(sg::scene_graph_3d& aGraph, brush_meshes& aMeshes, std::string const& aName, vec3 const& aPosition, std::string const& aComponents) :
            iGraph{ aGraph }, iMeshes{ aMeshes }
        {
            iRoot = iGraph.add_node(aName, aPosition);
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
        brush_meshes& iMeshes;
        sg::index iRoot;
    };
}

int main(int argc, char* argv[])
{
    std::string const output = argc > 1 ? argv[1] : "zone.gltf";
    try
    {
        auto model = std::make_shared<sg::scene_graph_3d>();
        brush_meshes meshes;
        zone_builder z{ *model, meshes, "Greywater Vale", vec3{},
            "\"zone\":{\"name\":\"Greywater Vale\",\"pvp\":\"outside_safe_zones\",\"level_range\":[1,8],\"extents\":[100,40,104]},"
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

        // the ground and the cliffs around the zone; the east cliff has a pass (z 3 to 9) into the Ashen Barrows
        scalar const PassNorth = 3.0;
        scalar const PassSouth = 9.0;
        z.brush("ground", vec3{ 2.0 * Half + 4.0, 1.0, 2.0 * Half + 4.0 }, vec3{ 0.0, -1.0, 0.0 }, grass);
        z.brush("cliff north", vec3{ 2.0 * Half + 4.0, 4.0, 2.0 }, vec3{ 0.0, 0.0, -Half - 1.0 }, cliff);
        z.brush("cliff south", vec3{ 2.0 * Half + 4.0, 4.0, 2.0 }, vec3{ 0.0, 0.0, Half + 1.0 }, cliff);
        z.brush("cliff west", vec3{ 2.0, 4.0, 2.0 * Half }, vec3{ -Half - 1.0, 0.0, 0.0 }, cliff);
        z.brush("cliff east north", vec3{ 2.0, 4.0, PassNorth + Half }, vec3{ Half + 1.0, 0.0, (PassNorth - Half) / 2.0 }, cliff);
        z.brush("cliff east south", vec3{ 2.0, 4.0, Half - PassSouth }, vec3{ Half + 1.0, 0.0, (PassSouth + Half) / 2.0 }, cliff);
        z.brush("pass road", vec3{ 20.0, 0.02, 3.0 }, vec3{ Half - 8.0, 0.0, (PassNorth + PassSouth) / 2.0 }, dirt, 0.0, sg::invalid_index, false);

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
        // node's -z, so the node's +z points at it. (Where a directional light is doesn't matter, but in the editor it is seen
        // there: in the sky, 80 m from the middle of the world (both zones), towards the sun.)
        vec3 const towardsSun = vec3{ 0.823, 0.259, 0.506 }.normalized();
        z.light("sun", sg::light_type::Directional, vec3{ 1.0, 0.853, 0.573 }, 2.25, std::nullopt, vec3{ Half + 1.0, 0.0, 0.0 } + towardsSun * 80.0,
            sg::scene_graph_3d::look_at(vec3{}, -towardsSun));

        // the Ashen Barrows: east of Greywater Vale (its ground from the vale's edge (x 50) to its east cliff), through the pass
        vec3 const barrowsAt{ 2.0 * Half + 2.0, 0.0, 0.0 };
        zone_builder b{ *model, meshes, "Ashen Barrows", barrowsAt,
            "\"zone\":{\"name\":\"Ashen Barrows\",\"pvp\":\"outside_safe_zones\",\"level_range\":[6,10],\"extents\":[100,40,104]}" };
        {
            neogfx::color const ash{ 92, 96, 78 };
            neogfx::color const barrowEarth{ 80, 88, 66 };
            neogfx::color const deadWood{ 70, 62, 56 };
            neogfx::color const canvas{ 176, 164, 132 };
            neogfx::color const darkStone{ 88, 86, 92 };

            // the ground and the cliffs (north, south and east: the west is the vale's, with the pass)
            b.brush("ground", vec3{ 2.0 * Half, 1.0, 2.0 * Half + 4.0 }, vec3{ 0.0, -1.0, 0.0 }, ash);
            b.brush("cliff north", vec3{ 2.0 * Half + 2.0, 4.0, 2.0 }, vec3{ 1.0, 0.0, -Half - 1.0 }, cliff);
            b.brush("cliff south", vec3{ 2.0 * Half + 2.0, 4.0, 2.0 }, vec3{ 1.0, 0.0, Half + 1.0 }, cliff);
            b.brush("cliff east", vec3{ 2.0, 4.0, 2.0 * Half }, vec3{ Half + 1.0, 0.0, 0.0 }, cliff);
            scalar const roadZ = (PassNorth + PassSouth) / 2.0;
            b.brush("west road", vec3{ 40.0, 0.02, 3.0 }, vec3{ -Half + 20.0, 0.0, roadZ }, dirt, 0.0, sg::invalid_index, false);

            // Barrowgate Camp (south of the road, by the pass): a stockade open to the north, tents and a fire; a safe zone where heroes
            // who die in the zone come back
            {
                auto const camp = b.group("Barrowgate Camp", vec3{ -32.0, 0.0, 17.0 });
                scalar const half = 7.0;
                scalar const gate = 2.0;
                scalar const height = 2.2;
                b.brush("stockade west", vec3{ 0.6, height, 2.0 * half }, vec3{ -half, 0.0, 0.0 }, timber, 0.0, camp);
                b.brush("stockade east", vec3{ 0.6, height, 2.0 * half }, vec3{ half, 0.0, 0.0 }, timber, 0.0, camp);
                b.brush("stockade south", vec3{ 2.0 * half, height, 0.6 }, vec3{ 0.0, 0.0, half }, timber, 0.0, camp);
                b.brush("stockade north west", vec3{ half - gate, height, 0.6 }, vec3{ -(half + gate) / 2.0, 0.0, -half }, timber, 0.0, camp);
                b.brush("stockade north east", vec3{ half - gate, height, 0.6 }, vec3{ (half + gate) / 2.0, 0.0, -half }, timber, 0.0, camp);
                b.brush("tent 1", vec3{ 3.0, 1.8, 2.2 }, vec3{ -3.5, 0.0, 3.5 }, canvas, 0.0, camp);
                b.brush("tent 2", vec3{ 3.0, 1.8, 2.2 }, vec3{ 3.5, 0.0, 3.5 }, canvas, 0.0, camp);
                b.brush("fire", vec3{ 1.0, 0.3, 1.0 }, vec3{ 0.0, 0.0, -1.0 }, stone, 0.0, camp);
                b.light("camp fire", sg::light_type::Point, vec3{ 1.0, 0.55, 0.25 }, 30.0, 10.0, vec3{ 0.0, 1.2, -1.0 }, Identity, camp);
                b.marker("camp spawn 1", vec3{ -2.0, 0.0, -2.5 }, "\"spawn_point\":{}", std::numbers::pi / 4.0, camp);
                b.marker("camp spawn 2", vec3{ 2.0, 0.0, -2.5 }, "\"spawn_point\":{}", -std::numbers::pi / 4.0, camp);
                b.marker("camp safe zone", vec3{ 0.0, 3.0, 0.0 }, "\"safe_zone\":{\"extents\":[14,6,14]}", 0.0, camp);
            }

            // the dead wood (north west): bare trunks; dire wolves in it
            {
                auto const wood = b.group("dead wood", vec3{ -20.0, 0.0, -26.0 });
                lcg r{ 4321u };
                std::vector<std::pair<scalar, scalar>> placed;
                int number = 0;
                for (int attempt = 0; attempt < 400 && number < 24; ++attempt)
                {
                    scalar const x = r.next(-16.0, 16.0);
                    scalar const zPos = r.next(-16.0, 16.0);
                    bool tooClose = std::hypot(x, zPos) < 5.0;
                    for (auto const& p : placed)
                        tooClose = tooClose || std::hypot(p.first - x, p.second - zPos) < 3.5;
                    if (tooClose)
                        continue;
                    placed.emplace_back(x, zPos);
                    auto const name = "dead tree " + std::to_string(++number);
                    auto const tree = b.group(name, vec3{ x, 0.0, zPos }, wood);
                    scalar const height = r.next(3.0, 4.5);
                    b.brush(name + " trunk", vec3{ 0.5, height, 0.5 }, vec3{}, deadWood, r.next(0.0, 1.5), tree);
                    b.brush(name + " branch", vec3{ 1.8, 0.25, 0.25 }, vec3{ 0.5, height * 0.7, 0.0 }, deadWood, r.next(0.0, 3.0), tree, false);
                }
                b.marker("wolf pack", vec3{ 0.0, 0.0, 0.0 }, "\"monster_spawn\":{\"monster\":\"dire_wolf\",\"count\":3,\"radius\":6,\"respawn\":90,\"level\":7}", 0.0, wood);
            }

            // the ruined watchtower (south): bandits
            {
                auto const tower = b.group("ruined watchtower", vec3{ 8.0, 0.0, 30.0 });
                b.brush("tower wall north", vec3{ 8.0, 3.0, 0.8 }, vec3{ 0.0, 0.0, -4.0 }, darkStone, 0.0, tower);
                b.brush("tower wall west", vec3{ 0.8, 2.2, 8.0 }, vec3{ -4.0, 0.0, 0.0 }, darkStone, 0.0, tower);
                b.brush("tower wall east broken", vec3{ 0.8, 1.2, 4.0 }, vec3{ 4.0, 0.0, -2.0 }, darkStone, 0.0, tower);
                b.brush("tower stair", vec3{ 1.6, 3.6, 1.6 }, vec3{ -2.5, 0.0, -2.5 }, darkStone, 0.0, tower);
                b.marker("bandit hideout", vec3{ 1.0, 0.0, 1.5 }, "\"monster_spawn\":{\"monster\":\"bandit\",\"count\":4,\"radius\":5,\"respawn\":60,\"level\":8}", 0.0, tower);
            }

            // the barrows (north east): grassy mounds; skeletons among them
            {
                auto const barrows = b.group("barrows", vec3{ 16.0, 0.0, -18.0 });
                struct mound { scalar x; scalar z; scalar size; };
                mound const mounds[] = { { -8.0, -6.0, 5.0 }, { 4.0, -9.0, 6.0 }, { 10.0, 2.0, 4.5 }, { -6.0, 8.0, 5.5 }, { 3.0, 9.0, 4.0 } };
                int number = 0;
                for (auto const& m : mounds)
                {
                    auto const name = "barrow " + std::to_string(++number);
                    auto const barrow = b.group(name, vec3{ m.x, 0.0, m.z }, barrows);
                    b.brush(name + " base", vec3{ m.size, 1.0, m.size }, vec3{}, barrowEarth, 0.0, barrow);
                    b.brush(name + " top", vec3{ m.size * 0.6, 0.8, m.size * 0.6 }, vec3{ 0.0, 1.0, 0.0 }, barrowEarth, 0.0, barrow);
                }
                b.marker("restless dead", vec3{ 0.0, 0.0, 0.0 }, "\"monster_spawn\":{\"monster\":\"skeleton\",\"count\":5,\"radius\":8,\"respawn\":45,\"level\":9}", 0.0, barrows);
            }

            // the standing stones (in the middle): a ring of stones and a pale light
            {
                auto const stones = b.group("standing stones", vec3{ 0.0, 0.0, 0.0 });
                for (int i = 0; i < 7; ++i)
                {
                    scalar const angle = i * 2.0 * std::numbers::pi / 7.0;
                    b.brush("stone " + std::to_string(i + 1), vec3{ 0.9, i % 3 == 1 ? 1.4 : 2.6, 0.6 }, vec3{ std::sin(angle) * 6.0, 0.0, std::cos(angle) * 6.0 },
                        darkStone, angle, stones);
                }
                b.light("stone light", sg::light_type::Point, vec3{ 0.55, 0.85, 1.0 }, 20.0, 9.0, vec3{ 0.0, 1.5, 0.0 }, Identity, stones);
            }

            // the Barrow King's great barrow (far east): a mound with standing stones at its entrance and a green glow; the Barrow King
            // in front of it
            {
                auto const great = b.group("great barrow", vec3{ 38.0, 0.0, 6.0 });
                b.brush("great barrow base", vec3{ 9.0, 1.4, 12.0 }, vec3{ 2.0, 0.0, 0.0 }, barrowEarth, 0.0, great);
                b.brush("great barrow top", vec3{ 6.0, 1.2, 8.0 }, vec3{ 2.0, 1.4, 0.0 }, barrowEarth, 0.0, great);
                b.brush("entrance stone north", vec3{ 0.8, 2.8, 0.8 }, vec3{ -3.0, 0.0, -1.6 }, darkStone, 0.0, great);
                b.brush("entrance stone south", vec3{ 0.8, 2.8, 0.8 }, vec3{ -3.0, 0.0, 1.6 }, darkStone, 0.0, great);
                b.brush("entrance lintel", vec3{ 0.8, 0.5, 4.0 }, vec3{ -3.0, 2.8, 0.0 }, darkStone, 0.0, great, false);
                b.light("barrow glow", sg::light_type::Point, vec3{ 0.4, 1.0, 0.5 }, 30.0, 10.0, vec3{ -3.5, 1.5, 0.0 }, Identity, great);
                b.marker("Barrow King", vec3{ -7.0, 0.0, 0.0 }, "\"monster_spawn\":{\"monster\":\"skeleton_lord\",\"count\":1,\"radius\":1,\"respawn\":300,\"level\":10}", 0.0, great);
            }
        }

        model->add_scene("Fantasy MMO", { z.root(), b.root() });
        neogfx::file::gltf::write(*model, output);

        // check it loads as a level: the players' spawn points are clear, each in the safe zone
        neogames::scene::level level{ output };
        for (auto const& warning : level.warnings())
            std::cerr << "warning: " << warning << std::endl;
        auto const monsters = neogfx::game::nodes_with_scene_component(level.model(), "monster_spawn");
        std::cout << output << ": " << level.model().scene(level.model().active_scene()).nodes().size() << " zones, " << 
            level.solids().size() << " solids, " << level.spawn_points().size() << " player spawn points, " << monsters.size() << 
            " monster spawns" << std::endl;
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
