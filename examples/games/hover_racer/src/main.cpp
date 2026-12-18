/*
neogfx C++ App/Game Engine - Examples - Games - Hover Racer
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

#include <hover_racer/hover_racer.hpp>

#include <filesystem>

#include <neogfx/app/app.hpp>
#include <neogfx/gui/window/window.hpp>
#include <neogfx/hid/i_surface_manager.hpp>

// (the app and its window, as designed in Design Studio: hover_racer.dsproj, src/hover_racer.nrc)
#include "hover_racer.ui.hpp"
#include <hover_racer/race_view.hpp>

using namespace ng::unit_literals;
using namespace neogfx::string_literals;

namespace
{
    // the circuits (see circuit): those in the source tree (so that edits made in Design Studio are raced without building
    // again), else those installed beside the program
    std::filesystem::path find_circuits(char const* aProgram)
    {
#ifdef HOVER_RACER_ASSETS_DIR
        std::filesystem::path const source{ HOVER_RACER_ASSETS_DIR };
        if (std::filesystem::exists(source))
            return source;
#endif
        return std::filesystem::absolute(std::filesystem::path{ aProgram }).parent_path() / "assets" / "hover_racer";
    }
}

int main(int argc, char* argv[])
{
    hover_racer::main_app app{ argc, argv, "neoGFX Example Game - Hover Racer" };

    try
    {
        app.change_style("Light").set_font_info(ng::font_info("Segoe UI", std::string("Regular"), 9));
        app.change_style("Dark").set_font_info(ng::font_info("Segoe UI", std::string("Regular"), 9));

        (void)ng::font::load_from_file(":/hover_racer/resources/Audiowide-Regular.ttf");

        // (the window as designed, or, full screen, one in the video mode asked for)
        std::optional<hover_racer::main_window> designedWindow;
        std::optional<ng::window> fullScreenWindow;
        if (!app.program_options().full_screen())
            designedWindow.emplace();
        else
            fullScreenWindow.emplace(ng::video_mode{ *app.program_options().full_screen() });

        ng::window& window = designedWindow ? static_cast<ng::window&>(*designedWindow) : *fullScreenWindow;

        hover_racer::race_view raceView{ window.client_layout(), find_circuits(argv[0]) };

        if (!app.program_options().full_screen())
        {
            // no smaller than half the resolution of the monitor the window is on
            auto const monitor = ng::service<ng::i_surface_manager>().display(window.surface()).rect();
            ng::size const minimumSize{ monitor.width() / 2.0, monitor.height() / 2.0 };
            window.set_minimum_size(minimumSize);
            window.resize(window.extents().max(minimumSize));
        }

        window.center_on_parent(false);

        return app.exec();
    }
    catch (std::exception& e)
    {
        app.thread().halt();
        ng::service<ng::debug::logger>() << "ng::app::exec: terminating with exception: " << e.what() << std::endl;
        ng::service<ng::i_surface_manager>().display_error_message(app.name().empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + app.name(), "main: terminating with exception: "_t + e.what());
        std::exit(EXIT_FAILURE);
    }
    catch (...)
    {
        app.thread().halt();
        ng::service<ng::debug::logger>() << "ng::app::exec: terminating with unknown exception" << std::endl;
        ng::service<ng::i_surface_manager>().display_error_message(app.name().empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + app.name(), "main: terminating with unknown exception"_t);
        std::exit(EXIT_FAILURE);
    }
}
