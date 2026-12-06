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

#include <cmath>
#include <memory>
#include <numbers>
#include <string>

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
