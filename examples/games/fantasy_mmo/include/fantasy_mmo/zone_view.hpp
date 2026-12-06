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
#include <fantasy_mmo/world.hpp>

namespace fantasy_mmo
{
    // The zone (assets/zone.gltf, as edited in Design Studio: lit physically, with shadows, under its sky) and the hero and
    // monsters in it (see world), seen from above: the
    // camera follows the hero (looking down at the pitch of the zone's editor component). Single player for now (the networked
    // game will run the world on a server, over neogames::game_net).
    //
    //   W/A/S/D move, left (or right) click a monster to target it (and attack it), click the ground to walk there, 1-4 abilities
    //   (Point/Direction abilities at the cursor), Tab nearest monster, Esc clear target, Q/E (or middle drag) turn the camera,
    //   wheel zoom, F2 change class (from level 1), F1 help
    class zone_view : public neogfx::scene_graph_canvas
    {
    public:
        zone_view(neogfx::i_layout& aLayout, std::string const& aLevel);
        ~zone_view();
    public:
        void mouse_button_clicked(neogfx::mouse_button aButton, const neogfx::point& aPosition, neogfx::key_modifier aKeyModifier) override;
        void mouse_button_double_clicked(neogfx::mouse_button aButton, const neogfx::point& aPosition, neogfx::key_modifier aKeyModifier) override;
        void mouse_button_released(neogfx::mouse_button aButton, const neogfx::point& aPosition) override;
        void mouse_moved(const neogfx::point& aPosition, neogfx::key_modifier aKeyModifier) override;
        bool mouse_wheel_scrolled(neogfx::mouse_wheel aWheel, const neogfx::point& aPosition, neogfx::delta aDelta, neogfx::key_modifier aKeyModifier) override;
    private:
        void build_scene();
        void tick();
        world::input read_input(scalar aDelta);
        std::optional<std::size_t> monster_at(neogfx::point const& aPosition) const;
        std::optional<vec3> ground_at(neogfx::point const& aPosition) const;
        void pose();
        void paint_hud(neogfx::i_graphics_context& aGc) const;
    private:
        neogames::scene::level iLevel;
        neogames::scene::sky_loader iSky;
        world iWorld;
        std::shared_ptr<neogfx::scene_graph::scene_graph_3d> iGraph;
        neogfx::scene_graph::index iHeroNode = neogfx::scene_graph::invalid_index;
        neogfx::scene_graph::index iHeroBody = neogfx::scene_graph::invalid_index;
        std::vector<neogfx::scene_graph::index> iClassMeshes;       // (the hero's body's mesh: its class's)
        std::vector<neogfx::scene_graph::index> iMonsterNodes;
        scalar iCameraYaw = 0.0;
        scalar iCameraPitch = 0.96;
        scalar iCameraDistance = 16.0;
        scalar iHelpFor = 12.0;
        std::optional<world::input> iPending;   // (clicks, since the last step)
        bool iTurning = false;
        neogfx::point iMouse;
        bool iKeys[8] = {};                     // (keys acted on when pressed: 1-4, Tab, Esc, F1, F2)
        std::chrono::steady_clock::time_point iLastTick;
        std::optional<neogfx::widget_timer> iFrameTimer;
    };
}
