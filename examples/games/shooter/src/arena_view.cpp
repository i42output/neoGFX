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

#include <shooter/arena_view.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>
#include <iomanip>
#include <limits>
#include <utility>
#include <numbers>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i18n.hpp>
#include <neogfx/app/settings.hpp>
#include <neogfx/audio/i_audio.hpp>
#include <neogfx/audio/audio_clip.hpp>
#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/hid/i_mouse.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gfx/text/font.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/box_collider.hpp>
#include <neogfx/game/entity_archetype.hpp>

namespace shooter
{
    namespace sg = neogfx::scene_graph;
    using neogfx::point;
    using neogfx::color;
    using neogfx::vec4;

    namespace
    {
        std::string clock_text(scalar aSeconds)
        {
            auto const total = static_cast<int>(std::ceil(std::max(aSeconds, 0.0)));
            std::ostringstream text;
            text << total / 60 << ":" << std::setw(2) << std::setfill('0') << total % 60;
            return text.str();
        }

        // a point transformed by a (column major) matrix
        vec3 transform_point(neogfx::mat44 const& aMatrix, vec3 const& aPoint)
        {
            return vec3{
                aMatrix[0][0] * aPoint.x + aMatrix[1][0] * aPoint.y + aMatrix[2][0] * aPoint.z + aMatrix[3][0],
                aMatrix[0][1] * aPoint.x + aMatrix[1][1] * aPoint.y + aMatrix[2][1] * aPoint.z + aMatrix[3][1],
                aMatrix[0][2] * aPoint.x + aMatrix[1][2] * aPoint.y + aMatrix[2][2] * aPoint.z + aMatrix[3][2] };
        }

        // the colour a team is identified by on the HUD
        color team_color(std::string const& aTeam)
        {
            // (the player's team (red): CTs, in blue; the other (blue): cyborgs, in red)
            return aTeam == "red" ? color{ 0x5A, 0x9C, 0xFF } : color{ 0xFF, 0x5A, 0x48 };
        }

        // the fighter (other than the player) a ray from the eye first meets, if the level doesn't stop it first, and how far
        std::optional<std::pair<std::size_t, scalar>> aimed_at(match const& aMatch, neogames::scene::level const& aLevel, vec3 const& aEye, vec3 const& aDirection)
        {
            std::optional<std::pair<std::size_t, scalar>> nearest;
            auto const& fighters = aMatch.fighters();
            for (std::size_t i = 1u; i < fighters.size(); ++i)
            {
                auto const& f = fighters[i];
                if (!f.alive())
                    continue;
                vec3 const min{ f.feet.x - match::Radius, f.feet.y, f.feet.z - match::Radius };
                vec3 const max{ f.feet.x + match::Radius, f.feet.y + f.height(), f.feet.z + match::Radius };
                scalar tNear = 0.0;
                scalar tFar = 1e9;
                bool missed = false;
                for (std::uint32_t a = 0u; a < 3u && !missed; ++a)
                {
                    if (std::abs(aDirection[a]) < 1e-12)
                    {
                        missed = aEye[a] < min[a] || aEye[a] > max[a];
                        continue;
                    }
                    auto t1 = (min[a] - aEye[a]) / aDirection[a];
                    auto t2 = (max[a] - aEye[a]) / aDirection[a];
                    if (t1 > t2)
                        std::swap(t1, t2);
                    tNear = std::max(tNear, t1);
                    tFar = std::min(tFar, t2);
                    missed = tNear > tFar;
                }
                if (!missed && (!nearest || tNear < nearest->second))
                    nearest.emplace(i, tNear);
            }
            if (nearest && aLevel.raycast(aEye, aDirection, nearest->second).has_value())
                nearest = std::nullopt;
            return nearest;
        }

        // how fast the player's view bobs (radians per second, a cycle two steps) at a speed: strides lengthen as it goes faster (a
        // cycle 1.5 m long standing still, 0.35 m longer for each m/s), so steps quicken less than its speed (about 1.8 a second
        // crouched, 2.9 jogging, 3.4 sprinting)
        scalar stride_rate(scalar aSpeed)
        {
            return aSpeed * 2.0 * std::numbers::pi / (1.5 + 0.35 * aSpeed);
        }

        // a rifle's middle (in its space: its butt at the origin, its muzzle along -z), about which a dropped one tumbles
        vec3 rifle_centre()
        {
            return vec3{ 0.0, 0.0, -0.53 };
        }

        // the physics world's time step, and its masks (colliders whose masks share a bit don't collide): the soldiers' share one
        // with each other and with the level (the match keeps them apart and out of it); each rifle has one of its own (so that rifles
        // hit each other); the soldiers' feet have every one (so that they hit only what has none: the paper clips, which hit
        // everything)
        constexpr scalar PhysicsTimeStep = 1.0 / 120.0;
        // (PhysX's on the GPU: longer, as a step costs it much the same however little is in it)
        constexpr scalar GpuPhysicsTimeStep = 1.0 / 60.0;
        constexpr std::uint64_t SoldierMask = neogfx::game::scene_graph_canvas::SceneColliderMask | 0x1ull;
        constexpr std::uint64_t FeetMask = ~0x0ull;
        constexpr std::uint64_t PaperClipMask = 0x0ull;
        std::uint64_t rifle_mask(std::size_t aFighter)
        {
            // (bits 1 to 62: not the soldiers' (or the ragdolls', bit 0) or the level's)
            return 0x2ull << (aFighter % 62u);
        }
        constexpr float RifleMass = 3.5f;       // kg
        constexpr float SoldierRadius = 0.28f;  // (a capsule round the soldier's body: inside the match's box)
        constexpr float SoldierShins = 0.45f;   // (and above its shins: it steps over rifles lying on the ground, rather than pushing
                                                // them along in front of it)
        constexpr float FeetRadius = 0.16f;     // (its feet: a capsule up to its shins, kicking paper clips about, from under the floor
        constexpr float FeetLow = -0.6f;        // (it doesn't hit the level): upright where they lie (and deep, so that the way out of
                                                // it is to the side), so that it pushes them aside, not down into the floor)
        constexpr float PaperClipMass = 0.4f;   // kg (light, for its size: kicked a long way)
        // the rifle's report (see play_shot): its sample rate, how much of it is played (it's all but silent after: under -40 dB),
        // and how many at once at most
        constexpr neogfx::audio_sample_rate RifleSoundRate = 48000u;
        constexpr double RifleSoundLength = 0.8;    // s
        constexpr std::size_t RifleVoices = 32u;
        // the plasma rifle's (the cyborgs': see match::fighter::plasma): where its sound starts (its file begins with 0.28 s of
        // silence), how much of it is played (under -40 dB after) and how much louder (its file is about 14 dB quieter)
        constexpr neogfx::audio_frame_index PlasmaSoundFrom = 13440u;  // (0.28 s at RifleSoundRate)
        constexpr double PlasmaSoundLength = 1.4;   // s
        constexpr float PlasmaSoundGain = 4.0f;
        constexpr std::array<std::uint32_t, 5u> PaperClipCounts{ 0u, 250u, 500u, 1000u, 10000u };  // (to choose from: see the settings)
        // its sizes (a few: bodies of one size share their engine's shape, not made for each)
        constexpr std::array<scalar, 6u> PaperClipScales{ 0.75, 0.86, 0.97, 1.08, 1.19, 1.30 };
        // the clips, by where they lie: in squares (wider than the longest clip is long), so that those near a point are found
        // without looking at all of them
        constexpr scalar PaperClipSquare = 1.2;    // m
        // (nearer the eye than this drawn in full: further, simpler, their wire then a few pixels thick)
        constexpr scalar PaperClipDetailDistance = 6.0; // m
        scalar max_clip_reach(scalar aExtent)
        {
            return aExtent * PaperClipScales.back();
        }
        std::int64_t paper_clip_square(scalar aCoordinate)
        {
            return static_cast<std::int64_t>(std::floor(aCoordinate / PaperClipSquare));
        }
        std::int64_t paper_clip_cell_of(std::int64_t aX, std::int64_t aZ)
        {
            return (aX << 32) ^ (aZ & 0xFFFFFFFFll);
        }
        std::int64_t paper_clip_cell(vec3 const& aPosition)
        {
            return paper_clip_cell_of(paper_clip_square(aPosition.x), paper_clip_square(aPosition.z));
        }
        // (those in the squares within aDistance of aAt (across the ground): aAction for each)
        template <typename Grid, typename Action>
        void near_paper_clips(Grid const& aGrid, vec3 const& aAt, scalar aDistance, Action aAction)
        {
            for (auto x = paper_clip_square(aAt.x - aDistance); x <= paper_clip_square(aAt.x + aDistance); ++x)
                for (auto z = paper_clip_square(aAt.z - aDistance); z <= paper_clip_square(aAt.z + aDistance); ++z)
                    if (auto const cell = aGrid.find(paper_clip_cell_of(x, z)); cell != aGrid.end())
                        for (auto const clip : cell->second)
                            aAction(clip);
        }
        // a clip's footprint, as it lies: a rectangle across the ground, its length along the clip's (as much of it as lies flat),
        // its width its loops' (with the wire's thickness)
        struct clip_footprint
        {
            vec3 centre;
            vec3 along;         // (a unit vector, across the ground)
            scalar length;      // (half its length)
            scalar width;       // (half its width)
        };
        clip_footprint footprint(auto const& aClip, scalar aExtent)
        {
            auto along = sg::scene_graph_3d::rotate(aClip.rotation, vec3{ 1.0, 0.0, 0.0 });
            along.y = 0.0;
            auto const flat = along.magnitude();
            auto const reach = aExtent * PaperClipScales[aClip.size];
            if (flat < 1e-3)
                return clip_footprint{ aClip.position, vec3{ 1.0, 0.0, 0.0 }, reach * 0.3, reach * 0.3 };
            return clip_footprint{ aClip.position, along / flat, std::max(reach * flat, reach * 0.3), reach * 0.3 };
        }
        // (whether two footprints overlap: none of their sides' directions separates them)
        bool overlap(clip_footprint const& aFirst, clip_footprint const& aSecond)
        {
            auto const project = [](clip_footprint const& aFootprint, vec3 const& aAxis)
            {
                vec3 const across{ -aFootprint.along.z, 0.0, aFootprint.along.x };
                return aFootprint.length * std::abs(aFootprint.along.x * aAxis.x + aFootprint.along.z * aAxis.z) +
                    aFootprint.width * std::abs(across.x * aAxis.x + across.z * aAxis.z);
            };
            auto const apart = aSecond.centre - aFirst.centre;
            for (auto const* footprint : { &aFirst, &aSecond })
                for (auto const& axis : { footprint->along, vec3{ -footprint->along.z, 0.0, footprint->along.x } })
                    if (std::abs(apart.x * axis.x + apart.z * axis.z) > project(aFirst, axis) + project(aSecond, axis))
                        return false;
            return true;
        }
        // (whether one clip lies on another: it's higher, and its underside within 2 cm of the other's top)
        bool lies_on(auto const& aUpper, auto const& aLower, scalar aThickness)
        {
            auto const upper = aThickness * PaperClipScales[aUpper.size];
            auto const lower = aThickness * PaperClipScales[aLower.size];
            return aUpper.position.y > aLower.position.y && (aUpper.position.y - upper) - (aLower.position.y + lower) < 0.02;
        }

        // whether a body has turned more than aAngle (radians) from one angle to another: how far it really has, not how far its
        // Euler angles have moved (those of one lying some ways can jump, or swing right round, as it barely turns)
        bool turned_more_than(neogfx::vec3f const& aFrom, neogfx::vec3f const& aTo, float aAngle)
        {
            if ((aTo - aFrom).magnitude() <= aAngle)
                return false;
            auto const from = neogfx::rotation_matrix(aFrom);
            auto const to = neogfx::rotation_matrix(aTo);
            // (the difference between their axes: 2 sqrt(2) sin(half the angle between them))
            float difference = 0.0f;
            for (std::uint32_t column = 0u; column < 3u; ++column)
                difference += (to[column] - from[column]).dot(to[column] - from[column]);
            return std::sqrt(difference / 8.0f) > std::sin(aAngle / 2.0f);
        }

        // the physics engine: one that neoGFX was built with, if any, else its own
        neogfx::game::physics_engine preferred_physics_engine()
        {
            auto const& available = neogfx::game::available_physics_engines();
            return available.size() > 1u ? available[1] : neogfx::game::physics_engine::NeoGfx;
        }

        std::string physics_engine_name(neogfx::game::physics_engine aEngine)
        {
            switch (aEngine)
            {
            case neogfx::game::physics_engine::Jolt:
                return "Jolt";
            case neogfx::game::physics_engine::Bullet:
                return "Bullet";
            case neogfx::game::physics_engine::PhysX:
                return "PhysX";
            case neogfx::game::physics_engine::PhysXGpu:
                return "PhysX (GPU)";
            case neogfx::game::physics_engine::Box3D:
                return "Box3D";
            default:
                return "neoGFX";
            }
        }

        // a string as shown: in the app's language (see the translations in resources: shooter.<language>.xneol), with %1%, %2% etc.
        // in it replaced by aArguments (so that each language can put them where its words need them)
        std::string tr(std::string const& aSource, std::vector<std::string> const& aArguments = {})
        {
            neogfx::string const source{ aSource };
            std::string result = neogfx::service<neogfx::i_app>().translate(source).to_std_string();
            for (std::size_t i = 0u; i < aArguments.size(); ++i)
            {
                auto const placeholder = "%" + std::to_string(i + 1u) + "%";
                for (auto at = result.find(placeholder); at != std::string::npos; at = result.find(placeholder, at + aArguments[i].size()))
                    result.replace(at, placeholder.size(), aArguments[i]);
            }
            return result;
        }

        // a fighter's name as shown: the match names them "You", "Red 1", "Blue 1" and so on (red: the CTs, blue: the cyborgs)
        std::string shown_name(std::string const& aName)
        {
            if (aName == "You")
                return tr("You");
            if (aName.starts_with("Red "))
                return tr("CT %1%", { aName.substr(4u) });
            if (aName.starts_with("Blue "))
                return tr("Cyborg %1%", { aName.substr(5u) });
            return aName;
        }

        // the match's result as shown (see match::winner)
        std::string shown_winner(std::string const& aWinner)
        {
            if (aWinner == "RED WINS")
                return tr("COUNTER-TERRORISTS WIN");
            if (aWinner == "BLUE WINS")
                return tr("CYBORGS WIN");
            return tr(aWinner);
        }

        // the game's settings, from one session to the next (see neogfx::settings: shooter.xml, in the app's settings folder): friendly
        // fire (off unless chosen), how many paper clips (none unless chosen) and the physics engine (see preferred_physics_engine,
        // unless chosen); n.b. the language is the app's (see neogfx::i_app::save_language)
        neolib::string const FriendlyFire{ "game.rules.friendly_fire" };
        neolib::string const PaperClips{ "game.scenery.paper_clip_count" };
        neolib::string const PhysicsEngine{ "game.physics.engine" };

        std::unique_ptr<neogfx::settings> game_settings()
        {
            auto const folder = neogfx::service<neogfx::i_app>().info().settings_folder().to_std_string();
            std::error_code ec;
            std::filesystem::create_directories(std::filesystem::path{ std::u8string{ folder.begin(), folder.end() } }, ec);
            auto result = std::make_unique<neogfx::settings>("shooter.xml");
            result->register_category(neolib::string{ "game" }, neolib::string{ "Game" });
            result->register_group(neolib::string{ "game.rules" }, neolib::string{ "Rules" });
            result->register_setting<bool>(FriendlyFire, false, neolib::string{ "Friendly fire: %?%" });
            result->register_group(neolib::string{ "game.scenery" }, neolib::string{ "Scenery" });
            result->register_setting<std::uint32_t>(PaperClips, 0u, neolib::string{ "Paperclips: %?%" });
            result->register_group(neolib::string{ "game.physics" }, neolib::string{ "Physics" });
            result->register_setting<std::uint32_t>(PhysicsEngine, static_cast<std::uint32_t>(preferred_physics_engine()), neolib::string{ "Physics engine: %?%" });
            return result;
        }

        // the language as shown: its name in itself (English: the untranslated source)
        std::string shown_language(std::string const& aLanguage)
        {
            return aLanguage.empty() ? "English" : neogfx::native_language_name(neogfx::string{ aLanguage }).to_std_string();
        }

        // the physics world's bodies (the soldiers, kinematic; the rifles, dynamic)
        neogfx::game::entity_archetype const& body_archetype()
        {
            static neogfx::game::entity_archetype const sArchetype{ "Shooter Body", { neogfx::game::rigid_body::meta::id(), neogfx::game::box_collider_3d::meta::id() } };
            return sArchetype;
        }


        // a muzzle flash's place: at its rifle's muzzle
        vec3 muzzle()
        {
            return vec3{ 0.0, soldier_assets::MuzzleY, soldier_assets::MuzzleZ };
        }
    }

    arena_view::arena_view(neogfx::i_layout& aLayout, std::string const& aLevel) :
        neogfx::scene_graph_canvas{ aLayout },
        iLevel{ aLevel },
        iSky{ iLevel },
        iMatch{ iLevel, true, RedBots, BlueBots }
    {
        set_size_policy(neogfx::size_constraint::Expanding);
        set_mouse_camera_control(false);
        // lit physically (by the level's sun and its sky, once that has been read: see the frame timer), with shadows
        set_lighting_model(neogfx::scene_lighting::PhysicallyBased);
        set_shadows(true);
        set_shadow_algorithm(neogfx::game::scene_shadow_algorithm::Cascaded);
        // (cascades spaced half logarithmically, half evenly: spaced logarithmically from the near plane (5 cm), two of the four
        // would cover less than the 2 m to the nearest ground in view, leaving one, with 20 cm texels, for everything beyond 11 m)
        set_shadow_cascade_uniformity(0.5);
        set_focus_policy(neogfx::focus_policy::ClickFocus);
        set_background_color(color{ 0x9C, 0xC4, 0xE4 });
        // (the HUD's and the menus' font, as Hover Racer's: Audiowide, loaded from the example's resources by main)
        iSmallFont.emplace("Audiowide", "Regular", 11.0);
        iFont.emplace("Audiowide", "Regular", 13.0);
        iRowFont.emplace("Audiowide", "Regular", 20.0);
        iLargeFont.emplace("Audiowide", "Regular", 26.0);
        iTitleFont.emplace("Audiowide", "Regular", 54.0);
        // (the menu, over a demo: the player's place taken by a bot until a game is started)
        iMatch.set_player(false);
        build_scene(aLevel);
        // the physics world, on the canvas's ECS (its colliders, the level's, are its static bodies; see place_soldiers and
        // drop_rifle for the others), under an engine neoGFX was built with, if any (see set_physics_engine and the settings menu)
        if (!ecs().archetype_registered(body_archetype()))
            ecs().register_archetype(body_archetype());
        if (!ecs().archetype_registered(neogfx::game::ragdoll_body_archetype()))
            ecs().register_archetype(neogfx::game::ragdoll_body_archetype());
        if (!ecs().archetype_registered(neogfx::game::ragdoll_joint_archetype()))
            ecs().register_archetype(neogfx::game::ragdoll_joint_archetype());
        iSoldierBodies.assign(iMatch.fighters().size(), neogfx::game::null_entity);
        iSoldierFeet.assign(iMatch.fighters().size(), neogfx::game::null_entity);
        iGameSettings = game_settings();
        // (the one chosen last time, if neoGFX is still built with it)
        auto const& engines = neogfx::game::available_physics_engines();
        auto const chosen = static_cast<neogfx::game::physics_engine>(iGameSettings->setting(PhysicsEngine).value<std::uint32_t>());
        set_physics_engine(std::find(engines.begin(), engines.end(), chosen) != engines.end() ? chosen : preferred_physics_engine());
        iFriendlyFire = iGameSettings->setting(FriendlyFire).value<bool>();
        iMatch.set_friendly_fire(iFriendlyFire);
        // (a number saved that isn't one of those to choose from (edited by hand): none)
        auto const clips = iGameSettings->setting(PaperClips).value<std::uint32_t>();
        set_paper_clips(std::find(PaperClipCounts.begin(), PaperClipCounts.end(), clips) != PaperClipCounts.end() ? clips : 0u);

        // mouse look: while the pointer is locked to this view, the mouse's own motion turns the player
        iMouseSink += neogfx::service<neogfx::i_mouse>().moved_relative()([this](neogfx::delta const& aMotion)
        {
            if (!mouse_look() || iScreen != screen::Playing)
                return;
            // (slower down the sights, in proportion to the zoom)
            auto const fieldOfView = HipFieldOfView + (AimFieldOfView - HipFieldOfView) * iAim;
            auto const sensitivity = MouseLookSensitivity * std::tan(neogfx::to_rad(fieldOfView) / 2.0) / std::tan(neogfx::to_rad(HipFieldOfView) / 2.0);
            iYaw -= aMotion.dx * sensitivity;
            iPitch = std::clamp(iPitch - aMotion.dy * sensitivity, -1.45, 1.45);
        });

        // the match is stepped as each frame is rendered; the timer just requests frames
        iLastTick = std::chrono::steady_clock::now();
        Animating([this]() { tick(); });
        Painted([this](neogfx::i_graphics_context& aGc) { paint_hud(aGc); });
        iFrameTimer.emplace(*this, [this](neogfx::widget_timer& aTimer)
        {
            // (not while painting: quitting, and taking the mouse for mouse look as a game starts or resumes)
            if (iQuitRequested)
            {
                iQuitRequested = false;
                neogfx::service<neogfx::i_app>().quit(0);
                return;
            }
            if (iTakeMouse)
            {
                iTakeMouse = false;
                if (iScreen == screen::Playing && has_focus())
                    set_mouse_look(true);
            }
            aTimer.again();
            // (not while painting)
            iSky.apply_when_ready(*this);
            update();
        }, std::chrono::milliseconds{ 1 });
    }

    arena_view::~arena_view()
    {
        set_mouse_look(false);
        iFrameTimer.reset();
        // (its sound stopped (and its device gone) before the sound it plays is)
        if (iAudio != nullptr)
        {
            iAudio->stop();
            neogfx::service<neogfx::i_audio>().destroy_device(*iAudio);
            iAudio = nullptr;
        }
    }

    bool arena_view::mouse_look() const
    {
        auto const& mouse = neogfx::service<neogfx::i_mouse>();
        return has_surface() && mouse.pointer_locked() && &mouse.pointer_lock_target() == &real_surface();
    }

    void arena_view::set_mouse_look(bool aMouseLook)
    {
        if (aMouseLook == mouse_look())
            return;
        auto& mouse = neogfx::service<neogfx::i_mouse>();
        if (!aMouseLook)
            mouse.unlock_pointer();
        else
        {
            try
            {
                mouse.lock_pointer(real_surface());
            }
            catch (neogfx::i_mouse::pointer_lock_not_supported const&)
            {
                iNoPointerLock = true; // (right drag still looks)
            }
        }
    }

    void arena_view::build_scene(std::string const& aLevel)
    {
        // the level as it was made (in Design Studio), a rigged soldier for each fighter (the player's team (red) CTs, the other team
        // (blue) cyborgs, each its team's model, if there is one), the player's own rifle and hands (first person), and bullet holes
        // (to be placed where rounds strike)
        iGraph = std::make_shared<sg::scene_graph_3d>(sg::scene_graph_model{ iLevel.model() });
        auto& g = *iGraph;
        if (g.active_scene() == sg::invalid_index)
            g.add_scene("arena", {});
        iSoldierAssets = add_soldier_assets(g);
        auto const assets = std::filesystem::path{ aLevel }.parent_path();
        iCtAssets = add_ct_assets(g, (assets / "ct.glb").string(), (assets / "rifle.glb").string());
        // (the cyborgs' weapon their plasma rifle, or (without it) the CTs' rifle)
        std::error_code missing;
        if (std::filesystem::exists(assets / "plasma_rifle.glb", missing))
            iCyborgAssets = add_ct_assets(g, (assets / "cyborg.glb").string(), (assets / "plasma_rifle.glb").string());
        if (!iCyborgAssets)
            iCyborgAssets = add_ct_assets(g, (assets / "cyborg.glb").string(), (assets / "rifle.glb").string(), iCtAssets ? &*iCtAssets : nullptr);
        // (the rifle's report: none if there's no audio device, or no file)
        if (iAudio == nullptr)
            try
            {
                auto& audio = neogfx::service<neogfx::i_audio>();
                iRifleClip = neogfx::make_ref<neogfx::audio_clip>(neogfx::string{ (assets / "rifle.wav").string() }, RifleSoundRate);
                iRifleSound = audio.create_audio_sample(*iRifleClip);
                iAudio = &audio.create_playback_device(neogfx::audio_data_format{ neogfx::audio_sample_format::F32, 2u, RifleSoundRate });
                // (not the default (quieter the more are playing): a firefight as loud as a shot, or louder)
                iAudio->set_master_gain(0.5f);
                iAudio->start();
            }
            catch (...)
            {
                iAudio = nullptr;
                iRifleSound = {};
                iRifleClip = {};
            }
        // (the plasma rifle's: none if there's no file, and the rifle's played instead)
        if (iAudio != nullptr && iPlasmaSound == nullptr)
            try
            {
                std::error_code noFile;
                if (std::filesystem::exists(assets / "plasma_rifle.wav", noFile))
                {
                    iPlasmaClip = neogfx::make_ref<neogfx::audio_clip>(neogfx::string{ (assets / "plasma_rifle.wav").string() }, RifleSoundRate);
                    iPlasmaSound = neogfx::service<neogfx::i_audio>().create_audio_sample(*iPlasmaClip);
                }
            }
            catch (...)
            {
                iPlasmaSound = {};
                iPlasmaClip = {};
            }
        auto& roots = g.scene(g.active_scene()).nodes();
        for (auto const& f : iMatch.fighters())
        {
            iRigs.push_back(add_soldier(g, iSoldierAssets, f.name, f.team == "blue"));
            roots.push_back(iRigs.back().root);
            iCtRigs.push_back(std::nullopt);
            iGaits.emplace_back();
            // (its team's model: the CTs' (red), or the cyborgs' (blue))
            auto const& model = f.team == "red" ? iCtAssets : iCyborgAssets;
            iCharacterAssets.push_back(model ? &*model : nullptr);
            if (model)
                iCtRigs.back() = add_ct(g, *model, iRigs.back(), f.name);
            // (its ragdoll's skeleton, for when it dies: its model's, else a soldier's)
            iSkeletons.push_back(iCtRigs.back() ? ct_skeleton(*model, *iCtRigs.back()) : soldier_skeleton(iRigs.back()));
            iDeadBodies.push_back(std::nullopt);
            iStride.push_back(0.0);
            iAirborne.push_back(0.0);
            iSprint.push_back(0.0);
            iFlashFor.push_back(0.0);
            iLastAmmo.push_back(f.ammo);
            iDropped.push_back(std::nullopt);
            iWasAliveFighter.push_back(f.alive());
        }
        vec4 const identity{ 0.0, 0.0, 0.0, 1.0 };
        vec3 const one{ 1.0, 1.0, 1.0 };
        iViewRifle = g.add_node("view rifle", vec3{}, identity, one, sg::invalid_index, iSoldierAssets.rifle);
        iViewArms = g.add_node("view arms", vec3{}, identity, one, iViewRifle, iSoldierAssets.viewArms);
        iViewFlash = g.add_node("view muzzle flash", vec3{}, identity, one, iViewRifle, iSoldierAssets.flash);
        if (iCtAssets)
        {
            // (the player's a CT: its rifle, and its sleeves and gloves, in place of the cyborg's)
            iViewCtRifle = g.add_node("view CT rifle", iCtAssets->rifleTransform, iViewRifle, iCtAssets->rifle);
            iViewCtArms = g.add_node("view CT arms", vec3{}, identity, one, iViewRifle, iCtAssets->viewArms);
        }
        roots.push_back(iViewRifle);
        // (the rifle's vertices: a dropped one rests on its lowest)
        iRifleVertices = sg::mesh_positions(g, iSoldierAssets.rifle);
        for (auto const& f : iMatch.fighters())
        {
            iDroppedRifles.push_back(g.add_node(f.name + " dropped rifle", vec3{}, identity, one, sg::invalid_index, iSoldierAssets.rifle));
            roots.push_back(iDroppedRifles.back());
            auto const* const model = iCharacterAssets[iDroppedCtRifles.size()];
            iDroppedCtRifles.push_back(model != nullptr ?
                g.add_node(f.name + " dropped CT rifle", model->rifleTransform, iDroppedRifles.back(), model->rifle) : sg::invalid_index);
        }
        iBulletHoles.make(g, iSoldierAssets.bulletHole, 64u, "bullet hole", g.active_scene());
        g.touch();
        set_graph(std::static_pointer_cast<sg::i_scene_graph>(iGraph));
        // (the muzzle flashes light their surroundings while they show (their lights off while they're hidden))
        clear_point_lights();
        for (std::size_t i = 0u; i < iRigs.size(); ++i)
        {
            // (a plasma rifle's blue)
            bool const plasma = i < iMatch.fighters().size() && iMatch.fighters()[i].plasma;
            if (plasma)
                g.node(iRigs[i].flash).set_mesh(iSoldierAssets.plasmaFlash);
            add_point_light(iRigs[i].flash, plasma ? vec3{ 2.4, 5.0, 9.0 } : vec3{ 9.0, 6.0, 2.6 }, 7.0, false, 0.05);
        }
        add_point_light(iViewFlash, vec3{ 9.0, 6.0, 2.6 }, 7.0, false, 0.05);
        auto const& p = iMatch.fighters()[0];
        iYaw = p.yaw;
        iPitch = p.pitch;
        iLastYaw = iYaw;
        iLastPitch = iPitch;
    }


    void arena_view::tick()
    {
        auto const now = std::chrono::steady_clock::now();
        auto const elapsed = std::chrono::duration<scalar>(now - iLastTick).count();
        auto const delta = std::min(elapsed, 0.05);
        iLastTick = now;
        // (for the statistics: the time between frames, smoothed)
        if (elapsed > 0.0)
            iFrameMs = (iFrameMs == 0.0 ? elapsed * 1000.0 : iFrameMs * 0.95 + elapsed * 1000.0 * 0.05);
        iHelpFor = std::max(iHelpFor - delta, 0.0);
        iHitMarker = std::max(iHitMarker - delta, 0.0);
        iDamageFlash = std::max(iDamageFlash - delta, 0.0);
        auto const input = read_input(delta);
        // (paused: everything stands still, under the pause menu)
        if (iScreen == screen::Paused)
        {
            pose();
            return;
        }
        // (the demo, with Scroll Lock on: it stands still too, under the main menu)
        if (iScreen == screen::MainMenu &&
            (neogfx::service<neogfx::i_keyboard>().locks() & neogfx::keyboard_locks::ScrollLock) == neogfx::keyboard_locks::ScrollLock)
        {
            pose();
            return;
        }
        if (iScreen == screen::Playing)
            iMatch.step(delta, input);
        else
        {
            iMatch.step(delta);
            chase(delta);
        }
        if (iMatch.player_hits() > 0)
            iHitMarker = 0.15;
        if (iMatch.player_hurt() > 0)
            iDamageFlash = 0.25;
        // (recoil and flinching throw the aim, which then settles back by itself to where the player aims: slowly while it keeps
        // firing, quickly once it stops)
        iRecoilYaw += iMatch.player_kick_yaw();
        iRecoilPitch += iMatch.player_kick_pitch();
        auto const settle = std::exp(-(iFiring ? 4.0 : 9.0) * delta);
        iRecoilYaw *= settle;
        iRecoilPitch *= settle;
        // (respawned: facing where its spawn point faces)
        auto const& p = iMatch.fighters()[0];
        if (p.alive() && !iWasAlive)
        {
            iYaw = p.yaw;
            iPitch = p.pitch;
            iRecoilYaw = 0.0;
            iRecoilPitch = 0.0;
            iLandDip = 0.0;
        }
        iWasAlive = p.alive();
        // (the sights raised and lowered, the stride, and the dip of a landing)
        iAim = std::clamp(iAim + (iScreen == screen::Playing && p.alive() && p.aiming ? 1.0 : -1.0) * delta / AimTime, 0.0, 1.0);
        if (p.alive() && p.grounded)
            iBobPhase += stride_rate(std::hypot(p.velocity.x, p.velocity.z)) * delta;
        if (p.alive() && p.grounded && !iWasGrounded)
            iLandDip = std::max(iLandDip, std::min(iFallSpeed * 0.025, 0.2));
        iLandDip = std::max(iLandDip - delta * 0.6, 0.0);
        iFallSpeed = p.grounded ? 0.0 : std::max(-p.velocity.y, 0.0);
        iWasGrounded = p.grounded;
        // the soldiers: their strides (see neogames::scene::stride_rate), easing into the air and into a sprint, and their muzzle flashes (as each
        // fires: its magazine goes down)
        auto const& fighters = iMatch.fighters();
        auto ease = [&](scalar& aValue, bool aTowardsOne, scalar aRate)
        {
            aValue = std::clamp(aValue + (aTowardsOne ? aRate : -aRate) * delta, 0.0, 1.0);
        };
        for (std::size_t i = 0u; i < fighters.size(); ++i)
        {
            auto const& f = fighters[i];
            auto const speed = std::hypot(f.velocity.x, f.velocity.z);
            // (the way it is going, relative to its facing (as in pose))
            auto const forward = match::facing(f.yaw);
            vec3 const right{ -forward.z, 0.0, forward.x };
            auto const ahead = speed > 0.1 ? (f.velocity.x * forward.x + f.velocity.z * forward.z) / speed : 0.0;
            auto const sideways = speed > 0.1 ? (f.velocity.x * right.x + f.velocity.z * right.z) / speed : 0.0;
            if (f.alive() && f.grounded)
                iStride[i] += neogames::scene::stride_rate(speed, f.crouch) * delta;
            // (its hips and steps turned to the way it is going; a CT, its clips' cycle)
            neogames::scene::turn_legs(iGaits[i], speed, ahead, sideways, f.alive() && f.grounded, delta);
            if (iCtRigs[i])
                advance_ct(*iCharacterAssets[i], iGaits[i], speed, f.alive() && f.grounded, delta);
            ease(iAirborne[i], f.alive() && !f.grounded, 6.0);
            ease(iSprint[i], f.alive() && f.sprinting, 5.0);
            iFlashFor[i] = std::max(iFlashFor[i] - delta, 0.0);
            if (f.alive() && f.ammo < iLastAmmo[i])
            {
                iFlashFor[i] = 0.045;
                if (i == 0u)
                    iViewKick = std::min(iViewKick + 0.6, 1.0);
                // (its report, a round at a time: the player's own in a game as loud as it gets)
                for (int round = 0; round < std::min(iLastAmmo[i] - f.ammo, 3); ++round)
                    play_shot(f.feet + vec3{ 0.0, match::Height * 0.8, 0.0 }, i == 0u && iScreen != screen::MainMenu, f.plasma);
            }
            iLastAmmo[i] = f.ammo;
        }
        iRandomRoll = std::fmod(iRandomRoll + 2.39996, 2.0 * std::numbers::pi);
        // the physics world: the soldiers where the match has them, and the rifles dropped by those who died (from where their hands
        // held them; the graph's world transformations worked out only when someone did), back in their hands when they respawn;
        // then stepped
        place_soldiers();
        std::optional<std::vector<std::optional<neogfx::mat44>>> world;
        for (std::size_t i = 0u; i < fighters.size(); ++i)
        {
            bool const alive = fighters[i].alive();
            if (iWasAliveFighter[i] && !alive)
            {
                if (!world)
                    world = sg::world_transformations(*iGraph, iGraph->active_scene());
                drop_rifle(i, *world);
                make_dead_body(i, *world);
            }
            else if (alive)
            {
                remove_rifle(i);
                remove_dead_body(i);
            }
            iWasAliveFighter[i] = alive;
        }
        // (the dead: their muscles giving out (and their servos failing, throwing sparks))
        std::vector<shooter::spark_burst> bursts;
        for (std::size_t i = 0u; i < fighters.size(); ++i)
            if (iDeadBodies[i])
                animate_ragdoll(iPhysics->ecs(), iDeadBodies[i]->ragdoll, cyborg(i), delta, bursts);
        for (auto const& burst : bursts)
            throw_sparks(burst.point, vec3{ 0.0, 1.0, 0.0 }, burst.count);
        auto const clipsStart = std::chrono::steady_clock::now();
        update_paper_clips(delta);
        auto const physicsStart = std::chrono::steady_clock::now();
        iPhysics->advance(delta);
        auto const physicsEnd = std::chrono::steady_clock::now();
        // (timed, for the statistics (F3), smoothed)
        auto const smooth = [](scalar& aAverage, std::chrono::steady_clock::duration aTime)
        {
            aAverage += (std::chrono::duration<scalar, std::milli>{ aTime }.count() - aAverage) * 0.1;
        };
        smooth(iPaperClipsMs, physicsStart - clipsStart);
        smooth(iPhysicsMs, physicsEnd - physicsStart);
        iPhysicsSteps += (iPhysics->steps() - iPhysicsSteps) * 0.1;
        // (sparks: flying, falling and dying away)
        iSparks.advance(delta);
        iPlasmaSparks.advance(delta);
        if (iPhysics->engine() == neogfx::game::physics_engine::NeoGfx)
            for (auto& dropped : iDropped)
                if (dropped)
                    settle_rifle(*dropped, delta);
        // the view rifle: recoil settling, and lagging the turn
        iViewKick *= std::exp(-14.0 * delta);
        auto const lag = std::min(10.0 * delta, 1.0);
        if (delta > 0.0)
        {
            iSwayYaw += (std::clamp((iYaw - iLastYaw) / delta * 0.012, -0.05, 0.05) - iSwayYaw) * lag;
            iSwayPitch += (std::clamp((iPitch - iLastPitch) / delta * 0.012, -0.05, 0.05) - iSwayPitch) * lag;
        }
        iLastYaw = iYaw;
        iLastPitch = iPitch;
        // bullet holes where rounds struck the level (the oldest moved to the newest)
        auto const& impacts = iMatch.impacts();
        auto const fresh = static_cast<std::size_t>(std::min<std::uint64_t>(iMatch.impact_count() - iImpactsSeen, impacts.size()));
        iImpactsSeen = iMatch.impact_count();
        for (auto i = impacts.size() - fresh; i < impacts.size(); ++i)
        {
            auto const& impact = impacts[i];
            // (a cyborg hit: sparks; a bolt: blue sparks, splashing)
            if (impact.plasma)
                iPlasmaSparks.emit(iRandom, impact.point, impact.normal, 12, 0.7, 1.5, 5.0, 0.2, 0.5);
            else if (impact.fighter && cyborg(*impact.fighter))
                throw_sparks(impact.point, impact.normal, 8);
            if (impact.flesh)
                continue;
            iBulletHoles.place(*iGraph, impact.point, impact.normal, iRandomRoll);
        }
        pose();
    }

    match::input arena_view::read_input(scalar aDelta)
    {
        auto const& keyboard = neogfx::service<neogfx::i_keyboard>();
        // (the keyboard's state is the system's: keys count only while this view has the focus, in the active window; losing it
        // frees the mouse and stops firing and looking, whose button releases may now go elsewhere)
        bool const focused = has_focus();
        if (!focused)
        {
            set_mouse_look(false);
            iFiring = false;
            iAiming = false;
            iLooking = false;
            // (a game pauses)
            if (iScreen == screen::Playing)
                pause_game();
        }
        auto key = [&](neogfx::scan_code_e aScanCode) { return focused && keyboard.is_key_pressed(aScanCode); };
        // (a key pressed since the last frame)
        auto pressed = [&](bool& aWasDown, bool aDown) { bool const result = aDown && !aWasDown; aWasDown = aDown; return result; };
        bool const escape = pressed(iEscapeKey, key(neogfx::ScanCode_ESCAPE));
        if (pressed(iStatisticsKey, key(neogfx::ScanCode_F3)))
            iStatistics = !iStatistics;
        // (F4: lit physically, or per vertex)
        if (pressed(iLightingKey, key(neogfx::ScanCode_F4)))
            set_lighting_model(lighting_model() == neogfx::scene_lighting::PhysicallyBased ? neogfx::scene_lighting::PerVertex : neogfx::scene_lighting::PhysicallyBased);
        // (F5: the paper clips drawn, or not (they're still simulated): to see what drawing them costs the physics (F3))
        if (pressed(iHideClipsKey, key(neogfx::ScanCode_F5)))
            iHideClips = !iHideClips;
        // (the letter keys by where they are, whatever the keyboard's layout calls them (scan codes: QWERTY's W, A, S and D; e.g.
        // AZERTY's Z, Q, S and D))
        auto const forwardKey = neogfx::ScanCode_W;
        auto const leftKey = neogfx::ScanCode_A;
        bool const up = pressed(iUpKey, key(neogfx::ScanCode_UP) || key(forwardKey));
        bool const down = pressed(iDownKey, key(neogfx::ScanCode_DOWN) || key(neogfx::ScanCode_S));
        bool const menuLeft = pressed(iLeftKey, key(neogfx::ScanCode_LEFT) || key(leftKey));
        bool const menuRight = pressed(iRightKey, key(neogfx::ScanCode_RIGHT) || key(neogfx::ScanCode_D));
        bool const select = pressed(iSelectKey, key(neogfx::ScanCode_RETURN) || key(neogfx::ScanCode_KEYPAD_ENTER) || key(neogfx::ScanCode_SPACE));
        if (iScreen != screen::Playing)
        {
            // the menus (see neogames::scene::navigate): Esc resumes a paused game, or leaves the settings; in the settings,
            // Left/Right change one
            auto shown = current_menu();
            auto const action = neogames::scene::navigate(shown, up, down, menuLeft, menuRight, select, escape);
            iMenuSelection = shown.selected;
            using neogames::scene::menu_action;
            if (action == menu_action::Back && iSettings)
                select_menu_item(shown.items.size() - 1u);
            else if (action == menu_action::Back && iScreen == screen::Paused)
                resume_game();
            else if (action == menu_action::Select)
                select_menu_item(iMenuSelection);
            else if (iSettings && (action == menu_action::Previous || action == menu_action::Next))
                change_setting(iMenuSelection, action == menu_action::Previous ? -1 : 1);
            return match::input{};
        }
        if (escape)
        {
            pause_game();
            return match::input{};
        }
        if (key(neogfx::ScanCode_F1) && !iHelpKey)
            iHelpFor = iHelpFor > 0.0 ? 0.0 : 1e9;
        iHelpKey = key(neogfx::ScanCode_F1);
        scalar const turn = 1.8 * aDelta;
        if (key(neogfx::ScanCode_LEFT)) iYaw += turn;
        if (key(neogfx::ScanCode_RIGHT)) iYaw -= turn;
        if (key(neogfx::ScanCode_UP)) iPitch = std::min(iPitch + turn, 1.45);
        if (key(neogfx::ScanCode_DOWN)) iPitch = std::max(iPitch - turn, -1.45);
        match::input input;
        auto const forward = match::facing(iYaw);
        vec3 const right{ -forward.z, 0.0, forward.x };
        if (key(forwardKey)) input.wish += forward;
        if (key(neogfx::ScanCode_S)) input.wish -= forward;
        if (key(neogfx::ScanCode_D)) input.wish += right;
        if (key(leftKey)) input.wish -= right;
        if (input.wish.magnitude() > 0.0)
            input.wish = input.wish.normalized();
        input.run = key(neogfx::ScanCode_LSHIFT) || key(neogfx::ScanCode_RSHIFT);
        input.jump = key(neogfx::ScanCode_SPACE);
        input.crouch = key(neogfx::ScanCode_LCTRL) || key(neogfx::ScanCode_C);
        input.reload = key(neogfx::ScanCode_R);
        input.aim = iAiming;
        input.fire = iFiring;
        // (where the player aims, thrown by recoil)
        input.yaw = iYaw + iRecoilYaw;
        input.pitch = std::clamp(iPitch + iRecoilPitch, -1.45, 1.45);
        return input;
    }

    void arena_view::pose()
    {
        auto& g = *iGraph;
        auto const& fighters = iMatch.fighters();
        // (what isn't drawn this frame: muzzle flashes but while they flash, the player's own soldier while it's alive (it's seen
        // from inside), the view rifle when it isn't seen through, and bullet holes not yet used)
        std::vector<bool> hidden(g.node_count(), false);
        auto hide = [&](sg::index aNode) { if (aNode < hidden.size()) hidden[aNode] = true; };
        for (auto hole : iBulletHoles.unused())
            hide(hole);
        // the soldiers
        for (std::size_t i = 0u; i < fighters.size(); ++i)
        {
            auto const& f = fighters[i];
            auto const& rig = iRigs[i];
            auto const forward = match::facing(f.yaw);
            vec3 const right{ -forward.z, 0.0, forward.x };
            auto const speed = std::hypot(f.velocity.x, f.velocity.z);
            soldier_pose pose;
            pose.feet = f.feet;
            pose.yaw = f.yaw;
            if (f.alive())
            {
                pose.aim = f.pitch;
                pose.crouch = f.crouch;
                pose.stride = iStride[i];
                pose.speed = speed;
                pose.gait = speed / 4.3;
                pose.hips = iGaits[i].hips;
                pose.steps = iGaits[i].steps;
                if (speed > 0.1)
                {
                    pose.forward = (f.velocity.x * forward.x + f.velocity.z * forward.z) / speed;
                    pose.sideways = (f.velocity.x * right.x + f.velocity.z * right.z) / speed;
                }
                pose.sprint = iSprint[i];
                pose.airborne = iAirborne[i];
            }
            else
                pose.fallen = std::clamp((match::RespawnDelay - f.respawnIn) / 0.6, 0.0, 1.0);
            pose_soldier(g, rig, pose);
            auto const& ct = iCtRigs[i];
            // (the dead: as their ragdolls lie)
            auto const* dead = !f.alive() && iDeadBodies[i] ? &*iDeadBodies[i] : nullptr;
            if (dead && !ct)
                pose_soldier_ragdoll(g, rig, dead->origin, ragdoll_bones(iPhysics->ecs(), dead->ragdoll));
            if (ct)
            {
                // (a CT or a cyborg: its model posed as the soldier is, the soldier's own body and rifle not drawn)
                if (dead)
                    pose_ct_ragdoll(g, *iCharacterAssets[i], *ct, rig, dead->origin, ragdoll_bones(iPhysics->ecs(), dead->ragdoll));
                else
                    pose_ct(g, *iCharacterAssets[i], *ct, rig, f.alive(), pose, iGaits[i]);
                hide(rig.body);
                hide(rig.rifle);
            }
            g.node(rig.flash).set_trs(sg::i_node::trs_transform{ muzzle(), sg::scene_graph_3d::axis_angle(vec3{ 0.0, 0.0, 1.0 }, iRandomRoll + static_cast<scalar>(i)) });
            bool const own = f.alive() && !f.bot;
            if (own)
            {
                hide(rig.body);
                hide(rig.rifle);
                if (ct)
                {
                    hide(ct->body);
                    hide(ct->rifle);
                }
            }
            if (iDropped[i])
            {
                // (its body is about its middle: see rifle_centre)
                auto const& body = iPhysics->ecs().component<neogfx::game::rigid_body>().entity_record_no_lock(iDropped[i]->body);
                auto const placement = neogfx::game::to_transformation_matrix(body).as<scalar>();
                g.node(iDroppedRifles[i]).set_trs(sg::i_node::trs_transform{ transform_point(placement, -rifle_centre()), sg::scene_graph_3d::rotation_of(placement) });
                hide(rig.rifle);
                if (ct)
                {
                    hide(ct->rifle);
                    hide(iDroppedRifles[i]);
                }
            }
            else
            {
                hide(iDroppedRifles[i]);
                if (iDroppedCtRifles[i] != sg::invalid_index)
                    hide(iDroppedCtRifles[i]);
            }
            if (own || iFlashFor[i] <= 0.0)
                hide(rig.flash);
        }
        detail_paper_clips();
        // the paper clips, where they've been kicked to (their colour's node's instances; a node with none, its colour's clips none or
        // the clips off, hidden: it would be drawn once, where it is; or all, if they're not to be drawn (F5))
        for (auto node : iPaperClipNodes)
            if (node != sg::invalid_index && (iHideClips || g.node(node).instances().empty()))
                hide(node);
        // (only those awake move: the others lie as they are)
        for (auto const index : iAwakePaperClips)
        {
            auto const& clip = iPaperClips[index];
            auto const& body = iPhysics->ecs().component<neogfx::game::rigid_body>().entity_record_no_lock(clip.body);
            auto const placement = neogfx::game::to_transformation_matrix(body).as<scalar>();
            auto const scale = PaperClipScales[clip.size];
            g.node(paper_clip_node(clip)).instances()[clip.instance] =
                sg::i_node::trs_transform{ body.position.as<scalar>(), sg::scene_graph_3d::rotation_of(placement), vec3{ scale, scale, scale } };
        }
        // the camera: in the demo, the chase camera; in a game, the player's eye (and the view rifle in front of it)
        auto const& p = fighters[0];
        bool viewRifle = false;
        if (iScreen == screen::MainMenu)
        {
            auto const target = (iChase.look - iChase.eye).magnitude() > 1e-6 ? iChase.look : iChase.eye + vec3{ 0.0, 0.0, -1.0 };
            set_camera_view(camera_view{ sg::i_node::to_matrix(sg::i_node::trs_transform{ iChase.eye, sg::scene_graph_3d::look_at(iChase.eye, target) }),
                neogfx::to_rad(60.0), 0.05, 1000.0 });
            iEye = iChase.eye;
        }
        else
        {
            auto eye = p.eye();
            auto yaw = iYaw + iRecoilYaw;
            auto pitch = std::clamp(iPitch + iRecoilPitch, -1.45, 1.45);
            if (!p.alive())
            {
                // (rising above where it died, looking down)
                eye += vec3{ 0.0, 2.5, 0.0 } * std::clamp(match::RespawnDelay - p.respawnIn, 0.0, 1.0);
                yaw = p.yaw;
                pitch = -0.6;
            }
            else
            {
                // (the stride bobs the view, less down the sights; a hard landing dips it)
                auto const stride = std::min(std::hypot(p.velocity.x, p.velocity.z) / 4.3, 1.5) * (1.0 - 0.75 * iAim);
                auto const forward = match::facing(yaw);
                vec3 const right{ -forward.z, 0.0, forward.x };
                eye += vec3{ 0.0, std::cos(2.0 * iBobPhase) * 0.025 * stride - iLandDip, 0.0 } + right * (std::sin(iBobPhase) * 0.02 * stride);
            }
            auto const rotation = sg::scene_graph_3d::multiply(sg::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, yaw),
                sg::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, pitch));
            auto const fieldOfView = HipFieldOfView + (AimFieldOfView - HipFieldOfView) * iAim;
            set_camera_view(camera_view{ sg::i_node::to_matrix(sg::i_node::trs_transform{ eye, rotation }), neogfx::to_rad(fieldOfView), 0.05, 1000.0 });
            iEye = eye;
            if (p.alive())
            {
                pose_view_rifle(p, rotation);
                viewRifle = true;
            }
        }
        if (!viewRifle || iFlashFor[0] <= 0.0)
            hide(iViewFlash);
        if (!viewRifle || iCtRigs[0])
        {
            // (the player's a CT: its rifle and arms in place of the cyborg's)
            hide(iViewRifle);
            hide(iViewArms);
        }
        if (!viewRifle && iViewCtRifle != sg::invalid_index)
        {
            hide(iViewCtRifle);
            hide(iViewCtArms);
        }
        set_hidden_nodes(std::move(hidden));
    }

    void arena_view::pose_view_rifle(match::fighter const& aPlayer, vec4 const& aCameraRotation)
    {
        // the player's rifle and hands, in front of its eye: low and to the right from the hip, its sights on the eye's line down the
        // sights; bobbing with the stride, lagging the turn, kicking as it fires, lowered and turned sprinting, dipped and rolled
        // reloading, and pulled back (its muzzle down) against a wall
        auto& g = *iGraph;
        auto const aim = iAim;
        auto const steady = 1.0 - 0.7 * aim;
        auto const sprint = iSprint[0] * (1.0 - aim);
        auto const reload = aPlayer.reloadIn > 0.0 ? std::sin(std::numbers::pi * (1.0 - aPlayer.reloadIn / match::ReloadTime)) : 0.0;
        auto const wall = iLevel.raycast(iEye, match::facing(iYaw + iRecoilYaw, iPitch + iRecoilPitch), 1.2);
        auto const pull = wall ? std::clamp(1.2 - wall->distance, 0.0, 0.55) : 0.0;
        auto const stride = aPlayer.grounded ? std::min(std::hypot(aPlayer.velocity.x, aPlayer.velocity.z) / 4.3, 1.5) * (1.0 - 0.8 * aim) : 0.0;
        vec3 const hip{ 0.13, -0.175, 0.08 };
        vec3 const sights{ 0.0, -(iCtRigs[0] ? iCharacterAssets[0]->sightHeight : soldier_assets::SightHeight), 0.07 };
        auto const offset = hip + (sights - hip) * aim
            + vec3{ std::sin(iBobPhase) * 0.006 * stride + iSwayYaw * 0.1 * steady,
                std::cos(2.0 * iBobPhase) * 0.004 * stride - iSwayPitch * 0.06 * steady - 0.08 * reload,
                0.035 * iViewKick + pull }
            + vec3{ -0.05, -0.06, 0.02 } * sprint;
        auto const turn = 0.03 * (1.0 - aim) - iSwayYaw * steady + 0.45 * sprint;
        auto const tilt = 0.02 * (1.0 - aim) + 0.06 * iViewKick - 1.2 * pull - 0.5 * sprint - 0.25 * reload - iSwayPitch * steady;
        auto const roll = 0.5 * reload;
        auto const local = sg::scene_graph_3d::multiply(sg::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, turn),
            sg::scene_graph_3d::multiply(sg::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, tilt), sg::scene_graph_3d::axis_angle(vec3{ 0.0, 0.0, 1.0 }, roll)));
        auto const camera = sg::i_node::to_matrix(sg::i_node::trs_transform{ iEye, aCameraRotation });
        g.node(iViewRifle).set_trs(sg::i_node::trs_transform{ transform_point(camera, offset), sg::scene_graph_3d::multiply(aCameraRotation, local) });
        g.node(iViewFlash).set_trs(sg::i_node::trs_transform{ muzzle(), sg::scene_graph_3d::axis_angle(vec3{ 0.0, 0.0, 1.0 }, iRandomRoll) });
    }

    void arena_view::set_physics_engine(neogfx::game::physics_engine aEngine)
    {
        // (the old engine taken off the canvas's ECS as the new one goes on: the bodies stay, as they are, for the new one; under
        // gravity; the rifles noting that they touch something (see settle_rifle))
        if (iPhysics && iPhysics->engine() == aEngine)
            return;
        // (the paper clips brought to rest first, their bodies gone (as each rests: see update_paper_clips), all but those falling
        // or flying (faster than 0.1 m/s, or turning faster than 1 rad/s: their bodies kept, for the new engine): it starts with
        // them still, and wakes only those disturbed; where each lies taken from its body before any rests, as each rests on what
        // it lies on)
        if (iPhysics && !iAwakePaperClips.empty())
        {
            auto const& bodies = iPhysics->ecs().component<neogfx::game::rigid_body>();
            std::vector<std::size_t> resting;
            for (auto const index : iAwakePaperClips)
            {
                auto& clip = iPaperClips[index];
                if (clip.body == neogfx::game::null_entity)
                    continue;
                auto const& body = bodies.entity_record_no_lock(clip.body);
                clip.position = body.position.as<scalar>();
                clip.rotation = sg::scene_graph_3d::rotation_of(neogfx::game::to_transformation_matrix(body).as<scalar>());
                if (body.velocity.magnitude() < 0.1f && body.spin.magnitude() < 1.0f)
                    resting.push_back(index);
            }
            for (auto const index : resting)
                rest_paper_clip(index);
            std::erase_if(iAwakePaperClips, [&](std::size_t aClip) { return iPaperClips[aClip].body == neogfx::game::null_entity; });
        }
        iPhysicsSink.clear();
        iPhysics.reset();
        iPhysics.emplace(ecs(), aEngine, aEngine == neogfx::game::physics_engine::PhysXGpu ? GpuPhysicsTimeStep : PhysicsTimeStep);
        iPhysics->set_gravity(neogfx::vec3f{ 0.0f, -9.81f, 0.0f });
        iPhysics->enable_collision_response();
        iPhysicsSink += iPhysics->contact()([this](neogfx::game::entity_id aFirst, neogfx::game::entity_id aSecond, vec3 const&, scalar)
        {
            for (auto& dropped : iDropped)
                if (dropped && (dropped->body == aFirst || dropped->body == aSecond))
                    dropped->touching = true;
        });
    }

    void arena_view::place_soldiers()
    {
        // the living: capsules from their knees to the tops of their heads (standing or kneeling), moved by the match (kinematic: they
        // push rifles, rifles don't push them); the dead: none (their rifles fall from where they were)
        auto& physics = iPhysics->ecs();
        auto const& fighters = iMatch.fighters();
        for (std::size_t i = 0u; i < fighters.size(); ++i)
        {
            auto const& f = fighters[i];
            auto& entity = iSoldierBodies[i];
            auto& feet = iSoldierFeet[i];
            if (!f.alive())
            {
                for (auto* e : { &entity, &feet })
                    if (*e != neogfx::game::null_entity)
                    {
                        physics.destroy_entity(*e);
                        *e = neogfx::game::null_entity;
                    }
                continue;
            }
            // (and its feet: kinematic too, kicking paper clips; none while the clips are off: there's nothing else for them to kick)
            if (iPaperClipCount == 0u)
            {
                if (feet != neogfx::game::null_entity)
                {
                    physics.destroy_entity(feet);
                    feet = neogfx::game::null_entity;
                }
            }
            else if (feet == neogfx::game::null_entity)
            {
                neogfx::game::box_collider_3d collider{ FeetMask };
                collider.hull.push_back(neogfx::vec3f{ 0.0f, FeetLow, 0.0f });
                collider.hull.push_back(neogfx::vec3f{ 0.0f, SoldierShins, 0.0f });
                collider.shape = neogfx::game::collider_shape::Hull;
                collider.radius = FeetRadius;
                feet = physics.create_entity(body_archetype(), neogfx::game::rigid_body{ f.feet.as<float>(), 0.0f }, collider);
            }
            if (feet != neogfx::game::null_entity)
            {
                auto& body = physics.component<neogfx::game::rigid_body>().entity_record_no_lock(feet);
                body.position = f.feet.as<float>();
                body.velocity = f.velocity.as<float>();
            }
            // (kneeling or not: the capsule changed only as it kneels or stands, not as it eases down or up)
            auto const top = static_cast<float>(f.crouch < 0.5 ? match::Height : match::CrouchHeight) - SoldierRadius;
            if (entity == neogfx::game::null_entity)
            {
                neogfx::game::box_collider_3d collider{ SoldierMask };
                collider.hull.push_back(neogfx::vec3f{ 0.0f, SoldierShins + SoldierRadius, 0.0f });
                collider.hull.push_back(neogfx::vec3f{ 0.0f, top, 0.0f });
                collider.shape = neogfx::game::collider_shape::Hull;
                collider.radius = SoldierRadius;
                // (no mass: kinematic)
                entity = physics.create_entity(body_archetype(), neogfx::game::rigid_body{ f.feet.as<float>(), 0.0f }, collider);
            }
            auto& collider = physics.component<neogfx::game::box_collider_3d>().entity_record_no_lock(entity);
            if (collider.hull[1].y != top)
                collider.hull[1].y = top;
            auto& body = physics.component<neogfx::game::rigid_body>().entity_record_no_lock(entity);
            body.position = f.feet.as<float>();
            body.velocity = f.velocity.as<float>();
        }
    }

    void arena_view::drop_rifle(std::size_t aFighter, std::vector<std::optional<neogfx::mat44>> const& aWorld)
    {
        // a body about its middle (see rifle_centre), from where its hands held it, with some of its momentum, tossed a little to
        // one side and up, tumbling
        remove_rifle(aFighter);
        auto const node = iRigs[aFighter].rifle;
        if (node >= aWorld.size() || !aWorld[node])
            return;
        auto const& held = *aWorld[node];
        auto const& f = iMatch.fighters()[aFighter];
        neogfx::game::rigid_body body{ transform_point(held, rifle_centre()).as<float>(), RifleMass };
        body.angle = sg::scene_graph_3d::euler_angles(sg::scene_graph_3d::rotation_of(held)).as<float>();
        std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
        auto const forward = match::facing(f.yaw);
        vec3 const right{ -forward.z, 0.0, forward.x };
        auto const toss = (unit(iRandom) < 0.5 ? -1.0 : 1.0) * (0.6 + 0.6 * unit(iRandom));
        body.velocity = (vec3{ f.velocity.x * 0.4, 0.0, f.velocity.z * 0.4 } + right * toss + vec3{ 0.0, 0.8 + 0.6 * unit(iRandom), 0.0 }).as<float>();
        std::normal_distribution<scalar> axis{ 0.0, 1.0 };
        vec3 spinAxis{ axis(iRandom), axis(iRandom), axis(iRandom) };
        spinAxis = spinAxis.magnitude() > 1e-6 ? spinAxis.normalized() : vec3{ 1.0, 0.0, 0.0 };
        body.spin = (spinAxis * (4.0 + 4.0 * unit(iRandom))).as<float>();
        neogfx::game::box_collider_3d collider{ rifle_mask(aFighter) };
        collider.hull = neogfx::game::hull_of(iCtRigs[aFighter] ? iCharacterAssets[aFighter]->rifleVertices : iRifleVertices, rifle_centre());
        collider.shape = neogfx::game::collider_shape::Hull;
        collider.radius = 0.0015f;
        iDropped[aFighter] = dropped_rifle{ iPhysics->ecs().create_entity(body_archetype(), body, collider) };
    }

    void arena_view::scatter_paper_clips()
    {
        // oversized paper clips, of any colour and one of a few sizes, lying flat where they fit (on level ground: the floor, or on
        // top of something; not where soldiers spawn, whose feet would come down on them), at any angle; not on another, unless
        // there are more than the floor holds lying flat (over 1000): then on those they'd overlap, flat, on the highest (three deep
        // at most); drawn
        // instanced (GPU instancing: see i_node::instances), a node for each colour, each clip one of its instances; none with a
        // body until disturbed (see update_paper_clips)
        if (iPaperClipMeshes.empty())
        {
            iPaperClipMeshes = add_paper_clips(*iGraph);
            auto const simpler = add_paper_clips(*iGraph, true);
            iPaperClipMeshes.insert(iPaperClipMeshes.end(), simpler.begin(), simpler.end());
        }
        auto const& meshes = iPaperClipMeshes;
        auto const colours = meshes.size() / 2u;
        auto const vertices = sg::mesh_positions(*iGraph, meshes[0]);
        iPaperClipExtent = 0.0;
        for (auto const& v : vertices)
            iPaperClipExtent = std::max(iPaperClipExtent, std::abs(v.x));
        iPaperClipThickness = std::max_element(vertices.begin(), vertices.end(), [](vec3 const& a, vec3 const& b) { return a.y < b.y; })->y;
        // (its farthest point 128 ways: the 26 leave its loops' curves and legs out, a clip upended resting on a face of its hull
        // that cuts through the wire, in the floor; one for each size)
        auto const hull = neogfx::game::hull_of(vertices, vec3{}, 128u);
        iPaperClipHulls.clear();
        for (auto const scale : PaperClipScales)
        {
            iPaperClipHulls.push_back(hull);
            for (auto& point : iPaperClipHulls.back())
                point = point * static_cast<float>(scale);
        }
        auto const& bounds = iLevel.bounds();
        auto const spawns = iLevel.spawn_points();
        bool const stack = iPaperClipCount > 1000u;
        std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
        std::vector<std::vector<sg::i_node::trs_transform>> instances(meshes.size());
        for (std::size_t attempt = 0u; attempt < iPaperClipCount * 40u && iPaperClips.size() < iPaperClipCount; ++attempt)
        {
            vec3 const at{ bounds.min.x + (bounds.max.x - bounds.min.x) * unit(iRandom), bounds.max.y + 1.0, bounds.min.z + (bounds.max.z - bounds.min.z) * unit(iRandom) };
            auto const yaw = 2.0 * std::numbers::pi * unit(iRandom);
            auto const size = std::uniform_int_distribution<std::size_t>{ 0u, PaperClipScales.size() - 1u }(iRandom);
            auto const scale = PaperClipScales[size];
            vec3 const along{ std::cos(yaw), 0.0, -std::sin(yaw) };
            vec3 const across{ -along.z, 0.0, along.x };
            auto const reach = iPaperClipExtent * scale;
            auto const width = reach * 0.3;
            if (std::any_of(spawns.begin(), spawns.end(), [&](neogames::scene::spawn_point const& aSpawn)
                { return std::hypot(aSpawn.position.x - at.x, aSpawn.position.z - at.z) < reach + FeetRadius + 0.5; }))
                continue;
            clip_footprint const mine{ at, along, reach, width };
            std::vector<std::size_t> under;
            near_paper_clips(iPaperClipGrid, at, reach + max_clip_reach(iPaperClipExtent), [&](std::size_t aOther)
            {
                if (overlap(mine, footprint(iPaperClips[aOther], iPaperClipExtent)))
                    under.push_back(aOther);
            });
            if (!under.empty() && !stack)
                continue;
            std::optional<scalar> ground;
            bool fits = true;
            for (auto const& offset : { vec3{}, along * reach + across * width, along * reach - across * width, along * -reach + across * width, along * -reach - across * width })
            {
                auto const hit = iLevel.raycast(at + offset, vec3{ 0.0, -1.0, 0.0 }, bounds.max.y - bounds.min.y + 2.0);
                if (!hit || hit->normal.y < 0.95 || (ground && std::abs(hit->point.y - *ground) > 0.01))
                {
                    fits = false;
                    break;
                }
                ground = hit->point.y;
            }
            if (!fits)
                continue;
            // (flat, on the floor or the highest it overlaps (on the same ground: not on one on top of something beside it); lying
            // on those it touches)
            std::erase_if(under, [&](std::size_t aOther) { return std::abs(iPaperClips[aOther].position.y - *ground) > 0.5; });
            auto const half = iPaperClipThickness * scale;
            auto height = *ground + half + 0.002;
            for (auto const other : under)
                height = std::max(height, iPaperClips[other].position.y + iPaperClipThickness * PaperClipScales[iPaperClips[other].size] + half + 0.002);
            // (three deep at most: deeper, they'd lie in heaps (none quite at rest, as they lie flat on those they overlap), and
            // one disturbed would disturb more and more of them)
            if (height - *ground > 6.0 * iPaperClipThickness * PaperClipScales.back())
                continue;
            auto const colour = std::uniform_int_distribution<std::size_t>{ 0u, colours - 1u }(iRandom);
            auto const index = iPaperClips.size();
            paper_clip clip{ colour, instances[colour].size(), size };
            clip.position = vec3{ at.x, height, at.z };
            clip.rotation = sg::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, yaw);
            clip.cell = paper_clip_cell(clip.position);
            for (auto const other : under)
                if (lies_on(clip, iPaperClips[other], iPaperClipThickness))
                {
                    clip.supports.push_back(other);
                    iPaperClips[other].dependents.push_back(index);
                }
            iPaperClipGrid[clip.cell].push_back(index);
            instances[colour].push_back(sg::i_node::trs_transform{ clip.position, clip.rotation, vec3{ scale, scale, scale } });
            iPaperClips.push_back(std::move(clip));
        }
        // (two nodes for each colour, near and far (all far until posed: see detail_paper_clips), added as it first has clips, kept as they're turned off and on again; one without instances is
        // hidden (see pose): it would be drawn once, where it is)
        auto& roots = iGraph->scene(iGraph->active_scene()).nodes();
        iPaperClipNodes.resize(meshes.size(), sg::invalid_index);
        for (std::size_t n = 0u; n < meshes.size(); ++n)
        {
            auto const colour = n % colours;
            if (iPaperClipNodes[n] == sg::invalid_index)
            {
                if (instances[colour].empty())
                    continue;
                iPaperClipNodes[n] = iGraph->add_node("paper clips", sg::i_node::trs_transform{}, sg::invalid_index, meshes[n]);
                roots.push_back(iPaperClipNodes[n]);
            }
            auto& nodeInstances = iGraph->node(iPaperClipNodes[n]).instances();
            nodeInstances.clear();
            if (n >= colours)
                for (auto const& instance : instances[colour])
                    nodeInstances.push_back(instance);
        }
        iPaperClipInstances.assign(meshes.size(), {});
        for (std::size_t index = 0u; index < iPaperClips.size(); ++index)
            iPaperClipInstances[iPaperClips[index].colour + colours].push_back(index);
        iGraph->touch();
    }

    void arena_view::set_paper_clips(std::size_t aCount)
    {
        // those there gone: the bodies of those awake from the physics world, their nodes left without instances (hidden: see
        // pose); then as many as chosen scattered afresh; none: the soldiers' feet gone too, which kick only them (see place_soldiers)
        if (aCount == iPaperClipCount && (aCount == 0u || !iPaperClips.empty()))
            return;
        for (auto const& clip : iPaperClips)
            if (clip.body != neogfx::game::null_entity)
                iPhysics->ecs().destroy_entity(clip.body);
        iPaperClips.clear();
        iPaperClipGrid.clear();
        iAwakePaperClips.clear();
        iPaperClipInstances.clear();
        for (auto node : iPaperClipNodes)
            if (node != sg::invalid_index)
                iGraph->node(node).instances().clear();
        iPaperClipCount = aCount;
        if (aCount != 0u)
            scatter_paper_clips();
        iGraph->touch();
    }

    sg::index arena_view::paper_clip_node(paper_clip const& aClip) const
    {
        return iPaperClipNodes[aClip.colour + (aClip.fine ? 0u : iPaperClipNodes.size() / 2u)];
    }

    void arena_view::detail_paper_clips()
    {
        // (thousands of clips in full, in the view and in every shadow cascade, are tens of millions of triangles a frame) those that
        // came near the eye, or left, moved to their colour's other node, the last of the instances there taking their place
        for (std::size_t index = 0u; index < iPaperClips.size(); ++index)
        {
            auto& clip = iPaperClips[index];
            auto const& at = (clip.body != neogfx::game::null_entity ? clip.previous : clip.position);
            // (a little further to leave than to come, so as not to flicker between them)
            bool const fine = (at - iEye).magnitude() < PaperClipDetailDistance * (clip.fine ? 1.1 : 1.0);
            if (fine == clip.fine)
                continue;
            auto const colours = iPaperClipNodes.size() / 2u;
            auto& from = iGraph->node(paper_clip_node(clip)).instances();
            auto& fromClips = iPaperClipInstances[clip.colour + (clip.fine ? 0u : colours)];
            auto const instance = from[clip.instance];
            from[clip.instance] = from[from.size() - 1u];
            fromClips[clip.instance] = fromClips.back();
            iPaperClips[fromClips.back()].instance = clip.instance;
            from.pop_back();
            fromClips.pop_back();
            clip.fine = fine;
            auto& to = iGraph->node(paper_clip_node(clip)).instances();
            clip.instance = to.size();
            to.push_back(instance);
            iPaperClipInstances[clip.colour + (clip.fine ? 0u : colours)].push_back(index);
        }
    }

    void arena_view::wake_paper_clip(std::size_t aClip)
    {
        // a body made for it, where it lies; and for what it lies on (with no bodies, it would fall through them), and what they
        // lie on, and so on down
        std::vector<std::size_t> waking{ aClip };
        while (!waking.empty())
        {
            auto const index = waking.back();
            waking.pop_back();
            auto& clip = iPaperClips[index];
            if (clip.body != neogfx::game::null_entity)
                continue;
            neogfx::game::rigid_body body{ clip.position.as<float>(), PaperClipMass };
            body.angle = sg::scene_graph_3d::euler_angles(clip.rotation).as<float>();
            neogfx::game::box_collider_3d collider{ PaperClipMask };
            collider.hull = iPaperClipHulls[clip.size];
            collider.shape = neogfx::game::collider_shape::Hull;
            collider.radius = 0.0015f;
            // (their contacts not reported (not with each other, or the ground), but with a dropped rifle: see settle_rifle)
            collider.reportContacts = false;
            clip.body = iPhysics->ecs().create_entity(body_archetype(), body, collider);
            clip.checked = clip.position;
            clip.checkedAngle = body.angle;
            clip.still = 0.0;
            clip.previous = clip.position;
            clip.previousAngle = body.angle;
            iAwakePaperClips.push_back(index);
            waking.insert(waking.end(), clip.supports.begin(), clip.supports.end());
        }
    }

    void arena_view::rest_paper_clip(std::size_t aClip)
    {
        // its body gone, it lies where its body was: its square, and what it lies on, as it lies now
        auto& clip = iPaperClips[aClip];
        auto& physics = iPhysics->ecs();
        auto const& body = physics.component<neogfx::game::rigid_body>().entity_record_no_lock(clip.body);
        clip.position = body.position.as<scalar>();
        clip.rotation = sg::scene_graph_3d::rotation_of(neogfx::game::to_transformation_matrix(body).as<scalar>());
        physics.destroy_entity(clip.body);
        clip.body = neogfx::game::null_entity;
        auto const scale = PaperClipScales[clip.size];
        iGraph->node(paper_clip_node(clip)).instances()[clip.instance] = sg::i_node::trs_transform{ clip.position, clip.rotation, vec3{ scale, scale, scale } };
        if (auto const cell = paper_clip_cell(clip.position); cell != clip.cell)
        {
            std::erase(iPaperClipGrid[clip.cell], aClip);
            clip.cell = cell;
            iPaperClipGrid[cell].push_back(aClip);
        }
        for (auto const other : clip.supports)
            std::erase(iPaperClips[other].dependents, aClip);
        clip.supports.clear();
        auto const mine = footprint(clip, iPaperClipExtent);
        // (by its hull, as it lies (tilted, its middle is higher than if it lay flat): its lowest point, and others' highest)
        auto const extreme = [&](paper_clip const& aClip, bool aHighest)
        {
            auto const placement = sg::i_node::to_matrix(sg::i_node::trs_transform{ aClip.position, aClip.rotation, vec3{ 1.0, 1.0, 1.0 } });
            auto result = aHighest ? -std::numeric_limits<scalar>::infinity() : std::numeric_limits<scalar>::infinity();
            for (auto const& point : iPaperClipHulls[aClip.size])
            {
                auto const y = (placement * point.as<scalar>()).y;
                result = aHighest ? std::max(result, y) : std::min(result, y);
            }
            return result;
        };
        auto const lowest = extreme(clip, false);
        near_paper_clips(iPaperClipGrid, clip.position, iPaperClipExtent * PaperClipScales[clip.size] + max_clip_reach(iPaperClipExtent), [&](std::size_t aOther)
        {
            if (aOther == aClip)
                return;
            auto& other = iPaperClips[aOther];
            // (awake: where its body is now)
            paper_clip where{ other.colour, other.instance, other.size };
            where.position = other.position;
            where.rotation = other.rotation;
            if (other.body != neogfx::game::null_entity)
            {
                auto const& otherBody = physics.component<neogfx::game::rigid_body>().entity_record_no_lock(other.body);
                where.position = otherBody.position.as<scalar>();
                where.rotation = sg::scene_graph_3d::from_euler_angles(otherBody.angle.as<scalar>());
            }
            if (where.position.y < clip.position.y && overlap(mine, footprint(where, iPaperClipExtent)) && lowest < extreme(where, true) + 0.02)
            {
                clip.supports.push_back(aOther);
                other.dependents.push_back(aClip);
            }
        });
    }

    void arena_view::update_paper_clips(scalar aDelta)
    {
        // (before the physics world is stepped) the paper clips near anything that could move them woken: the living soldiers (from
        // their feet to their heads, and where they'll be in a moment), rifles dropped, and the dead's bones; those lying on one that
        // has moved woken (before they're left in the air); and (four times a second) those still for half a second, with nothing near
        // (further than to wake them: not woken again at once) and none still awake lying on them, rested
        if (iPaperClips.empty())
            return;
        auto& physics = iPhysics->ecs();
        auto& bodies = physics.component<neogfx::game::rigid_body>();
        // (what could move them: each an upright segment (a point, if it has no height) and how far from it it reaches)
        struct disturber
        {
            vec3 at;
            scalar height;
            scalar reach;
            scalar distance(vec3 const& aPoint) const
            {
                auto const across = std::hypot(aPoint.x - at.x, aPoint.z - at.z);
                auto const up = aPoint.y < at.y ? at.y - aPoint.y : aPoint.y > at.y + height ? aPoint.y - (at.y + height) : 0.0;
                return std::hypot(across, up) - reach;
            }
        };
        std::vector<disturber> disturbers;
        auto const add = [&](neogfx::game::entity_id aEntity, scalar aHeight, scalar aReach)
        {
            if (aEntity == neogfx::game::null_entity || !bodies.has_entity_record_no_lock(aEntity))
                return;
            auto const& body = bodies.entity_record_no_lock(aEntity);
            disturbers.push_back(disturber{ body.position.as<scalar>(), aHeight, aReach });
        };
        // (a soldier: from under its feet to its head, and where it'll be in a tenth of a second)
        for (auto const feet : iSoldierFeet)
            if (feet != neogfx::game::null_entity && bodies.has_entity_record_no_lock(feet))
            {
                auto const& body = bodies.entity_record_no_lock(feet);
                auto const at = body.position.as<scalar>() + vec3{ 0.0, FeetLow, 0.0 };
                for (auto const ahead : { 0.0, 0.1 })
                    disturbers.push_back(disturber{ at + body.velocity.as<scalar>() * ahead, match::Height - FeetLow, SoldierRadius + 0.1 });
            }
        for (auto const& dropped : iDropped)
            if (dropped)
                add(dropped->body, 0.0, 0.8);
        for (auto const& dead : iDeadBodies)
            if (dead)
                for (auto const bone : dead->ragdoll.physics.bodies)
                    add(bone, 0.0, 0.4);
        auto const maxReach = max_clip_reach(iPaperClipExtent);
        for (auto const& d : disturbers)
            near_paper_clips(iPaperClipGrid, d.at, d.reach + maxReach, [&](std::size_t aClip)
            {
                auto const& clip = iPaperClips[aClip];
                if (clip.body == neogfx::game::null_entity && d.distance(clip.position) < iPaperClipExtent * PaperClipScales[clip.size])
                    wake_paper_clip(aClip);
            });
        for (std::size_t k = 0u; k < iAwakePaperClips.size(); ++k)
        {
            auto& clip = iPaperClips[iAwakePaperClips[k]];
            auto const& body = bodies.entity_record_no_lock(clip.body);
            // (moved more than it would settling: left as they lay, they'd be in the air, or in it)
            if ((body.position.as<scalar>() - clip.checked).magnitude() > 0.03 || turned_more_than(clip.checkedAngle, body.angle, 0.15f))
            {
                clip.checked = body.position.as<scalar>();
                clip.checkedAngle = body.angle;
                auto const dependents = clip.dependents;
                for (auto const other : dependents)
                    wake_paper_clip(other);
            }
            // (still: barely moved since a frame ago (by where it is, not its velocity: an engine's may have one at rest, held up by
            // others, still falling, each step, as it holds it up))
            auto const position = body.position.as<scalar>();
            clip.still = (position - clip.previous).magnitude() < 0.15 * aDelta && !turned_more_than(clip.previousAngle, body.angle, 0.3f * static_cast<float>(aDelta)) ?
                clip.still + aDelta : 0.0;
            clip.previous = position;
            clip.previousAngle = body.angle;
        }
        iPaperClipRestIn -= aDelta;
        if (iPaperClipRestIn > 0.0)
            return;
        iPaperClipRestIn = 0.25;
        // (where those awake are now, and which squares they're in)
        std::unordered_map<std::size_t, paper_clip> where;
        std::unordered_map<std::int64_t, std::vector<std::size_t>> awake;
        for (auto const index : iAwakePaperClips)
        {
            auto const& clip = iPaperClips[index];
            auto const& body = bodies.entity_record_no_lock(clip.body);
            paper_clip now{ clip.colour, clip.instance, clip.size };
            now.position = body.position.as<scalar>();
            now.rotation = sg::scene_graph_3d::from_euler_angles(body.angle.as<scalar>());
            awake[paper_clip_cell(now.position)].push_back(index);
            where.emplace(index, std::move(now));
        }
        std::vector<std::size_t> resting;
        std::unordered_set<std::size_t> staying;
        for (auto const index : iAwakePaperClips)
        {
            auto const& clip = iPaperClips[index];
            auto const& now = where.at(index);
            auto const reach = iPaperClipExtent * PaperClipScales[clip.size];
            if (clip.still >= 0.5 && std::none_of(disturbers.begin(), disturbers.end(),
                [&](disturber const& d) { return d.distance(now.position) < reach + 0.25; }))
                resting.push_back(index);
            else
                staying.insert(index);
        }
        std::vector<std::size_t> rested;
        for (auto const index : resting)
        {
            auto const& lying = where.at(index);
            auto const mine = footprint(lying, iPaperClipExtent);
            bool held = false;
            near_paper_clips(awake, lying.position, iPaperClipExtent * PaperClipScales[lying.size] + maxReach, [&](std::size_t aOther)
            {
                if (!held && aOther != index && staying.contains(aOther))
                {
                    auto const& other = where.at(aOther);
                    held = overlap(mine, footprint(other, iPaperClipExtent)) && lies_on(other, lying, iPaperClipThickness);
                }
            });
            if (held)
                staying.insert(index);
            else
                rested.push_back(index);
        }
        for (auto const index : rested)
            rest_paper_clip(index);
        std::erase_if(iAwakePaperClips, [&](std::size_t aClip) { return !staying.contains(aClip); });
    }

    void arena_view::play_shot(vec3 const& aFrom, bool aOwn, bool aPlasma)
    {
        if (iAudio == nullptr || iRifleSound == nullptr)
            return;
        bool const plasma = aPlasma && iPlasmaSound != nullptr;
        // (quieter the further away: full at the camera, half at 10 m, a quarter at 30 m; its tail (it's all but silent after
        // RifleSoundLength) not played)
        auto const distance = aOwn ? 0.0 : (aFrom - iEye).magnitude();
        auto const gain = static_cast<float>(1.0 / (1.0 + distance / 10.0));
        if (iRifleVoices.size() >= RifleVoices)
        {
            iAudio->stop(iRifleVoices.front());
            iRifleVoices.erase(iRifleVoices.begin());
        }
        if (plasma)
            iRifleVoices.push_back(iAudio->play(*iPlasmaSound, PlasmaSoundFrom, std::chrono::duration<double>{ PlasmaSoundLength }, gain * PlasmaSoundGain));
        else
            iRifleVoices.push_back(iAudio->play(*iRifleSound, 0ULL, std::chrono::duration<double>{ RifleSoundLength }, gain));
    }

    void arena_view::make_dead_body(std::size_t aFighter, std::vector<std::optional<neogfx::mat44>> const& aWorld)
    {
        // pushed away from whoever killed it (its killer the newest in the kill feed to have killed it), harder by a headshot;
        // a fall pushes it nowhere; its ragdoll's bodies collide with the level and the rifles, not with the living or each other
        constexpr std::uint64_t RagdollMask = 0x1ull;
        remove_dead_body(aFighter);
        auto const& fighters = iMatch.fighters();
        auto const& f = fighters[aFighter];
        vec3 push;
        bool headshot = false;
        auto const& feed = iMatch.kill_feed();
        for (auto k = feed.rbegin(); k != feed.rend(); ++k)
            if (k->victim == f.name)
            {
                headshot = k->headshot;
                for (auto const& killer : fighters)
                    if (killer.name == k->killer)
                    {
                        auto const away = vec3{ f.feet.x - killer.feet.x, 0.0, f.feet.z - killer.feet.z };
                        if (away.magnitude() > 1e-3)
                            push = away.normalized() * (headshot ? 3.0 : 2.2);
                    }
                break;
            }
        std::uniform_int_distribution<std::uint32_t> seed;
        iDeadBodies[aFighter] = dead_body{ make_ragdoll(iPhysics->ecs(), iSkeletons[aFighter], aWorld, vec3{ f.velocity.x, 0.0, f.velocity.z }, push, headshot,
            RagdollMask, seed(iRandom)), iGraph->node(iRigs[aFighter].root).trs() };
    }

    void arena_view::remove_dead_body(std::size_t aFighter)
    {
        if (!iDeadBodies[aFighter])
            return;
        neogfx::game::destroy_ragdoll(iPhysics->ecs(), iDeadBodies[aFighter]->ragdoll.physics);
        iDeadBodies[aFighter] = std::nullopt;
    }

    void arena_view::throw_sparks(vec3 const& aPoint, vec3 const& aNormal, int aCount)
    {
        // (thrown out, more or less the way the surface faces, fast; short lived)
        iSparks.emit(iRandom, aPoint, aNormal, aCount, 0.6, 2.0, 6.0, 0.25, 0.6);
    }

    bool arena_view::cyborg(std::size_t aFighter) const
    {
        // (the blue team's: cyborgs, whatever they're drawn as)
        return aFighter < iMatch.fighters().size() && iMatch.fighters()[aFighter].team == "blue";
    }

    void arena_view::remove_rifle(std::size_t aFighter)
    {
        if (!iDropped[aFighter])
            return;
        iPhysics->ecs().destroy_entity(iDropped[aFighter]->body);
        iDropped[aFighter] = std::nullopt;
    }

    void arena_view::settle_rifle(dropped_rifle& aRifle, scalar aDelta)
    {
        // once it has come down on something, its tumbling dies away and it topples onto its side, pointing the way it lies, on
        // whichever side was up, as what it lies on would turn it: about its lowest point, which stays where it is while it touches
        // something (turned about its middle, it would be lifted off what it lies on and left to fall back, again and again)
        bool const touching = std::exchange(aRifle.touching, false);
        aRifle.landed = aRifle.landed || touching;
        if (!aRifle.landed)
            return;
        auto& physics = iPhysics->ecs();
        auto& body = physics.component<neogfx::game::rigid_body>().entity_record_no_lock(aRifle.body);
        auto const& hull = physics.component<neogfx::game::box_collider_3d>().entity_record_no_lock(aRifle.body).hull;
        auto const lowest = [&](neogfx::mat44 const& aOrientation)
        {
            auto result = std::numeric_limits<scalar>::max();
            for (auto const& point : hull)
                result = std::min(result, transform_point(aOrientation, point.as<scalar>()).y);
            return result;
        };
        body.spin = body.spin * static_cast<float>(std::exp(-10.0 * aDelta));
        auto const orientation = neogfx::game::to_transformation_matrix(body, false).as<scalar>();
        auto const along = transform_point(orientation, vec3{ 0.0, 0.0, -1.0 });
        auto const side = transform_point(orientation, vec3{ 1.0, 0.0, 0.0 });
        auto const flat = sg::scene_graph_3d::multiply(sg::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, std::atan2(-along.x, -along.z)),
            sg::scene_graph_3d::axis_angle(vec3{ 0.0, 0.0, 1.0 }, side.y >= 0.0 ? std::numbers::pi / 2.0 : -std::numbers::pi / 2.0));
        auto const toppled = sg::i_node::to_matrix(sg::i_node::trs_transform{ vec3{}, sg::scene_graph_3d::nlerp(sg::scene_graph_3d::rotation_of(orientation), flat, std::min(12.0 * aDelta, 1.0)) });
        body.angle = sg::scene_graph_3d::euler_angles(sg::scene_graph_3d::rotation_of(toppled)).as<float>();
        if (touching)
            body.position.y += static_cast<float>(lowest(orientation) - lowest(toppled));
    }

    void arena_view::start_game()
    {
        // the player takes its place (from the bot in it) in a new match
        iMatch.set_player(true);
        iMatch.new_match();
        auto const& fighters = iMatch.fighters();
        iYaw = fighters[0].yaw;
        iPitch = fighters[0].pitch;
        iLastYaw = iYaw;
        iLastPitch = iPitch;
        iWasAlive = true;
        iAim = 0.0;
        iViewKick = 0.0;
        iLandDip = 0.0;
        iRecoilYaw = 0.0;
        iRecoilPitch = 0.0;
        iDamageFlash = 0.0;
        iHitMarker = 0.0;
        iHelpFor = 10.0;
        iSparks.clear();
        iPlasmaSparks.clear();
        for (std::size_t i = 0u; i < fighters.size(); ++i)
        {
            remove_rifle(i);
            remove_dead_body(i);
            iWasAliveFighter[i] = fighters[i].alive();
            iLastAmmo[i] = fighters[i].ammo;
            iFlashFor[i] = 0.0;
        }
        iScreen = screen::Playing;
        iSettings = false;
        iTakeMouse = true;
    }

    void arena_view::pause_game()
    {
        iScreen = screen::Paused;
        iSettings = false;
        iMenuSelection = 0u;
        set_mouse_look(false);
        iFiring = false;
        iAiming = false;
        iLooking = false;
    }

    void arena_view::resume_game()
    {
        iScreen = screen::Playing;
        iSettings = false;
        iLastTick = std::chrono::steady_clock::now();
        iTakeMouse = true;
    }

    std::vector<std::string> arena_view::menu_items() const
    {
        // (the first starts or resumes a game, the second shows the settings, the third exits; in the settings, the physics
        // engine, the language, friendly fire, the paper clips, then back)
        if (iSettings)
            return { tr("Physics: %1%", { physics_engine_name(iPhysics->engine()) }),
                tr("Language: %1%", { shown_language(neogfx::service<neogfx::i_app>().language().to_std_string()) }),
                tr("Friendly fire: %1%", { iFriendlyFire ? tr("On") : tr("Off") }),
                tr("Paperclips: %1%", { iPaperClipCount == 0u ? tr("None") : std::to_string(iPaperClipCount) }), tr("Back") };
        if (iScreen == screen::Paused)
            return { tr("Resume Game"), tr("Settings"), tr("Exit") };
        return { tr("New Game"), tr("Settings"), tr("Exit") };
    }

    neogames::scene::menu arena_view::current_menu() const
    {
        neogames::scene::menu result;
        result.title = tr(iSettings ? "SETTINGS" : iScreen == screen::Paused ? "PAUSED" : "SHOOTER");
        if (iSettings)
            result.subtitle = tr(neogfx::game::available_physics_engines().size() > 1u ? "physics: which engine moves the dropped rifles" :
                "physics: neoGFX was built with no other engines (see NEOGFX_PHYSICS_JOLT etc.)");
        else if (iScreen != screen::Paused)
            result.subtitle = tr("a neoGFX example");
        result.items = menu_items();
        result.selected = iMenuSelection;
        if (iSettings)
            result.hint = tr("Up/Down or the mouse to choose   Left/Right, Enter or click to change   Esc to go back");
        else
            result.hint = tr(iScreen == screen::Paused ? "Up/Down or the mouse to choose   Enter or click to select   Esc to resume" :
                "Up/Down or the mouse to choose   Enter or click to select");
        // (the scene dimmed behind it: a little over the demo, more over a paused game)
        result.dim = iScreen == screen::Paused ? 0.45 : 0.2;
        return result;
    }

    neogames::scene::menu_style arena_view::menu_style() const
    {
        return neogames::scene::menu_style{ *iTitleFont, *iRowFont, *iSmallFont };
    }

    std::optional<std::size_t> arena_view::menu_item_at(point const& aPosition) const
    {
        neogfx::graphics_context gc{ *this, neogfx::graphics_context::type::Unattached };
        return neogames::scene::menu_item_at(gc, client_rect(), current_menu(), menu_style(), aPosition);
    }

    void arena_view::change_setting(std::size_t aItem, int aDirection)
    {
        auto const step = [aDirection](std::size_t aCurrent, std::size_t aCount)
        {
            return (aCurrent + (aDirection < 0 ? aCount - 1u : 1u)) % aCount;
        };
        if (aItem == 0u)
        {
            // the physics engine: those neoGFX was built with; saved for next time
            auto const& engines = neogfx::game::available_physics_engines();
            auto const current = static_cast<std::size_t>(std::distance(engines.begin(), std::find(engines.begin(), engines.end(), iPhysics->engine())));
            set_physics_engine(engines[step(current, engines.size())]);
            iGameSettings->setting(PhysicsEngine).set_value(static_cast<std::uint32_t>(iPhysics->engine()));
            iGameSettings->apply_changes();
        }
        else if (aItem == 1u)
        {
            // the language: English (the untranslated source), then those translations have been loaded for, by tag (the one now
            // in use found by its tag, or its language's: e.g. "de-DE" from the system's locale for "de"); saved for next time
            auto& app = neogfx::service<neogfx::i_app>();
            std::vector<std::string> languages;
            for (auto const& language : app.languages())
                languages.push_back(language.to_std_string());
            std::sort(languages.begin(), languages.end());
            languages.insert(languages.begin(), std::string{});
            auto const now = app.language().to_std_string();
            auto current = static_cast<std::size_t>(std::distance(languages.begin(), std::find(languages.begin(), languages.end(), now)));
            if (current == languages.size())
                current = static_cast<std::size_t>(std::distance(languages.begin(), std::find(languages.begin(), languages.end(), now.substr(0u, now.find('-')))));
            if (current == languages.size())
                current = 0u;
            app.set_language(neogfx::string{ languages[step(current, languages.size())] });
            app.save_language();
        }
        else if (aItem == 2u)
        {
            // friendly fire: off or on (at once, in a game being played); saved for next time
            iFriendlyFire = !iFriendlyFire;
            iMatch.set_friendly_fire(iFriendlyFire);
            iGameSettings->setting(FriendlyFire).set_value(iFriendlyFire);
            iGameSettings->apply_changes();
        }
        else if (aItem == 3u)
        {
            // how many paper clips: none, 250, 500, 1000 or 10,000 (at once: scattered afresh, or gone); saved for next time
            auto const current = static_cast<std::size_t>(std::distance(PaperClipCounts.begin(), std::find(PaperClipCounts.begin(), PaperClipCounts.end(),
                static_cast<std::uint32_t>(iPaperClipCount))));
            auto const next = PaperClipCounts[current < PaperClipCounts.size() ? step(current, PaperClipCounts.size()) : 0u];
            set_paper_clips(next);
            iGameSettings->setting(PaperClips).set_value(next);
            iGameSettings->apply_changes();
        }
    }

    void arena_view::select_menu_item(std::size_t aItem)
    {
        if (iSettings)
        {
            // (a setting: the next; back: to the menu, on Settings)
            if (aItem + 1u < menu_items().size())
                change_setting(aItem, 1);
            else
            {
                iSettings = false;
                iMenuSelection = 1u;
            }
            return;
        }
        if (aItem == 0u)
        {
            if (iScreen == screen::Paused)
                resume_game();
            else
                start_game();
        }
        else if (aItem == 1u)
        {
            iSettings = true;
            iMenuSelection = 0u;
        }
        else if (aItem == 2u)
            iQuitRequested = true;
    }

    void arena_view::chase(scalar aDelta)
    {
        // the demo's camera: over the shoulder of one soldier at a time (see neogames::scene::follow), a new one every ten seconds
        // (or soon after it dies), one in a fight if any is; it cuts between soldiers
        auto const& fighters = iMatch.fighters();
        iChaseFor -= aDelta;
        auto const& current = fighters[iChaseTarget];
        bool const lost = !current.alive() && current.respawnIn < match::RespawnDelay - 2.5;
        if (iChaseFor <= 0.0 || lost)
        {
            std::optional<std::size_t> fighting;
            std::optional<std::size_t> living;
            for (std::size_t n = 1u; n <= fighters.size(); ++n)
            {
                auto const i = (iChaseTarget + n) % fighters.size();
                if (!fighters[i].alive())
                    continue;
                if (!living)
                    living = i;
                if (fighters[i].enemy)
                {
                    fighting = i;
                    break;
                }
            }
            if (fighting || living)
            {
                iChaseTarget = fighting ? *fighting : *living;
                iChase.cut = true;
            }
            iChaseFor = 10.0;
        }
        auto const& f = fighters[iChaseTarget];
        neogames::scene::follow(iLevel, iChase, f.eye(), f.yaw, f.pitch, aDelta);
    }

    void arena_view::paint_menu(neogfx::i_graphics_context& aGc) const
    {
        neogames::scene::paint_menu(aGc, client_rect(), current_menu(), menu_style());
    }

    void arena_view::mouse_button_clicked(neogfx::mouse_button aButton, const point& aPosition, neogfx::key_modifier aKeyModifier)
    {
        widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        set_focus();
        iLastMouse = aPosition;
        if (iScreen != screen::Playing)
        {
            // (a menu's item clicked)
            if (aButton == neogfx::mouse_button::Left)
                if (auto const item = menu_item_at(aPosition))
                    select_menu_item(*item);
            return;
        }
        if (aButton == neogfx::mouse_button::Left)
        {
            // the click that takes the mouse for mouse look doesn't fire
            bool const takeMouse = !mouse_look() && !iNoPointerLock;
            if (takeMouse)
                set_mouse_look(true);
            iFiring = !takeMouse || !mouse_look();
        }
        else if (aButton == neogfx::mouse_button::Right)
        {
            // (down the sights while looking with the mouse, else dragging to look)
            if (mouse_look())
                iAiming = true;
            else
                iLooking = true;
        }
    }

    void arena_view::mouse_button_double_clicked(neogfx::mouse_button aButton, const point& aPosition, neogfx::key_modifier aKeyModifier)
    {
        mouse_button_clicked(aButton, aPosition, aKeyModifier);
    }

    void arena_view::mouse_button_released(neogfx::mouse_button aButton, const point& aPosition)
    {
        widget::mouse_button_released(aButton, aPosition);
        if (aButton == neogfx::mouse_button::Left)
            iFiring = false;
        else if (aButton == neogfx::mouse_button::Right)
        {
            iAiming = false;
            iLooking = false;
        }
    }

    void arena_view::mouse_moved(const point& aPosition, neogfx::key_modifier aKeyModifier)
    {
        widget::mouse_moved(aPosition, aKeyModifier);
        auto const dx = aPosition.x - iLastMouse.x;
        auto const dy = aPosition.y - iLastMouse.y;
        iLastMouse = aPosition;
        if (iScreen != screen::Playing)
        {
            // (a menu's item under the pointer is selected)
            if (auto const item = menu_item_at(aPosition))
                iMenuSelection = *item;
            return;
        }
        if (!iLooking)
            return;
        iYaw -= dx * 0.004;
        iPitch = std::clamp(iPitch - dy * 0.004, -1.45, 1.45);
    }

    bool arena_view::mouse_wheel_scrolled(neogfx::mouse_wheel, const point&, neogfx::delta, neogfx::key_modifier)
    {
        return true; // (no camera zoom)
    }

    void arena_view::paint_hud(neogfx::i_graphics_context& aGc) const
    {
        // n.b. a canvas's logical coordinates are game coordinates: y up, origin at the bottom left
        auto const area = client_rect();
        scalar const w = area.width();
        scalar const h = area.height();
        scalar const margin = 16.0;
        auto const to_gc = [h](point const& aPoint) { return point{ aPoint.x, h - aPoint.y }; };
        auto const& font = *iFont;
        auto const& large = *iLargeFont;
        enum class align { Left, Centre, Right };
        auto text = [&](std::string const& aText, neogfx::font const& aFont, color const& aColor, scalar aX, scalar aY, align aAlign = align::Left)
        {
            neogfx::string const label{ aText };
            auto const extents = aGc.text_extent(label, aFont);
            auto x = aX;
            if (aAlign == align::Centre)
                x -= extents.cx / 2.0;
            else if (aAlign == align::Right)
                x -= extents.cx;
            // (the outline fades with the text: a faded label is fainter, not darker)
            aGc.draw_text(point{ x, aY }, label, aFont, neogfx::text_format{ aColor, neogfx::text_effect{ neogfx::text_effect_type::Outline, color::Black.with_alpha(aColor.alpha<scalar>()), 2.0 } });
            return extents;
        };
        auto const lineHeight = aGc.text_extent(neogfx::string{ "0" }, font).cy;

        auto const fieldOfView = neogfx::to_rad(HipFieldOfView + (AimFieldOfView - HipFieldOfView) * iAim);
        // (how many pixels a length is, at a distance)
        auto const pixels = [&](scalar aLength, scalar aDistance) { return aLength / std::max(aDistance, 0.05) / std::tan(fieldOfView / 2.0) * (h / 2.0); };

        // (the effects are painted over the scene, so what's behind a solid is left out: seen from the eye, not behind one (a
        // point on a surface, as an impact's, is a little short of it))
        auto const visible = [&](vec3 const& aPoint)
        {
            auto const toPoint = aPoint - iEye;
            auto const distance = toPoint.magnitude();
            return distance < 0.05 || !iLevel.raycast(iEye, toPoint, distance - 0.05).has_value();
        };

        // tracers: glowing streaks flying from the muzzle to where they strike (in pieces: only those in sight drawn)
        for (auto const& t : iMatch.tracers())
        {
            auto const path = t.to - t.from;
            auto const length = path.magnitude();
            if (length < 1e-3 || t.life <= 0.0)
                continue;
            auto const flown = std::clamp(1.0 - t.ttl / t.life, 0.0, 1.0);
            auto const head = t.from + path * flown;
            auto const tail = head - path * (std::min(4.0, length * flown) / length);
            auto const streak = [&](vec3 const& aFrom, vec3 const& aTo)
            {
                auto const a = project(aFrom);
                auto const b = project(aTo);
                if (!a || !b)
                    return;
                aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xFF, 0x8C, 0x40 }.with_alpha(0.35), 4.0 });
                aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xFF, 0xE0, 0xA8 }.with_alpha(0.9), 1.5 });
            };
            // (each run of pieces in sight drawn as one streak)
            int constexpr Pieces = 8;
            std::optional<vec3> run;
            for (int piece = 0; piece < Pieces; ++piece)
            {
                auto const from = tail + (head - tail) * (static_cast<scalar>(piece) / Pieces);
                auto const to = tail + (head - tail) * (static_cast<scalar>(piece + 1) / Pieces);
                if (visible((from + to) / 2.0))
                {
                    if (!run)
                        run = from;
                    if (piece == Pieces - 1)
                        streak(*run, to);
                }
                else if (run)
                {
                    streak(*run, from);
                    run = std::nullopt;
                }
            }
        }
        // plasma bolts: a white-hot core in a blue glow, trailing a short streak, seen coming from the muzzle (see match::bolt)
        for (auto const& b : iMatch.bolts())
        {
            auto const fromMuzzle = std::clamp(1.0 - b.flown / 6.0, 0.0, 1.0);
            auto const head = b.position + b.offset * fromMuzzle;
            auto const tail = head - b.direction * std::min(0.9, b.flown + match::BoltGlow);
            if (!visible(head))
                continue;
            auto const a = project(head);
            auto const t = project(tail);
            if (!a || !t)
                continue;
            auto const glow = std::max(pixels(0.09, (head - iEye).magnitude()), 2.0);
            aGc.fill_circle(to_gc(*a), glow * 2.2, color{ 0x30, 0x80, 0xFF }.with_alpha(0.18));
            aGc.draw_line(to_gc(*t), to_gc(*a), neogfx::pen{ color{ 0x40, 0x9C, 0xFF }.with_alpha(0.35), std::max(glow * 1.6, 3.0) });
            aGc.draw_line(to_gc(*t), to_gc(*a), neogfx::pen{ color{ 0x90, 0xD4, 0xFF }.with_alpha(0.8), std::max(glow * 0.7, 1.5) });
            aGc.fill_circle(to_gc(*a), glow, color{ 0xE8, 0xF6, 0xFF }.with_alpha(0.95));
        }
        // impacts: dust thrown up from the surface (or a red mist from a fighter), spreading and fading; a bolt's, a blue flash
        // swelling and fading
        for (auto const& i : iMatch.impacts())
        {
            auto const age = match::ImpactTime - i.ttl;
            auto const fade = std::clamp(i.ttl / match::ImpactTime, 0.0, 1.0);
            if (i.plasma)
            {
                auto const at = i.point + i.normal * 0.04;
                auto const shown = project(at);
                if (!shown || !visible(at))
                    continue;
                auto const distance = (at - iEye).magnitude();
                auto const flash = fade * fade;
                aGc.fill_circle(to_gc(*shown), std::max(pixels(0.08 + age * 0.9, distance), 1.0), color{ 0x40, 0x9C, 0xFF }.with_alpha(0.35 * flash));
                aGc.fill_circle(to_gc(*shown), std::max(pixels(0.05 + age * 0.25, distance), 1.0), color{ 0xD8, 0xF0, 0xFF }.with_alpha(0.9 * flash * flash));
                continue;
            }
            auto const spread = (i.flesh ? 0.03 + age * 0.25 : 0.04 + age * 0.45);
            vec3 const drift{ 0.0, age * 0.25, 0.0 };
            for (int puff = 0; puff < 3; ++puff)
            {
                auto const at = i.point + i.normal * (spread * (0.4 + 0.3 * puff)) + drift * (0.5 + 0.5 * puff);
                auto const shown = project(at);
                if (!shown || !visible(at))
                    continue;
                auto const radius = pixels(spread * (1.0 - 0.2 * puff), (at - iEye).magnitude());
                if (radius < 0.5)
                    continue;
                // (a cyborg hit: a puff of grey smoke, not blood)
                bool const metal = i.fighter && cyborg(*i.fighter);
                auto const tint = metal ? color{ 0x8C, 0x8C, 0x90 } : i.flesh ? color{ 0x8A, 0x12, 0x10 } : color{ 0xB4, 0xA8, 0x94 };
                aGc.fill_circle(to_gc(*shown), radius, tint.with_alpha(fade * (metal ? 0.3 : i.flesh ? 0.55 : 0.4)));
            }
        }
        // sparks: hot streaks (white, cooling to orange) along the way they fly
        for (auto const& s : iSparks.all())
        {
            auto const a = project(s.position);
            auto const b = project(s.position - s.velocity * 0.02);
            if (!a || !b || !visible(s.position))
                continue;
            auto const heat = s.heat();
            aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xFF, 0x9A, 0x30 }.with_alpha(0.5 * heat), 3.0 });
            aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xFF, 0xF4, 0xC8 }.with_alpha(heat), 1.2 });
        }
        // plasma's sparks: blue-white, cooling to blue
        for (auto const& s : iPlasmaSparks.all())
        {
            auto const a = project(s.position);
            auto const b = project(s.position - s.velocity * 0.02);
            if (!a || !b || !visible(s.position))
                continue;
            auto const heat = s.heat();
            aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0x30, 0x88, 0xFF }.with_alpha(0.5 * heat), 3.0 });
            aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xD8, 0xF0, 0xFF }.with_alpha(heat), 1.2 });
        }
        // hurt (and badly hurt): red at the edges of the view
        auto vignette = [&](color const& aColor, scalar aStrength)
        {
            for (int band = 1; band <= 6; ++band)
            {
                auto const depth = std::min(w, h) * 0.035 * band;
                auto const tint = aColor.with_alpha(std::clamp(aStrength * 0.18, 0.0, 1.0));
                aGc.fill_rect(neogfx::rect{ point{ 0.0, 0.0 }, neogfx::size{ w, depth } }, tint);
                aGc.fill_rect(neogfx::rect{ point{ 0.0, h - depth }, neogfx::size{ w, depth } }, tint);
                aGc.fill_rect(neogfx::rect{ point{ 0.0, depth }, neogfx::size{ depth, h - 2.0 * depth } }, tint);
                aGc.fill_rect(neogfx::rect{ point{ w - depth, depth }, neogfx::size{ depth, h - 2.0 * depth } }, tint);
            }
        };
        // the demo: no HUD, only the menu over it (and the statistics, if asked for)
        if (iScreen == screen::MainMenu)
        {
            paint_menu(aGc);
            if (iStatistics)
                paint_statistics(aGc);
            return;
        }
        if (iDamageFlash > 0.0)
            vignette(color{ 0xC0, 0x10, 0x10 }, iDamageFlash * 4.0);
        if (auto const& player = iMatch.fighters()[0]; player.alive() && player.health < 35)
            vignette(color{ 0x80, 0x00, 0x00 }, (1.0 - player.health / 35.0) * 0.8);

        auto const& p = iMatch.fighters()[0];
        point const centre{ w / 2.0, h / 2.0 };
        auto const& small = *iSmallFont;
        color const friendly{ 0x50, 0xE8, 0x78 };
        color const hostile{ 0xFF, 0x40, 0x30 };

        // friends: a chevron in the team's colour over each one's head, with its name when it's in sight and near enough (behind
        // cover, dimmed, so that the player knows where its team is); enemies have none: they're to be spotted
        for (std::size_t i = 1u; i < iMatch.fighters().size(); ++i)
        {
            auto const& f = iMatch.fighters()[i];
            if (!f.alive() || f.team != p.team)
                continue;
            auto const over = f.feet + vec3{ 0.0, f.height() + 0.35, 0.0 };
            auto const shown = project(over);
            if (!shown)
                continue;
            auto const distance = (f.eye() - iEye).magnitude();
            bool const inSight = distance < 1e-3 || !iLevel.raycast(iEye, f.eye() - iEye, distance - 0.05).has_value();
            auto const size = std::clamp(9.0 - distance * 0.08, 5.0, 9.0);
            auto const alpha = inSight ? 0.95 : 0.45;
            auto const at = to_gc(*shown);
            point const left{ at.x - size, at.y + size * 0.9 };
            point const right{ at.x + size, at.y + size * 0.9 };
            aGc.draw_line(left, at, neogfx::pen{ color::Black.with_alpha(alpha * 0.8), 4.5 });
            aGc.draw_line(at, right, neogfx::pen{ color::Black.with_alpha(alpha * 0.8), 4.5 });
            aGc.draw_line(left, at, neogfx::pen{ team_color(f.team).with_alpha(alpha), 2.5 });
            aGc.draw_line(at, right, neogfx::pen{ team_color(f.team).with_alpha(alpha), 2.5 });
            if (inSight && distance < 30.0)
                text(shown_name(f.name), small, team_color(f.team).with_alpha(alpha), at.x, at.y + size + 4.0, align::Centre);
        }

        if (p.alive())
        {
            // who the aim is on (if anyone, in sight): the crosshair turns green on a friend, red on an enemy, and names them
            auto const target = aimed_at(iMatch, iLevel, iEye, match::facing(iYaw + iRecoilYaw, iPitch + iRecoilPitch));
            std::optional<color> identified;
            if (target && target->second < 80.0)
            {
                auto const& f = iMatch.fighters()[target->first];
                bool const isFriend = f.team == p.team;
                identified = isFriend ? friendly : hostile;
                text(isFriend ? tr("%1%  (friendly)", { shown_name(f.name) }) : shown_name(f.name), small, *identified, centre.x, centre.y - 34.0, align::Centre);
            }
            // crosshair, its gap the weapon's spread (fading out down the sights, where the iron sights are used, but for a dot when
            // someone is identified; none while sprinting), and a hit marker
            auto const gap = 3.0 + std::tan(2.0 * p.spread) / std::tan(fieldOfView / 2.0) * (h / 2.0);
            auto const crosshair = (1.0 - iAim) * (p.sprinting ? 0.0 : 0.9);
            if (crosshair > 0.0)
                for (auto const& d : { point{ 1.0, 0.0 }, point{ -1.0, 0.0 }, point{ 0.0, 1.0 }, point{ 0.0, -1.0 } })
                    aGc.draw_line(centre + d * gap, centre + d * (gap + 8.0), neogfx::pen{ identified.value_or(color::White).with_alpha(crosshair), 2.0 });
            if (identified && iAim > 0.5)
                aGc.fill_circle(centre, 2.0, identified->with_alpha((iAim - 0.5) * 2.0));
            if (iHitMarker > 0.0)
                for (auto const& d : { point{ 1.0, 1.0 }, point{ -1.0, 1.0 }, point{ 1.0, -1.0 }, point{ -1.0, -1.0 } })
                    aGc.draw_line(centre + d * 7.0, centre + d * 14.0, neogfx::pen{ color{ 0xFF, 0x50, 0x40 }, 2.0 });
            // health
            scalar const barWidth = 220.0;
            aGc.fill_rect(neogfx::rect{ point{ margin, margin }, neogfx::size{ barWidth, 14.0 } }, color{ 0x00, 0x00, 0x00, 0x90 });
            aGc.fill_rect(neogfx::rect{ point{ margin + 2.0, margin + 2.0 }, neogfx::size{ (barWidth - 4.0) * std::clamp(p.health / 100.0, 0.0, 1.0), 10.0 } },
                p.health > 35 ? color{ 0x60, 0xE0, 0x70 } : color{ 0xFF, 0x50, 0x40 });
            text(tr("HEALTH %1%", { std::to_string(std::max(p.health, 0)) }), font, color::White, margin, margin + 18.0);
            // (the player's own team)
            text(tr(p.team == "red" ? "COUNTER-TERRORISTS" : "CYBORGS"), small, team_color(p.team), margin, margin + 18.0 + lineHeight * 1.3);
            // ammunition (the magazine and the rounds spare), and a reload's progress
            auto const low = p.ammo <= match::Magazine / 5;
            text(std::to_string(p.ammo) + " / " + std::to_string(p.reserve), large, low ? color{ 0xFF, 0x50, 0x40 } : color::White,
                w - margin, margin + lineHeight * 1.5, align::Right);
            if (p.reloadIn > 0.0)
            {
                scalar const reloadWidth = 120.0;
                point const at{ centre.x - reloadWidth / 2.0, centre.y - 48.0 };
                aGc.fill_rect(neogfx::rect{ at, neogfx::size{ reloadWidth, 6.0 } }, color{ 0x00, 0x00, 0x00, 0x90 });
                aGc.fill_rect(neogfx::rect{ at + point{ 1.0, 1.0 }, neogfx::size{ (reloadWidth - 2.0) * (1.0 - p.reloadIn / match::ReloadTime), 4.0 } }, color::White);
                text(tr("RELOADING"), font, color::White, centre.x, centre.y - 40.0, align::Centre);
            }
            else if (p.ammo == 0 && p.reserve == 0)
                text(tr("OUT OF AMMO - back to base for more"), font, color{ 0xFF, 0x50, 0x40 }, centre.x, centre.y - 40.0, align::Centre);
        }
        else if (!iMatch.over())
            text(tr("Respawning in %1%", { std::to_string(static_cast<int>(std::ceil(p.respawnIn))) }), large, color::White, centre.x, centre.y, align::Centre);

        // score and time
        auto const top = h - margin - lineHeight * 1.6;
        text(tr("CT %1%", { std::to_string(iMatch.score("red")) }), large, color{ 0x80, 0xB8, 0xFF }, centre.x - 70.0, top, align::Right);
        text(clock_text(iMatch.time_left()), font, color::White, centre.x, top + 6.0, align::Centre);
        text(tr("%1% CYBORGS", { std::to_string(iMatch.score("blue")) }), large, color{ 0xFF, 0x70, 0x60 }, centre.x + 70.0, top);
        text(tr("first to %1%", { std::to_string(iMatch.score_limit()) }), font, color::White.with_alpha(0.7), centre.x, top - lineHeight, align::Centre);
        text(tr("K %1%  D %2%", { std::to_string(p.kills), std::to_string(p.deaths) }), font, color::White, w - margin, margin, align::Right);

        // kill feed
        auto y = h - margin - lineHeight;
        auto const& feed = iMatch.kill_feed();
        for (auto it = feed.rbegin(); it != feed.rend(); ++it)
        {
            auto const line = it->killer.empty() ? tr("%1% fell", { shown_name(it->victim) }) :
                shown_name(it->killer) + "  >  " + shown_name(it->victim) + (it->headshot ? "  " + tr("(headshot)") : std::string{});
            text(line, font, color::White.with_alpha(std::clamp(it->ttl, 0.0, 1.0)), w - margin, y, align::Right);
            y -= lineHeight * 1.2;
        }

        if (iMatch.over())
        {
            text(shown_winner(iMatch.winner()), large, color::White, centre.x, centre.y + 20.0, align::Centre);
            text(tr("Next match in %1%", { std::to_string(static_cast<int>(std::ceil(iMatch.next_match_in()))) }), font, color::White, centre.x, centre.y - 10.0, align::Centre);
        }
        if (iScreen == screen::Playing && iHelpFor > 0.0)
        {
            // (the movement keys as the keyboard's layout labels them (e.g. AZERTY's Z/Q/S/D): they're found by where they are)
            auto help = tr("click to look with the mouse   Esc menu   W/A/S/D move   Shift sprint   Ctrl/C crouch   Space jump   left button fire   right button aim   R reload   F1 help   F3 statistics   F4 lighting   (friends: chevrons; crosshair red on an enemy)");
            auto const& keyboard = neogfx::service<neogfx::i_keyboard>();
            auto const label = [&](neogfx::scan_code_e aScanCode, char aDefault)
            {
                auto const code = static_cast<std::int32_t>(keyboard.scan_code_to_key_code(aScanCode));
                return code >= 'a' && code <= 'z' ? static_cast<char>(code - 'a' + 'A') : code >= 'A' && code <= 'Z' ? static_cast<char>(code) : aDefault;
            };
            if (auto const keys = help.find("W/A/S/D"); keys != std::string::npos)
                help.replace(keys, 7u, std::string{ label(neogfx::ScanCode_W, 'W'), '/', label(neogfx::ScanCode_A, 'A'), '/',
                    label(neogfx::ScanCode_S, 'S'), '/', label(neogfx::ScanCode_D, 'D') });
            // (on two lines, to fit: split at the gap between keys (three spaces) nearest its middle)
            auto split = std::string::npos;
            for (auto gap = help.find("   "); gap != std::string::npos; gap = help.find("   ", gap + 3u))
                if (split == std::string::npos || std::abs(static_cast<std::ptrdiff_t>(gap) - static_cast<std::ptrdiff_t>(help.size() / 2u)) <
                    std::abs(static_cast<std::ptrdiff_t>(split) - static_cast<std::ptrdiff_t>(help.size() / 2u)))
                    split = gap;
            auto const helpColor = color::White.with_alpha(std::clamp(iHelpFor / 2.0, 0.0, 1.0));
            if (split == std::string::npos)
                text(help, font, helpColor, centre.x, margin + 40.0, align::Centre);
            else
            {
                text(help.substr(0u, split), font, helpColor, centre.x, margin + 40.0 + lineHeight * 1.2, align::Centre);
                text(help.substr(split + 3u), font, helpColor, centre.x, margin + 40.0, align::Centre);
            }
        }
        if (iScreen != screen::Playing)
            paint_menu(aGc);
        if (iStatistics)
            paint_statistics(aGc);
    }

    void arena_view::paint_statistics(neogfx::i_graphics_context& aGc) const
    {
        // F3: the frame rate and times (as Hover Racer's), top left
        auto const area = client_rect();
        auto const& window = root();
        auto lines = neogames::scene::frame_statistics(window.fps(), window.potential_fps(), iFrameMs, area,
            window.device_metrics().horizontal_dpi(), window.device_metrics().vertical_dpi());
        lines.push_back(std::string{ "shadows cascaded   lighting " } + (lighting_model() == neogfx::scene_lighting::PhysicallyBased ? "PBR" : "per vertex") +
            "   soldiers " + std::to_string(iMatch.fighters().size()));
        auto const milliseconds = [](scalar aValue)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(1) << aValue;
            return oss.str();
        };
        // (PhysX on the GPU or the CPU: see physics_world_3d::gpu)
        bool const physX = iPhysics->engine() == neogfx::game::physics_engine::PhysX || iPhysics->engine() == neogfx::game::physics_engine::PhysXGpu;
        lines.push_back("physics " + (physX ? std::string{ iPhysics->gpu() ? "PhysX (GPU)" : "PhysX (CPU)" } : physics_engine_name(iPhysics->engine())) +
            "   " + milliseconds(iPhysicsMs) + " ms   steps " + milliseconds(iPhysicsSteps) +
            (iPhysicsSteps > 0.05 ? "   " + milliseconds(iPhysicsMs / iPhysicsSteps) + " ms a step" : ""));
        // (what the engine says it did in its last step: see physics_world_3d::statistics)
        if (auto const did = iPhysics->statistics())
            lines.push_back("last step   awake " + std::to_string(did->activeBodies) +
                "   pairs " + std::to_string(did->pairs) +
                (iPhysics->gpu() ? "   GPU contacts " + std::to_string(did->gpuContacts) + "   touching on the CPU " + std::to_string(did->cpuPairs) : "") +
                "   waited " + milliseconds(did->waitMs) + " ms");
        // (the paper clips: how many have bodies, and how many of those are moving (not asleep: its engine reports a sleeping body's
        // velocities as zero), and their bookkeeping's time)
        if (!iPaperClips.empty())
        {
            std::size_t moving = 0u;
            auto const& bodies = iPhysics->ecs().component<neogfx::game::rigid_body>();
            for (auto const index : iAwakePaperClips)
            {
                auto const& body = bodies.entity_record_no_lock(iPaperClips[index].body);
                if (body.velocity.magnitude() > 1e-3f || body.spin.magnitude() > 1e-3f)
                    ++moving;
            }
            auto const fine = std::count_if(iPaperClips.begin(), iPaperClips.end(), [](auto const& aClip) { return aClip.fine; });
            lines.push_back("paper clips " + std::to_string(iPaperClips.size()) + "   in full " + std::to_string(fine) + "   with bodies " + std::to_string(iAwakePaperClips.size()) +
                "   moving " + std::to_string(moving) + "   " + milliseconds(iPaperClipsMs) + " ms" + (iHideClips ? "   not drawn (F5)" : "   (F5: don't draw them)"));
        }
        neogames::scene::paint_text_box(aGc, area, lines, neogfx::font{ neogfx::font{}, neogfx::font_style::Bold, 12.0 });
    }
}
