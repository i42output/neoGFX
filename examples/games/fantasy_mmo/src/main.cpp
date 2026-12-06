/*
neogfx C++ App/Game Engine - Examples - Games - Fantasy MMO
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
#include <neogfx/gui/window/window.hpp>
#include <neogfx/hid/i_surface_manager.hpp>

// (the app and its window, as designed in Design Studio: fantasy_mmo.dsproj, src/fantasy_mmo.nrc)
#include "fantasy_mmo.ui.hpp"
#include <fantasy_mmo/zone_view.hpp>

namespace ng = neogfx;
using namespace neogfx::string_literals;

namespace
{
    // the zone: the one in the source tree (so that edits made in Design Studio are played without building again), else the one
    // installed beside the program
    std::string find_level(char const* aProgram)
    {
#ifdef FANTASY_MMO_ASSETS_DIR
        std::filesystem::path const source{ FANTASY_MMO_ASSETS_DIR "/zone.gltf" };
        if (std::filesystem::exists(source))
            return source.string();
#endif
        return (std::filesystem::absolute(std::filesystem::path{ aProgram }).parent_path() / "assets" / "zone.gltf").string();
    }
}

int main(int argc, char* argv[])
{
    fantasy_mmo::main_app app{ argc, argv, "neoGFX Example Game - Fantasy MMO" };

    try
    {
        app.change_style("Dark");

        fantasy_mmo::main_window window;
        fantasy_mmo::zone_view zone{ window.client_layout(), find_level(argv[0]) };
        zone.set_focus();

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
