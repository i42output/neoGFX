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

#pragma once

#include <hover_racer/hover_racer.hpp>

#include <chrono>
#include <filesystem>
#include <optional>
#include <memory>
#include <vector>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/gui/widget/timer.hpp>

#include <hover_racer/track.hpp>
#include <hover_racer/race.hpp>
#include <hover_racer/neogfx_physics.hpp>

namespace hover_racer
{
    // The race, drawn as a 3D scene graph: the circuit and scenery are static geometry (one mesh, its primitives
    // baked in world space); each craft is a node posed (with the chase camera) from the simulation as each frame
    // is rendered (scene_graph_canvas::Animating). The HUD (and the menus, over a demo race) is drawn over the
    // scene when the canvas has painted.
    class race_view : public ng::scene_graph_canvas
    {
    public:
        // the circuits: the scenes in aCircuits (a folder; see circuit), read once
        race_view(ng::i_layout& aLayout, std::filesystem::path const& aCircuits);
        ~race_view();
    private:
        struct craft_nodes
        {
            ng::scene_graph::index root;
            ng::scene_graph::index body;
            ng::scene_graph::index flame;
            // the body's mesh with the livery's animal print and without it (the hull plain)
            ng::scene_graph::index printed;
            ng::scene_graph::index plain;
        };
        enum class camera_mode
        {
            Chase,
            FarChase,
            Nose,
            COUNT
        };
        enum class screen
        {
            MainMenu,
            Settings,
            Race
        };
        enum class shadow_mode
        {
            Off,
            Scene,      // one shadow map covering the whole scene
            Cascaded,   // shadow maps fitted to slices of the camera's view (the nearest finest)
            Camera,     // one shadow map following the camera (see ShadowDistance)
            COUNT
        };
        enum class time_of_day
        {
            Morning,    // a low sun (from the east)
            Noon,       // a high sun
            Evening,    // a low sun (from the west), the first windows lit
            Night,      // the moon, the windows lit
            COUNT
        };
        // (after HoverRacer: as neogfx_physics::engine; those neoGFX was built with: see physics_models)
        enum class physics_model
        {
            HoverRacer, // the race's own (track relative) integration
            NeoGfx,     // neoGFX's simple_physics_3d and collision_detector_3d (see neogfx_physics)
            Jolt,       // Jolt Physics (jolt_physics_3d)
            Bullet,     // Bullet (bullet_physics_3d)
            PhysX,      // NVIDIA PhysX (physx_physics_3d)
            Box3D       // Box3D (box3d_physics_3d)
        };
        // edge detection for keys and buttons acted on when pressed (rather than held)
        struct press
        {
            bool down = false;
            bool operator()(bool aDown)
            {
                bool const pressed = aDown && !down;
                down = aDown;
                return pressed;
            }
        };
    private:
        // the sky, the sun or moon and the background (by the time of day)
        void apply_time_of_day();
        // settings that change the scene (it is built again; a new track also ends a race and restarts the demo)
        void set_time_of_day(time_of_day aTime);
        void set_track(std::size_t aCircuit);
        void build_scene();
        void build_track();
        void build_scenery();
        void build_crafts();
        void animate();
        controls read_controls();
        void menu_input(bool aUp, bool aDown, bool aLeft, bool aRight, bool aSelect, bool aBack);
        void start_race();
        void start_demo();
        // the physics models available: the race's own and the engines neoGFX was built with
        static std::vector<physics_model> physics_models();
        void set_physics_model(physics_model aModel);
        void set_shadow_mode(shadow_mode aMode);
        // the craft the camera follows: the player's (in the menus, the leader of the demo race)
        std::size_t camera_subject() const;
        void pose_scene(scalar aDelta_s);
        void paint_hud(ng::i_graphics_context& aGc) const;
        void paint_menu(ng::i_graphics_context& aGc) const;
        void paint_minimap(ng::i_graphics_context& aGc, ng::rect const& aArea) const;
        // F3: the frame rate and times (as fantasy_mmo's zone_view)
        void paint_statistics(ng::i_graphics_context& aGc) const;
    private:
        std::vector<hover_racer::circuit> iCircuits;
        std::size_t iCircuit = 0u;
        hover_racer::track iTrack;
        hover_racer::race iRace;
        std::unique_ptr<neogfx_physics> iPhysics;   ///< (the engine integrating the race, if not the race itself)
        physics_model iPhysicsModel = physics_model::HoverRacer;
        shadow_mode iShadowMode = shadow_mode::Cascaded;
        screen iScreen = screen::MainMenu;
        std::size_t iMenuSelection = 0;
        bool iQuitRequested = false;
        std::shared_ptr<ng::scene_graph_3d> iGraph;
        ng::scene_graph::index iCameraNode = ng::scene_graph::invalid_index;
        std::vector<craft_nodes> iCraftNodes;
        std::optional<ng::widget_timer> iFrameTimer;
        std::optional<std::chrono::steady_clock::time_point> iLastFrame;
        scalar iClock = 0.0;
        bool iPaused = false;
        // a race (the player's) paused while in the menus
        bool iSuspended = false;
        bool iPhysicallyBased = true;
        // the time of day (a setting): the sky, the sun or moon and the scene's palette
        time_of_day iTimeOfDay = time_of_day::Night;
        bool iShowLivery = true;
        camera_mode iCameraMode = camera_mode::Chase;
        std::optional<vec3> iCameraEye;
        vec3 iCameraTarget;
        vec3 iCameraUp;
        scalar iShake = 0.0;
        press iRestartKey;
        press iPauseKey;
        press iCameraKey;
        press iLightingKey;
        press iLiveryKey;
        press iStatisticsKey;
        bool iStatistics = false;
        scalar iFrameMs = 0.0;      // the time between frames (smoothed)
        press iUpKey;
        press iDownKey;
        press iLeftKey;
        press iRightKey;
        press iSelectKey;
        press iBackKey;
        std::int32_t iLastPlayerLap = 0;
        scalar iFinalLapBanner = 0.0;
        // the circuit's extents on the ground (x, z) for the minimap
        vec3 iMapMin;
        vec3 iMapMax;
        std::optional<ng::font> iSmallFont;
        std::optional<ng::font> iFont;
        std::optional<ng::font> iLargeFont;
        std::optional<ng::font> iHugeFont;
    };
}
