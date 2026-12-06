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

#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/gui/widget/timer.hpp>

#include <game_scene/level.hpp>
#include <game_scene/sky.hpp>
#include <shooter/match.hpp>

namespace shooter
{
    // The arena (assets/arena.gltf, as edited in Design Studio: lit physically, with shadows, under its sky) and a team deathmatch
    // in it (see match), seen in the first person:
    // the player (red) with red bots against blue bots. Single player for now (the networked game will run the match on a
    // server, over neogames::game_net).
    //
    //   click in the view to look with the mouse (Esc frees the mouse), W/A/S/D move, Shift run, Space jump, left button fire,
    //   F1 help; right drag or the arrow keys also look; the dead respawn after 3 seconds. Mouse look locks the pointer to the
    //   view (see neogfx::i_mouse::lock_pointer).
    class arena_view : public neogfx::scene_graph_canvas
    {
    public:
        static constexpr int RedBots = 3;
        static constexpr int BlueBots = 4;
        static constexpr scalar MouseLookSensitivity = 0.0022; // radians per mouse count
    public:
        arena_view(neogfx::i_layout& aLayout, std::string const& aLevel);
        ~arena_view();
    public:
        void mouse_button_clicked(neogfx::mouse_button aButton, const neogfx::point& aPosition, neogfx::key_modifier aKeyModifier) override;
        void mouse_button_double_clicked(neogfx::mouse_button aButton, const neogfx::point& aPosition, neogfx::key_modifier aKeyModifier) override;
        void mouse_button_released(neogfx::mouse_button aButton, const neogfx::point& aPosition) override;
        void mouse_moved(const neogfx::point& aPosition, neogfx::key_modifier aKeyModifier) override;
        bool mouse_wheel_scrolled(neogfx::mouse_wheel aWheel, const neogfx::point& aPosition, neogfx::delta aDelta, neogfx::key_modifier aKeyModifier) override;
    private:
        void build_scene();
        void tick();
        match::input read_input(scalar aDelta);
        void pose();
        void paint_hud(neogfx::i_graphics_context& aGc) const;
        bool mouse_look() const;
        void set_mouse_look(bool aMouseLook);
    private:
        neogames::scene::level iLevel;
        neogames::scene::sky_loader iSky;
        match iMatch;
        std::shared_ptr<neogfx::scene_graph::scene_graph_3d> iGraph;
        std::vector<neogfx::scene_graph::index> iFighterNodes;
        scalar iYaw = 0.0;
        scalar iPitch = 0.0;
        bool iWasAlive = false;
        scalar iHelpFor = 10.0;
        scalar iHitMarker = 0.0;
        scalar iDamageFlash = 0.0;
        bool iFiring = false;
        bool iLooking = false;
        bool iHelpKey = false;
        bool iEscapeKey = false;
        bool iNoPointerLock = false;
        neolib::sink iMouseSink;
        neogfx::point iLastMouse;
        std::chrono::steady_clock::time_point iLastTick;
        std::optional<neogfx::widget_timer> iFrameTimer;
    };
}
