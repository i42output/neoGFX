// main.cpp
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

// A standard neoGFX app, with a window and a spinning cube of its own, that runs neos scripts embedded in it as resources
// (resources/script.py and resources/script.neo). The scripts use neoGFX too, making windows, widgets and spinning cubes in this app.

#include <neogfx/neogfx.hpp>

#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#include <neogfx/app/app.hpp>
#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/app/neos_host.hpp>
#include <neogfx/app/neos_script.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/gui/window/window.hpp>

namespace ng = neogfx;
using namespace ng::unit_literals;

int main(int argc, char* argv[])
{
    // (--run: run the Python script at once; the option is the test's, not neoGFX's)
    bool runNow = false;
    for (int i = 1; i < argc; ++i)
        if (std::string{ argv[i] } == "--run")
        {
            runNow = true;
            std::copy(argv + i + 1, argv + argc + 1, argv + i);
            --argc;
            --i;
        }

    ng::app app{ argc, argv, "neos Test App" };
    ng::neos_host host;

    ng::window window{ ng::window_placement{ ng::size{ 640.0, 480.0 } }, ng::string{ "neoGFX C++ app" } };
    ng::vertical_layout layout{ window.client_layout() };
    ng::label title{ layout, ng::string{ "This window and its cube are made in C++; a script makes its own." } };

    // the C++ cube
    auto graph = std::make_shared<ng::scene_graph_3d>();
    auto const cubeMesh = graph->add_box(ng::vec3{ 1.5, 1.5, 1.5 }, ng::color::SteelBlue);
    auto const cube = graph->add_node("cube", ng::vec3{}, ng::vec4{ 0.0, 0.0, 0.0, 1.0 }, ng::vec3{ 1.0, 1.0, 1.0 }, 
        ng::scene_graph::invalid_index, cubeMesh);
    ng::vec3 const eye{ 2.0, 2.0, 4.0 };
    auto const camera = graph->add_node("camera", eye, ng::scene_graph_3d::look_at(eye, ng::vec3{}));
    graph->node(camera).set_camera(graph->add_perspective_camera());
    graph->add_scene("scene", { cube, camera });
    ng::scene_graph_canvas canvas{ layout };
    canvas.set_background_color(ng::color::Black);
    canvas.set_graph(graph);
    canvas.set_lighting(true);
    auto const start = std::chrono::steady_clock::now();
    canvas.Animating([&]()
    {
        auto const seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        graph->set_transform(cube, ng::vec3{}, ng::scene_graph_3d::axis_angle(ng::vec3{ 0.0, 1.0, 0.0 }, seconds));
    });
    ng::widget_timer frames{ canvas, [&](ng::widget_timer& aTimer)
    {
        aTimer.again();
        canvas.update();
    }, std::chrono::milliseconds{ 16 } };

    ng::horizontal_layout buttons{ layout };
    ng::push_button runPython{ buttons, ng::string{ "Run the Python script" } };
    ng::push_button runNeoscript{ buttons, ng::string{ "Run the neoscript script" } };
    ng::label status{ buttons, ng::string{ "" } };

    // the script that is running, if one is (after the host: it ends before it)
    std::optional<ng::neos_script> script;
    auto run = [&](std::string const& aLanguage, std::string const& aResource)
    {
        auto const source = ng::service<ng::i_resource_manager>().load_resource(aResource);
        script.reset();
        script.emplace(host, aLanguage, std::string{ static_cast<char const*>(source->cdata()), source->size() });
    };
    runPython.Clicked([&]() { run("python", ":/neos_test_app/resources/script.py"); });
    runNeoscript.Clicked([&]() { run("neoscript", ":/neos_test_app/resources/script.neo"); });
    ng::widget_timer watch{ window, [&](ng::widget_timer& aTimer)
    {
        aTimer.again();
        bool const running = script && script->running();
        status.set_text(ng::string{ running ? "Running" : "Not running" });
        runPython.enable(!running);
        runNeoscript.enable(!running);
    }, std::chrono::milliseconds{ 100 } };

    // (the app ends with its window, and the script with the app)
    window.Closed([&]() { app.quit(0); });

    if (runNow)
        run("python", ":/neos_test_app/resources/script.py");

    return app.exec();
}
