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
#include <game_scene/walker.hpp>
#include <game_scene/locomotion.hpp>
#include <game_scene/chase_camera.hpp>
#include <game_scene/particles.hpp>
#include <game_scene/game_menu.hpp>
#include <random>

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

    // collider shapes
    {
        auto const turn = [](vec3 const& aAxis, double aRadians)
        {
            auto const h = std::sin(aRadians / 2.0);
            return vec4{ aAxis.x * h, aAxis.y * h, aAxis.z * h, std::cos(aRadians / 2.0) };
        };
        auto const collider = [](std::string const& aProperties)
        {
            return neolib::string{ R"({"NEOGFX_game":{"components":{"collider":)" + aProperties + "}}}" };
        };
        auto const quarter = std::numbers::pi / 4.0;
        auto shapes = std::make_shared<sg::scene_graph_3d>();
        auto& h = *shapes;
        std::vector<sg::index> roots;
        auto const add = [&](std::string const& aName, vec3 const& aPosition, vec4 const& aRotation, sg::index aMesh, std::string const& aCollider)
        {
            auto const node = h.add_node(aName, aPosition, aRotation, vec3{ 1.0, 1.0, 1.0 }, sg::invalid_index, aMesh);
            h.node(node).set_extensions(collider(aCollider));
            roots.push_back(node);
        };
        vec4 const none{ 0.0, 0.0, 0.0, 1.0 };
        auto const floorMesh = h.add_box(vec3{ 40.0, 1.0, 40.0 }, neogfx::color::Gray, "floor");
        auto const cube = h.add_box(vec3{ 1.0, 1.0, 1.0 }, neogfx::color::Brown, "cube");
        add("floor", vec3{ 0.0, -0.5, 0.0 }, none, floorMesh, "{}");
        add("sphere", vec3{ 0.0, 1.0, 0.0 }, none, sg::invalid_index, R"({"shape":"sphere","radius":1})");
        add("capsule", vec3{ 0.0, 1.5, 6.0 }, none, sg::invalid_index, R"({"shape":"capsule","radius":0.5,"height":2})");
        add("cylinder", vec3{ 0.0, 0.5, -6.0 }, turn(vec3{ 0.0, 0.0, 1.0 }, std::numbers::pi / 2.0), sg::invalid_index, R"({"shape":"cylinder","radius":0.5,"height":4})");
        add("wall", vec3{ -8.0, 0.0, 0.0 }, turn(vec3{ 0.0, 0.0, 1.0 }, -std::numbers::pi / 2.0), sg::invalid_index, R"({"shape":"plane","doubleSided":true})");
        add("panel", vec3{ -4.0, 2.0, -6.0 }, none, sg::invalid_index, R"({"shape":"plane","size":[2,2]})");
        add("turned", vec3{ -4.0, 0.5, 6.0 }, turn(vec3{ 0.0, 1.0, 0.0 }, quarter), cube, "{}");
        add("convex", vec3{ 8.0, 0.5, 6.0 }, turn(vec3{ 0.0, 1.0, 0.0 }, quarter), cube, R"({"shape":"convex"})");
        add("mesh", vec3{ 8.0, 0.5, -6.0 }, turn(vec3{ 0.0, 1.0, 0.0 }, quarter), sg::invalid_index, R"({"shape":"mesh","mesh":1})");
        h.add_scene("shapes", roots);
        auto const shapesPath = (std::filesystem::temp_directory_path() / "game_scene_shapes.glb").string();
        neogfx::file::gltf::write(h, shapesPath);
        neogames::scene::level shapeLevel{ shapesPath };
        for (auto const& w : shapeLevel.warnings())
            std::printf("warning: %s\n", w.c_str());
        CHECK(shapeLevel.solids().size() == 9u && shapeLevel.shapes().size() == 9u);
        // (the infinite wall doesn't stretch the level's bounds)
        CHECK(shapeLevel.bounds().min.x > -21.0 && shapeLevel.bounds().max.x < 21.0);
        auto const hits = [&](vec3 const& aOrigin, vec3 const& aDirection, char const* aNode, double aDistance)
        {
            auto const result = shapeLevel.raycast(aOrigin, aDirection, 100.0);
            bool const ok = result && shapeLevel.solids()[result->solid].node == aNode && close_to(result->distance, aDistance, 1e-3);
            if (!ok)
                std::printf("ray (%.2f %.2f %.2f): %s %.4f (expected %s %.4f)\n", aOrigin.x, aOrigin.y, aOrigin.z,
                    result ? shapeLevel.solids()[result->solid].node.c_str() : "nothing", result ? result->distance : 0.0, aNode, aDistance);
            return ok;
        };
        double const diagonal = std::sqrt(0.5);
        // sphere: its side, and past its box's corner (where its box would be hit)
        CHECK(hits(vec3{ -5.0, 1.0, 0.0 }, vec3{ 1.0, 0.0, 0.0 }, "sphere", 4.0));
        CHECK(hits(vec3{ 0.8, 5.0, 0.8 }, vec3{ 0.0, -1.0, 0.0 }, "floor", 5.0));
        CHECK(shapeLevel.clear(neogames::scene::box{ vec3{ 0.72, 1.72, 0.72 }, vec3{ 1.0, 2.0, 1.0 }, {} }));
        CHECK(!shapeLevel.clear(neogames::scene::box{ vec3{ 0.5, 1.5, 0.5 }, vec3{ 1.0, 2.0, 1.0 }, {} }));
        // capsule: its top (y 3), and beside it
        CHECK(hits(vec3{ 0.0, 5.0, 6.0 }, vec3{ 0.0, -1.0, 0.0 }, "capsule", 2.0));
        CHECK(hits(vec3{ 0.45, 5.0, 6.45 }, vec3{ 0.0, -1.0, 0.0 }, "floor", 5.0));
        // cylinder lying along x (x -2 to 2): its top (y 1), and past its end
        CHECK(hits(vec3{ 1.5, 5.0, -6.0 }, vec3{ 0.0, -1.0, 0.0 }, "cylinder", 4.0));
        CHECK(hits(vec3{ 2.2, 5.0, -6.0 }, vec3{ 0.0, -1.0, 0.0 }, "floor", 5.0));
        // the infinite wall at x -8, from either side
        CHECK(hits(vec3{ -6.0, 1.0, 30.0 }, vec3{ -1.0, 0.0, 0.0 }, "wall", 2.0));
        CHECK(hits(vec3{ -10.0, 1.0, 0.0 }, vec3{ 1.0, 0.0, 0.0 }, "wall", 2.0));
        // the finite plane at y 2 (x -5 to -3)
        CHECK(hits(vec3{ -4.0, 5.0, -6.0 }, vec3{ 0.0, -1.0, 0.0 }, "panel", 3.0));
        CHECK(hits(vec3{ -2.9, 5.0, -6.0 }, vec3{ 0.0, -1.0, 0.0 }, "floor", 5.0));
        // a mesh turned 45 degrees (its default collider, its convex hull and its triangles): the side of the diamond, not its
        // box's
        double const side = 6.0 - (diagonal - 0.6);
        CHECK(hits(vec3{ -3.4, 0.5, 0.0 }, vec3{ 0.0, 0.0, 1.0 }, "turned", side));
        CHECK(hits(vec3{ 8.6, 0.5, 0.0 }, vec3{ 0.0, 0.0, 1.0 }, "convex", side));
        CHECK(hits(vec3{ 8.6, 0.5, 0.0 }, vec3{ 0.0, 0.0, -1.0 }, "mesh", side));
        // movement: landing on the sphere off its top (where its box's top is 2), and stopping at the infinite wall
        bool landed = false;
        auto at = shapeLevel.move(vec3{ 1.2, 5.0, 0.0 }, vec3{ 0.0, -5.0, 0.0 }, 0.4, 1.8, 0.35, landed);
        CHECK(landed);
        CHECK(close_to(at.y, 1.0 + std::sqrt(1.0 - 0.8 * 0.8), 1e-3));
        at = shapeLevel.move(vec3{ -6.0, 0.0, 30.0 }, vec3{ -5.0, 0.0, 0.0 }, 0.4, 1.8, 0.35, landed);
        CHECK(close_to(at.x, -7.6, 1e-3));
    }

    // physics extensions' colliders (as glTF files give them) become collider components
    {
        sg::scene_graph_3d p;
        auto const mesh = p.add_box(vec3{ 1.0, 1.0, 1.0 }, neogfx::color::Gray, "cube");
        auto const khrShape = p.add_node("khr shape", vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 });
        p.node(khrShape).set_extensions(neolib::string{ R"({"KHR_physics_rigid_bodies":{"collider":{"geometry":{"shape":0}}}})" });
        auto const khrHull = p.add_node("khr hull", vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, sg::invalid_index, mesh);
        p.node(khrHull).set_extensions(neolib::string{ R"({"KHR_physics_rigid_bodies":{"collider":{"geometry":{"mesh":0,"convexHull":true}}}})" });
        auto const omiPlane = p.add_node("omi trimesh", vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 });
        p.node(omiPlane).set_extensions(neolib::string{ R"({"OMI_physics_body":{"collider":{"shape":1}}})" });
        auto const omiSphere = p.add_node("omi sphere", vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 });
        p.node(omiSphere).set_extensions(neolib::string{ R"({"OMI_physics_body":{"collider":{"shape":0}}})" });
        std::string const document = R"({"KHR_implicit_shapes":{"shapes":[{"type":"capsule","capsule":{"height":2,"radiusTop":0.3,"radiusBottom":0.5}}]},)"
            R"("OMI_physics_shape":{"shapes":[{"type":"sphere","sphere":{"radius":0.25}},{"type":"trimesh","trimesh":{"mesh":0}}]}})";
        CHECK(neogfx::game::apply_physics_colliders(p, document) == 4u);
        auto const component = [&](sg::index aNode) { return neogfx::game::find_scene_component(p.node(aNode), "collider"); };
        auto c = component(khrShape);
        CHECK(c && c->text("shape") == "capsule" && close_to(c->number("radius"), 0.5) && close_to(c->number("height"), 2.0));
        c = component(khrHull);
        CHECK(c && c->text("shape") == "convex" && close_to(c->number("mesh", -1.0), 0.0));
        c = component(omiPlane);
        CHECK(c && c->text("shape") == "mesh" && close_to(c->number("mesh", -1.0), 0.0));
        c = component(omiSphere);
        CHECK(c && c->text("shape") == "sphere" && close_to(c->number("radius"), 0.25));
    }

    // a model referred to: its mesh collider's mesh is its own (not the level's mesh of that index)
    {
        auto const folder = std::filesystem::temp_directory_path() / "game_scene_model_test";
        std::filesystem::create_directories(folder);
        sg::scene_graph_3d m;
        auto const cube = m.add_box(vec3{ 1.0, 1.0, 1.0 }, neogfx::color::Brown, "cube");
        double const h = std::sin(std::numbers::pi / 8.0), k = std::cos(std::numbers::pi / 8.0);
        auto const block = m.add_node("block", vec3{}, vec4{ 0.0, h, 0.0, k }, vec3{ 1.0, 1.0, 1.0 }, sg::invalid_index, cube);
        m.node(block).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"collider":{"shape":"mesh","mesh":0}}}})" });
        m.add_scene("model", { block });
        neogfx::file::gltf::write(m, (folder / "block.glb").string());
        sg::scene_graph_3d l;
        auto const floorMesh = l.add_box(vec3{ 40.0, 1.0, 40.0 }, neogfx::color::Gray, "floor");
        auto const floorNode = l.add_node("floor", vec3{ 0.0, -0.5, 0.0 }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, sg::invalid_index, floorMesh);
        l.node(floorNode).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"collider":{}}}})" });
        auto const reference = l.add_node("reference", vec3{ 0.0, 0.5, 10.0 }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 });
        l.node(reference).set_extensions(neolib::string{ R"({"NEOGFX_game":{"components":{"model":{"uri":"block.glb"}}}})" });
        l.add_scene("level", { floorNode, reference });
        auto const levelPath = (folder / "level.glb").string();
        neogfx::file::gltf::write(l, levelPath);
        neogames::scene::level modelLevel{ levelPath };
        for (auto const& w : modelLevel.warnings())
            std::printf("warning: %s\n", w.c_str());
        auto const hit = modelLevel.raycast(vec3{ 0.6, 0.5, 5.0 }, vec3{ 0.0, 0.0, 1.0 }, 100.0);
        CHECK(hit && close_to(hit->distance, 5.0 - (std::sqrt(0.5) - 0.6), 1e-3));
    }

    // walking: dropped onto the floor, it lands (and stands on it); walking at the wall (x=5) it's stopped by it; stepping up
    // onto the step (0.3 high, at z=-4)
    {
        neogames::scene::walker_traits const traits;
        neogames::scene::walker w{ vec3{ 0.0, 2.0, 0.0 }, vec3{} };
        std::optional<double> landed;
        for (int i = 0; i < 120 && !landed; ++i)
            landed = neogames::scene::walk(lvl, traits, w, vec3{}, false, 0.0, 1.0 / 60.0);
        CHECK(landed && *landed > 5.0 && *landed < 7.0);
        CHECK(w.grounded && close_to(w.feet.y, 0.0, 0.02));
        for (int i = 0; i < 240; ++i)
            neogames::scene::walk(lvl, traits, w, vec3{ 1.0, 0.0, 0.0 }, false, 4.0, 1.0 / 60.0);
        CHECK(w.feet.x < 5.0 - 0.5 - traits.radius + 0.05 && w.feet.x > 3.5);
        neogames::scene::walker climber{ vec3{ 0.0, 0.0, -1.5 }, vec3{}, true };
        for (int i = 0; i < 120; ++i)
            neogames::scene::walk(lvl, traits, climber, vec3{ 0.0, 0.0, -1.0 }, false, 2.0, 1.0 / 60.0);
        CHECK(climber.grounded && close_to(climber.feet.y, 0.3, 0.02));
        // (crouching: down in a fifth of a second; pushed apart from another it stands in)
        for (int i = 0; i < 30; ++i)
            neogames::scene::crouch(lvl, traits, climber, true, 1.0 / 60.0);
        CHECK(close_to(climber.crouch, 1.0) && close_to(neogames::scene::walker_height(traits, climber), traits.crouchHeight));
        neogames::scene::walker a{ vec3{ -2.0, 0.0, 2.0 }, vec3{}, true };
        neogames::scene::walker const b{ vec3{ -2.1, 0.0, 2.0 }, vec3{}, true };
        neogames::scene::push_apart(lvl, traits, a, b, vec3{ 1.0, 0.0, 0.0 });
        CHECK(close_to((a.feet - b.feet).magnitude(), 2.0 * traits.radius, 1e-3));
    }
    // a biped's legs and steps: its hips turned as far as 45 degrees towards the way it's going (sideways), its steps the rest; going
    // backwards, its steps backwards; its steps as long as its speed needs, its swing steady on the ground
    {
        neogames::scene::leg_turn turn;
        for (int i = 0; i < 120; ++i)
            neogames::scene::turn_legs(turn, 4.0, 0.0, 1.0, true, 1.0 / 60.0);
        CHECK(close_to(turn.hips, std::numbers::pi / 4.0, 1e-3) && close_to(turn.hips + turn.steps, std::numbers::pi / 2.0, 1e-3) && !turn.backwards);
        for (int i = 0; i < 120; ++i)
            neogames::scene::turn_legs(turn, 4.0, -1.0, 0.0, true, 1.0 / 60.0);
        CHECK(turn.backwards && close_to(turn.hips, 0.0, 1e-3));
        for (double speed : { 0.5, 1.5, 4.3, 6.5 })
            CHECK(close_to(neogames::scene::step_length(speed, 0.0) * neogames::scene::step_cadence(speed, 0.0), speed));
        CHECK(neogames::scene::step_length(1.9, 1.0) < neogames::scene::step_length(1.9, 0.0));
        CHECK(close_to(neogames::scene::stride_swing(0.0), -1.0) && close_to(neogames::scene::stride_swing(std::numbers::pi), 1.0));
        CHECK(close_to(neogames::scene::stride_swing(1.5 * std::numbers::pi), 0.0) && close_to(neogames::scene::stride_swing(2.0 * std::numbers::pi), -1.0));
    }
    // a chase camera: behind and over its subject, nearer where the wall comes between them
    {
        neogames::scene::chase_camera camera;
        neogames::scene::follow(lvl, camera, vec3{ 0.0, 1.6, 0.0 }, 0.0, 0.0, 1.0 / 60.0);
        CHECK(!camera.cut && close_to(camera.eye.z, 3.0) && close_to(camera.eye.y, 2.05) && close_to(camera.look.z, -8.0));
        // (facing -x near the wall at x=5 (its face at 4.5): the camera, behind it at +x, kept in front of the wall)
        camera.cut = true;
        neogames::scene::follow(lvl, camera, vec3{ 3.5, 1.6, 0.0 }, std::numbers::pi / 2.0, 0.0, 1.0 / 60.0);
        CHECK(camera.eye.x < 4.5 && camera.eye.x > 3.5);
    }
    // particles: thrown, falling, gone once their lives are up; no more than the pool holds
    {
        std::mt19937 random{ 1u };
        neogames::scene::particles sparks{ 10u };
        sparks.emit(random, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, 1.0, 0.0 }, 20, 0.6, 2.0, 6.0, 0.25, 0.6);
        CHECK(sparks.all().size() == 10u);
        CHECK(close_to(sparks.all()[0].heat(), 1.0));
        sparks.advance(0.2);
        CHECK(sparks.all().size() == 10u && sparks.all()[0].heat() < 1.0);
        sparks.advance(0.5);
        CHECK(sparks.all().empty());
    }
    // a menu's keys: round from one end to the other; what's chosen
    {
        neogames::scene::menu m;
        m.items = { "one", "two", "three" };
        CHECK(neogames::scene::navigate(m, true, false, false, false, false, false) == neogames::scene::menu_action::None && m.selected == 2u);
        CHECK(neogames::scene::navigate(m, false, true, false, false, false, false) == neogames::scene::menu_action::None && m.selected == 0u);
        CHECK(neogames::scene::navigate(m, false, false, false, false, true, false) == neogames::scene::menu_action::Select);
        CHECK(neogames::scene::navigate(m, false, false, true, false, false, false) == neogames::scene::menu_action::Previous);
        CHECK(neogames::scene::navigate(m, false, false, false, true, false, true) == neogames::scene::menu_action::Back);
    }

    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
