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
#include <fstream>
#include <system_error>
#include <iomanip>
#include <limits>
#include <utility>
#include <numbers>
#include <sstream>

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i18n.hpp>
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
        // with each other and with the level (the match keeps them apart and out of it); the rifles' none
        constexpr scalar PhysicsTimeStep = 1.0 / 120.0;
        constexpr std::uint64_t SoldierMask = neogfx::game::scene_graph_canvas::SceneColliderMask | 0x1ull;
        constexpr std::uint64_t RifleMask = 0x0ull;
        constexpr float RifleMass = 3.5f;       // kg
        constexpr float SoldierRadius = 0.28f;  // (a capsule round the soldier's body: inside the match's box)
        constexpr float SoldierShins = 0.45f;   // (and above its shins: it steps over rifles lying on the ground, rather than pushing
                                                // them along in front of it)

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

        // the keyboard layout chosen (see the settings: AZERTY, else QWERTY), from one session to the next: a file in the app's
        // settings folder (as the app's language is: see neogfx::app::language_file)
        std::filesystem::path keyboard_layout_file()
        {
            auto const folder = neogfx::service<neogfx::i_app>().info().settings_folder().to_std_string();
            return std::filesystem::path{ std::u8string{ folder.begin(), folder.end() } } / "keyboard";
        }

        bool saved_azerty()
        {
            std::ifstream input{ keyboard_layout_file() };
            std::string layout;
            return std::getline(input, layout) && layout.starts_with("AZERTY");
        }

        void save_azerty(bool aAzerty)
        {
            auto const file = keyboard_layout_file();
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream output{ file, std::ios::out | std::ios::trunc };
            output << (aAzerty ? "AZERTY" : "QWERTY") << std::endl;
        }

        // friendly fire (see the settings: off unless chosen), from one session to the next: a file in the app's settings folder
        std::filesystem::path friendly_fire_file()
        {
            auto const folder = neogfx::service<neogfx::i_app>().info().settings_folder().to_std_string();
            return std::filesystem::path{ std::u8string{ folder.begin(), folder.end() } } / "friendly-fire";
        }

        bool saved_friendly_fire()
        {
            std::ifstream input{ friendly_fire_file() };
            std::string setting;
            return std::getline(input, setting) && setting.starts_with("On");
        }

        void save_friendly_fire(bool aFriendlyFire)
        {
            auto const file = friendly_fire_file();
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream output{ file, std::ios::out | std::ios::trunc };
            output << (aFriendlyFire ? "On" : "Off") << std::endl;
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

        // a rifle's collider's points (about its middle: see rifle_centre): its mesh's farthest each way (26 ways), whose hull
        // is the collider
        neogfx::game::vertices rifle_hull(std::vector<vec3> const& aVertices)
        {
            neogfx::game::vertices hull;
            auto const centre = rifle_centre();
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    for (int z = -1; z <= 1; ++z)
                    {
                        if (x == 0 && y == 0 && z == 0)
                            continue;
                        vec3 const direction{ static_cast<scalar>(x), static_cast<scalar>(y), static_cast<scalar>(z) };
                        std::optional<vec3> farthest;
                        for (auto const& v : aVertices)
                            if (!farthest || v.dot(direction) > farthest->dot(direction))
                                farthest = v;
                        if (!farthest)
                            continue;
                        auto const point = (*farthest - centre).as<float>();
                        if (std::find(hull.begin(), hull.end(), point) == hull.end())
                            hull.push_back(point);
                    }
            return hull;
        }

        // a rotation's (a column major, unscaled transformation's) Euler angles, as rigid bodies have them (see rotation_matrix: 
        // about z, then y, then x)
        neogfx::vec3f euler_angles(neogfx::mat44 const& aMatrix)
        {
            // (r(row, column) = aMatrix[column][row])
            auto const r = [&](int aRow, int aColumn) { return aMatrix[aColumn][aRow]; };
            auto const sy = std::clamp(-r(2, 0), -1.0, 1.0);
            auto const ay = std::asin(sy);
            // (n.b. right up to gimbal lock: its terms all scaled by cos y, which atan2 doesn't mind)
            if (std::abs(sy) < 1.0 - 1e-12)
                return vec3{ std::atan2(r(2, 1), r(2, 2)), ay, std::atan2(r(1, 0), r(0, 0)) }.as<float>();
            // (gimbal lock: x taken as 0)
            return vec3{ 0.0, ay, std::atan2(-r(0, 1), r(1, 1)) }.as<float>();
        }

        // a quaternion made unit length again (as rotations are composed, rounding errors build up)
        neogfx::vec4 unit_rotation(neogfx::vec4 const& aRotation)
        {
            return aRotation / std::sqrt(aRotation[0] * aRotation[0] + aRotation[1] * aRotation[1] + aRotation[2] * aRotation[2] + aRotation[3] * aRotation[3]);
        }

        // the rotation (a unit quaternion: x, y, z, w) of a (column major, unscaled) transformation
        neogfx::vec4 rotation_of(neogfx::mat44 const& aMatrix)
        {
            // (r(row, column) = aMatrix[column][row])
            auto const r = [&](int aRow, int aColumn) { return aMatrix[aColumn][aRow]; };
            auto const trace = r(0, 0) + r(1, 1) + r(2, 2);
            neogfx::vec4 q;
            if (trace > 0.0)
            {
                auto const s = std::sqrt(trace + 1.0) * 2.0;
                q = neogfx::vec4{ (r(2, 1) - r(1, 2)) / s, (r(0, 2) - r(2, 0)) / s, (r(1, 0) - r(0, 1)) / s, 0.25 * s };
            }
            else if (r(0, 0) > r(1, 1) && r(0, 0) > r(2, 2))
            {
                auto const s = std::sqrt(1.0 + r(0, 0) - r(1, 1) - r(2, 2)) * 2.0;
                q = neogfx::vec4{ 0.25 * s, (r(0, 1) + r(1, 0)) / s, (r(0, 2) + r(2, 0)) / s, (r(2, 1) - r(1, 2)) / s };
            }
            else if (r(1, 1) > r(2, 2))
            {
                auto const s = std::sqrt(1.0 + r(1, 1) - r(0, 0) - r(2, 2)) * 2.0;
                q = neogfx::vec4{ (r(0, 1) + r(1, 0)) / s, 0.25 * s, (r(1, 2) + r(2, 1)) / s, (r(0, 2) - r(2, 0)) / s };
            }
            else
            {
                auto const s = std::sqrt(1.0 + r(2, 2) - r(0, 0) - r(1, 1)) * 2.0;
                q = neogfx::vec4{ (r(0, 2) + r(2, 0)) / s, (r(1, 2) + r(2, 1)) / s, 0.25 * s, (r(1, 0) - r(0, 1)) / s };
            }
            return unit_rotation(q);
        }

        // a rotation part way to another (normalized linear interpolation: the short way)
        neogfx::vec4 towards(neogfx::vec4 const& aFrom, neogfx::vec4 aTo, scalar aT)
        {
            if (aFrom[0] * aTo[0] + aFrom[1] * aTo[1] + aFrom[2] * aTo[2] + aFrom[3] * aTo[3] < 0.0)
                aTo = -aTo;
            return unit_rotation(aFrom + (aTo - aFrom) * aT);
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
        if (!ecs().archetype_registered(ragdoll_body_archetype()))
            ecs().register_archetype(ragdoll_body_archetype());
        if (!ecs().archetype_registered(ragdoll_joint_archetype()))
            ecs().register_archetype(ragdoll_joint_archetype());
        iSoldierBodies.assign(iMatch.fighters().size(), neogfx::game::null_entity);
        set_physics_engine(preferred_physics_engine());
        iAzerty = saved_azerty();
        iFriendlyFire = saved_friendly_fire();
        iMatch.set_friendly_fire(iFriendlyFire);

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
        // the level as it was made (in Design Studio), a rigged soldier for each fighter (the player's team (red) CTs, if there is
        // their model, the other team (blue) cyborgs, in red), the player's own rifle and hands (first person), and bullet holes (to
        // be placed where rounds strike)
        iGraph = std::make_shared<sg::scene_graph_3d>(sg::scene_graph_model{ iLevel.model() });
        auto& g = *iGraph;
        if (g.active_scene() == sg::invalid_index)
            g.add_scene("arena", {});
        iSoldierAssets = add_soldier_assets(g);
        auto const assets = std::filesystem::path{ aLevel }.parent_path();
        iCtAssets = add_ct_assets(g, (assets / "ct.glb").string(), (assets / "rifle.glb").string());
        auto& roots = g.scene(g.active_scene()).nodes();
        for (auto const& f : iMatch.fighters())
        {
            iRigs.push_back(add_soldier(g, iSoldierAssets, f.name, f.team == "blue"));
            roots.push_back(iRigs.back().root);
            iCtRigs.push_back(std::nullopt);
            iGaits.emplace_back();
            if (iCtAssets && f.team == "red")
                iCtRigs.back() = add_ct(g, *iCtAssets, iRigs.back(), f.name);
            // (its ragdoll's skeleton, for when it dies: a CT's (a human's), else a soldier's (a cyborg's))
            iSkeletons.push_back(iCtRigs.back() ? ct_skeleton(*iCtAssets, *iCtRigs.back()) : soldier_skeleton(iRigs.back()));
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
        for (std::uint32_t p = 0u; p < g.mesh(iSoldierAssets.rifle).primitive_count(); ++p)
        {
            std::uint32_t components = 0u;
            auto const positions = sg::read_accessor(g, g.mesh(iSoldierAssets.rifle).primitive(p).attributes().attribute(sg::vertex_attribute::POSITION), components);
            for (std::size_t v = 0u; v + 2u < positions.size(); v += components)
                iRifleVertices.push_back(vec3{ positions[v], positions[v + 1u], positions[v + 2u] });
        }
        for (auto const& f : iMatch.fighters())
        {
            iDroppedRifles.push_back(g.add_node(f.name + " dropped rifle", vec3{}, identity, one, sg::invalid_index, iSoldierAssets.rifle));
            roots.push_back(iDroppedRifles.back());
            iDroppedCtRifles.push_back(iCtRigs[iDroppedCtRifles.size()] ?
                g.add_node(f.name + " dropped CT rifle", iCtAssets->rifleTransform, iDroppedRifles.back(), iCtAssets->rifle) : sg::invalid_index);
        }
        for (std::size_t i = 0u; i < 64u; ++i)
        {
            iBulletHoles.push_back(g.add_node("bullet hole " + std::to_string(i + 1u), vec3{}, identity, one,
                sg::invalid_index, iSoldierAssets.bulletHole));
            roots.push_back(iBulletHoles.back());
        }
        g.touch();
        set_graph(std::static_pointer_cast<sg::i_scene_graph>(iGraph));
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
        // the soldiers: their strides (see soldier_stride_rate), easing into the air and into a sprint, and their muzzle flashes (as each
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
                iStride[i] += soldier_stride_rate(speed, f.crouch) * delta;
            // (its hips and steps turned to the way it is going; a CT, its clips' cycle)
            turn_legs(iGaits[i], speed, ahead, sideways, f.alive() && f.grounded, delta);
            if (iCtRigs[i])
                advance_ct(*iCtAssets, iGaits[i], speed, f.alive() && f.grounded, delta);
            ease(iAirborne[i], f.alive() && !f.grounded, 6.0);
            ease(iSprint[i], f.alive() && f.sprinting, 5.0);
            iFlashFor[i] = std::max(iFlashFor[i] - delta, 0.0);
            if (f.alive() && f.ammo < iLastAmmo[i])
            {
                iFlashFor[i] = 0.045;
                if (i == 0u)
                    iViewKick = std::min(iViewKick + 0.6, 1.0);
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
        iPhysics->advance(delta);
        // (sparks: flying, falling and dying away)
        for (auto& s : iSparks)
        {
            s.velocity = s.velocity + vec3{ 0.0, -9.81, 0.0 } * delta;
            s.position = s.position + s.velocity * delta;
            s.ttl -= delta;
        }
        std::erase_if(iSparks, [](spark const& s) { return s.ttl <= 0.0; });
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
            // (a cyborg hit: sparks)
            if (impact.fighter && cyborg(*impact.fighter))
                throw_sparks(impact.point, impact.normal, 8);
            if (impact.flesh)
                continue;
            auto const up = std::abs(impact.normal.y) > 0.9 ? vec3{ 0.0, 0.0, 1.0 } : vec3{ 0.0, 1.0, 0.0 };
            auto const facing = sg::scene_graph_3d::multiply(sg::scene_graph_3d::look_at(impact.point, impact.point - impact.normal, up),
                sg::scene_graph_3d::axis_angle(vec3{ 0.0, 0.0, 1.0 }, iRandomRoll));
            iGraph->node(iBulletHoles[iNextBulletHole]).set_trs(sg::i_node::trs_transform{ impact.point + impact.normal * 0.002, facing });
            iNextBulletHole = (iNextBulletHole + 1u) % iBulletHoles.size();
            iBulletHolesUsed = std::max(iBulletHolesUsed, iNextBulletHole == 0u ? iBulletHoles.size() : iNextBulletHole);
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
        // (the letter keys as the keyboard's layout has them: forward and left are W and A (QWERTY), else Z and Q (AZERTY))
        auto const forwardKey = iAzerty ? neogfx::ScanCode_Z : neogfx::ScanCode_W;
        auto const leftKey = iAzerty ? neogfx::ScanCode_Q : neogfx::ScanCode_A;
        bool const up = pressed(iUpKey, key(neogfx::ScanCode_UP) || key(forwardKey));
        bool const down = pressed(iDownKey, key(neogfx::ScanCode_DOWN) || key(neogfx::ScanCode_S));
        bool const menuLeft = pressed(iLeftKey, key(neogfx::ScanCode_LEFT) || key(leftKey));
        bool const menuRight = pressed(iRightKey, key(neogfx::ScanCode_RIGHT) || key(neogfx::ScanCode_D));
        bool const select = pressed(iSelectKey, key(neogfx::ScanCode_RETURN) || key(neogfx::ScanCode_KEYPAD_ENTER) || key(neogfx::ScanCode_SPACE));
        if (iScreen != screen::Playing)
        {
            // the menus: Esc resumes a paused game, or leaves the settings; in the settings, Left/Right change one
            auto const items = menu_items().size();
            if (up)
                iMenuSelection = (iMenuSelection + items - 1u) % items;
            if (down)
                iMenuSelection = (iMenuSelection + 1u) % items;
            if (escape && iSettings)
                select_menu_item(items - 1u);
            else if (escape && iScreen == screen::Paused)
                resume_game();
            else if (select)
                select_menu_item(iMenuSelection);
            else if (iSettings && (menuLeft || menuRight))
                change_setting(iMenuSelection, menuLeft ? -1 : 1);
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
        std::vector<sg::index> flashing;
        for (std::size_t i = iBulletHolesUsed; i < iBulletHoles.size(); ++i)
            hide(iBulletHoles[i]);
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
                pose.hips = iGaits[i].legs;
                pose.steps = iGaits[i].warp;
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
                // (a CT: its model posed as the soldier is, the soldier's own body and rifle not drawn)
                if (dead)
                    pose_ct_ragdoll(g, *iCtAssets, *ct, rig, dead->origin, ragdoll_bones(iPhysics->ecs(), dead->ragdoll));
                else
                    pose_ct(g, *iCtAssets, *ct, rig, f.alive(), pose, iGaits[i]);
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
                g.node(iDroppedRifles[i]).set_trs(sg::i_node::trs_transform{ transform_point(placement, -rifle_centre()), rotation_of(placement) });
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
            else
                flashing.push_back(rig.flash);
        }
        // the camera: in the demo, the chase camera; in a game, the player's eye (and the view rifle in front of it)
        auto const& p = fighters[0];
        bool viewRifle = false;
        if (iScreen == screen::MainMenu)
        {
            auto const target = (iChaseLook - iChaseEye).magnitude() > 1e-6 ? iChaseLook : iChaseEye + vec3{ 0.0, 0.0, -1.0 };
            set_camera_view(camera_view{ sg::i_node::to_matrix(sg::i_node::trs_transform{ iChaseEye, sg::scene_graph_3d::look_at(iChaseEye, target) }),
                neogfx::to_rad(60.0), 0.05, 1000.0 });
            iEye = iChaseEye;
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
        else
            flashing.push_back(iViewFlash);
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
        // (the flashes light their surroundings while they show; n.b. a point light isn't hidden with its node)
        if (flashing != iLitFlashes)
        {
            clear_point_lights();
            for (auto flash : flashing)
                add_point_light(flash, vec3{ 9.0, 6.0, 2.6 }, 7.0, false, 0.05);
            iLitFlashes = std::move(flashing);
        }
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
        vec3 const sights{ 0.0, -(iCtRigs[0] ? iCtAssets->sightHeight : soldier_assets::SightHeight), 0.07 };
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
        iPhysicsSink.clear();
        iPhysics.reset();
        iPhysics.emplace(ecs(), aEngine, PhysicsTimeStep);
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
            if (!f.alive())
            {
                if (entity != neogfx::game::null_entity)
                {
                    physics.destroy_entity(entity);
                    entity = neogfx::game::null_entity;
                }
                continue;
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
        body.angle = euler_angles(held);
        std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
        auto const forward = match::facing(f.yaw);
        vec3 const right{ -forward.z, 0.0, forward.x };
        auto const toss = (unit(iRandom) < 0.5 ? -1.0 : 1.0) * (0.6 + 0.6 * unit(iRandom));
        body.velocity = (vec3{ f.velocity.x * 0.4, 0.0, f.velocity.z * 0.4 } + right * toss + vec3{ 0.0, 0.8 + 0.6 * unit(iRandom), 0.0 }).as<float>();
        std::normal_distribution<scalar> axis{ 0.0, 1.0 };
        vec3 spinAxis{ axis(iRandom), axis(iRandom), axis(iRandom) };
        spinAxis = spinAxis.magnitude() > 1e-6 ? spinAxis.normalized() : vec3{ 1.0, 0.0, 0.0 };
        body.spin = (spinAxis * (4.0 + 4.0 * unit(iRandom))).as<float>();
        neogfx::game::box_collider_3d collider{ RifleMask };
        collider.hull = rifle_hull(iCtRigs[aFighter] ? iCtAssets->rifleVertices : iRifleVertices);
        collider.shape = neogfx::game::collider_shape::Hull;
        collider.radius = 0.0015f;
        iDropped[aFighter] = dropped_rifle{ iPhysics->ecs().create_entity(body_archetype(), body, collider) };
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
        destroy_ragdoll(iPhysics->ecs(), iDeadBodies[aFighter]->ragdoll);
        iDeadBodies[aFighter] = std::nullopt;
    }

    void arena_view::throw_sparks(vec3 const& aPoint, vec3 const& aNormal, int aCount)
    {
        // (thrown out, more or less the way the surface faces, fast; short lived)
        std::uniform_real_distribution<scalar> unit{ 0.0, 1.0 };
        std::normal_distribution<scalar> spread{ 0.0, 1.0 };
        for (int i = 0; i < aCount && iSparks.size() < 400u; ++i)
        {
            auto way = aNormal + vec3{ spread(iRandom), spread(iRandom), spread(iRandom) } * 0.6;
            way = way.magnitude() > 1e-6 ? way.normalized() : vec3{ 0.0, 1.0, 0.0 };
            auto const life = 0.25 + 0.35 * unit(iRandom);
            iSparks.push_back(spark{ aPoint, way * (2.0 + 4.0 * unit(iRandom)), life, life });
        }
    }

    bool arena_view::cyborg(std::size_t aFighter) const
    {
        return aFighter < iCtRigs.size() && !iCtRigs[aFighter];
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
        auto const toppled = sg::i_node::to_matrix(sg::i_node::trs_transform{ vec3{}, towards(rotation_of(orientation), flat, std::min(12.0 * aDelta, 1.0)) });
        body.angle = euler_angles(toppled);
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
        // engine, the language, the keyboard's layout, friendly fire, then back)
        if (iSettings)
            return { tr("Physics: %1%", { physics_engine_name(iPhysics->engine()) }),
                tr("Language: %1%", { shown_language(neogfx::service<neogfx::i_app>().language().to_std_string()) }),
                tr("Keyboard: %1%", { iAzerty ? "AZERTY" : "QWERTY" }), tr("Friendly fire: %1%", { iFriendlyFire ? tr("On") : tr("Off") }),
                tr("Back") };
        if (iScreen == screen::Paused)
            return { tr("Resume Game"), tr("Settings"), tr("Exit") };
        return { tr("New Game"), tr("Settings"), tr("Exit") };
    }

    neogfx::rect arena_view::menu_item_rect(std::size_t aItem) const
    {
        // (wide enough for the widest of the menu's items, e.g. a physics engine's name, with room either side)
        auto const area = client_rect();
        neogfx::graphics_context gc{ *this, neogfx::graphics_context::type::Unattached };
        scalar widest = 0.0;
        for (auto const& item : menu_items())
            widest = std::max(widest, gc.text_extent(neogfx::string{ item }, *iRowFont).cx);
        scalar const width = std::max(320.0, widest + 80.0);
        scalar const height = 46.0;
        scalar const spacing = 58.0;
        return neogfx::rect{ point{ (area.width() - width) / 2.0, area.height() * 0.48 + spacing * static_cast<scalar>(aItem) }, neogfx::size{ width, height } };
    }

    std::optional<std::size_t> arena_view::menu_item_at(point const& aPosition) const
    {
        auto const items = menu_items().size();
        for (std::size_t i = 0u; i < items; ++i)
        {
            auto const r = menu_item_rect(i);
            if (aPosition.x >= r.x && aPosition.x < r.x + r.cx && aPosition.y >= r.y && aPosition.y < r.y + r.cy)
                return i;
        }
        return std::nullopt;
    }

    void arena_view::change_setting(std::size_t aItem, int aDirection)
    {
        auto const step = [aDirection](std::size_t aCurrent, std::size_t aCount)
        {
            return (aCurrent + (aDirection < 0 ? aCount - 1u : 1u)) % aCount;
        };
        if (aItem == 0u)
        {
            // the physics engine: those neoGFX was built with
            auto const& engines = neogfx::game::available_physics_engines();
            auto const current = static_cast<std::size_t>(std::distance(engines.begin(), std::find(engines.begin(), engines.end(), iPhysics->engine())));
            set_physics_engine(engines[step(current, engines.size())]);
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
            // the keyboard's layout: QWERTY or AZERTY (the letter keys moved with); saved for next time
            iAzerty = !iAzerty;
            save_azerty(iAzerty);
        }
        else if (aItem == 3u)
        {
            // friendly fire: off or on (at once, in a game being played); saved for next time
            iFriendlyFire = !iFriendlyFire;
            iMatch.set_friendly_fire(iFriendlyFire);
            save_friendly_fire(iFriendlyFire);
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
        // the demo's camera: over the shoulder of one soldier at a time, a new one every ten seconds (or soon after it dies),
        // one in a fight if any is; it follows smoothly, closer where a wall would come between them, and cuts between soldiers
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
                iChaseCut = true;
            }
            iChaseFor = 10.0;
        }
        auto const& f = fighters[iChaseTarget];
        auto const forward = match::facing(f.yaw);
        vec3 const right{ -forward.z, 0.0, forward.x };
        auto const head = f.eye();
        auto wanted = head + vec3{ 0.0, 0.45, 0.0 } - forward * 3.0 + right * 0.55;
        auto const toCamera = wanted - head;
        auto const reach = toCamera.magnitude();
        if (auto const blocked = iLevel.raycast(head, toCamera, reach))
            wanted = head + toCamera * (std::max(blocked->distance - 0.25, 0.3) / reach);
        auto const look = head + match::facing(f.yaw, f.pitch * 0.5) * 8.0;
        if (iChaseCut)
        {
            iChaseEye = wanted;
            iChaseLook = look;
            iChaseCut = false;
        }
        else
        {
            iChaseEye += (wanted - iChaseEye) * std::min(5.0 * aDelta, 1.0);
            iChaseLook += (look - iChaseLook) * std::min(6.0 * aDelta, 1.0);
        }
    }

    void arena_view::paint_menu(neogfx::i_graphics_context& aGc) const
    {
        // n.b. game coordinates: y up, origin at the bottom left (the items' rects are client coordinates: flipped)
        auto const area = client_rect();
        scalar const w = area.width();
        scalar const h = area.height();
        auto const& title = *iTitleFont;
        auto const& row = *iRowFont;
        auto const& small = *iSmallFont;
        color const accent{ 0xFF, 0x9A, 0x3C };
        auto centred = [&](std::string const& aText, neogfx::font const& aFont, color const& aColor, scalar aY)
        {
            neogfx::string const label{ aText };
            auto const extents = aGc.text_extent(label, aFont);
            // (the outline fades with the text: a faded label is fainter, not darker)
            aGc.draw_text(point{ (w - extents.cx) / 2.0, aY }, label, aFont, neogfx::text_format{ aColor, neogfx::text_effect{ neogfx::text_effect_type::Outline, color::Black.with_alpha(aColor.alpha<scalar>()), 2.0 } });
            return extents;
        };
        // (the scene dimmed behind it: a little over the demo, more over a paused game)
        aGc.fill_rect(area, color::Black.with_alpha(iScreen == screen::Paused ? 0.45 : 0.2));
        auto const titleY = h * 0.68;
        centred(tr(iSettings ? "SETTINGS" : iScreen == screen::Paused ? "PAUSED" : "SHOOTER"), title, accent, titleY);
        if (iSettings)
            centred(tr(neogfx::game::available_physics_engines().size() > 1u ? "physics: which engine moves the dropped rifles" :
                "physics: neoGFX was built with no other engines (see NEOGFX_PHYSICS_JOLT etc.)"), small, color::White.with_alpha(0.85), titleY - 20.0);
        else if (iScreen != screen::Paused)
            centred(tr("a neoGFX example"), small, color::White.with_alpha(0.85), titleY - 20.0);
        auto const items = menu_items();
        for (std::size_t i = 0u; i < items.size(); ++i)
        {
            auto const r = menu_item_rect(i);
            neogfx::rect const shown{ point{ r.x, h - r.y - r.cy }, neogfx::size{ r.cx, r.cy } };
            bool const selected = i == iMenuSelection;
            aGc.fill_rect(shown, selected ? accent.with_alpha(0.32) : color::Black.with_alpha(0.35));
            if (selected)
                aGc.fill_rect(neogfx::rect{ shown.top_left(), neogfx::size{ 4.0, shown.cy } }, accent);
            auto const extents = aGc.text_extent(neogfx::string{ items[i] }, row);
            centred(items[i], row, selected ? accent : color::White, shown.y + (shown.cy - extents.cy) / 2.0);
        }
        if (iSettings)
            centred(tr("Up/Down or the mouse to choose   Left/Right, Enter or click to change   Esc to go back"), small, color::White.with_alpha(0.75), 24.0);
        else
            centred(tr(iScreen == screen::Paused ? "Up/Down or the mouse to choose   Enter or click to select   Esc to resume" :
                "Up/Down or the mouse to choose   Enter or click to select"), small, color::White.with_alpha(0.75), 24.0);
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

        // tracers: glowing streaks flying from the muzzle to where they strike
        for (auto const& t : iMatch.tracers())
        {
            auto const path = t.to - t.from;
            auto const length = path.magnitude();
            if (length < 1e-3 || t.life <= 0.0)
                continue;
            auto const flown = std::clamp(1.0 - t.ttl / t.life, 0.0, 1.0);
            auto const head = t.from + path * flown;
            auto const tail = head - path * (std::min(4.0, length * flown) / length);
            auto const a = project(tail);
            auto const b = project(head);
            if (!a || !b)
                continue;
            aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xFF, 0x8C, 0x40 }.with_alpha(0.35), 4.0 });
            aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xFF, 0xE0, 0xA8 }.with_alpha(0.9), 1.5 });
        }
        // impacts: dust thrown up from the surface (or a red mist from a fighter), spreading and fading
        for (auto const& i : iMatch.impacts())
        {
            auto const age = match::ImpactTime - i.ttl;
            auto const fade = std::clamp(i.ttl / match::ImpactTime, 0.0, 1.0);
            auto const spread = (i.flesh ? 0.03 + age * 0.25 : 0.04 + age * 0.45);
            vec3 const drift{ 0.0, age * 0.25, 0.0 };
            for (int puff = 0; puff < 3; ++puff)
            {
                auto const at = i.point + i.normal * (spread * (0.4 + 0.3 * puff)) + drift * (0.5 + 0.5 * puff);
                auto const shown = project(at);
                if (!shown)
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
        for (auto const& s : iSparks)
        {
            auto const a = project(s.position);
            auto const b = project(s.position - s.velocity * 0.02);
            if (!a || !b)
                continue;
            auto const heat = std::clamp(s.ttl / s.life, 0.0, 1.0);
            aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xFF, 0x9A, 0x30 }.with_alpha(0.5 * heat), 3.0 });
            aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ color{ 0xFF, 0xF4, 0xC8 }.with_alpha(heat), 1.2 });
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
            // (the movement keys as the keyboard's layout has them)
            auto help = tr("click to look with the mouse   Esc menu   W/A/S/D move   Shift sprint   Ctrl/C crouch   Space jump   left button fire   right button aim   R reload   F1 help   F3 statistics   (friends: chevrons; crosshair red on an enemy)");
            if (auto const keys = help.find("W/A/S/D"); iAzerty && keys != std::string::npos)
                help.replace(keys, 7u, "Z/Q/S/D");
            text(help,
                font, color::White.with_alpha(std::clamp(iHelpFor / 2.0, 0.0, 1.0)), centre.x, margin + 40.0, align::Centre);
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
        neogfx::font const font{ neogfx::font{}, neogfx::font_style::Bold, 12.0 };
        auto const number = [](scalar aValue, int aDecimals)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(aDecimals) << aValue;
            return oss.str();
        };
        auto const& window = root();
        std::vector<std::string> const lines = {
            "FPS " + number(window.fps(), 1) + " (rendering alone: " + number(window.potential_fps(), 1) + ")",
            "frame " + number(iFrameMs, 2) + " ms   view " +
                std::to_string(static_cast<int>(window.device_metrics().horizontal_dpi() / 96.0 * area.width())) + " x " +
                std::to_string(static_cast<int>(window.device_metrics().vertical_dpi() / 96.0 * area.height())) + " px",
            "shadows cascaded   lighting PBR   soldiers " + std::to_string(iMatch.fighters().size()),
            "physics " + physics_engine_name(iPhysics->engine()) };
        scalar width = 0.0;
        for (auto const& line : lines)
            width = std::max(width, aGc.text_extent(neogfx::string{ line }, font).cx);
        scalar const lineHeight = aGc.text_extent(neogfx::string{ "0" }, font).cy;
        // (y up)
        scalar const margin = 8.0;
        neogfx::rect const box{ point{ margin, area.height() - lineHeight * lines.size() - margin * 3.0 },
            neogfx::size{ width + margin * 2.0, lineHeight * lines.size() + margin * 2.0 } };
        aGc.fill_rect(box, color{ 0x00, 0x00, 0x00, 0xB0 });
        scalar y = box.bottom() - margin - lineHeight;
        for (auto const& line : lines)
        {
            aGc.draw_text(point{ box.x + margin, y }, neogfx::string{ line }, font, neogfx::text_format{ color::White });
            y -= lineHeight;
        }
    }
}
