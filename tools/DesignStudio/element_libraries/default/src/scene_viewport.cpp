// scene_viewport.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.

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

#include <neogfx/neogfx.hpp>

#include "scene_editor.hpp"

namespace neogfx::DesignStudio
{
    scene_viewport::scene_viewport(i_layout& aLayout) :
        base_type{ aLayout }
    {
        set_mouse_camera_control(false);
        set_focus_policy(focus_policy::ClickFocus);
        set_lighting_model(scene_lighting::PhysicallyBased);
        set_shadows(true);
        set_shadow_algorithm(game::scene_shadow_algorithm::Cascaded);
        // (the camera usually looks at the scene from a distance: its cascades spaced for that, see shadow_cascade_uniformity)
        set_shadow_cascade_uniformity(0.5);
        set_environment_background(pbr_background_source::Prefiltered);
        // reversed float depth: the precision for the editor's near plane and distant views (and the grid over the ground)
        service<i_rendering_engine>().set_scene_depth(scene_depth::Reversed);
        service<i_rendering_engine>().set_depth_precision(depth_precision::Float32);
        iGridSink += EntitiesRendered([this](i_graphics_context& aGc, std::int32_t aLayer)
        {
            if (aLayer == 0)
            {
                draw_grid(aGc);
                draw_player(aGc);
            }
        });
        apply_camera();
    }

    scene_viewport::camera_mode scene_viewport::mode() const
    {
        return iMode;
    }

    void scene_viewport::set_mode(camera_mode aMode)
    {
        if (iMode == aMode)
            return;
        // keep looking at the same thing (isometric: from as far away as would show as much)
        auto const world = camera_world();
        auto const eye = iMode == camera_mode::Isometric ? iTarget + orbit_direction() * (iDistance / std::tan(iYfov / 2.0)) : 
            scene_editing::translation_of(world);
        auto const forward = -vec3{ world[2][0], world[2][1], world[2][2] };
        auto const focused = focus();
        if (aMode == camera_mode::Fly || aMode == camera_mode::Walk)
        {
            iEye = eye;
            iYaw = std::atan2(-forward.x, -forward.z);
            iPitch = std::asin(std::clamp(forward.y, -1.0, 1.0));
            if (aMode == camera_mode::Walk)
                iPitch = std::clamp(iPitch, -0.4, 0.4); // (looking ahead: dropped onto what is below, see settle)
        }
        else if (aMode == camera_mode::Isometric)
        {
            // (looking at what was being looked at (on the ground), from the diagonal nearest the way it was looked at, showing as 
            // much as was shown there (iDistance: half the view's height))
            iTarget = iMode == camera_mode::Fly || iMode == camera_mode::Walk ? vec3{ focused.x, 0.0, focused.z } : focused;
            auto const shown = iMode == camera_mode::Fly || iMode == camera_mode::Walk ? 10.0 : iDistance;
            iDistance = std::clamp(shown * std::tan(iYfov / 2.0), 0.5, 5000.0);
            auto const quarter = std::numbers::pi / 2.0;
            iYaw = std::round((std::atan2(-forward.x, -forward.z) - quarter / 2.0) / quarter) * quarter + quarter / 2.0;
            iPitch = IsometricPitch;
        }
        else if (aMode == camera_mode::Chase)
        {
            // (behind and above what was being looked at, facing the same way)
            iTarget = vec3{ focused.x, focused.y + EyeHeight, focused.z };
            iDistance = ChaseDistance;
            iYaw = std::atan2(-forward.x, -forward.z);
            iPitch = 0.3;
        }
        else if (iMode == camera_mode::Isometric)
        {
            // (orbiting where it was looking, as far away as shows as much)
            iDistance = iDistance / std::tan(iYfov / 2.0);
            iPitch = std::asin(std::clamp(-forward.y, -1.0, 1.0));
        }
        else
        {
            iTarget = eye + forward * iDistance;
            iYaw = std::atan2(-forward.x, -forward.z);
            iPitch = std::asin(std::clamp(-forward.y, -1.0, 1.0));
        }
        iMode = aMode;
        settle();
        apply_camera();
    }

    // the physics engine that keeps the player (walk and chase) out of the scene's colliders (neoGFX's own (the default), or 
    // one that neoGFX was built with: see available_physics_engines)
    physics_engine scene_viewport::physics() const
    {
        return iPhysicsEngine;
    }

    void scene_viewport::set_physics_engine(physics_engine aEngine)
    {
        auto const& available = available_physics_engines();
        if (std::find(available.begin(), available.end(), aEngine) == available.end())
            aEngine = physics_engine::NeoGfx;
        if (iPhysicsEngine == aEngine)
            return;
        iPhysicsEngine = aEngine;
        iEngineWorld = std::nullopt;
        settle();
        apply_camera();
    }

    // the camera as numbers (kept between sessions: see scene_editor::save_camera): its mode (0: orbit, 1: fly, 2: walk, 
    // 3: chase), orbit target and distance, fly eye, yaw and pitch
    std::vector<scalar> scene_viewport::camera_state() const
    {
        return { static_cast<scalar>(iMode), iTarget.x, iTarget.y, iTarget.z, iDistance, iEye.x, iEye.y, iEye.z, iYaw, iPitch };
    }

    bool scene_viewport::set_camera_state(std::vector<scalar> const& aState)
    {
        if (aState.size() != 10u || !std::all_of(aState.begin(), aState.end(), [](scalar aValue) { return std::isfinite(aValue); }))
            return false;
        iMode = static_cast<camera_mode>(std::clamp(static_cast<int>(aState[0]), 0, static_cast<int>(camera_mode::Isometric)));
        iTarget = vec3{ aState[1], aState[2], aState[3] };
        iDistance = std::max(aState[4], 0.05);
        iEye = vec3{ aState[5], aState[6], aState[7] };
        iYaw = aState[8];
        iPitch = std::clamp(aState[9], -1.55, 1.55);
        settle();
        apply_camera();
        return true;
    }

    // orbit: looking at aTarget from aDistance, aYaw about +y (0: from +z) and aPitch down
    void scene_viewport::set_orbit(vec3 const& aTarget, scalar aDistance, scalar aYaw, scalar aPitch)
    {
        iMode = camera_mode::Orbit;
        iTarget = aTarget;
        iDistance = std::max(aDistance, 0.05);
        iYaw = aYaw;
        iPitch = std::clamp(aPitch, -1.55, 1.55);
        apply_camera();
    }

    // walk and chase: the player put with its feet at aFeet (then settled onto what is below), facing aYaw (0: -z; else the way 
    // it faces): walk, the camera at eye height looking ahead; chase, the camera behind and above it, looking at it (so its 
    // capsule is in view)
    void scene_viewport::place_player(vec3 const& aFeet, std::optional<scalar> const& aYaw)
    {
        if (iMode != camera_mode::Walk && iMode != camera_mode::Chase)
            return;
        if (aYaw)
            iYaw = *aYaw;
        iFall = 0.0;
        if (iMode == camera_mode::Walk)
        {
            iEye = aFeet + vec3{ 0.0, EyeHeight, 0.0 };
            iPitch = 0.0;
        }
        else
        {
            iTarget = aFeet + vec3{ 0.0, EyeHeight, 0.0 };
            iDistance = ChaseDistance;
            iPitch = 0.3;
        }
        settle();
        apply_camera();
    }

    // fly: at aEye facing aYaw (0: -z) and aPitch (up)
    void scene_viewport::set_fly(vec3 const& aEye, scalar aYaw, scalar aPitch)
    {
        iMode = camera_mode::Fly;
        iEye = aEye;
        iYaw = aYaw;
        iPitch = std::clamp(aPitch, -1.55, 1.55);
        apply_camera();
    }

    // bring something into view (a centre and radius)
    void scene_viewport::frame(vec3 const& aCentre, scalar aRadius)
    {
        auto const distance = std::max(aRadius, 0.25) / std::sin(iYfov / 2.0) * 1.2;
        if (iMode == camera_mode::Orbit)
        {
            iTarget = aCentre;
            iDistance = distance;
        }
        else if (iMode == camera_mode::Isometric)
        {
            iTarget = aCentre;
            iDistance = std::max(aRadius, 0.25) * 1.2; // (half the view's height)
        }
        else if (iMode == camera_mode::Chase)
            iTarget = vec3{ aCentre.x, aCentre.y + EyeHeight, aCentre.z };
        else
            iEye = aCentre - forward() * distance;
        settle();
        apply_camera();
    }

    mat44 scene_viewport::camera_world() const
    {
        vec3 eye;
        vec4 rotation;
        if (orbiting())
        {
            // (chase: nearer if something is between the camera and the player, see chase_clearance)
            auto const distance = iMode == camera_mode::Chase ? std::min(iDistance, iChaseClearance) : 
                iMode == camera_mode::Isometric ? isometric_eye_distance(iDistance) : iDistance;
            eye = iTarget + orbit_direction() * distance;
            rotation = scene_graph::scene_graph_3d::look_at(eye, iTarget);
        }
        else
        {
            eye = iEye;
            rotation = scene_graph::scene_graph_3d::multiply(
                scene_graph::scene_graph_3d::axis_angle(vec3{ 0.0, 1.0, 0.0 }, iYaw),
                scene_graph::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, iPitch));
        }
        return scene_graph::i_node::to_matrix(scene_graph::i_node::trs_transform{ eye, rotation });
    }

    // (isometric: where a perspective camera that showed as much would be (e.g. for the size of handles drawn))
    vec3 scene_viewport::eye() const
    {
        if (iMode == camera_mode::Isometric)
            return iTarget + orbit_direction() * (iDistance / std::tan(iYfov / 2.0));
        return scene_editing::translation_of(camera_world());
    }

    // where the camera is looking at on (or towards) the ground: the orbit target, or a point ahead of the fly camera
    vec3 scene_viewport::focus() const
    {
        return orbiting() ? iTarget : iEye + forward() * 10.0;
    }

    // the near plane: as far as it can be without clipping what is being looked at, as the depth buffer's precision at a
    // distance is in proportion to it (with it at a few centimetres, surfaces a centimetre apart (e.g. a road on the ground) 
    // fight a few tens of metres away)
    scalar scene_viewport::near_plane() const
    {
        if (iMode == camera_mode::Isometric)
            return 1.0;
        return orbiting() ? std::clamp(iDistance * 0.02, 0.05, 5.0) : 0.25;
    }

    // the grid's spacing (0 for no grid)
    void scene_viewport::set_grid(scalar aStep)
    {
        iGridStep = aStep;
        iGridView = std::nullopt;
        update();
    }

    bool scene_viewport::grid_shown() const
    {
        return iGridShown;
    }

    void scene_viewport::show_grid(bool aShow)
    {
        iGridShown = aShow;
        update();
    }

    bool scene_viewport::mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier)
    {
        if (aWheel != mouse_wheel::Vertical || aDelta.dy == 0.0)
            return base_type::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
        // (the delta is in wheel units: 120 a notch (finer on a high resolution wheel or a touchpad))
        auto const notches = aDelta.dy / 120.0;
        if (iMode == camera_mode::Chase)
            iDistance = std::clamp(iDistance * std::pow(0.85, notches), 1.5, 20.0);
        else if (iMode == camera_mode::Orbit)
            iDistance = std::clamp(iDistance * std::pow(0.85, notches), 0.05, 1e5);
        else if (iMode == camera_mode::Isometric)
            iDistance = std::clamp(iDistance * std::pow(0.85, notches), 0.5, 5000.0); // (half the view's height)
        else if (iMode == camera_mode::Walk)
            move_player(forward() * (notches * speed(aKeyModifier) * 0.25), 0.0);
        else
            iEye = iEye + forward() * (notches * speed(aKeyModifier) * 0.25);
        apply_camera();
        return true;
    }

    void scene_viewport::mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        iLastMouse = aPosition;
        if (aButton == mouse_button::Left)
        {
            iDragging = mouse_button::Left;
            if (OnLeftPressed)
                OnLeftPressed(aPosition, aKeyModifier);
        }
        else if (aButton == mouse_button::Right || aButton == mouse_button::Middle)
        {
            iDragging = aButton;
            iPanning = (aButton == mouse_button::Middle) || (aKeyModifier & key_modifier::SHIFT) != key_modifier::None;
        }
    }

    void scene_viewport::mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        // (as a click: the editor selects; no camera reset)
        mouse_button_clicked(aButton, aPosition, aKeyModifier);
    }

    void scene_viewport::mouse_button_released(mouse_button aButton, const point& aPosition)
    {
        widget::mouse_button_released(aButton, aPosition);
        if (iDragging == mouse_button::Left && aButton == mouse_button::Left && OnLeftReleased)
            OnLeftReleased(aPosition);
        if (iDragging == aButton)
            iDragging = std::nullopt;
    }

    void scene_viewport::mouse_moved(const point& aPosition, key_modifier aKeyModifier)
    {
        widget::mouse_moved(aPosition, aKeyModifier);
        auto const dx = aPosition.x - iLastMouse.x;
        auto const dy = aPosition.y - iLastMouse.y;
        iLastMouse = aPosition;
        if (!iDragging)
            return;
        if (*iDragging == mouse_button::Left)
        {
            if (OnLeftDragged)
                OnLeftDragged(aPosition);
            return;
        }
        if (iMode == camera_mode::Isometric)
        {
            // (panned over the ground: what is under the mouse stays there)
            auto const world = camera_world();
            vec3 const right{ world[0][0], 0.0, world[0][2] };
            vec3 const ahead = vec3{ -world[2][0], 0.0, -world[2][2] }.normalized();
            auto const unitsPerPixel = 2.0 * iDistance / std::max(client_rect().extents().cy, 1.0);
            iTarget = iTarget - right.normalized() * (dx * unitsPerPixel) + ahead * (dy * unitsPerPixel / std::sin(IsometricPitch));
        }
        else if (iMode == camera_mode::Orbit && iPanning)
        {
            auto const world = camera_world();
            vec3 const right{ world[0][0], world[0][1], world[0][2] };
            vec3 const up{ world[1][0], world[1][1], world[1][2] };
            auto const unitsPerPixel = 2.0 * iDistance * std::tan(iYfov / 2.0) / std::max(client_rect().extents().cy, 1.0);
            iTarget = iTarget - right * (dx * unitsPerPixel) + up * (dy * unitsPerPixel);
        }
        else if (orbiting())
        {
            iYaw -= dx * 0.01;
            iPitch = std::clamp(iPitch + dy * 0.01, iMode == camera_mode::Chase ? -0.3 : -1.55, iMode == camera_mode::Chase ? 1.3 : 1.55);
        }
        else
        {
            iYaw -= dx * 0.005;
            iPitch = std::clamp(iPitch - dy * 0.005, -1.55, 1.55);
        }
        apply_camera();
    }

    bool scene_viewport::key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier)
    {
        // (isometric: Q/E turn the view a quarter turn)
        if (iMode == camera_mode::Isometric && (aKeyModifier & key_modifier::CTRL) == key_modifier::None && 
            (aKeyCode == KeyCode_q || aKeyCode == KeyCode_e))
        {
            iYaw += (aKeyCode == KeyCode_q ? -1.0 : 1.0) * std::numbers::pi / 2.0;
            apply_camera();
            return true;
        }
        if ((aKeyModifier & key_modifier::CTRL) == key_modifier::None && is_movement_key(aKeyCode))
        {
            iKeysDown.insert(aKeyCode);
            iModifiers = aKeyModifier;
            if (!iMover)
            {
                iLastMove = std::chrono::steady_clock::now();
                iMover.emplace(*this, [this](widget_timer& aTimer) { move_tick(aTimer); }, std::chrono::milliseconds{ 16 });
            }
            return true;
        }
        if (OnKey && OnKey(aKeyCode, aKeyModifier))
            return true;
        return base_type::key_pressed(aScanCode, aKeyCode, aKeyModifier);
    }

    bool scene_viewport::key_released(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier)
    {
        iKeysDown.erase(aKeyCode);
        iModifiers = aKeyModifier;
        return base_type::key_released(aScanCode, aKeyCode, aKeyModifier);
    }

    void scene_viewport::focus_lost(focus_reason aFocusReason)
    {
        base_type::focus_lost(aFocusReason);
        iKeysDown.clear();
    }

    bool scene_viewport::is_movement_key(key_code_e aKeyCode)
    {
        switch (aKeyCode)
        {
        case KeyCode_w:
        case KeyCode_a:
        case KeyCode_s:
        case KeyCode_d:
        case KeyCode_q:
        case KeyCode_e:
            return true;
        default:
            return false;
        }
    }

    scalar scene_viewport::speed(key_modifier aKeyModifier) const
    {
        // (walking, and the chase camera's player walking: 4 m/s (running: 16))
        scalar const base = iMode == camera_mode::Orbit ? std::max(iDistance * 0.6, 2.0) : 
            iMode == camera_mode::Isometric ? std::max(iDistance * 1.2, 2.0) : iMode == camera_mode::Fly ? 6.0 : 4.0;
        return (aKeyModifier & key_modifier::SHIFT) != key_modifier::None ? base * 4.0 : base;
    }

    vec3 scene_viewport::forward() const
    {
        auto const world = camera_world();
        return -vec3{ world[2][0], world[2][1], world[2][2] };
    }

    void scene_viewport::move_tick(widget_timer& aTimer)
    {
        auto const now = std::chrono::steady_clock::now();
        scalar const seconds = std::min(std::chrono::duration<scalar>(now - iLastMove).count(), 0.1);
        iLastMove = now;
        // (and while the player falls)
        if (iKeysDown.empty() && !(on_ground() && iFall > 0.0))
        {
            iMover = std::nullopt;
            return;
        }
        aTimer.again();
        auto const world = camera_world();
        vec3 const right{ world[0][0], world[0][1], world[0][2] };
        vec3 ahead = forward();
        if (iMode != camera_mode::Fly)
        {
            // over the ground
            ahead.y = 0.0;
            ahead = ahead.magnitude() > 0.0 ? ahead.normalized() : vec3{ 0.0, 0.0, -1.0 };
        }
        vec3 move{};
        if (iKeysDown.contains(KeyCode_w)) move += ahead;
        if (iKeysDown.contains(KeyCode_s)) move -= ahead;
        if (iKeysDown.contains(KeyCode_d)) move += right;
        if (iKeysDown.contains(KeyCode_a)) move -= right;
        if (!on_ground() && iMode != camera_mode::Isometric && iKeysDown.contains(KeyCode_e)) move += vec3{ 0.0, 1.0, 0.0 };
        if (!on_ground() && iMode != camera_mode::Isometric && iKeysDown.contains(KeyCode_q)) move -= vec3{ 0.0, 1.0, 0.0 };
        if (move.magnitude() != 0.0)
            move = move.normalized() * (speed(iModifiers) * seconds);
        else if (!on_ground())
            return;
        if (on_ground())
            move_player(move, seconds);
        else if (orbiting())
            iTarget += move;
        else
            iEye += move;
        apply_camera();
    }

    // orbit and chase: around a target (else the camera is where it is: fly and walk)
    bool scene_viewport::orbiting() const
    {
        return iMode == camera_mode::Orbit || iMode == camera_mode::Chase || iMode == camera_mode::Isometric;
    }

    // walk and chase: at eye height over the ground
    bool scene_viewport::on_ground() const
    {
        return iMode == camera_mode::Walk || iMode == camera_mode::Chase;
    }

    vec3 scene_viewport::orbit_direction() const
    {
        return vec3{ std::cos(iPitch) * std::sin(iYaw), std::sin(iPitch), std::cos(iPitch) * std::cos(iYaw) };
    }

    // the player (walk and chase): its eye (the walk camera's eye, the chase camera's target)
    vec3& scene_viewport::player_eye()
    {
        return iMode == camera_mode::Chase ? iTarget : iEye;
    }

    bool scene_viewport::overlap(aabb const& aLeft, aabb const& aRight)
    {
        return aLeft.min.x <= aRight.max.x && aLeft.max.x >= aRight.min.x && aLeft.min.y <= aRight.max.y && aLeft.max.y >= aRight.min.y &&
            aLeft.min.z <= aRight.max.z && aLeft.max.z >= aRight.min.z;
    }

    // the scene's colliders (made by scene_graph_canvas from its "collider" components) whose bounds meet aBounds (n.b. used while 
    // their data is locked)
    std::vector<scene_viewport::nearby_collider> scene_viewport::colliders_near(aabb const& aBounds) const
    {
        std::vector<nearby_collider> result;
        auto& colliders = ecs().component<game::box_collider_3d>();
        auto& infos = ecs().component<game::entity_info>();
        for (auto entity : colliders.entities())
        {
            if (infos.has_entity_record_no_lock(entity) && infos.entity_record_no_lock(entity).destroyed)
                continue;
            auto const& collider = colliders.entity_record_no_lock(entity);
            if (collider.hull.empty())
                continue;
            std::optional<mat44> transformation;
            if (collider.transformation)
                transformation = collider.transformation->as<scalar>();
            if (overlap(game::collider_aabb(collider, transformation), aBounds))
                result.push_back(nearby_collider{ &collider, transformation });
        }
        return result;
    }

    // the player's capsule, its feet at aFeet
    game::box_collider_3d scene_viewport::player_collider(vec3 const& aFeet)
    {
        game::box_collider_3d result{ 0u };
        result.shape = game::collider_shape::Hull;
        result.hull.push_back((aFeet + vec3{ 0.0, PlayerRadius, 0.0 }).as<float>());
        result.hull.push_back((aFeet + vec3{ 0.0, PlayerHeight - PlayerRadius, 0.0 }).as<float>());
        result.radius = static_cast<float>(PlayerRadius);
        return result;
    }

    // the player out of the colliders: moved by its deepest penetration (along its normal, by its depth) until it is in none 
    // (as far as eight moves go); whether it was pushed up (onto something: standing on it). aDown: coming down (onto something,
    // so moved straight up out of it, not back off an edge that it is coming down onto)
    bool scene_viewport::resolve(std::vector<nearby_collider> const& aColliders, vec3& aFeet, bool aDown)
    {
        bool standing = false;
        for (int i = 0; i < 8; ++i)
        {
            auto const player = player_collider(aFeet);
            std::optional<game::shape_penetration> deepest;
            for (auto const& nearby : aColliders)
                if (auto const penetration = game::colliders_penetration(player, std::nullopt, *nearby.collider, nearby.transformation); 
                    penetration && (!deepest || penetration->depth > deepest->depth))
                    deepest = penetration;
            if (!deepest || deepest->depth <= 1e-5)
                break;
            if (aDown && deepest->normal.y > 0.1)
            {
                aFeet.y += std::min(deepest->depth / deepest->normal.y, StepHeight) + 1e-4;
                standing = true;
                continue;
            }
            aFeet += deepest->normal * (deepest->depth + 1e-4);
            if (deepest->normal.y > 0.6)
                standing = true;
        }
        return standing;
    }

    bool scene_viewport::penetrates(std::vector<nearby_collider> const& aColliders, vec3 const& aFeet)
    {
        auto const player = player_collider(aFeet);
        for (auto const& nearby : aColliders)
            if (game::colliders_overlap(player, std::nullopt, *nearby.collider, nearby.transformation))
                return true;
        return false;
    }

    // the player moved (over the ground by aMove, up a step if there is one, and down by its fall over aSeconds) and kept out 
    // of the colliders (moving no more than half its radius at a time, so as not to pass through thin ones)
    void scene_viewport::move_player(vec3 aMove, scalar aSeconds)
    {
        if (!on_ground())
            return;
        aMove.y = 0.0;
        if (iPhysicsEngine != physics_engine::NeoGfx)
        {
            move_engine_player(aMove, aSeconds);
            return;
        }
        auto& eye = player_eye();
        vec3 feet = eye - vec3{ 0.0, EyeHeight, 0.0 };
        iFall += Gravity * aSeconds;
        auto const fall = iFall * aSeconds;
        auto const reach = aMove.magnitude() + PlayerRadius + StepHeight + fall + 1.0;
        std::optional<scoped_component_data_lock<game::box_collider_3d>> lock;
        std::vector<nearby_collider> colliders;
        if (have_ecs())
        {
            lock.emplace(ecs());
            colliders = colliders_near(aabb{ feet - vec3{ reach, reach, reach }, feet + vec3{ reach, reach + PlayerHeight, reach } });
        }
        scalar const substep = PlayerRadius * 0.5;
        // up a step (unless something is above)
        vec3 at = feet + vec3{ 0.0, StepHeight, 0.0 };
        scalar raised = StepHeight;
        if (penetrates(colliders, at))
        {
            at = feet;
            raised = 0.0;
        }
        // across
        auto const across = std::max<std::size_t>(1u, static_cast<std::size_t>(std::ceil(aMove.magnitude() / substep)));
        for (std::size_t i = 0u; i < across; ++i)
        {
            at += aMove / static_cast<scalar>(across);
            resolve(colliders, at);
        }
        // and down (by the step and its fall), onto what is below (or the ground)
        auto const down = raised + fall;
        auto const downs = std::max<std::size_t>(1u, static_cast<std::size_t>(std::ceil(down / substep)));
        bool standing = false;
        for (std::size_t i = 0u; i < downs && !standing; ++i)
        {
            at.y -= down / static_cast<scalar>(downs);
            standing = resolve(colliders, at, true);
            if (at.y <= 0.0)
            {
                at.y = 0.0;
                standing = true;
            }
        }
        if (standing)
            iFall = 0.0;
        eye = at + vec3{ 0.0, EyeHeight, 0.0 };
    }

    // the player (walk and chase) out of the colliders and dropped onto what is below it (or the ground)
    void scene_viewport::settle()
    {
        if (!on_ground())
            return;
        iFall = 0.0;
        if (iPhysicsEngine != physics_engine::NeoGfx)
        {
            settle_engine_player();
            return;
        }
        auto& eye = player_eye();
        vec3 at = eye - vec3{ 0.0, EyeHeight, 0.0 };
        at.y = std::max(at.y, 0.0);
        std::optional<scoped_component_data_lock<game::box_collider_3d>> lock;
        std::vector<nearby_collider> colliders;
        if (have_ecs())
        {
            lock.emplace(ecs());
            auto const reach = PlayerRadius + 1.0;
            colliders = colliders_near(aabb{ vec3{ at.x - reach, -1.0, at.z - reach }, vec3{ at.x + reach, at.y + PlayerHeight + 1.0, at.z + reach } });
        }
        bool standing = resolve(colliders, at);
        scalar const substep = PlayerRadius * 0.5;
        while (!standing && at.y > 0.0)
        {
            at.y -= std::min(substep, at.y);
            standing = resolve(colliders, at, true);
        }
        at.y = std::max(at.y, 0.0);
        eye = at + vec3{ 0.0, EyeHeight, 0.0 };
    }

    game::entity_archetype const& scene_viewport::engine_collider_archetype()
    {
        static game::entity_archetype const sArchetype{ "SceneEditorCollider", { game::box_collider_3d::meta::id() } };
        return sArchetype;
    }

    game::entity_archetype const& scene_viewport::engine_player_archetype()
    {
        static game::entity_archetype const sArchetype{ "SceneEditorPlayer", { game::rigid_body::meta::id(), game::box_collider_3d::meta::id() } };
        return sArchetype;
    }

    scene_viewport::engine_world& scene_viewport::physics_world()
    {
        if (iEngineWorld)
            return *iEngineWorld;
        auto constexpr flags = game::ecs_flags::Default | game::ecs_flags::NoThreads;
        engine_world world;
        switch (iPhysicsEngine)
        {
#ifdef NEOGFX_PHYSICS_JOLT
        case physics_engine::Jolt:
            world.ecs = game::make_ecs<game::jolt_physics_3d>(flags);
            world.step = [ecs = world.ecs.get()](std::uint32_t aSteps) { ecs->system<game::jolt_physics_3d>().step(aSteps); };
            break;
#endif
#ifdef NEOGFX_PHYSICS_BULLET
        case physics_engine::Bullet:
            world.ecs = game::make_ecs<game::bullet_physics_3d>(flags);
            world.step = [ecs = world.ecs.get()](std::uint32_t aSteps) { ecs->system<game::bullet_physics_3d>().step(aSteps); };
            break;
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
        case physics_engine::PhysX:
            world.ecs = game::make_ecs<game::physx_physics_3d>(flags);
            world.step = [ecs = world.ecs.get()](std::uint32_t aSteps) { ecs->system<game::physx_physics_3d>().step(aSteps); };
            break;
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
        case physics_engine::Box3D:
            world.ecs = game::make_ecs<game::box3d_physics_3d>(flags);
            world.step = [ecs = world.ecs.get()](std::uint32_t aSteps) { ecs->system<game::box3d_physics_3d>().step(aSteps); };
            break;
#endif
        default:
            throw std::logic_error("neogfx::DesignStudio::scene_viewport: no such physics engine");
        }
        for (auto const* archetype : { &engine_collider_archetype(), &engine_player_archetype() })
            if (!world.ecs->archetype_registered(*archetype))
                world.ecs->register_archetype(*archetype);
        // (stepped by the editor, in fixed steps, under gravity)
        auto& gameWorld = world.ecs->system<game::game_world>();
        gameWorld.set_physics_pump(game::physics_pump::Step);
        gameWorld.set_time_step(EngineTimeStep);
        auto& worldClock = world.ecs->shared_component<game::clock>()[0];
        worldClock.timestepGrowth = 1.0;
        worldClock.maximumTimestep = worldClock.timestep;
        world.ecs->shared_component<game::physics>()[0].uniformGravity = vec3f{ 0.0f, static_cast<float>(-Gravity), 0.0f };
        // the ground (as far as neoGFX's own colliders' octree reaches: see scene_graph_canvas)
        game::box_collider_3d ground{ SceneColliderMask };
        ground.hull.push_back(vec3f{ -4096.0f, -1.0f, -4096.0f });
        ground.hull.push_back(vec3f{ 4096.0f, 0.0f, 4096.0f });
        world.ecs->create_entity(engine_collider_archetype(), ground);
        // the player (its rigid body at its feet)
        auto capsule = player_collider(vec3{});
        auto const feet = player_eye() - vec3{ 0.0, EyeHeight, 0.0 };
        world.player = world.ecs->create_entity(engine_player_archetype(), game::rigid_body{ feet.as<float>(), PlayerMass }, capsule);
        iEngineWorld.emplace(std::move(world));
        return *iEngineWorld;
    }

    // the engine's copies of the canvas's colliders: new ones made, those moved moved, those gone gone
    void scene_viewport::update_engine_colliders(engine_world& aWorld) const
    {
        if (!have_ecs())
            return;
        scoped_component_data_lock<game::box_collider_3d> lock{ ecs() };
        auto& colliders = ecs().component<game::box_collider_3d>();
        auto& infos = ecs().component<game::entity_info>();
        auto& copies = aWorld.ecs->component<game::box_collider_3d>();
        std::set<entity_id> present;
        for (auto entity : colliders.entities())
        {
            if (infos.has_entity_record_no_lock(entity) && infos.entity_record_no_lock(entity).destroyed)
                continue;
            auto const& collider = colliders.entity_record_no_lock(entity);
            if (collider.hull.empty())
                continue;
            present.insert(entity);
            auto const existing = aWorld.colliders.find(entity);
            if (existing == aWorld.colliders.end())
                aWorld.colliders.emplace(entity, aWorld.ecs->create_entity(engine_collider_archetype(), game::box_collider_3d{ collider }));
            else
            {
                auto& copy = copies.entity_record_no_lock(existing->second);
                if (copy.transformation != collider.transformation || copy.hull.size() != collider.hull.size() || copy.shape != collider.shape)
                    copy = collider;
            }
        }
        for (auto i = aWorld.colliders.begin(); i != aWorld.colliders.end();)
            if (!present.contains(i->first))
            {
                aWorld.ecs->destroy_entity(i->second);
                i = aWorld.colliders.erase(i);
            }
            else
                ++i;
    }

    // the player's rigid body: upright (and, if given, at aFeet, still)
    game::rigid_body& scene_viewport::engine_player(engine_world& aWorld, std::optional<vec3> const& aFeet)
    {
        auto& body = aWorld.ecs->component<game::rigid_body>().entity_record_no_lock(aWorld.player);
        body.angle = vec3f{};
        body.spin = vec3f{};
        if (aFeet)
        {
            body.position = aFeet->as<float>();
            body.velocity = vec3f{};
        }
        return body;
    }

    // the player walked (by aMove over aSeconds: its velocity over the ground, keeping its vertical velocity) and the engine 
    // stepped for the time (aSeconds 0 (e.g. the wheel): moved there, then one step)
    void scene_viewport::move_engine_player(vec3 const& aMove, scalar aSeconds)
    {
        auto& world = physics_world();
        update_engine_colliders(world);
        auto& eye = player_eye();
        std::uint32_t steps = 1u;
        {
            auto& body = engine_player(world);
            if (aSeconds > 0.0)
            {
                body.velocity = vec3f{ static_cast<float>(aMove.x / aSeconds), body.velocity.y, static_cast<float>(aMove.z / aSeconds) };
                world.owed += std::min(aSeconds, 0.1);
                steps = static_cast<std::uint32_t>(world.owed / EngineTimeStep);
                world.owed -= steps * EngineTimeStep;
            }
            else
                body.position = (body.position.as<scalar>() + aMove).as<float>();
        }
        if (steps > 0u)
            world.step(steps);
        auto& body = engine_player(world);
        // (still falling: see move_tick)
        iFall = std::abs(body.velocity.y) > 0.05f ? std::abs(body.velocity.y) : 0.0;
        eye = body.position.as<scalar>() + vec3{ 0.0, EyeHeight, 0.0 };
    }

    // the player put where it is (out of the colliders, by the engine) and dropped onto what is below it: stepped until it 
    // is at rest (as far as five seconds go)
    void scene_viewport::settle_engine_player()
    {
        auto& world = physics_world();
        update_engine_colliders(world);
        auto& eye = player_eye();
        auto feet = eye - vec3{ 0.0, EyeHeight, 0.0 };
        feet.y = std::max(feet.y, 0.0);
        engine_player(world, feet);
        world.owed = 0.0;
        for (int i = 0; i < static_cast<int>(5.0 / EngineTimeStep); ++i)
        {
            auto const before = engine_player(world).position;
            world.step(1u);
            auto const& body = engine_player(world);
            if (i > 1 && std::abs(body.velocity.y) < 0.05f && (body.position - before).magnitude() < 1e-4f)
                break;
        }
        auto& body = engine_player(world);
        body.velocity = vec3f{};
        iFall = 0.0;
        eye = body.position.as<scalar>() + vec3{ 0.0, EyeHeight, 0.0 };
    }

    // how far the chase camera can be from the player before something is in the way (a small sphere (the camera) moved out 
    // from the player's eye in steps of less than its size, so as not to pass through thin colliders; not below the ground)
    scalar scene_viewport::chase_clearance() const
    {
        static constexpr scalar Size = 0.15;
        static constexpr scalar Step = 0.1;
        auto const direction = orbit_direction();
        if (!have_ecs())
            return iDistance;
        scoped_component_data_lock<game::box_collider_3d> lock{ ecs() };
        auto const end = iTarget + direction * iDistance;
        aabb const bounds{ vec3{ std::min(iTarget.x, end.x), std::min(iTarget.y, end.y), std::min(iTarget.z, end.z) } - vec3{ Size, Size, Size },
            vec3{ std::max(iTarget.x, end.x), std::max(iTarget.y, end.y), std::max(iTarget.z, end.z) } + vec3{ Size, Size, Size } };
        auto const colliders = colliders_near(bounds);
        game::box_collider_3d camera{ 0u };
        camera.shape = game::collider_shape::Hull;
        camera.radius = static_cast<float>(Size);
        for (scalar distance = PlayerRadius + Size; distance < iDistance; distance += Step)
        {
            auto const at = iTarget + direction * distance;
            camera.hull.clear();
            camera.hull.push_back(at.as<float>());
            bool blocked = at.y < Size;
            for (auto const& nearby : colliders)
                if (!blocked && game::colliders_overlap(camera, std::nullopt, *nearby.collider, nearby.transformation))
                    blocked = true;
            if (blocked)
                return std::max(distance - Step, PlayerRadius + Size);
        }
        return iDistance;
    }

    void scene_viewport::apply_camera()
    {
        if (iMode == camera_mode::Chase)
            iChaseClearance = chase_clearance();
        set_camera_view(camera_view{ camera_world(), iYfov, near_plane(), 
            iMode == camera_mode::Isometric ? isometric_eye_distance(iDistance) * 2.0 + 5000.0 : 5000.0,
            iMode == camera_mode::Isometric ? std::optional<scalar>{ iDistance } : std::nullopt });
        if (OnCameraChanged)
            OnCameraChanged();
    }

    // the grid: drawn after the scene's entities, depth tested against them (its entities, on an ECS of its own, are made again
    // when the view changes). N.B. the drawing is queued: the shader program's state (its lights, shadows and background) is read
    // when it is done, for the scene and the grid alike, so it isn't changed here.
    void scene_viewport::draw_grid(i_graphics_context& aGc)
    {
        static constexpr std::size_t Bands = 12u;
        static constexpr scalar MajorOpacity = 0.35;
        if (!iGridShown || iGridStep <= 0.0 || !entity_transformation())
            return;
        auto const extents = client_rect().extents();
        if (extents.cx < 1.0 || extents.cy < 1.0)
            return;
        if (!iGridEcs)
        {
            iGridEcs = std::make_shared<game::ecs>(ecs_flags::Default | ecs_flags::NoThreads);
            iGridEcs->component<game::mesh_filter>();
            iGridEcs->component<game::mesh_renderer>();
            iGridEcs->component<game::mesh_render_cache>();
            static game::renderable_entity_archetype const sArchetype
            {
                { 0x0987f192, 0xb41f, 0x4798, 0xa244, { 0xc8, 0x4b, 0x65, 0xfc, 0x2b, 0xdd } },
                "SceneEditorGrid",
                { game::mesh_renderer::meta::id(), game::mesh_filter::meta::id(), game::model_transformation::meta::id() }
            };
            if (!iGridEcs->archetype_registered(sArchetype))
                iGridEcs->register_archetype(sArchetype);
            game::pbr_material emitter;
            emitter.metallic = 0.0;
            emitter.roughness = 1.0;
            emitter.emissive = vec3{ 1.0, 1.0, 1.0 };
            emitter.doubleSided = true;
            for (std::size_t band = 1u; band <= Bands; ++band)
            {
                game::material material{ neogfx::to_ecs_component(color::Black.with_alpha(MajorOpacity * band / Bands)) };
                material.pbr = emitter;
                iGridEntities.push_back(iGridEcs->create_entity(sArchetype,
                    game::mesh_filter{ {}, game::mesh{}, {} },
                    game::mesh_renderer{ material },
                    game::model_transformation{}));
            }
        }
        auto const world = camera_world();
        grid_view const view{ world, extents, iGridStep, near_plane(), 
            iMode == camera_mode::Isometric ? iDistance / std::tan(iYfov / 2.0) : orbiting() ? iDistance : 0.0 };
        if (iGridView != view)
        {
            iGridView = view;
            // rays through the view's edges (isometric: as seen by a (perspective) camera looking the same way, as far away as would
            // show as much, so its lines are spaced and drawn as for orbiting)
            std::vector<vec3> rays;
            auto eye = scene_editing::translation_of(world);
            if (iMode == camera_mode::Isometric)
                eye = iTarget + orbit_direction() * view.distance;
            for (int i = 0; i <= 8; ++i)
            {
                scalar const s = i / 8.0;
                for (auto const& at : { point{ s * extents.cx, 0.0 }, point{ s * extents.cx, extents.cy }, point{ 0.0, s * extents.cy }, point{ extents.cx, s * extents.cy } })
                    if (iMode == camera_mode::Isometric)
                    {
                        vec3 const right{ world[0][0], world[0][1], world[0][2] };
                        vec3 const up{ world[1][0], world[1][1], world[1][2] };
                        vec3 const back{ world[2][0], world[2][1], world[2][2] };
                        auto const tanHalf = std::tan(iYfov / 2.0);
                        auto const x = at.x / std::max(extents.cx, 1.0) * 2.0 - 1.0;
                        auto const y = 1.0 - at.y / std::max(extents.cy, 1.0) * 2.0;
                        rays.push_back((-back + right * (x * tanHalf * extents.cx / std::max(extents.cy, 1.0)) + up * (y * tanHalf)).normalized());
                    }
                    else if (auto const r = ray(at))
                        rays.push_back(r->second);
            }
            auto meshes = scene_editing::ground_grid(eye, view.distance, rays, iGridStep,
                2.0 * std::tan(iYfov / 2.0) / extents.cy, near_plane(), Bands);
            // (each band's vertices and faces padded (degenerate triangles) to a power of two (at least 1024), so that as the view
            // changes its mesh's size seldom does: a mesh whose size changes is given new space in the vertex buffer, the old freed 
            // only frames later and not merged with free space next to it, so a grid made again every frame grew the buffer without
            // end (until allocating it failed))
            for (auto& mesh : meshes)
            {
                if (mesh.vertices.empty())
                    continue;
                auto const vertexCapacity = std::max<std::size_t>(std::bit_ceil(mesh.vertices.size()), 1024u);
                auto const faceCapacity = std::max<std::size_t>(std::bit_ceil(mesh.faces.size()), 1024u);
                auto const padding = mesh.vertices[0];
                while (mesh.vertices.size() < vertexCapacity)
                    mesh.vertices.push_back(padding);
                while (mesh.faces.size() < faceCapacity)
                    mesh.faces.push_back(game::face{ 0u, 0u, 0u });
            }
            for (std::size_t band = 1u; band <= Bands; ++band)
            {
                auto const entity = iGridEntities[band - 1u];
                {
                    scoped_component_data_lock<game::mesh_filter, game::mesh_render_cache> lock{ *iGridEcs };
                    iGridEcs->populate(entity, game::mesh_filter{ {}, std::move(meshes[band]), {} });
                }
                game::set_render_cache_dirty(*iGridEcs, entity);
            }
        }
        aGc.draw_entities(*iGridEcs, 0, *entity_transformation(), reversed_depth());
    }

    // 3PV (chase): the player, its capsule (see move_player) where it stands, half transparent (so that it is seen as the 
    // editor's, not the scene's, and what is behind it can be seen)
    void scene_viewport::draw_player(i_graphics_context& aGc)
    {
        if (iMode != camera_mode::Chase || !entity_transformation())
            return;
        if (!iPlayerEcs)
        {
            iPlayerEcs = std::make_shared<game::ecs>(ecs_flags::Default | ecs_flags::NoThreads);
            iPlayerEcs->component<game::mesh_filter>();
            iPlayerEcs->component<game::mesh_renderer>();
            iPlayerEcs->component<game::mesh_render_cache>();
            static game::renderable_entity_archetype const sArchetype
            {
                { 0xa8d57bed, 0xb47f, 0x4cf6, 0x9a79, { 0x65, 0xc8, 0x37, 0xfc, 0x2a, 0xac } },
                "SceneEditorPlayer",
                { game::mesh_renderer::meta::id(), game::mesh_filter::meta::id(), game::model_transformation::meta::id() }
            };
            if (!iPlayerEcs->archetype_registered(sArchetype))
                iPlayerEcs->register_archetype(sArchetype);
            // (a capsule, its feet at its origin: rings from pole to pole, outward faces anticlockwise, smooth)
            static constexpr std::uint32_t Segments = 24u;
            static constexpr std::uint32_t Rings = 8u; // (each hemisphere's)
            game::mesh mesh;
            game::model_transformation model;
            for (std::uint32_t ring = 0u; ring <= Rings * 2u + 1u; ++ring)
            {
                bool const top = ring > Rings;
                auto const latitude = std::numbers::pi * ((top ? ring - 1u : ring) / static_cast<scalar>(Rings * 2u) - 0.5);
                auto const y = (top ? PlayerHeight - PlayerRadius : PlayerRadius) + PlayerRadius * std::sin(latitude);
                auto const across = PlayerRadius * std::cos(latitude);
                for (std::uint32_t segment = 0u; segment < Segments; ++segment)
                {
                    auto const longitude = 2.0 * std::numbers::pi * segment / Segments;
                    vec3 const out{ std::sin(longitude), 0.0, std::cos(longitude) };
                    mesh.vertices.push_back(vec3{ out.x * across, y, out.z * across }.as<float>());
                    mesh.uv.push_back(vec2f{ static_cast<float>(segment) / Segments, static_cast<float>(y / PlayerHeight) });
                    model.vertexNormals.push_back((out * std::cos(latitude) + vec3{ 0.0, std::sin(latitude), 0.0 }).as<float>());
                }
            }
            for (std::uint32_t ring = 0u; ring <= Rings * 2u; ++ring)
                for (std::uint32_t segment = 0u; segment < Segments; ++segment)
                {
                    auto const a = ring * Segments + segment;
                    auto const b = ring * Segments + (segment + 1u) % Segments;
                    auto const c = a + Segments;
                    auto const d = b + Segments;
                    mesh.faces.push_back(game::face{ a, b, d });
                    mesh.faces.push_back(game::face{ a, d, c });
                }
            game::material material{ neogfx::to_ecs_component(color{ 0xFF, 0x8A, 0x3D }.with_alpha(0.5)) };
            game::pbr_material pbr;
            pbr.metallic = 0.0;
            pbr.roughness = 0.5;
            material.pbr = pbr;
            iPlayer = iPlayerEcs->create_entity(sArchetype,
                game::mesh_filter{ {}, std::move(mesh), {} },
                game::mesh_renderer{ material },
                std::move(model));
        }
        {
            scoped_component_data_lock<game::model_transformation> lock{ *iPlayerEcs };
            // where it stands (moved on the GPU: its vertices are unchanged)
            auto& model = iPlayerEcs->component<game::model_transformation>().entity_record_no_lock(iPlayer);
            auto const feet = iTarget - vec3{ 0.0, EyeHeight, 0.0 };
            model.matrix = mat44f::identity();
            model.matrix[3][0] = static_cast<float>(feet.x);
            model.matrix[3][1] = static_cast<float>(feet.y);
            model.matrix[3][2] = static_cast<float>(feet.z);
        }
        aGc.draw_entities(*iPlayerEcs, 0, *entity_transformation(), reversed_depth());
    }

    // the cursor over the view (with none, the usual one: see widget::mouse_cursor), e.g. the paint brush in brush and paint modes
    void scene_viewport::set_cursor(std::optional<neogfx::mouse_cursor> const& aCursor)
    {
        if (iCursor == aCursor)
            return;
        iCursor = aCursor;
        if (has_root())
            service<i_window_manager>().update_mouse_cursor(root());
    }

    neogfx::mouse_cursor scene_viewport::mouse_cursor() const
    {
        return iCursor ? *iCursor : base_type::mouse_cursor();
    }
}
