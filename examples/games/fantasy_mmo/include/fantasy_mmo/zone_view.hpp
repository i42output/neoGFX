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
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/gfx/text/glyph_text.hpp>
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
    //
    // and, to find what a frame spends its time on, features turned on and off: F3 statistics (frame rate and times), F4 shadows
    // (following the camera, cascaded, one map for the world, none), F5 point lights, F6 physically based shading (else per vertex), F7 sky, F8 HUD, F9 monsters,
    // F11 zones (all of them, the hero's, none)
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
        void paint_statistics(neogfx::i_graphics_context& aGc) const;
        // the HUD's text, shaped once (most of it is the same from frame to frame)
        neogfx::glyph_text const& shaped(neogfx::i_graphics_context& aGc, std::string const& aText, neogfx::font const& aFont) const;
        // the scene's roots: the zones (all of them, or the hero's), the hero and the monsters (unless hidden)
        void apply_visibility();
        void set_point_lights(bool aOn);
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
        bool iKeys[16] = {};                    // (keys acted on when pressed: 1-4, Tab, Esc, F1, F2, F3-F9, F11)
        // the features turned on and off (see above)
        bool iStatistics = false;
        int iShadowMode = 0;                    // (0 following the camera, 1 cascaded, 2 one map for the world, 3 none)
        bool iPointLights = true;
        bool iPhysicallyBased = true;
        bool iSkyShown = true;
        bool iHudShown = true;
        bool iMonstersShown = true;
        int iZonesShown = 0;                    // (0 all, 1 the hero's, 2 none)
        std::vector<neogfx::scene_graph::index> iZoneRoots;                                         // (the level's scene's roots)
        std::vector<std::pair<neogfx::scene_graph::index, neogfx::scene_graph::index>> iPointLightNodes;  // (node, light)
        std::optional<std::size_t> iShownZone;
        std::optional<std::pair<std::optional<neogfx::pbr_background_source>, scalar>> iHiddenSky;
        // (milliseconds, smoothed)
        scalar iFrameMs = 0.0;
        scalar iTickMs = 0.0;
        mutable scalar iHudMs = 0.0;
        mutable std::map<std::pair<std::string, scalar>, neogfx::glyph_text> iShaped;
        std::chrono::steady_clock::time_point iLastTick;
        std::optional<neogfx::widget_timer> iFrameTimer;
    };
}
