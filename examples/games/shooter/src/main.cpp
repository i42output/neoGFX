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

#include <filesystem>
#include <string>

#include <neogfx/app/app.hpp>
#include <neogfx/gfx/text/font.hpp>
#include <neogfx/gui/window/window.hpp>
#include <neogfx/hid/i_surface_manager.hpp>

// (the app and its window, as designed in Design Studio: shooter.dsproj, src/shooter.nrc)
#include "shooter.ui.hpp"
#include <shooter/arena_view.hpp>

namespace ng = neogfx;
using namespace neogfx::string_literals;

namespace
{
    // the arena: the one in the source tree (so that edits made in Design Studio are played without building again), else the one
    // installed beside the program
    std::string find_level(char const* aProgram)
    {
#ifdef SHOOTER_ASSETS_DIR
        std::filesystem::path const source{ SHOOTER_ASSETS_DIR "/arena.gltf" };
        if (std::filesystem::exists(source))
            return source.string();
#endif
        return (std::filesystem::absolute(std::filesystem::path{ aProgram }).parent_path() / "assets" / "arena.gltf").string();
    }
}

int main(int argc, char* argv[])
{
    shooter::main_app app{ argc, argv, "neoGFX Example Game - Shooter" };

    try
    {
        app.change_style("Dark");
        // (the HUD's and the menus' font, as Hover Racer's)
        (void)ng::font::load_from_file(":/shooter/resources/Audiowide-Regular.ttf");

        // (as it was last session, if it was (and is on a display), else its default size (see shooter.nrc: 75% of 1080p); kept
        // for next time)
        shooter::main_window window;
        window.remember_geometry();

        shooter::arena_view arena{ window.client_layout(), find_level(argv[0]) };
        arena.set_focus();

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
