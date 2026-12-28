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

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/app/settings.hpp>
#include <neogfx/gfx/text/font.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/game/physics_world.hpp>
#include <neogfx/game/box_collider.hpp>
#include <neogfx/audio/i_audio_device.hpp>
#include <neogfx/audio/i_audio_clip.hpp>
#include <neogfx/audio/i_audio_sample.hpp>
#include <neogfx/gui/widget/timer.hpp>

#include <game_scene/level.hpp>
#include <game_scene/chase_camera.hpp>
#include <game_scene/decals.hpp>
#include <game_scene/game_menu.hpp>
#include <game_scene/particles.hpp>
#include <game_scene/sky.hpp>
#include <shooter/match.hpp>
#include <shooter/soldier.hpp>

namespace shooter
{
    // The arena (assets/arena.gltf, as edited in Design Studio: lit physically, with shadows, under its sky) and a team deathmatch
    // in it (see match), seen in the first person:
    // the player (red) with red bots against blue bots. Single player for now (the networked game will run the match on a
    // server, over neogames::game_net).
    // The fighters are rigged soldiers (see soldier.hpp), animated from the match each frame (walking, kneeling, aiming, sprinting,
    // jumping, falling dead) and flashing at the muzzle as they fire; the player sees its own rifle and gloved hands (iron sights
    // when aiming), swaying, kicking as it fires and pulled back against walls. Rounds fly as tracers, and kick up dust and leave
    // holes where they strike. The dead drop their rifles, which fall, tumble and come to rest under physics (whichever engine
    // neoGFX was built with: see neogfx::game::physics_world_3d), against the level and the soldiers.
    //
    // It opens on a menu (New Game, Exit) over a demo: the match played by bots alone (the player's place too), followed by a chase
    // camera from soldier to soldier. In a game:
    //   click in the view to look with the mouse, W/A/S/D move, Shift sprint, Ctrl or C crouch, Space jump, left button fire, right
    //   button aim down the sights, R reload, F1 help, F3 statistics and F4 lighting (physically based or per vertex) (both on any
    //   screen), Esc pause (a menu: Resume Game, Exit; the game
    //   also pauses when the view loses the focus); without mouse look right drag looks (the arrow keys always do); the dead respawn after 3 seconds. Mouse look locks
    //   the pointer to the view (see neogfx::i_mouse::lock_pointer). The menus: Up/Down (or W/S) and Enter (or Space), or the mouse.
    class arena_view : public neogfx::scene_graph_canvas
    {
    public:
        static constexpr int RedBots = 3;
        static constexpr int BlueBots = 4;
        static constexpr scalar MouseLookSensitivity = 0.0022; // radians per mouse count (less when aiming: in proportion to the zoom)
        static constexpr scalar HipFieldOfView = 65.0;         // degrees, vertical
        static constexpr scalar AimFieldOfView = 40.0;         // down the sights
        static constexpr scalar AimTime = 0.2;                 // seconds to raise or lower the sights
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
        // a rifle dropped by a soldier as it died: a body in the physics world (see iPhysics), falling, tumbling and coming to rest,
        // until the soldier respawns
        struct dropped_rifle
        {
            neogfx::game::entity_id body;
            bool touching = false;      // (since last settled: see settle_rifle)
            bool landed = false;        // (it has come down on something)
        };
    private:
        enum class screen
        {
            MainMenu,   // over the demo
            Playing,
            Paused      // (the pause menu)
        };
    private:
        // (the CT team's model and its rifle (assets/ct.glb, rifle.glb, beside aLevel), and the cyborgs' (assets/cyborg.glb, holding
        // the CTs' rifle), if there are: a team without its model made of a soldier's parts (see add_soldier))
        void build_scene(std::string const& aLevel);
        void start_game();
        void pause_game();
        void resume_game();
        std::vector<std::string> menu_items() const;
        neogames::scene::menu current_menu() const;                            // (the menu shown: see neogames::scene::menu)
        neogames::scene::menu_style menu_style() const;
        std::optional<std::size_t> menu_item_at(neogfx::point const& aPosition) const;
        void select_menu_item(std::size_t aItem);
        // a setting changed: to the next (or previous) physics engine or language, or friendly fire on or off, or how many paper clips (see
        // the settings menu)
        void change_setting(std::size_t aItem, int aDirection);
        void paint_menu(neogfx::i_graphics_context& aGc) const;
        // F3: the frame rate and times (as Hover Racer's)
        void paint_statistics(neogfx::i_graphics_context& aGc) const;
        void chase(scalar aDelta);
        // the physics world (on the canvas's ECS): the level's colliders (the canvas's: static), the soldiers (kinematic capsules,
        // moved by the match) and the dropped rifles (dynamic), under whichever engine is chosen (see the settings menu)
        void set_physics_engine(neogfx::game::physics_engine aEngine);
        void place_soldiers();
        // a soldier's rifle falling from its hands as it dies (see dropped_rifle), and taken away as it respawns
        void drop_rifle(std::size_t aFighter, std::vector<std::optional<neogfx::mat44>> const& aWorld);
        void remove_rifle(std::size_t aFighter);
        // litter: oversized paper clips lying about (kicked about by the soldiers' feet); as many as chosen (see the settings: none,
        // 250, 500, 1000 or 10,000), scattered afresh as the number is chosen, gone if none; bodies in the physics world only while
        // disturbed (see update_paper_clips): woken (a body made, where it lies) as something that could move it comes near, and
        // rested (its body gone) once it's still, with nothing near
        struct paper_clip;
        void scatter_paper_clips();
        void set_paper_clips(std::size_t aCount);
        void update_paper_clips(scalar aDelta);
        // each clip drawn as finely as its distance from the eye calls for
        void detail_paper_clips();
        neogfx::scene_graph::index paper_clip_node(paper_clip const& aClip) const;
        // a round (or a plasma bolt) fired from aFrom (its report: see iRifleSound, iPlasmaSound), the player's own (aOwn) as loud
        // as it gets
        void play_shot(vec3 const& aFrom, bool aOwn, bool aPlasma);
        void wake_paper_clip(std::size_t aClip);
        void rest_paper_clip(std::size_t aClip);
        // a fighter's ragdoll, as it dies (pushed away from whoever killed it), and gone as it respawns
        void make_dead_body(std::size_t aFighter, std::vector<std::optional<neogfx::mat44>> const& aWorld);
        void remove_dead_body(std::size_t aFighter);
        // sparks flying from a point (a cyborg's: hit, or dying)
        void throw_sparks(vec3 const& aPoint, vec3 const& aNormal, int aCount);
        // is a fighter a cyborg (not a CT)?
        bool cyborg(std::size_t aFighter) const;
        // (neoGFX's own engine doesn't turn bodies as they collide: a rifle that has come down is stopped tumbling and toppled onto
        // its side)
        void settle_rifle(dropped_rifle& aRifle, scalar aDelta);
        void tick();
        match::input read_input(scalar aDelta);
        void pose();
        void pose_view_rifle(match::fighter const& aPlayer, neogfx::vec4 const& aCameraRotation);
        void paint_hud(neogfx::i_graphics_context& aGc) const;
        bool mouse_look() const;
        void set_mouse_look(bool aMouseLook);
    private:
        neogames::scene::level iLevel;
        neogames::scene::sky_loader iSky;
        match iMatch;
        std::shared_ptr<neogfx::scene_graph::scene_graph_3d> iGraph;
        soldier_assets iSoldierAssets;
        std::vector<soldier_rig> iRigs;             // (by fighter)
        std::optional<ct_assets> iCtAssets;         // (the CT team's model, if there is one: see add_ct_assets)
        std::optional<ct_assets> iCyborgAssets;     // (the cyborg team's)
        std::vector<ct_assets const*> iCharacterAssets; // (by fighter: its team's model, if there is one)
        std::vector<std::optional<ct_rig>> iCtRigs; // (by fighter: its model's rig, if its team has a model)
        std::vector<ct_gait> iGaits;                // (by fighter: how their legs are turned; the CT team's, where they are in their clips)
        std::vector<neogfx::scene_graph::index> iDroppedCtRifles;   // (by fighter: the CT team's dropped rifles' models)
        neogfx::scene_graph::index iViewCtRifle = neogfx::scene_graph::invalid_index;
        neogfx::scene_graph::index iViewCtArms = neogfx::scene_graph::invalid_index;
        std::vector<scalar> iStride;                // (by fighter: radians, where each is in its walk cycle)
        std::vector<scalar> iAirborne;              // (by fighter: 0 .. 1, eased)
        std::vector<scalar> iSprint;                // (by fighter: 0 .. 1, eased)
        std::vector<scalar> iFlashFor;              // (by fighter: seconds its muzzle flash shows for)
        std::vector<int> iLastAmmo;                 // (by fighter: to see that it fired)
        neogfx::scene_graph::index iViewRifle = neogfx::scene_graph::invalid_index;
        neogfx::scene_graph::index iViewArms = neogfx::scene_graph::invalid_index;
        neogfx::scene_graph::index iViewFlash = neogfx::scene_graph::invalid_index;
        neogames::scene::decals iBulletHoles;                   // (those not yet used are hidden)
        std::uint64_t iImpactsSeen = 0u;
        vec3 iEye;                                  // (the camera's, as last posed)
        scalar iViewKick = 0.0;                     // 0 .. 1: the rifle's recoil
        scalar iSwayYaw = 0.0;                      // radians: the rifle lagging the turn
        scalar iSwayPitch = 0.0;
        scalar iLastYaw = 0.0;
        scalar iLastPitch = 0.0;
        scalar iRandomRoll = 0.0;                   // (the flashes', varied each frame)
        std::vector<neogfx::scene_graph::index> iDroppedRifles; // (by fighter: its rifle's node once it's dropped)
        std::vector<vec3> iRifleVertices;                       // (the rifle mesh's: its collider is their hull)
        std::vector<std::optional<dropped_rifle>> iDropped;     // (by fighter)
        // the dead: their ragdolls (see make_ragdoll), and their roots as they died; and the sparks flying from cyborgs (hit, or
        // dying)
        struct dead_body
        {
            shooter::ragdoll ragdoll;
            neogfx::scene_graph::i_node::trs_transform origin;
        };
        std::vector<shooter::ragdoll_skeleton> iSkeletons;      // (by fighter: a cyborg's or a CT's)
        std::vector<std::optional<dead_body>> iDeadBodies;      // (by fighter)
        neogames::scene::particles iSparks{ 400u };
        neogames::scene::particles iPlasmaSparks{ 300u };   // (plasma's: blue)
        std::optional<neogfx::game::physics_world_3d> iPhysics;
        std::vector<neogfx::game::entity_id> iSoldierBodies;    // (by fighter: its capsule, while it's alive)
        std::vector<neogfx::game::entity_id> iSoldierFeet;      // (by fighter: its feet's, while it's alive)
        struct paper_clip
        {
            std::size_t colour;     // (its colour's node: see iPaperClipNodes)
            std::size_t instance;   // (which of that node's instances it is)
            std::size_t size;       // (its size: its scale, and its hull, see iPaperClipHulls)
            bool fine = false;      // (drawn in full, near the eye, else simpler: see detail_paper_clips)
            neogfx::game::entity_id body = neogfx::game::null_entity;   // (while it's awake)
            vec3 position;          // (where it lies (awake: where it lay as it woke))
            neogfx::vec4 rotation;
            vec3 checked;           // (awake: where it was, and its angle, when those lying on it were last thought of)
            neogfx::vec3f checkedAngle;
            scalar still = 0.0;     // (awake: how long it's been still, in seconds; and where it was, and its angle, a frame ago)
            vec3 previous;
            neogfx::vec3f previousAngle;
            std::int64_t cell = 0;  // (where it lies: see iPaperClipGrid)
            std::vector<std::size_t> supports;      // (the clips it lies on)
            std::vector<std::size_t> dependents;    // (the clips lying on it)
        };
        std::vector<paper_clip> iPaperClips;
        std::unordered_map<std::int64_t, std::vector<std::size_t>> iPaperClipGrid;  // (the clips, by where they lie, in squares)
        std::vector<std::size_t> iAwakePaperClips;
        std::vector<neogfx::game::vertices> iPaperClipHulls;    // (by size: a clip's collider's hull)
        scalar iPaperClipExtent = 0.0;          // (half a clip's length, at scale 1)
        scalar iPaperClipThickness = 0.0;       // (half its thickness)
        scalar iPaperClipRestIn = 0.0;          // (until those still are thought of: see update_paper_clips)
        // the rifle's report (assets/rifle.wav: a single shot), on the app's audio (none if there's no device, or no file): each
        // round fired, by anyone, played once, quieter the further it is from the camera (a few at once at most: the oldest cut short)
        neogfx::i_audio_device* iAudio = nullptr;
        neogfx::ref_ptr<neogfx::i_audio_clip> iRifleClip;
        neogfx::ref_ptr<neogfx::i_audio_sample> iRifleSound;
        std::vector<neogfx::audio_playback_id> iRifleVoices;
        neogfx::ref_ptr<neogfx::i_audio_clip> iPlasmaClip;
        neogfx::ref_ptr<neogfx::i_audio_sample> iPlasmaSound;  // (the plasma rifle's: none, and the rifle's played instead)
        std::vector<neogfx::scene_graph::index> iPaperClipMeshes;  // (by colour, in full, then by colour, simpler: added once, as they're first scattered)
        std::vector<neogfx::scene_graph::index> iPaperClipNodes;   // (as iPaperClipMeshes: drawn instanced, a clip for each instance)
        std::vector<std::vector<std::size_t>> iPaperClipInstances; // (by node: the clip each of its instances is)
        neolib::sink iPhysicsSink;
        std::vector<bool> iWasAliveFighter;                     // (by fighter: to see that it died)
        std::mt19937 iRandom{ 2026u };
        scalar iYaw = 0.0;                          // where the player aims
        scalar iPitch = 0.0;
        scalar iRecoilYaw = 0.0;                    // and how far recoil (and flinching) has thrown it, settling back
        scalar iRecoilPitch = 0.0;
        bool iWasAlive = false;
        bool iWasGrounded = true;
        scalar iFallSpeed = 0.0;
        scalar iLandDip = 0.0;      // metres the view drops on a hard landing
        scalar iBobPhase = 0.0;     // radians: the player's stride
        scalar iAim = 0.0;          // 0 from the hip .. 1 down the sights
        scalar iHelpFor = 10.0;
        scalar iHitMarker = 0.0;
        scalar iDamageFlash = 0.0;
        bool iFiring = false;
        bool iAiming = false;
        bool iLooking = false;
        bool iHelpKey = false;
        bool iEscapeKey = false;
        screen iScreen = screen::MainMenu;
        bool iSettings = false;                                 // (the main or pause menu's settings shown in its place)
        bool iFriendlyFire = false;                             // (see the settings, and match::set_friendly_fire)
        std::size_t iPaperClipCount = 0u;                       // (see the settings, and set_paper_clips)
        std::unique_ptr<neogfx::settings> iGameSettings;        // (its settings, kept: see game_settings)
        std::size_t iMenuSelection = 0u;
        bool iUpKey = false;
        bool iDownKey = false;
        bool iLeftKey = false;
        bool iRightKey = false;
        bool iSelectKey = false;
        bool iQuitRequested = false;
        bool iStatistics = false;
        bool iStatisticsKey = false;
        bool iLightingKey = false;                  // (F4: see scene_lighting)
        scalar iFrameMs = 0.0;                      // the time between frames (smoothed)
        bool iHideClipsKey = false;                 // (F5: the paper clips not drawn, to see what drawing them costs)
        bool iHideClips = false;
        scalar iPhysicsSteps = 0.0;                 // the steps the physics took, each frame (smoothed; F3)
        scalar iPhysicsMs = 0.0;                    // the time the physics took, each frame (smoothed; F3)
        scalar iPaperClipsMs = 0.0;                 // the time the paper clips' bookkeeping took, each frame (smoothed; F3: see update_paper_clips)
        // the HUD's and the menus' fonts (Audiowide, as Hover Racer's)
        std::optional<neogfx::font> iSmallFont;
        std::optional<neogfx::font> iFont;
        std::optional<neogfx::font> iRowFont;
        std::optional<neogfx::font> iLargeFont;
        std::optional<neogfx::font> iTitleFont;
        bool iTakeMouse = false;                    // (for mouse look, as a game starts or resumes)
        // the demo's chase camera: who it follows (and for how much longer), where it is and what it looks at
        std::size_t iChaseTarget = 0u;
        scalar iChaseFor = 0.0;
        neogames::scene::chase_camera iChase;
        bool iNoPointerLock = false;
        neolib::sink iMouseSink;
        neogfx::point iLastMouse;
        std::chrono::steady_clock::time_point iLastTick;
        std::optional<neogfx::widget_timer> iFrameTimer;
    };
}
