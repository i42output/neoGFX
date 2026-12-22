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
#include <fstream>
#include <optional>
#include <string>
#include <system_error>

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

    // the window's place from one session to the next: where it was and its size (as it was last not maximized), and whether it was
    // maximized; kept in a file in the app's settings folder (as the app's language is: see neogfx::app::language_file)
    struct window_geometry
    {
        ng::point position;
        ng::size extents;
        bool maximized = false;
    };

    std::filesystem::path window_geometry_file(ng::app const& aApp)
    {
        auto const folder = aApp.info().settings_folder().to_std_string();
        return std::filesystem::path{ std::u8string{ folder.begin(), folder.end() } } / "window";
    }

    std::optional<window_geometry> saved_window_geometry(ng::app const& aApp)
    {
        std::ifstream input{ window_geometry_file(aApp) };
        window_geometry geometry;
        if (!(input >> geometry.position.x >> geometry.position.y >> geometry.extents.cx >> geometry.extents.cy >> geometry.maximized) ||
            geometry.extents.cx < 320.0 || geometry.extents.cy < 200.0)
            return {};
        // (only if enough of it is on a display there is now: a display it was on may have gone)
        auto const& surfaces = ng::service<ng::i_surface_manager>();
        ng::rect const placed{ geometry.position, geometry.extents };
        for (std::uint32_t display = 0u; display < surfaces.display_count(); ++display)
            if (auto const shown = placed.intersection(surfaces.desktop_rect(display)); shown.cx >= 160.0 && shown.cy >= 100.0)
                return geometry;
        return {};
    }

    void save_window_geometry(ng::app const& aApp, window_geometry const& aGeometry)
    {
        auto const file = window_geometry_file(aApp);
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream output{ file, std::ios::out | std::ios::trunc };
        output << aGeometry.position.x << ' ' << aGeometry.position.y << ' ' << aGeometry.extents.cx << ' ' << aGeometry.extents.cy << ' ' << aGeometry.maximized << std::endl;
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

        // (as it was last session, if it was (and is on a display), else its default size (see shooter.nrc: 75% of 1080p))
        shooter::main_window window;
        auto const saved = saved_window_geometry(app);
        if (saved)
        {
            window.surface().move_surface(saved->position);
            window.surface().resize_surface(saved->extents);
        }
        // (where it is and its size kept track of as it is moved and resized (but not as it is maximized or minimized), to be saved
        // as the app exits)
        window_geometry geometry{ window.surface().surface_position(), window.surface().surface_extents() };
        if (saved && saved->maximized)
        {
            window.maximize();
            geometry.maximized = true;
        }
        auto const track = [&]()
        {
            if (window.is_closed() || !window.has_native_window())
                return;
            geometry.maximized = window.is_maximized();
            if (!geometry.maximized && !window.is_iconic())
            {
                geometry.position = window.surface().surface_position();
                geometry.extents = window.surface().surface_extents();
            }
        };
        window.PositionChanged(track);
        window.SizeChanged(track);

        shooter::arena_view arena{ window.client_layout(), find_level(argv[0]) };
        arena.set_focus();

        auto const result = app.exec();
        save_window_geometry(app, geometry);
        return result;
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
