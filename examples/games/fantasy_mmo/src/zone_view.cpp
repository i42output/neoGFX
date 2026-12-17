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

#include <fantasy_mmo/zone_view.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <numbers>
#include <sstream>

#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/gui/window/i_window.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/gfx/text/font.hpp>
#include <neogfx/game/scene_components.hpp>

namespace fantasy_mmo
{
    namespace sg = neogfx::scene_graph;
    using neogfx::point;
    using neogfx::color;
    using neogfx::vec4;

    namespace
    {
        constexpr std::array<std::uint32_t, 3> sClassColors{ 0x9AA4B0, 0x5A4AA8, 0x3E7A3A };  // Warrior, Mage, Ranger

        color rgb(std::uint32_t aRgb)
        {
            return color{ static_cast<std::uint8_t>(aRgb >> 16), static_cast<std::uint8_t>((aRgb >> 8) & 0xFF), static_cast<std::uint8_t>(aRgb & 0xFF) };
        }

        color effect_color(visual aEffect)
        {
            switch (aEffect)
            {
            case visual::Firebolt:
            case visual::Meteor:
                return color{ 0xFF, 0x80, 0x20 };
            case visual::FrostNova:
                return color{ 0x90, 0xE0, 0xFF };
            case visual::Heal:
                return color{ 0x60, 0xFF, 0x80 };
            case visual::Blink:
                return color{ 0xC0, 0x80, 0xFF };
            case visual::Arrow:
            case visual::Volley:
                return color{ 0xE8, 0xD0, 0x90 };
            case visual::Bite:
            case visual::Club:
            case visual::Smash:
                return color{ 0xFF, 0x50, 0x40 };
            default:
                return color::White;
            }
        }

        bool ray_box(vec3 const& aOrigin, vec3 const& aDirection, vec3 const& aMin, vec3 const& aMax, scalar& aDistance)
        {
            scalar tNear = 0.0;
            scalar tFar = 1e9;
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                if (std::abs(aDirection[a]) < 1e-12)
                {
                    if (aOrigin[a] < aMin[a] || aOrigin[a] > aMax[a])
                        return false;
                    continue;
                }
                auto t1 = (aMin[a] - aOrigin[a]) / aDirection[a];
                auto t2 = (aMax[a] - aOrigin[a]) / aDirection[a];
                if (t1 > t2)
                    std::swap(t1, t2);
                tNear = std::max(tNear, t1);
                tFar = std::min(tFar, t2);
                if (tNear > tFar)
                    return false;
            }
            aDistance = tNear;
            return true;
        }
    }

    zone_view::zone_view(neogfx::i_layout& aLayout, std::string const& aLevel) :
        neogfx::scene_graph_canvas{ aLayout },
        iLevel{ aLevel },
        iSky{ iLevel },
        iWorld{ iLevel, hero_class::Warrior }
    {
        set_size_policy(neogfx::size_constraint::Expanding);
        set_mouse_camera_control(false);
        // lit physically (by the zone's sun and its sky, once that has been read: see the frame timer), with shadows
        set_lighting_model(neogfx::scene_lighting::PhysicallyBased);
        set_shadows(true);
        // (one shadow map, following the camera: seen from above, the camera sees little more than the ground around the hero, so
        // cascades (four maps) would cost more for no better shadows)
        set_shadow_algorithm(neogfx::game::scene_shadow_algorithm::Camera);
        set_shadow_distance(80.0);
        set_focus_policy(neogfx::focus_policy::ClickFocus);
        set_background_color(color{ 0x9C, 0xC4, 0xE4 });
        // (the camera looks down as steeply as the zone's editor component says the zone is designed to be seen)
        auto const& model = iLevel.model();
        if (model.active_scene() != sg::invalid_index)
            for (auto root : model.scene(model.active_scene()).nodes())
                if (auto editor = neogfx::game::find_scene_component(model.node(root), "editor"))
                    iCameraPitch = neogfx::to_rad(editor->number("pitch", neogfx::to_deg(iCameraPitch)));
        iCameraYaw = std::numbers::pi / 4.0;
        build_scene();

        // the world is stepped as each frame is rendered; the timer just requests frames
        iLastTick = std::chrono::steady_clock::now();
        Animating([this]() { tick(); });
        Painted([this](neogfx::i_graphics_context& aGc)
        {
            auto const start = std::chrono::steady_clock::now();
            if (iHudShown)
                paint_hud(aGc);
            auto const hudMs = std::chrono::duration<scalar, std::milli>(std::chrono::steady_clock::now() - start).count();
            iHudMs = iHudMs == 0.0 ? hudMs : iHudMs * 0.95 + hudMs * 0.05;
            if (iStatistics)
                paint_statistics(aGc);
        });
        iFrameTimer.emplace(*this, [this](neogfx::widget_timer& aTimer)
        {
            aTimer.again();
            // (not while painting)
            iSky.apply_when_ready(*this);
            update();
        }, std::chrono::milliseconds{ 1 });
    }

    zone_view::~zone_view()
    {
        iFrameTimer.reset();
    }

    void zone_view::build_scene()
    {
        // the zone as it was made (in Design Studio), the hero and the monsters
        iGraph = std::make_shared<sg::scene_graph_3d>(sg::scene_graph_model{ iLevel.model() });
        auto& g = *iGraph;
        if (g.active_scene() == sg::invalid_index)
            g.add_scene("zone", {});
        for (auto root : g.scene(g.active_scene()).nodes())
            iZoneRoots.push_back(root);
        for (sg::index n = 0u; n < g.node_count(); ++n)
            if (g.node(n).has_light() && g.node(n).light() < g.light_count() && g.light(g.node(n).light()).type() != sg::light_type::Directional)
                iPointLightNodes.emplace_back(n, g.node(n).light());
        vec4 const identity{ 0.0, 0.0, 0.0, 1.0 };
        vec3 const unit{ 1.0, 1.0, 1.0 };
        auto const skin = g.add_box(unit, color{ 0xE0, 0xB8, 0x98 }, "skin");
        for (auto c : sClassColors)
            iClassMeshes.push_back(g.add_box(unit, rgb(c), "hero body"));
        iHeroNode = g.add_node("hero", iWorld.player().feet, identity);
        iHeroBody = g.add_node("hero body", vec3{ 0.0, 0.6, 0.0 }, identity, vec3{ 0.6, 1.2, 0.4 }, iHeroNode, iClassMeshes[0]);
        g.add_node("hero head", vec3{ 0.0, 1.5, 0.0 }, identity, vec3{ 0.36, 0.36, 0.36 }, iHeroNode, skin);
        g.add_node("hero weapon", vec3{ 0.38, 1.0, -0.25 }, identity, vec3{ 0.08, 0.08, 0.9 }, iHeroNode, g.add_box(unit, color{ 0x50, 0x48, 0x40 }, "weapon"));
        g.scene(g.active_scene()).nodes().push_back(iHeroNode);
        std::map<std::string_view, sg::index> meshes;
        for (auto const& m : iWorld.monsters())
        {
            auto& mesh = meshes[m.def->key];
            if (!mesh)
                mesh = g.add_box(unit, rgb(m.def->color), std::string{ m.def->name });
            auto const node = g.add_node(std::string{ m.def->name }, m.feet, identity);
            auto const r = m.def->radius;
            auto const h = m.def->height;
            bool const upright = h > 1.4;
            if (upright)
            {
                g.add_node("body", vec3{ 0.0, h * 0.38, 0.0 }, identity, vec3{ r * 1.8, h * 0.76, r * 1.2 }, node, mesh);
                g.add_node("head", vec3{ 0.0, h * 0.86, 0.0 }, identity, vec3{ r * 1.0, h * 0.2, r * 1.0 }, node, mesh);
            }
            else
            {
                // (on all fours: long, with its head in front)
                g.add_node("body", vec3{ 0.0, h * 0.45, 0.0 }, identity, vec3{ r * 1.6, h * 0.55, r * 2.6 }, node, mesh);
                g.add_node("head", vec3{ 0.0, h * 0.7, -r * 1.5 }, identity, vec3{ r * 1.1, h * 0.4, r * 1.0 }, node, mesh);
            }
            g.scene(g.active_scene()).nodes().push_back(node);
            iMonsterNodes.push_back(node);
        }
        g.touch();
        set_graph(std::static_pointer_cast<sg::i_scene_graph>(iGraph));
    }

    void zone_view::tick()
    {
        auto const now = std::chrono::steady_clock::now();
        auto const frame = std::chrono::duration<scalar>(now - iLastTick).count();
        auto const delta = std::min(frame, 0.05);
        iLastTick = now;
        iHelpFor = std::max(iHelpFor - delta, 0.0);
        iWorld.step(delta, read_input(delta));
        if (iZonesShown == 1 && iWorld.hero_zone() != iShownZone)
            apply_visibility();
        pose();
        auto const smooth = [](scalar& aAverage, scalar aSample) { aAverage = aAverage == 0.0 ? aSample : aAverage * 0.95 + aSample * 0.05; };
        smooth(iFrameMs, frame * 1000.0);
        smooth(iTickMs, std::chrono::duration<scalar, std::milli>(std::chrono::steady_clock::now() - now).count());
    }

    void zone_view::apply_visibility()
    {
        auto& g = *iGraph;
        auto& roots = g.scene(g.active_scene()).nodes();
        roots.clear();
        // (a zone root is the hero's zone's if its zone is: zones are numbered in the order of the roots with zone components)
        iShownZone = iWorld.hero_zone();
        std::size_t zone = 0u;
        for (auto root : iZoneRoots)
        {
            bool const isZone = neogfx::game::find_scene_component(g.node(root), "zone").has_value();
            if (iZonesShown == 0 || (iZonesShown == 1 && (!isZone || zone == iShownZone)))
                roots.push_back(root);
            if (isZone)
                ++zone;
        }
        roots.push_back(iHeroNode);
        if (iMonstersShown)
            for (auto node : iMonsterNodes)
                roots.push_back(node);
        update();
    }

    void zone_view::set_point_lights(bool aOn)
    {
        iPointLights = aOn;
        for (auto const& [node, light] : iPointLightNodes)
            iGraph->node(node).set_light(aOn ? light : sg::invalid_index);
        update();
    }

    world::input zone_view::read_input(scalar aDelta)
    {
        auto const& keyboard = neogfx::service<neogfx::i_keyboard>();
        // (the keyboard's state is the system's: keys count only while this view has the focus, in the active window)
        bool const focused = has_focus();
        auto key = [&](neogfx::scan_code_e aScanCode) { return focused && keyboard.is_key_pressed(aScanCode); };
        // (keys acted on when pressed)
        auto pressed = [&](std::size_t aIndex, neogfx::scan_code_e aScanCode)
        {
            bool const down = key(aScanCode);
            bool const result = down && !iKeys[aIndex];
            iKeys[aIndex] = down;
            return result;
        };
        auto input = iPending.value_or(world::input{});
        iPending = std::nullopt;
        // the camera
        if (key(neogfx::ScanCode_Q)) iCameraYaw += 1.6 * aDelta;
        if (key(neogfx::ScanCode_E)) iCameraYaw -= 1.6 * aDelta;
        // moving: relative to the camera
        vec3 const forward{ -std::sin(iCameraYaw), 0.0, -std::cos(iCameraYaw) };
        vec3 const right{ -forward.z, 0.0, forward.x };
        if (key(neogfx::ScanCode_W)) input.wish += forward;
        if (key(neogfx::ScanCode_S)) input.wish -= forward;
        if (key(neogfx::ScanCode_D)) input.wish += right;
        if (key(neogfx::ScanCode_A)) input.wish -= right;
        if (input.wish.magnitude() > 0.0)
            input.wish = input.wish.normalized();
        input.cursor = ground_at(iMouse);
        static constexpr neogfx::scan_code_e sAbilityKeys[] = { neogfx::ScanCode_1, neogfx::ScanCode_2, neogfx::ScanCode_3, neogfx::ScanCode_4 };
        for (std::size_t a = 0u; a < 4u; ++a)
            if (pressed(a, sAbilityKeys[a]))
                input.ability = a;
        if (pressed(4u, neogfx::ScanCode_TAB))
        {
            // (the nearest living monster)
            std::optional<std::size_t> nearest;
            scalar nearestDistance = 25.0;
            auto const& h = iWorld.player();
            for (std::size_t m = 0u; m < iWorld.monsters().size(); ++m)
            {
                auto const& monster = iWorld.monsters()[m];
                auto const distance = std::hypot(monster.feet.x - h.feet.x, monster.feet.z - h.feet.z);
                if (monster.alive() && distance < nearestDistance && m != h.target)
                {
                    nearest = m;
                    nearestDistance = distance;
                }
            }
            if (nearest)
                input.select = std::optional<std::size_t>{ nearest };
        }
        if (pressed(5u, neogfx::ScanCode_ESCAPE))
            input.select = std::optional<std::size_t>{};
        if (pressed(6u, neogfx::ScanCode_F1))
            iHelpFor = iHelpFor > 0.0 ? 0.0 : 1e9;
        if (pressed(7u, neogfx::ScanCode_F2))
        {
            auto const next = static_cast<hero_class>((static_cast<int>(iWorld.player().cls) + 1) % static_cast<int>(hero_class::COUNT));
            iWorld.change_class(next);
        }
        // the features turned on and off (to find what a frame spends its time on)
        if (pressed(8u, neogfx::ScanCode_F3))
            iStatistics = !iStatistics;
        if (pressed(9u, neogfx::ScanCode_F4))
        {
            iShadowMode = (iShadowMode + 1) % 4;
            set_shadows(iShadowMode != 3);
            set_shadow_algorithm(iShadowMode == 0 ? neogfx::game::scene_shadow_algorithm::Camera : iShadowMode == 1 ?
                neogfx::game::scene_shadow_algorithm::Cascaded : neogfx::game::scene_shadow_algorithm::Scene);
        }
        if (pressed(10u, neogfx::ScanCode_F5))
            set_point_lights(!iPointLights);
        if (pressed(11u, neogfx::ScanCode_F6))
        {
            iPhysicallyBased = !iPhysicallyBased;
            set_lighting_model(iPhysicallyBased ? neogfx::scene_lighting::PhysicallyBased : neogfx::scene_lighting::PerVertex);
        }
        if (pressed(12u, neogfx::ScanCode_F7))
        {
            iSkyShown = !iSkyShown;
            if (!iSkyShown)
            {
                iHiddenSky = std::make_pair(environment_background(), environment_background_blur());
                set_environment_background(std::nullopt);
            }
            else if (iHiddenSky)
                set_environment_background(iHiddenSky->first, iHiddenSky->second);
        }
        if (pressed(13u, neogfx::ScanCode_F8))
            iHudShown = !iHudShown;
        if (pressed(14u, neogfx::ScanCode_F9))
        {
            iMonstersShown = !iMonstersShown;
            apply_visibility();
        }
        if (pressed(15u, neogfx::ScanCode_F11))
        {
            iZonesShown = (iZonesShown + 1) % 3;
            apply_visibility();
        }
        return input;
    }

    std::optional<std::size_t> zone_view::monster_at(point const& aPosition) const
    {
        auto const ray = this->ray(aPosition);
        if (!ray)
            return {};
        std::optional<std::size_t> nearest;
        scalar nearestDistance = 1e9;
        for (std::size_t i = 0u; i < iWorld.monsters().size(); ++i)
        {
            auto const& m = iWorld.monsters()[i];
            if (!m.alive())
                continue;
            // (a little bigger than it is, so that it's easy to click)
            auto const r = std::max(m.def->radius * 1.4, 0.5);
            scalar distance = 0.0;
            if (ray_box(ray->first, ray->second, m.feet - vec3{ r, 0.0, r }, m.feet + vec3{ r, m.def->height * 1.1, r }, distance) && distance < nearestDistance)
            {
                nearest = i;
                nearestDistance = distance;
            }
        }
        return nearest;
    }

    std::optional<vec3> zone_view::ground_at(point const& aPosition) const
    {
        auto const ray = this->ray(aPosition);
        if (!ray)
            return {};
        if (auto const hit = iLevel.raycast(ray->first, ray->second, 1000.0))
            return hit->point;
        return {};
    }

    void zone_view::pose()
    {
        auto& g = *iGraph;
        auto const& h = iWorld.player();
        auto const axis = vec3{ 0.0, 1.0, 0.0 };
        g.node(iHeroBody).set_mesh(iClassMeshes[static_cast<std::size_t>(h.cls)]);
        // (the dead fall over)
        auto const heroRotation = h.alive() ? sg::scene_graph_3d::axis_angle(axis, h.yaw) :
            sg::scene_graph_3d::multiply(sg::scene_graph_3d::axis_angle(axis, h.yaw), sg::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, -std::numbers::pi / 2.0));
        g.node(iHeroNode).set_trs(sg::i_node::trs_transform{ h.feet + (h.alive() ? vec3{} : vec3{ 0.0, 0.2, 0.0 }), heroRotation });
        auto const hidden = iLevel.bounds().min.y - 100.0;
        for (std::size_t i = 0u; i < iMonsterNodes.size(); ++i)
        {
            auto const& m = iWorld.monsters()[i];
            g.node(iMonsterNodes[i]).set_trs(sg::i_node::trs_transform{ m.alive() ? m.feet : vec3{ m.feet.x, hidden, m.feet.z }, sg::scene_graph_3d::axis_angle(axis, m.yaw) });
        }
        // the camera: following the hero, looking down at it
        auto const target = h.feet + vec3{ 0.0, 1.0, 0.0 };
        auto const eye = target + vec3{ std::sin(iCameraYaw) * std::cos(iCameraPitch), std::sin(iCameraPitch), std::cos(iCameraYaw) * std::cos(iCameraPitch) } * iCameraDistance;
        set_camera_view(camera_view{ sg::i_node::to_matrix(sg::i_node::trs_transform{ eye, sg::scene_graph_3d::look_at(eye, target) }), neogfx::to_rad(50.0), 0.2, 1000.0 });
    }

    void zone_view::mouse_button_clicked(neogfx::mouse_button aButton, const point& aPosition, neogfx::key_modifier aKeyModifier)
    {
        widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        set_focus();
        iMouse = aPosition;
        if (aButton == neogfx::mouse_button::Middle)
        {
            iTurning = true;
            return;
        }
        if (aButton != neogfx::mouse_button::Left && aButton != neogfx::mouse_button::Right)
            return;
        // a monster: target it; the ground: walk there
        auto input = iPending.value_or(world::input{});
        if (auto const monster = monster_at(aPosition))
            input.select = std::optional<std::size_t>{ monster };
        else if (auto const ground = ground_at(aPosition))
            input.moveTo = ground;
        iPending = input;
    }

    void zone_view::mouse_button_double_clicked(neogfx::mouse_button aButton, const point& aPosition, neogfx::key_modifier aKeyModifier)
    {
        mouse_button_clicked(aButton, aPosition, aKeyModifier);
    }

    void zone_view::mouse_button_released(neogfx::mouse_button aButton, const point& aPosition)
    {
        widget::mouse_button_released(aButton, aPosition);
        if (aButton == neogfx::mouse_button::Middle)
            iTurning = false;
    }

    void zone_view::mouse_moved(const point& aPosition, neogfx::key_modifier aKeyModifier)
    {
        widget::mouse_moved(aPosition, aKeyModifier);
        if (iTurning)
            iCameraYaw -= (aPosition.x - iMouse.x) * 0.008;
        iMouse = aPosition;
    }

    bool zone_view::mouse_wheel_scrolled(neogfx::mouse_wheel aWheel, const point&, neogfx::delta aDelta, neogfx::key_modifier)
    {
        // (the delta is in wheel units: 120 a notch (finer on a high resolution wheel or a touchpad))
        if (aWheel == neogfx::mouse_wheel::Vertical)
            iCameraDistance = std::clamp(iCameraDistance * std::pow(0.88, aDelta.dy / 120.0), 6.0, 45.0);
        return true;
    }

    void zone_view::paint_hud(neogfx::i_graphics_context& aGc) const
    {
        // n.b. a canvas's logical coordinates are game coordinates: y up, origin at the bottom left
        auto const area = client_rect();
        scalar const w = area.width();
        scalar const ht = area.height();
        scalar const margin = 16.0;
        auto const to_gc = [ht](point const& aPoint) { return point{ aPoint.x, ht - aPoint.y }; };
        auto const projected = [&](vec3 const& aPoint) -> std::optional<point>
        {
            if (auto p = project(aPoint))
                return to_gc(*p);
            return {};
        };
        neogfx::font const small{ neogfx::font{}, neogfx::font_style::Bold, 10.0 };
        neogfx::font const font{ neogfx::font{}, neogfx::font_style::Bold, 13.0 };
        neogfx::font const large{ neogfx::font{}, neogfx::font_style::Bold, 22.0 };
        enum class align { Left, Centre, Right };
        auto text = [&](std::string const& aText, neogfx::font const& aFont, color const& aColor, scalar aX, scalar aY, align aAlign = align::Left)
        {
            auto const& label = shaped(aGc, aText, aFont);
            auto const extents = aGc.glyph_text_extent(label);
            auto x = aX;
            if (aAlign == align::Centre)
                x -= extents.cx / 2.0;
            else if (aAlign == align::Right)
                x -= extents.cx;
            aGc.draw_glyph_text(point{ x, aY }, label, neogfx::text_format{ aColor, neogfx::text_effect{ neogfx::text_effect_type::Outline, color::Black, 2.0 } });
            return extents;
        };
        auto bar = [&](point const& aAt, scalar aWidth, scalar aHeight, scalar aFraction, color const& aColor)
        {
            aGc.fill_rect(neogfx::rect{ aAt, neogfx::size{ aWidth, aHeight } }, color{ 0x00, 0x00, 0x00, 0xA0 });
            aGc.fill_rect(neogfx::rect{ aAt + point{ 1.0, 1.0 }, neogfx::size{ std::max((aWidth - 2.0) * std::clamp(aFraction, 0.0, 1.0), 0.0), aHeight - 2.0 } }, aColor);
        };
        auto ground_circle = [&](vec3 const& aCentre, scalar aRadius, color const& aColor, scalar aWidth)
        {
            for (int s = 0; s < 32; ++s)
            {
                auto const a0 = s * std::numbers::pi / 16.0;
                auto const a1 = (s + 1) * std::numbers::pi / 16.0;
                auto const p0 = projected(aCentre + vec3{ std::cos(a0) * aRadius, 0.05, std::sin(a0) * aRadius });
                auto const p1 = projected(aCentre + vec3{ std::cos(a1) * aRadius, 0.05, std::sin(a1) * aRadius });
                if (p0 && p1)
                    aGc.draw_line(*p0, *p1, neogfx::pen{ aColor, aWidth });
            }
        };
        auto const lineHeight = aGc.glyph_text_extent(shaped(aGc, "0", font)).cy;
        auto const& h = iWorld.player();
        auto const& cls = class_info(h.cls);

        // the target (a ring under it) and the monsters' health (over the hurt and the target)
        if (h.target)
            ground_circle(iWorld.monsters()[*h.target].feet, iWorld.monsters()[*h.target].def->radius + 0.35, color{ 0xFF, 0x40, 0x30 }, 2.0);
        for (std::size_t i = 0u; i < iWorld.monsters().size(); ++i)
        {
            auto const& m = iWorld.monsters()[i];
            if (!m.alive() || (m.hp >= m.maxHp && h.target != i))
                continue;
            if (auto const at = projected(m.feet + vec3{ 0.0, m.def->height + 0.4, 0.0 }))
                bar(*at - point{ 25.0, 0.0 }, 50.0, 6.0, static_cast<scalar>(m.hp) / m.maxHp, color{ 0xE0, 0x40, 0x30 });
        }
        // what happened: attacks and abilities, damage and healing
        for (auto const& e : iWorld.events())
        {
            auto const fade = std::clamp(1.0 - e.age / 1.5, 0.0, 1.0);
            switch (e.what)
            {
            case world::event::kind::Effect:
                if (e.age < 0.35)
                {
                    auto const c = effect_color(e.effect).with_alpha(1.0 - e.age / 0.35);
                    if (e.effect == visual::FrostNova)
                        ground_circle(e.from, 3.2 * std::min(1.0, e.age / 0.2), c, 3.0);
                    else if (e.effect == visual::Meteor || e.effect == visual::Volley)
                        ground_circle(e.to, e.effect == visual::Meteor ? 2.6 : 2.4, c, 3.0);
                    else if (e.effect == visual::Heal)
                        ground_circle(e.from, 1.0, c, 3.0);
                    else
                    {
                        auto const a = projected(e.from);
                        auto const b = projected(e.to);
                        if (a && b)
                            aGc.draw_line(*a, *b, neogfx::pen{ c, 3.0 });
                    }
                }
                break;
            case world::event::kind::Damage:
            case world::event::kind::Heal:
                if (auto const at = projected(e.from + vec3{ 0.0, e.age * 1.2, 0.0 }))
                    text((e.what == world::event::kind::Heal ? "+" : "") + std::to_string(e.amount), font,
                        (e.what == world::event::kind::Heal ? color{ 0x70, 0xFF, 0x80 } : e.toHero ? color{ 0xFF, 0x50, 0x40 } : color{ 0xFF, 0xF0, 0xA0 }).with_alpha(fade),
                        at->x, at->y, align::Centre);
                break;
            case world::event::kind::Message:
                if (e.toHero)
                    text(e.text, large, color{ 0xFF, 0xE0, 0x80 }.with_alpha(fade), w / 2.0, ht * 0.62 + e.age * 20.0, align::Centre);
                else if (auto const at = projected(e.from + vec3{ 0.0, 2.0 + e.age, 0.0 }))
                    text(e.text, font, color{ 0xB0, 0x90, 0xFF }.with_alpha(fade), at->x, at->y, align::Centre);
                break;
            default:
                break;
            }
        }

        // top left: the zone
        bool const safe = iWorld.in_safe_zone(h.feet);
        text(iWorld.zone_name(), large, color::White, margin, ht - margin - lineHeight * 1.8);
        text(safe ? "Safe zone: no fighting" : (iWorld.pvp_rule() == "outside_safe_zones" ? "PvP: players can fight here" : "Wilds"), font,
            safe ? color{ 0x80, 0xFF, 0x90 } : color{ 0xFF, 0xA0, 0x80 }, margin, ht - margin - lineHeight * 3.0);
        text("Kills " + std::to_string(iWorld.kills()), font, color::White, w - margin, ht - margin - lineHeight, align::Right);

        // top centre: the target
        if (h.target)
        {
            auto const& m = iWorld.monsters()[*h.target];
            auto const top = ht - margin - lineHeight * 1.4;
            text(std::string{ m.def->name } + "  (level " + std::to_string(m.level) + ")", font, color::White, w / 2.0, top, align::Centre);
            bar(point{ w / 2.0 - 120.0, top - 16.0 }, 240.0, 12.0, static_cast<scalar>(m.hp) / m.maxHp, color{ 0xE0, 0x40, 0x30 });
        }

        // bottom left: the hero
        {
            auto const maxHp = max_hp(h.cls, h.level);
            auto const maxMp = max_mp(h.cls, h.level);
            auto const toNext = xp_to_next(h.level);
            bar(point{ margin, margin + 40.0 }, 240.0, 14.0, static_cast<scalar>(h.hp) / maxHp, color{ 0x50, 0xD0, 0x60 });
            bar(point{ margin, margin + 22.0 }, 240.0, 12.0, static_cast<scalar>(h.mp) / maxMp, color{ 0x40, 0x80, 0xF0 });
            bar(point{ margin, margin + 10.0 }, 240.0, 6.0, toNext > 0 ? static_cast<scalar>(h.xp) / toNext : 1.0, color{ 0xE0, 0xC0, 0x40 });
            text(std::string{ cls.name } + "  level " + std::to_string(h.level) + "   " + std::to_string(h.hp) + "/" + std::to_string(maxHp) +
                " hp   " + std::to_string(h.mp) + "/" + std::to_string(maxMp) + " mana", font, color::White, margin, margin + 58.0);
        }

        // bottom centre: the abilities
        {
            scalar const slot = 92.0;
            scalar const gap = 8.0;
            auto x = w / 2.0 - (4.0 * slot + 3.0 * gap) / 2.0;
            for (std::size_t a = 0u; a < 4u; ++a, x += slot + gap)
            {
                auto const& ability = cls.abilities[a];
                bool const usable = iWorld.cannot_use(a, ground_at(iMouse)).empty();
                neogfx::rect const box{ point{ x, margin }, neogfx::size{ slot, 46.0 } };
                aGc.fill_rect(box, usable ? color{ 0x20, 0x28, 0x34, 0xD0 } : color{ 0x20, 0x20, 0x20, 0xB0 });
                auto const cooldown = std::max(h.cooldowns[a], h.globalCooldown);
                if (cooldown > 0.0)
                {
                    auto const fraction = std::clamp(cooldown / std::max(static_cast<scalar>(ability.cooldown), static_cast<scalar>(GlobalCooldown)), 0.0, 1.0);
                    aGc.fill_rect(neogfx::rect{ point{ x, margin }, neogfx::size{ slot, 46.0 * fraction } }, color{ 0x00, 0x00, 0x00, 0x90 });
                }
                aGc.draw_rect(box, neogfx::pen{ usable ? color{ 0xC0, 0xC8, 0xD0 } : color{ 0x60, 0x60, 0x60 }, 1.0 });
                text(std::to_string(a + 1), small, color{ 0xFF, 0xE0, 0x80 }, x + 4.0, margin + 32.0);
                text(std::string{ ability.name }, small, usable ? color::White : color{ 0xA0, 0xA0, 0xA0 }, x + slot / 2.0, margin + 16.0, align::Centre);
                if (ability.manaCost > 0)
                    text(std::to_string(ability.manaCost), small, color{ 0x80, 0xB0, 0xFF }, x + slot - 4.0, margin + 32.0, align::Right);
            }
        }

        if (!h.alive())
            text("Returning to town in " + std::to_string(static_cast<int>(std::ceil(h.respawnIn))), large, color::White, w / 2.0, ht / 2.0, align::Centre);
        if (iHelpFor > 0.0)
        {
            auto const alpha = std::clamp(iHelpFor / 2.0, 0.0, 1.0);
            text("click a monster to attack it, the ground to walk there   W/A/S/D move   1-4 abilities (at the cursor)   Tab next target   Esc clear",
                font, color::White.with_alpha(alpha), w / 2.0, margin + 96.0, align::Centre);
            text("Q/E or middle drag turn   wheel zoom   F2 change class (Warrior, Mage, Ranger)   F1 help", font, color::White.with_alpha(alpha), w / 2.0, margin + 96.0 - lineHeight * 1.3, align::Centre);
            text("F3 statistics   F4 shadows   F5 point lights   F6 PBR   F7 sky   F8 HUD   F9 monsters   F11 zones", font, color::White.with_alpha(alpha), w / 2.0, margin + 96.0 - lineHeight * 2.6, align::Centre);
        }
    }

    neogfx::glyph_text const& zone_view::shaped(neogfx::i_graphics_context& aGc, std::string const& aText, neogfx::font const& aFont) const
    {
        // (the HUD's fonts differ only in size; what changes (e.g. numbers) is shaped again, so the cache is emptied when it grows)
        auto const key = std::make_pair(aText, aFont.size());
        auto existing = iShaped.find(key);
        if (existing != iShaped.end())
            return existing->second;
        if (iShaped.size() > 512u)
            iShaped.clear();
        return iShaped.emplace(key, aGc.to_glyph_text(neogfx::string{ aText }, aFont)).first->second;
    }

    // the frame rate and times, and which features are on (plain text: no outline, as it shouldn't cost much itself)
    void zone_view::paint_statistics(neogfx::i_graphics_context& aGc) const
    {
        auto const area = client_rect();
        neogfx::font const font{ neogfx::font{}, neogfx::font_style::Bold, 12.0 };
        auto const lineHeight = aGc.glyph_text_extent(shaped(aGc, "0", font)).cy;
        auto const on = [](bool aOn) { return aOn ? "on" : "off"; };
        auto const number = [](scalar aValue, int aDecimals)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(aDecimals) << aValue;
            return oss.str();
        };
        auto const& window = root();
        std::vector<std::string> const lines = {
            "FPS " + number(window.fps(), 1) + " (rendering alone: " + number(window.potential_fps(), 1) + ")",
            "frame " + number(iFrameMs, 2) + " ms   world step " + number(iTickMs, 2) + " ms   HUD (queued) " + number(iHudMs, 2) + " ms   view " +
                std::to_string(static_cast<int>(window.device_metrics().horizontal_dpi() / 96.0 * area.width())) + " x " +
                std::to_string(static_cast<int>(window.device_metrics().vertical_dpi() / 96.0 * area.height())) + " px",
            std::string{ "F4 shadows " } + (iShadowMode == 0 ? "camera" : iShadowMode == 1 ? "cascaded" : iShadowMode == 2 ? "world" : "off") + "   F5 point lights " + on(iPointLights) +
                " (" + std::to_string(iPointLightNodes.size()) + ")   F6 PBR " + on(iPhysicallyBased),
            std::string{ "F7 sky " } + on(iSkyShown) + "   F8 HUD " + on(iHudShown) + "   F9 monsters " + on(iMonstersShown) + " (" +
                std::to_string(iWorld.monsters().size()) + ")   F11 zones " + (iZonesShown == 0 ? "all" : iZonesShown == 1 ? "the hero's" : "none") };
        scalar width = 0.0;
        for (auto const& line : lines)
            width = std::max(width, aGc.text_extent(neogfx::string{ line }, font).cx);
        // (y up)
        scalar const margin = 8.0;
        neogfx::rect const box{ point{ area.width() - width - margin * 3.0, area.height() - lineHeight * lines.size() - margin * 3.0 },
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
