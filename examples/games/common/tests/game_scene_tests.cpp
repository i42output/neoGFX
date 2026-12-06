// game_scene_tests: neogames::scene::level and the NEOGFX_game components it reads, through a glTF round trip
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <numbers>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>
#include <neogfx/game/scene_components.hpp>
#include <game_scene/level.hpp>
#include <game_scene/navigation.hpp>
#include <game_scene/sky.hpp>

namespace sg = neogfx::scene_graph;
using neogfx::vec3;
using neogfx::vec4;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); ++failures; } } while(0)

static bool close_to(double a, double b, double e = 1e-4) { return std::abs(a - b) < e; }

int main()
{
    auto model = std::make_shared<sg::scene_graph_3d>();
    auto& g = *model;
    // floor 20x1x20, top at y=0
    auto floorMesh = g.add_box(vec3{ 20.0, 1.0, 20.0 }, neogfx::color::Gray, "floor");
    auto floor = g.add_node("floor", vec3{ 0.0, -0.5, 0.0 }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, sg::invalid_index, floorMesh);
    g.node(floor).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"collider":{},"sky":{"hdr":"skies/day.hdr","blur":0.25}}}})" });
    // a wall at x=5, 1 thick, 3 high, 10 long (rotated mesh: a box 10 long in x rotated 90 degrees about y)
    auto wallMesh = g.add_box(vec3{ 10.0, 3.0, 1.0 }, neogfx::color::Brown, "wall");
    double const s = std::sin(std::numbers::pi / 4.0), c = std::cos(std::numbers::pi / 4.0);
    auto wall = g.add_node("wall", vec3{ 5.0, 1.5, 0.0 }, vec4{ 0.0, s, 0.0, c }, vec3{ 1.0, 1.0, 1.0 }, sg::invalid_index, wallMesh);
    g.node(wall).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"collider":{}}}})" });
    // a step 0.3 high at z=-4
    auto step = g.add_node("step", vec3{ 0.0, 0.15, -4.0 }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 });
    g.node(step).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"collider":{"extents":[4,0.3,2]}}}})" });
    // spawns: red facing +x (yaw -pi/2), blue facing -z, a free one; plus another extension that must be kept
    auto red = g.add_node("red spawn", vec3{ -5.0, 0.0, 0.0 }, vec4{ 0.0, -s, 0.0, c }, vec3{ 1.0, 1.0, 1.0 });
    g.node(red).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"spawn_point":{"team":"red"},"note":{"text":"hi","n":[1,2.5,3],"on":true}}},"OTHER_ext":{"a":1}})" });
    auto blue = g.add_node("blue spawn", vec3{ 8.0, 0.0, 0.0 }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 });
    g.node(blue).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"spawn_point":{"team":"blue"}}}})" });
    auto any = g.add_node("any spawn", vec3{ 0.0, 0.0, 6.0 }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 });
    g.node(any).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"spawn_point":{}}}})" });
    g.add_scene("arena", { floor, wall, step, red, blue, any });

    // components
    auto comps = neogfx::game::scene_components(g.node(red));
    CHECK(comps.size() == 2u);
    if (comps.size() == 2u)
    {
        CHECK(comps[0].name() == "spawn_point");
        CHECK(comps[0].text("team") == "red");
        CHECK(comps[1].name() == "note");
        CHECK(comps[1].text("text") == "hi");
        CHECK(comps[1].boolean("on"));
        CHECK((comps[1].numbers("n") == std::vector<double>{ 1.0, 2.5, 3.0 }));
        CHECK(comps[1].number("missing", 7.0) == 7.0);
    }
    CHECK(neogfx::game::nodes_with_scene_component(g, "collider").size() == 3u);
    CHECK(neogfx::game::scene_components(g.node(floor)).size() == 2u); // (its collider and the sky)

    // save and reload through glTF, so the level is tested as a game would load it
    auto const path = (std::filesystem::temp_directory_path() / "game_scene_tests.glb").string();
    neogfx::file::gltf::write(g, path);
    neogames::scene::level lvl{ path };
    for (auto const& w : lvl.warnings())
        std::printf("warning: %s\n", w.c_str());

    CHECK(lvl.solids().size() == 3u);
    for (auto const& b : lvl.solids())
        std::printf("solid '%s' (%.3f %.3f %.3f)-(%.3f %.3f %.3f)\n", b.node.c_str(), b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z);
    // wall rotated: x extent 1, z extent 10
    for (auto const& b : lvl.solids())
        if (b.node == "wall")
        {
            CHECK(close_to(b.max.x - b.min.x, 1.0));
            CHECK(close_to(b.max.z - b.min.z, 10.0));
            CHECK(close_to(b.max.y, 3.0));
        }
    CHECK(lvl.spawn_points().size() == 3u);
    CHECK(lvl.spawn_points("red").size() == 2u);   // red + any
    CHECK(lvl.spawn_points("blue").size() == 2u);
    for (auto const& sp : lvl.spawn_points())
    {
        std::printf("spawn '%s' (%.2f %.2f %.2f) yaw %.4f\n", sp.team.c_str(), sp.position.x, sp.position.y, sp.position.z, sp.yaw);
        if (sp.team == "red")
        {
            CHECK(close_to(sp.position.x, -5.0));
            CHECK(close_to(sp.yaw, -std::numbers::pi / 2.0));  // facing +x
        }
        if (sp.team == "blue")
            CHECK(close_to(sp.yaw, 0.0));
    }

    // raycast: from the red spawn at eye height towards +x hits the wall's near face at x=4.5
    auto hit = lvl.raycast(vec3{ -5.0, 1.6, 0.0 }, vec3{ 1.0, 0.0, 0.0 }, 100.0);
    CHECK(hit.has_value());
    if (hit)
    {
        CHECK(close_to(hit->distance, 9.5));
        CHECK(close_to(hit->normal.x, -1.0));
        CHECK(lvl.solids()[hit->solid].node == "wall");
    }
    // over the wall: misses
    CHECK(!lvl.raycast(vec3{ -5.0, 3.5, 0.0 }, vec3{ 1.0, 0.0, 0.0 }, 100.0).has_value());
    // down: hits the floor top
    hit = lvl.raycast(vec3{ 2.0, 5.0, 2.0 }, vec3{ 0.0, -2.0, 0.0 }, 100.0);
    CHECK(hit && close_to(hit->distance, 5.0) && close_to(hit->normal.y, 1.0));
    // out of range
    CHECK(!lvl.raycast(vec3{ -5.0, 1.6, 0.0 }, vec3{ 1.0, 0.0, 0.0 }, 5.0).has_value());

    // movement: falling onto the floor
    bool grounded = false;
    auto p = lvl.move(vec3{ 0.0, 2.0, 0.0 }, vec3{ 0.0, -5.0, 0.0 }, 0.4, 1.8, 0.35, grounded);
    CHECK(grounded);
    CHECK(close_to(p.y, 0.0, 1e-3));
    // walking into the wall stops at its face (x = 4.5 - 0.4)
    p = lvl.move(vec3{ 0.0, 0.0, 0.0 }, vec3{ 10.0, 0.0, 0.0 }, 0.4, 1.8, 0.35, grounded);
    CHECK(p.x <= 4.1 + 1e-6 && p.x > 3.5);
    CHECK(grounded);
    // sliding: diagonal into the wall keeps the z motion
    p = lvl.move(vec3{ 3.0, 0.0, 0.0 }, vec3{ 3.0, 0.0, 2.0 }, 0.4, 1.8, 0.35, grounded);
    CHECK(close_to(p.z, 2.0, 1e-3));
    // stepping up the 0.3 step
    p = lvl.move(vec3{ 0.0, 0.0, 0.0 }, vec3{ 0.0, 0.0, -4.0 }, 0.4, 1.8, 0.35, grounded);
    std::printf("after step: (%.3f %.3f %.3f)\n", p.x, p.y, p.z);
    CHECK(close_to(p.z, -4.0, 1e-3));
    CHECK(close_to(p.y, 0.3, 1e-3));
    // but not without a step height
    p = lvl.move(vec3{ 0.0, 0.0, 0.0 }, vec3{ 0.0, 0.0, -4.0 }, 0.4, 1.8, 0.0, grounded);
    CHECK(p.z >= -2.6 - 1e-6 && p.z < -2.0);

    // navigation: from one side of the wall to the other goes round it (it's 10 m long, centred on z = 0, at x = 5)
    {
        neogames::scene::navigation nav{ lvl, 0.0, 0.4, 1.8, 0.35 };
        CHECK(nav.walkable(vec3{ 0.0, 0.0, 0.0 }));
        CHECK(!nav.walkable(vec3{ 5.0, 0.0, 0.0 }));
        CHECK(!nav.direct(vec3{ 2.0, 0.0, 0.0 }, vec3{ 8.0, 0.0, 0.0 }));
        CHECK(nav.direct(vec3{ 2.0, 0.0, 7.0 }, vec3{ 8.0, 0.0, 7.0 }));
        auto const path = nav.path(vec3{ 2.0, 0.0, 0.0 }, vec3{ 8.0, 0.0, 0.0 });
        CHECK(path.has_value());
        if (path)
        {
            neogfx::scalar length = 0.0;
            vec3 at{ 2.0, 0.0, 0.0 };
            for (auto const& p : *path)
            {
                CHECK(nav.direct(at, p));
                length += (p - at).magnitude();
                at = p;
            }
            std::printf("path round the wall: %zu points, %.2f m\n", path->size(), length);
            CHECK(close_to(at.x, 8.0) && close_to(at.z, 0.0));
            CHECK(length > 2.0 * std::hypot(3.0, 5.4) - 0.5);   // (round an end of the wall, not through it)
        }
    }

    // the sky: its file relative to the level's
    {
        auto const s = neogames::scene::sky_of(lvl);
        CHECK(s.has_value());
        if (s)
        {
            CHECK(std::filesystem::path{ s->file } == (std::filesystem::path{ path }.parent_path() / "skies" / "day.hdr").lexically_normal());
            CHECK(close_to(s->blur, 0.25) && close_to(s->intensity, 1.0));
        }
        // a small flat (not run length encoded) panorama: 8 x 2 pixels, each RGBE (128, 64, 32, 129): (128.5, 64.5, 32.5) / 128
        std::string hdr = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 8\n";
        for (int i = 0; i < 16; ++i)
            hdr += std::string{ char(128), char(64), char(32), char(129) };
        auto const image = neogames::scene::load_radiance_hdr(hdr.data(), hdr.size());
        CHECK(image.has_value());
        if (image)
        {
            CHECK(image->extents.cx == 8u && image->extents.cy == 2u && image->pixels.size() == 64u);
            CHECK(close_to(image->pixels[0], 128.5 / 128.0) && close_to(image->pixels[1], 64.5 / 128.0) && close_to(image->pixels[2], 32.5 / 128.0) && close_to(image->pixels[3], 1.0));
        }
        CHECK(!neogames::scene::load_radiance_hdr(hdr.data(), 20u).has_value());
    }

    // the other extension survived the round trip, components and all
    neogfx::file::gltf reloaded{ path };
    bool foundOther = false;
    for (sg::index n = 0; n < reloaded.model().node_count(); ++n)
        if (reloaded.model().node(n).extensions().to_std_string().find("OTHER_ext") != std::string::npos)
            foundOther = true;
    CHECK(foundOther);

    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
