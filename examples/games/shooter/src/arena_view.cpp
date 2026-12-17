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
#include <iomanip>
#include <sstream>

#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/hid/i_mouse.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/gfx/text/font.hpp>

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

        color team_color(std::string const& aTeam)
        {
            return aTeam == "red" ? color{ 0xFF, 0xB0, 0x60 } : color{ 0x90, 0xC8, 0xFF };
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
        build_scene();

        // mouse look: while the pointer is locked to this view, the mouse's own motion turns the player
        iMouseSink += neogfx::service<neogfx::i_mouse>().moved_relative()([this](neogfx::delta const& aMotion)
        {
            if (!mouse_look())
                return;
            iYaw -= aMotion.dx * MouseLookSensitivity;
            iPitch = std::clamp(iPitch - aMotion.dy * MouseLookSensitivity, -1.45, 1.45);
        });

        // the match is stepped as each frame is rendered; the timer just requests frames
        iLastTick = std::chrono::steady_clock::now();
        Animating([this]() { tick(); });
        Painted([this](neogfx::i_graphics_context& aGc) { paint_hud(aGc); });
        iFrameTimer.emplace(*this, [this](neogfx::widget_timer& aTimer)
        {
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

    void arena_view::build_scene()
    {
        // the level as it was made (in Design Studio) and a node for each fighter (its body, head and gun)
        iGraph = std::make_shared<sg::scene_graph_3d>(sg::scene_graph_model{ iLevel.model() });
        auto& g = *iGraph;
        auto const redBody = g.add_box(vec3{ 1.0, 1.0, 1.0 }, color{ 0xB0, 0x3A, 0x30 }, "red body");
        auto const blueBody = g.add_box(vec3{ 1.0, 1.0, 1.0 }, color{ 0x34, 0x5C, 0xB8 }, "blue body");
        auto const head = g.add_box(vec3{ 1.0, 1.0, 1.0 }, color{ 0xE0, 0xB8, 0x98 }, "head");
        auto const gun = g.add_box(vec3{ 1.0, 1.0, 1.0 }, color{ 0x30, 0x30, 0x34 }, "gun");
        if (g.active_scene() == sg::invalid_index)
            g.add_scene("arena", {});
        vec4 const identity{ 0.0, 0.0, 0.0, 1.0 };
        for (auto const& f : iMatch.fighters())
        {
            auto const node = g.add_node(f.name, f.feet, identity);
            g.add_node(f.name + " body", vec3{ 0.0, 0.65, 0.0 }, identity, vec3{ 0.7, 1.3, 0.45 }, node, f.team == "red" ? redBody : blueBody);
            g.add_node(f.name + " head", vec3{ 0.0, 1.55, 0.0 }, identity, vec3{ 0.38, 0.38, 0.38 }, node, head);
            g.add_node(f.name + " gun", vec3{ 0.22, 1.2, -0.45 }, identity, vec3{ 0.08, 0.1, 0.7 }, node, gun);
            g.scene(g.active_scene()).nodes().push_back(node);
            iFighterNodes.push_back(node);
        }
        g.touch();
        set_graph(std::static_pointer_cast<sg::i_scene_graph>(iGraph));
        auto const& p = iMatch.fighters()[0];
        iYaw = p.yaw;
        iPitch = p.pitch;
    }

    void arena_view::tick()
    {
        auto const now = std::chrono::steady_clock::now();
        auto const delta = std::min(std::chrono::duration<scalar>(now - iLastTick).count(), 0.05);
        iLastTick = now;
        iHelpFor = std::max(iHelpFor - delta, 0.0);
        iHitMarker = std::max(iHitMarker - delta, 0.0);
        iDamageFlash = std::max(iDamageFlash - delta, 0.0);
        iMatch.step(delta, read_input(delta));
        if (iMatch.player_hits() > 0)
            iHitMarker = 0.15;
        if (iMatch.player_hurt() > 0)
            iDamageFlash = 0.25;
        // (respawned: facing where its spawn point faces)
        auto const& p = iMatch.fighters()[0];
        if (p.alive() && !iWasAlive)
        {
            iYaw = p.yaw;
            iPitch = p.pitch;
        }
        iWasAlive = p.alive();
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
            iLooking = false;
        }
        auto key = [&](neogfx::scan_code_e aScanCode) { return focused && keyboard.is_key_pressed(aScanCode); };
        if (key(neogfx::ScanCode_F1) && !iHelpKey)
            iHelpFor = iHelpFor > 0.0 ? 0.0 : 1e9;
        iHelpKey = key(neogfx::ScanCode_F1);
        if (key(neogfx::ScanCode_ESCAPE) && !iEscapeKey)
            set_mouse_look(false);
        iEscapeKey = key(neogfx::ScanCode_ESCAPE);
        scalar const turn = 1.8 * aDelta;
        if (key(neogfx::ScanCode_LEFT)) iYaw += turn;
        if (key(neogfx::ScanCode_RIGHT)) iYaw -= turn;
        if (key(neogfx::ScanCode_UP)) iPitch = std::min(iPitch + turn, 1.45);
        if (key(neogfx::ScanCode_DOWN)) iPitch = std::max(iPitch - turn, -1.45);
        match::input input;
        auto const forward = match::facing(iYaw);
        vec3 const right{ -forward.z, 0.0, forward.x };
        if (key(neogfx::ScanCode_W)) input.wish += forward;
        if (key(neogfx::ScanCode_S)) input.wish -= forward;
        if (key(neogfx::ScanCode_D)) input.wish += right;
        if (key(neogfx::ScanCode_A)) input.wish -= right;
        if (input.wish.magnitude() > 0.0)
            input.wish = input.wish.normalized();
        input.run = key(neogfx::ScanCode_LSHIFT) || key(neogfx::ScanCode_RSHIFT);
        input.jump = key(neogfx::ScanCode_SPACE);
        input.fire = iFiring;
        input.yaw = iYaw;
        input.pitch = iPitch;
        return input;
    }

    void arena_view::pose()
    {
        auto& g = *iGraph;
        auto const& fighters = iMatch.fighters();
        for (std::size_t i = 0u; i < fighters.size(); ++i)
        {
            auto const& f = fighters[i];
            // (the dead, and the player (seen from inside), out of sight below the level)
            bool const hidden = !f.alive() || i == 0u;
            vec3 const at = hidden ? vec3{ f.feet.x, iLevel.bounds().min.y - 100.0, f.feet.z } : f.feet;
            g.node(iFighterNodes[i]).set_trs(sg::i_node::trs_transform{ at, sg::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, f.yaw) });
        }
        auto const& p = fighters[0];
        auto eye = p.eye();
        auto yaw = iYaw;
        auto pitch = iPitch;
        if (!p.alive())
        {
            // (rising above where it died, looking down)
            eye += vec3{ 0.0, 2.5, 0.0 } * std::clamp(match::RespawnDelay - p.respawnIn, 0.0, 1.0);
            yaw = p.yaw;
            pitch = -0.6;
        }
        auto const rotation = sg::scene_graph_3d::multiply(sg::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, yaw),
            sg::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, pitch));
        set_camera_view(camera_view{ sg::i_node::to_matrix(sg::i_node::trs_transform{ eye, rotation }), neogfx::to_rad(75.0), 0.05, 1000.0 });
    }

    void arena_view::mouse_button_clicked(neogfx::mouse_button aButton, const point& aPosition, neogfx::key_modifier aKeyModifier)
    {
        widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        set_focus();
        iLastMouse = aPosition;
        if (aButton == neogfx::mouse_button::Left)
        {
            // the click that takes the mouse for mouse look doesn't fire
            bool const takeMouse = !mouse_look() && !iNoPointerLock;
            if (takeMouse)
                set_mouse_look(true);
            iFiring = !takeMouse || !mouse_look();
        }
        else if (aButton == neogfx::mouse_button::Right)
            iLooking = true;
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
            iLooking = false;
    }

    void arena_view::mouse_moved(const point& aPosition, neogfx::key_modifier aKeyModifier)
    {
        widget::mouse_moved(aPosition, aKeyModifier);
        auto const dx = aPosition.x - iLastMouse.x;
        auto const dy = aPosition.y - iLastMouse.y;
        iLastMouse = aPosition;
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
        neogfx::font const font{ neogfx::font{}, neogfx::font_style::Bold, 13.0 };
        neogfx::font const large{ neogfx::font{}, neogfx::font_style::Bold, 26.0 };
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
            aGc.draw_text(point{ x, aY }, label, aFont, neogfx::text_format{ aColor, neogfx::text_effect{ neogfx::text_effect_type::Outline, color::Black, 2.0 } });
            return extents;
        };
        auto const lineHeight = aGc.text_extent(neogfx::string{ "0" }, font).cy;

        // shots
        for (auto const& t : iMatch.tracers())
        {
            auto const a = project(t.from);
            auto const b = project(t.to);
            if (a && b)
                aGc.draw_line(to_gc(*a), to_gc(*b), neogfx::pen{ team_color(t.team).with_alpha(std::clamp(t.ttl / 0.07, 0.0, 1.0)), 2.0 });
        }
        // hurt
        if (iDamageFlash > 0.0)
            aGc.fill_rect(area, color{ 0xFF, 0x20, 0x20 }.with_alpha(iDamageFlash * 1.2));

        auto const& p = iMatch.fighters()[0];
        point const centre{ w / 2.0, h / 2.0 };
        if (p.alive())
        {
            // crosshair (and a hit marker)
            for (auto const& d : { point{ 1.0, 0.0 }, point{ -1.0, 0.0 }, point{ 0.0, 1.0 }, point{ 0.0, -1.0 } })
                aGc.draw_line(centre + d * 5.0, centre + d * 13.0, neogfx::pen{ color::White.with_alpha(0.9), 2.0 });
            if (iHitMarker > 0.0)
                for (auto const& d : { point{ 1.0, 1.0 }, point{ -1.0, 1.0 }, point{ 1.0, -1.0 }, point{ -1.0, -1.0 } })
                    aGc.draw_line(centre + d * 7.0, centre + d * 14.0, neogfx::pen{ color{ 0xFF, 0x50, 0x40 }, 2.0 });
            // health
            scalar const barWidth = 220.0;
            aGc.fill_rect(neogfx::rect{ point{ margin, margin }, neogfx::size{ barWidth, 14.0 } }, color{ 0x00, 0x00, 0x00, 0x90 });
            aGc.fill_rect(neogfx::rect{ point{ margin + 2.0, margin + 2.0 }, neogfx::size{ (barWidth - 4.0) * std::clamp(p.health / 100.0, 0.0, 1.0), 10.0 } },
                p.health > 35 ? color{ 0x60, 0xE0, 0x70 } : color{ 0xFF, 0x50, 0x40 });
            text("HEALTH " + std::to_string(std::max(p.health, 0)), font, color::White, margin, margin + 18.0);
        }
        else if (!iMatch.over())
            text("Respawning in " + std::to_string(static_cast<int>(std::ceil(p.respawnIn))), large, color::White, centre.x, centre.y, align::Centre);

        // score and time
        auto const top = h - margin - lineHeight * 1.6;
        text("RED " + std::to_string(iMatch.score("red")), large, color{ 0xFF, 0x70, 0x60 }, centre.x - 70.0, top, align::Right);
        text(clock_text(iMatch.time_left()), font, color::White, centre.x, top + 6.0, align::Centre);
        text(std::to_string(iMatch.score("blue")) + " BLUE", large, color{ 0x80, 0xB8, 0xFF }, centre.x + 70.0, top);
        text("first to " + std::to_string(iMatch.score_limit()), font, color::White.with_alpha(0.7), centre.x, top - lineHeight, align::Centre);
        text("K " + std::to_string(p.kills) + "  D " + std::to_string(p.deaths), font, color::White, w - margin, margin, align::Right);

        // kill feed
        auto y = h - margin - lineHeight;
        auto const& feed = iMatch.kill_feed();
        for (auto it = feed.rbegin(); it != feed.rend(); ++it)
        {
            text(it->first, font, color::White.with_alpha(std::clamp(it->second, 0.0, 1.0)), w - margin, y, align::Right);
            y -= lineHeight * 1.2;
        }

        if (iMatch.over())
        {
            text(iMatch.winner(), large, color::White, centre.x, centre.y + 20.0, align::Centre);
            text("Next match in " + std::to_string(static_cast<int>(std::ceil(iMatch.next_match_in()))), font, color::White, centre.x, centre.y - 10.0, align::Centre);
        }
        if (iHelpFor > 0.0)
            text("click to look with the mouse (Esc frees it)   W/A/S/D move   Shift run   Space jump   left button fire   F1 help",
                font, color::White.with_alpha(std::clamp(iHelpFor / 2.0, 0.0, 1.0)), centre.x, margin + 40.0, align::Centre);
    }
}
