// scene_editor_view.cpp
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

// (scene_editor: its view: the camera, picking, the gizmo, dragging, keys and what is drawn over it)
namespace neogfx::DesignStudio
{
    // (the node and element (primitive) under the mouse)
    std::optional<std::pair<scene_editor::node_index, std::uint32_t>> scene_editor::pick_element(point const& aPosition) const
    {
        auto const picked = pick(aPosition);
        if (!picked || !iModel->node(*picked).has_mesh())
            return {};
        auto const world = world_of(*picked);
        auto const ray = iViewport.ray(aPosition);
        auto const inverse = world ? scene_editing::inverse(*world) : std::nullopt;
        if (!ray || !inverse)
            return std::make_pair(*picked, 0u);
        auto const origin = scene_editing::transform_point(*inverse, ray->first);
        auto const direction = scene_editing::transform_direction(*inverse, ray->second);
        auto const& mesh = iModel->mesh(iModel->node(*picked).mesh());
        std::optional<scalar> nearest;
        std::uint32_t element = 0u;
        for (std::uint32_t p = 0u; p < mesh.primitive_count(); ++p)
        {
            game::mesh m;
            if (!scene_graph::to_ecs_mesh(*iModel, mesh.primitive(p), m))
                continue;
            for (auto const& face : m.faces)
            {
                if (face[0] >= m.vertices.size() || face[1] >= m.vertices.size() || face[2] >= m.vertices.size())
                    continue;
                vec3 const a = m.vertices[face[0]].as<scalar>();
                auto const e1 = m.vertices[face[1]].as<scalar>() - a;
                auto const e2 = m.vertices[face[2]].as<scalar>() - a;
                auto const pv = direction.cross(e2);
                auto const det = e1.dot(pv);
                if (std::abs(det) < 1e-12)
                    continue;
                auto const sv = origin - a;
                auto const u = sv.dot(pv) / det;
                auto const qv = sv.cross(e1);
                auto const v = direction.dot(qv) / det;
                auto const t = e2.dot(qv) / det;
                if (u >= 0.0 && v >= 0.0 && u + v <= 1.0 && t > 0.0 && (!nearest || t < *nearest))
                {
                    nearest = t;
                    element = p;
                }
            }
        }
        return std::make_pair(*picked, element);
    }

    // (the modes' toolbar actions: the tools, brush, paint and modeling modes, clone mode and snapping)
    std::array<neogfx::action*, 9> scene_editor::mode_actions()
    {
        return { &iSelectTool, &iMoveTool, &iRotateTool, &iScaleTool, &iAddBrush, &iPaint, &iModeling, &iDuplicate, &iSnap };
    }

    // the modes' toolbar icons' glows: the icons themselves are their own (themable) images at the toolbars' icon size, as the 
    // other buttons' are (so their buttons are the same size and line up when the toolbar wraps); each glow alone (the icon's 
    // size and the glow's margin all round, the icon in the middle, made as the perspectives' icons' glows are), drawn by the 
    // toolbar (before its buttons, so it may reach past the button's image) centred on the button's image while the mode is 
    // active (see animate_glow); made again if the toolbars' icon size (aIconSizeChanged: the toolbar having just sized the 
    // buttons' images to it) changes
    void scene_editor::update_mode_icons(bool aIconSizeChanged)
    {
        for (auto* action : mode_actions())
            if (auto* const button = toolbar_button_of(*action))
            {
                auto& image = button->image_widget();
                scoped_units su{ image, units::Pixels };
                auto source = iModeIconSources.find(action);
                if (source == iModeIconSources.end())
                    source = iModeIconSources.emplace(action, std::make_pair(texture{ action->image() }, size{})).first;
                if (aIconSizeChanged || source->second.second.cx < 1.0)
                {
                    if (!image.has_fixed_size())
                        continue;
                    source->second.second = image.fixed_size();
                }
                auto const& icon = source->second.first;
                auto const iconExtents = source->second.second;
                if (icon.is_empty() || iconExtents.cx < 1.0 || iconExtents.cy < 1.0)
                    continue;
                auto const radius = glow_radius(image.dpi_scale_factor());
                auto const margin = std::ceil(blur_filter{ rect{}, radius }.outset());
                // (each its icon's own colour)
                auto const glowColor = action == &iAddBrush ? BrushGlowColor : action == &iPaint ? color{ 0xA5, 0xD6, 0xA7 } : 
                    action == &iModeling || action == &iDuplicate ? color{ 0xCE, 0x93, 0xD8 } : action == &iSnap ? color{ 0x80, 0xCB, 0xC4 } : ModeGlowColor;
                texture glow{ iconExtents + size{ margin * 2.0 }, image.dpi_scale_factor(), texture_sampling::Multisample };
                {
                    graphics_context gc{ glow };
                    scoped_render_target srt{ gc };
                    rect const all{ point{}, glow.extents() };
                    scoped_filter sf{ gc, blur_filter{ all, radius, gain{ 2.0 } } };
                    sf.front_buffer().draw_texture(rect{ point{ margin, margin }, iconExtents }, icon, glowColor, shader_effect::ColorizeAlpha);
                }
                iGlows.insert_or_assign(action, std::make_pair(glow, margin));
            }
        if (!iGlowsDrawn)
        {
            iGlowsDrawn = true;
            iGlowSink += iToolbar.PaintingChildren([this](i_graphics_context& aGc)
            {
                scoped_units su{ iToolbar, units::Pixels };
                for (auto* action : mode_actions())
                {
                    auto const glow = iGlows.find(action);
                    auto* const button = toolbar_button_of(*action);
                    if (!action->is_checked() || glow == iGlows.end() || button == nullptr || !button->effectively_visible())
                        continue;
                    auto const source = iModeIconSources.find(action);
                    if (source == iModeIconSources.end())
                        continue;
                    // (centred on the icon where the button's image draws it (its placement rect: not its client rect's 
                    // centre, which it may be off), the glow (made for the icon at its image's size, its margin all round) 
                    // scaled with it if drawn another size)
                    auto& image = button->image_widget();
                    scoped_units su2{ image, units::Pixels };
                    auto const where = iToolbar.to_client_coordinates(image.to_window_coordinates(image.placement_rect()));
                    auto const& iconExtents = source->second.second;
                    if (where.cx < 1.0 || where.cy < 1.0 || iconExtents.cx < 1.0 || iconExtents.cy < 1.0)
                        continue;
                    auto const margin = glow->second.second;
                    size const extents{ (iconExtents.cx + margin * 2.0) * where.cx / iconExtents.cx, 
                        (iconExtents.cy + margin * 2.0) * where.cy / iconExtents.cy };
                    aGc.draw_texture(rect{ where.center() - point{ extents.cx / 2.0, extents.cy / 2.0 }, extents }, 
                        glow->second.first, color::White.with_alpha(pulse_mode_icons() ? glow_alpha() : 1.0));
                }
            });
        }
    }

    // (the glow around a mode's icon: its blur's radius, the perspectives' icons' glow's (see main_window_ex::
    // update_perspective_icons): 2.5 dip, whatever the icon's size)
    scalar scene_editor::glow_radius(scalar aDpiScale)
    {
        return 2.5 * aDpiScale;
    }

    // (an active mode's toolbar icon glowing: its glow at full strength (see update_mode_icons) drawn behind it, with the alpha it is 
    // drawn with rising and falling (see glow_alpha), unless that is turned off (a setting), the timer having the icon drawn again)
    void scene_editor::animate_glow()
    {
        if (!pulse_mode_icons())
            return;
        for (auto* action : mode_actions())
            if (action->is_checked())
            {
                iToolbar.update();
                break;
            }
    }

    // (whether the active modes' icons' glows pulse (a setting: on unless turned off))
    bool scene_editor::pulse_mode_icons() const
    {
        return iPulseModeIcons == nullptr || iPulseModeIcons->value<bool>(true);
    }

    // (its icon drawn again, without its glow, as it is no longer active)
    void scene_editor::stop_glow(neogfx::action& aAction)
    {
        if (auto* const button = toolbar_button_of(aAction))
            button->image_widget().update();
    }

    // (the toolbar's button for an action)
    toolbar_button* scene_editor::toolbar_button_of(i_action const& aAction)
    {
        for (std::uint32_t index = 0u; index < iToolbar.button_count(); ++index)
            if (&iToolbar.button(index).action() == &aAction)
                return &iToolbar.button(index);
        return nullptr;
    }

    // (the glow's alpha now: rising and falling, once a second)
    double scene_editor::glow_alpha()
    {
        auto const seconds = std::chrono::duration<double>{ std::chrono::steady_clock::now().time_since_epoch() }.count();
        return 0.15 + 0.85 * (0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * std::fmod(seconds, 1.0)));
    }

    void scene_editor::frame_selection()
    {
        if (auto const bounds = selection_bounds())
            iViewport.frame((bounds->first + bounds->second) / 2.0, std::max((bounds->second - bounds->first).magnitude() / 2.0, 1.0));
    }

    // the selection's (else the scene's) bounds, world
    std::optional<std::pair<vec3, vec3>> scene_editor::selection_bounds() const
    {
        std::optional<std::pair<vec3, vec3>> bounds;
        for_each_selection_point([&](vec3 const& aPoint)
        {
            if (!bounds)
                bounds.emplace(aPoint, aPoint);
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                bounds->first[a] = std::min(bounds->first[a], aPoint[a]);
                bounds->second[a] = std::max(bounds->second[a], aPoint[a]);
            }
        });
        return bounds;
    }

    // the selection's (else the scene's) extent along a (world) direction: its points' least and greatest distances along it
    std::optional<std::pair<scalar, scalar>> scene_editor::selection_span(vec3 const& aDirection) const
    {
        std::optional<std::pair<scalar, scalar>> span;
        for_each_selection_point([&](vec3 const& aPoint)
        {
            auto const distance = aPoint.dot(aDirection);
            if (!span)
                span.emplace(distance, distance);
            span->first = std::min(span->first, distance);
            span->second = std::max(span->second, distance);
        });
        return span;
    }

    // (the selection's (else the scene's) points, world: its meshes' (and the models' it refers to) bounds' corners, else its 
    // nodes' positions)
    void scene_editor::for_each_selection_point(std::function<void(vec3 const&)> const& include) const
    {
        auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
        for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
        {
            if (!world[n] || (!iSelected.empty() &&
                std::none_of(iSelected.begin(), iSelected.end(), [&](node_index s) { return is_self_or_descendant(n, s); })))
                continue;
            auto const local = iModel->node(n).has_mesh() ? scene_editing::mesh_bounds(*iModel, iModel->node(n).mesh()) : std::nullopt;
            if (local)
            {
                for (int corner = 0; corner < 8; ++corner)
                    include(scene_editing::transform_point(*world[n], vec3{ (corner & 1) ? local->second.x : local->first.x,
                        (corner & 2) ? local->second.y : local->first.y, (corner & 4) ? local->second.z : local->first.z }));
            }
            else
                include(scene_editing::translation_of(*world[n]));
        }
        // (the models referred to)
        for_each_model_mesh([&](node_index aOwner, mat44 const& aWorld, std::pair<vec3, vec3> const& aBounds)
        {
            if (!iSelected.empty() && std::none_of(iSelected.begin(), iSelected.end(), [&](node_index s) { return is_self_or_descendant(aOwner, s); }))
                return;
            for (int corner = 0; corner < 8; ++corner)
                include(scene_editing::transform_point(aWorld, vec3{ (corner & 1) ? aBounds.second.x : aBounds.first.x,
                    (corner & 2) ? aBounds.second.y : aBounds.first.y, (corner & 4) ? aBounds.second.z : aBounds.first.z }));
        });
    }

    // the camera, as it was when this scene's editor was last closed (for each scene, kept as the panes' widths are), in place
    // of the scene's editor component's
    std::string scene_editor::camera_key() const
    {
        return editor_panels::key("scene-camera", iPath);
    }

    // (the camera in a perspective: see apply_perspective)
    std::string scene_editor::camera_key(std::string const& aPerspective) const
    {
        return editor_panels::key("scene-camera-" + aPerspective, iPath);
    }

    void scene_editor::save_camera()
    {
        editor_panels::save(iPanels, camera_key(), iViewport.camera_state(), false);
        if (!iCameraPerspective.empty())
            editor_panels::save(iPanels, camera_key(iCameraPerspective), iViewport.camera_state(), false);
    }

    // the camera mode button: showing the camera's mode
    void scene_editor::update_camera_mode()
    {
        // (walk as fly, chase as orbit)
        auto const mode = iViewport.mode();
        auto const perspective = perspective_mode().value_or(scene_viewport::camera_mode::Orbit);
        auto const player = [](scene_viewport::camera_mode aMode) { return aMode == scene_viewport::camera_mode::Walk || aMode == scene_viewport::camera_mode::Chase; };
        iResetPlayer.enable(player(mode) || player(perspective));
        bool const fly = mode == scene_viewport::camera_mode::Fly || mode == scene_viewport::camera_mode::Walk;
        iCameraMode.set_image(string{ fly ? 
            ":/neogfx/DesignStudio/default_nel/resources/scene_editor/fly.svg" : 
            ":/neogfx/DesignStudio/default_nel/resources/scene_editor/orbit.svg" });
        iCameraMode.set_text(mode == scene_viewport::camera_mode::Walk ? "1PV"_t : mode == scene_viewport::camera_mode::Chase ? "3PV"_t : 
            mode == scene_viewport::camera_mode::Isometric ? "Isometric"_t : fly ? "Fly"_t : "Orbit"_t);
        iCameraMode.set_tool_tip_text(mode == scene_viewport::camera_mode::Walk ? "First person view camera (click to fly)"_t : 
            mode == scene_viewport::camera_mode::Chase ? "Third person view camera (click to fly)"_t : 
            mode == scene_viewport::camera_mode::Isometric ? "Isometric camera (Q/E: turn the view; click to fly)"_t : 
            fly ? (perspective == scene_viewport::camera_mode::Walk ? "Fly camera (click for first person view)"_t :
                perspective == scene_viewport::camera_mode::Chase ? "Fly camera (click for third person view)"_t :
                perspective == scene_viewport::camera_mode::Isometric ? "Fly camera (click for isometric)"_t : "Fly camera (click to orbit)"_t) :
            "Orbit camera (click to fly)"_t);
    }

    // the camera mode of the IDE's perspective (see apply_perspective), if it has one
    std::optional<scene_viewport::camera_mode> scene_editor::perspective_mode() const
    {
        if (iCameraPerspective == "3D_FPS_game")
            return scene_viewport::camera_mode::Walk;
        if (iCameraPerspective == "3D_top_down_game")
            return scene_viewport::camera_mode::Chase;
        if (iCameraPerspective == "2.5D_game")
            return scene_viewport::camera_mode::Isometric;
        if (iCameraPerspective == "3D_game")
            return scene_viewport::camera_mode::Orbit;
        return {};
    }

    // the IDE's perspective: 3D 1PV Game: the camera in first person view (walk); 3D 3PV Game: in third person view (chase);
    // 2.5D Game: isometric; 3D Game: orbit (the default)
    // (the camera is remembered for each perspective (for each scene, between sessions): as it was when the perspective was last 
    // left, else as the perspective's mode puts it)
    void scene_editor::apply_perspective()
    {
        auto const ide = scene_editor_ide();
        if (!ide)
            return;
        auto const perspective = ide->perspective().to_std_string();
        if (perspective == iCameraPerspective)
            return;
        if (!iCameraPerspective.empty())
            editor_panels::save(iPanels, camera_key(iCameraPerspective), iViewport.camera_state(), false);
        iCameraPerspective = perspective;
        auto const mode = perspective_mode();
        // (as it was left; unless in another mode than the perspective's, flying aside (e.g. orbiting in 3PV, as the camera button 
        // once allowed): then the perspective's, the player reset)
        if (iViewport.set_camera_state(editor_panels::load(iPanels, camera_key(perspective))) && 
            (!mode || iViewport.mode() == *mode || iViewport.mode() == scene_viewport::camera_mode::Fly))
        {
            update_camera_mode();
            return;
        }
        if (!mode)
        {
            update_camera_mode();
            return;
        }
        iViewport.set_mode(*mode);
        update_camera_mode();
        // (1PV and 3PV, the first time: the player on the ground (see reset_player))
        reset_player();
    }

    void scene_editor::restore_camera()
    {
        if (iViewport.set_camera_state(editor_panels::load(iPanels, camera_key())))
            update_camera_mode();
    }

    // 1PV and 3PV: the player put back where it starts: at the scene's first spawn point (on what is below it), facing its way, 
    // else on the ground where the view is looking
    void scene_editor::reset_player()
    {
        // (from another camera (e.g. flying): the perspective's, if 1PV or 3PV)
        auto const mode = iViewport.mode();
        if (mode != scene_viewport::camera_mode::Walk && mode != scene_viewport::camera_mode::Chase)
        {
            auto const perspective = perspective_mode();
            if (perspective != scene_viewport::camera_mode::Walk && perspective != scene_viewport::camera_mode::Chase)
                return;
            iViewport.set_mode(*perspective);
            update_camera_mode();
        }
        for (node_index n : game::nodes_with_scene_component(*iModel, "spawn_point"))
        {
            auto const world = world_of(n);
            if (!world)
                continue;
            auto const forward = scene_editing::transform_direction(*world, vec3{ 0.0, 0.0, -1.0 });
            iViewport.place_player(scene_editing::translation_of(*world), std::atan2(-forward.x, -forward.z));
            return;
        }
        auto const focus = iViewport.focus();
        iViewport.place_player(vec3{ focus.x, 0.0, focus.z });
    }

    // the grid's size: the scene's (its "editor" component's "grid" (metres)), if it has one, else the default (a setting)
    void scene_editor::update_grid()
    {
        iSceneGrid = std::nullopt;
        if (auto const editor = editor_component())
            if (auto const sceneGrid = editor->number("grid", std::numeric_limits<double>::quiet_NaN()); std::isfinite(sceneGrid) && sceneGrid > 0.0)
                iSceneGrid = sceneGrid;
        iGrid = iSceneGrid ? *iSceneGrid : iGridSize != nullptr ? iGridSize->value<double>(true) : 1.0;
        iViewport.set_grid(grid());
        iViewport.update();
    }

    // the cascaded shadows' spacing (see scene_graph_canvas::shadow_cascade_uniformity): the scene's (its "editor" component's 
    // "shadow_cascade_uniformity", 0 (logarithmic) to 1 (uniform)), if it has one, else 0.5 (for a camera looking at a scene 
    // from a distance; a scene kilometres across may want less, its nearest shadows being coarser the more)
    void scene_editor::update_shadows()
    {
        scalar uniformity = 0.5;
        if (auto const editor = editor_component())
            if (auto const sceneUniformity = editor->number("shadow_cascade_uniformity", std::numeric_limits<double>::quiet_NaN()); std::isfinite(sceneUniformity))
                uniformity = std::clamp(sceneUniformity, 0.0, 1.0);
        iViewport.set_shadow_cascade_uniformity(uniformity);
    }

    // the shadows button: showing the shadows' algorithm (or off) and what a click changes them to
    void scene_editor::update_shadows_button()
    {
        auto const algorithm = iViewport.shadow_algorithm();
        bool const on = iViewport.shadows();
        iShadows.set_image(string{ !on ? ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_off.svg" :
            algorithm == game::scene_shadow_algorithm::Cascaded ? ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_cascaded.svg" :
            algorithm == game::scene_shadow_algorithm::Camera ? ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_camera.svg" :
            ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_scene.svg" });
        iShadows.set_tool_tip_text(!on ? "Shadows off (click for cascaded shadows)"_t :
            algorithm == game::scene_shadow_algorithm::Cascaded ? 
                "Cascaded shadows: shadow maps over slices of the view, the finest nearest the camera (click for camera shadows)"_t :
            algorithm == game::scene_shadow_algorithm::Camera ? 
                "Camera shadows: one shadow map following the camera (click for scene shadows)"_t :
            "Scene shadows: one shadow map covering the whole scene (click for no shadows)"_t);
    }

    void scene_editor::init_viewport()
    {
        iViewport.set_minimum_size(size{ 240.0_dip, 160.0_dip });
        iViewport.set_size_policy(size_constraint::Expanding);
        iViewport.OnLeftPressed = [this](point const& aPosition, key_modifier aModifiers) { left_pressed(aPosition, aModifiers); };
        iViewport.OnLeftDragged = [this](point const& aPosition) { left_dragged(aPosition); };
        iViewport.OnLeftReleased = [this](point const&) { left_released(); };
        iViewport.OnKey = [this](key_code_e aKey, key_modifier aModifiers) { return key(aKey, aModifiers); };
        iViewport.OnCameraChanged = [this]() { update_camera_info(); };
        iSink += iViewport.Painted([this](i_graphics_context& aGc) { paint_overlay(aGc); });
        // (assets dragged from the asset toolbox dropped into the scene: see drop_asset)
        iViewport.enable_drag_drop_target();
        iSink += iViewport.object_acceptable([this](i_drag_drop_object const& aObject, optional_point const& aPosition, drop_operation& aOperation)
        {
            if (dragged_asset() && aPosition)
                if (auto const asset = dragged_asset()(aObject))
                    if (can_drop_asset(*asset, *aPosition))
                        aOperation = drop_operation::Copy;
        });
        iSink += iViewport.object_dropped([this](i_drag_drop_object const& aObject, optional_point const& aPosition)
        {
            if (dragged_asset() && aPosition)
                if (auto const asset = dragged_asset()(aObject))
                    drop_asset(*asset, *aPosition);
        });
    }

    void scene_editor::update_camera_info()
    {
        if (!iCameraInfo)
            return;
        auto const eye = iViewport.eye();
        std::ostringstream text;
        text.precision(1);
        auto const mode = iViewport.mode();
        text << std::fixed << (mode == scene_viewport::camera_mode::Fly ? "Fly" : mode == scene_viewport::camera_mode::Walk ? "1PV" : 
            mode == scene_viewport::camera_mode::Chase ? "3PV" : mode == scene_viewport::camera_mode::Isometric ? "Isometric" : "Orbit") << "  (" << eye.x << ", " << eye.y << ", " << eye.z << ")";
        iCameraInfo->set_text(string{ text.str() });
    }

    // the view: picking, gizmos and keys
    std::optional<scene_editor::node_index> scene_editor::pick(point const& aPosition) const
    {
        if (auto const hit = pick_nearest(aPosition))
            return hit->second;
        return {};
    }

    // (the node picked, and how far along the ray it is)
    // (aLocked: locked nodes picked too (e.g. to place on), else not (as selecting))
    std::optional<std::pair<scalar, scene_editor::node_index>> scene_editor::pick_nearest(point const& aPosition, bool aLocked) const
    {
        auto const ray = iViewport.ray(aPosition);
        if (!ray)
            return {};
        auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
        // (a skeleton's bones first (selecting): their markers are drawn over the scene; the one drawn nearest the point, within a
        // little more than its marker)
        auto const bone = bones();
        if (!aLocked)
        {
            std::optional<std::pair<scalar, node_index>> nearestBone;
            auto nearestPixels = 8.0 * iViewport.dpi_scale_factor();
            for (node_index n = 0u; n < bone.size() && n < world.size(); ++n)
            {
                if (!bone[n] || !world[n] || hidden(n) || locked(n))
                    continue;
                auto const position = scene_editing::translation_of(*world[n]);
                if (auto const at = iViewport.project(position))
                    if (auto const pixels = std::hypot(at->x - aPosition.x, at->y - aPosition.y); pixels <= nearestPixels)
                    {
                        nearestPixels = pixels;
                        nearestBone.emplace((position - ray->first).magnitude(), n);
                    }
            }
            if (nearestBone)
                return nearestBone;
        }
        std::optional<std::pair<scalar, node_index>> nearest;
        for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
        {
            // (n.b. not a hidden one, nor a locked one unless aLocked: see toggle_flag)
            if (!world[n] || hidden(n) || (!aLocked && locked(n)))
                continue;
            auto const& node = iModel->node(n);
            std::optional<scalar> distance;
            auto const bounds = node.has_mesh() ? scene_editing::mesh_bounds(*iModel, node.mesh()) : std::nullopt;
            if (bounds)
            {
                // (in the node's own space; the distance measured back in the world's)
                auto const inverse = scene_editing::inverse(*world[n]);
                if (!inverse)
                    continue;
                auto const localOrigin = scene_editing::transform_point(*inverse, ray->first);
                auto const localDirection = scene_editing::transform_direction(*inverse, ray->second);
                auto const t = scene_editing::ray_box(localOrigin, localDirection, bounds->first, bounds->second);
                if (t)
                    distance = (scene_editing::transform_point(*world[n], localOrigin + localDirection * *t) - ray->first).magnitude();
            }
            else if (is_marker(n) && !(n < bone.size() && bone[n]))
                distance = scene_editing::ray_sphere(ray->first, ray->second, scene_editing::translation_of(*world[n]), marker_radius(scene_editing::translation_of(*world[n])));
            if (distance && (!nearest || *distance < nearest->first))
                nearest.emplace(*distance, n);
        }
        // (the models referred to: picking their referring nodes)
        for_each_model_mesh([&](node_index aOwner, mat44 const& aWorld, std::pair<vec3, vec3> const& aBounds)
        {
            if (hidden(aOwner) || (!aLocked && locked(aOwner)))
                return;
            auto const inverse = scene_editing::inverse(aWorld);
            if (!inverse)
                return;
            auto const localOrigin = scene_editing::transform_point(*inverse, ray->first);
            auto const localDirection = scene_editing::transform_direction(*inverse, ray->second);
            if (auto const t = scene_editing::ray_box(localOrigin, localDirection, aBounds.first, aBounds.second))
            {
                auto const distance = (scene_editing::transform_point(aWorld, localOrigin + localDirection * *t) - ray->first).magnitude();
                if (!nearest || distance < nearest->first)
                    nearest.emplace(distance, aOwner);
            }
        });
        return nearest;
    }

    bool scene_editor::is_marker(node_index aNode) const
    {
        auto const& node = iModel->node(aNode);
        return !node.has_mesh() && node.children().empty();
    }

    // which nodes are a skeleton's bones: its skin's joints, and the nodes below them (e.g. the ends of the fingers and toes, and
    // the top of the head, which have no weights, so aren't joints), but not a mesh hung on one (e.g. something held); none if the
    // scene has no skins
    std::vector<bool> scene_editor::bones() const
    {
        std::vector<bool> result;
        if (iModel->skin_count() == 0u)
            return result;
        result.assign(iModel->node_count(), false);
        std::vector<node_index> pending;
        for (std::uint32_t s = 0u; s < iModel->skin_count(); ++s)
        {
            auto const& joints = iModel->skin(s).joints();
            for (std::size_t j = 0u; j < joints.size(); ++j)
                if (joints[j] < iModel->node_count())
                    pending.push_back(joints[j]);
        }
        while (!pending.empty())
        {
            auto const n = pending.back();
            pending.pop_back();
            if (result[n])
                continue;
            result[n] = true;
            for (auto child : iModel->node(n).children())
                if (child < iModel->node_count())
                    pending.push_back(child);
        }
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            if (iModel->node(n).has_mesh())
                result[n] = false;
        return result;
    }

    scalar scene_editor::marker_radius(vec3 const& aPosition) const
    {
        // (about 10 pixels: a little bigger further away)
        return std::clamp((aPosition - iViewport.eye()).magnitude() * 0.02, 0.15, 5.0);
    }

    // the gizmo: its origin and its handles' axes (world: Move along the world's; Rotate and Scale the node's own)
    std::optional<std::pair<vec3, std::array<vec3, 3>>> scene_editor::gizmo() const
    {
        if (iModelingState)
            return modeling_gizmo();
        // (none if any of the selection is locked: it isn't moved in the view, see toggle_flag)
        if (!iSelection || iTool == tool::Select || paint_mode() || std::any_of(iSelected.begin(), iSelected.end(), [&](node_index n) { return locked(n); }))
            return {};
        auto const world = world_of(*iSelection);
        if (!world)
            return {};
        std::array<vec3, 3> axes{ vec3{ 1.0, 0.0, 0.0 }, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, 0.0, 1.0 } };
        if (iTool != tool::Move)
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                auto const axis = scene_editing::transform_direction(*world, axes[a]);
                if (axis.magnitude() > 1e-9)
                    axes[a] = axis.normalized();
            }
        return std::make_pair(scene_editing::translation_of(*world), axes);
    }

    scalar scene_editor::gizmo_length(vec3 const& aOrigin) const
    {
        return std::max((aOrigin - iViewport.eye()).magnitude() * 0.15, 0.05);
    }

    int scene_editor::gizmo_handle_at(point const& aPosition) const
    {
        auto const g = gizmo();
        if (!g)
            return -1;
        if (iTool == tool::Rotate)
            return rotation_handle_at(aPosition, *g);
        auto const origin = iViewport.project(g->first);
        if (!origin)
            return -1;
        auto const length = gizmo_length(g->first);
        int nearest = -1;
        scalar nearestDistance = 8.0_dip;
        for (int a = 0; a < 3; ++a)
        {
            auto const end = iViewport.project(g->first + g->second[a] * length);
            if (!end)
                continue;
            auto const distance = scene_editing::distance_to_segment(aPosition, *origin, *end);
            if (distance < nearestDistance)
            {
                nearest = a;
                nearestDistance = distance;
            }
        }
        return nearest;
    }

    // ---- the rotation gizmo: a ring about each of its axes (in their colours; their halves away from the camera faint), a ring 
    // about the view's direction around them, and within them (off the rings) a sphere that turns the selection freely, as a 
    // trackball; a ring's angle is the mouse's around the gizmo's centre (so the selection turns with it), or along the ring's 
    // tangent if it is edge on; snapped to 15 degrees ----
    // (a ring about an axis: points around it (world), the last the first)
    std::vector<vec3> scene_editor::ring_points(vec3 const& aOrigin, vec3 const& aAxis, scalar aRadius, std::uint32_t aSegments)
    {
        auto const helper = std::abs(aAxis.x) < 0.9 ? vec3{ 1.0, 0.0, 0.0 } : vec3{ 0.0, 1.0, 0.0 };
        auto const u = aAxis.cross(helper).normalized();
        auto const v = aAxis.cross(u).normalized();
        std::vector<vec3> result;
        for (std::uint32_t s = 0u; s <= aSegments; ++s)
        {
            auto const t = 2.0 * std::numbers::pi * s / aSegments;
            result.push_back(aOrigin + (u * std::cos(t) + v * std::sin(t)) * aRadius);
        }
        return result;
    }

    // (the camera's axes (world, unit): 0 right, 1 up, 2 back)
    vec3 scene_editor::camera_axis(std::uint32_t aAxis) const
    {
        auto const camera = iViewport.camera_world();
        return vec3{ camera[aAxis][0], camera[aAxis][1], camera[aAxis][2] }.normalized();
    }

    // (a sphere's radius on the screen)
    std::optional<scalar> scene_editor::screen_radius(vec3 const& aCentre, scalar aRadius) const
    {
        auto const centre = iViewport.project(aCentre);
        auto const edge = iViewport.project(aCentre + camera_axis(0u) * aRadius);
        if (!centre || !edge)
            return {};
        return (*edge - *centre).magnitude();
    }

    // (a node's own axes (world, unit))
    std::array<vec3, 3> scene_editor::world_axes(node_index aNode) const
    {
        std::array<vec3, 3> axes{ vec3{ 1.0, 0.0, 0.0 }, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, 0.0, 1.0 } };
        if (auto const world = world_of(aNode))
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                auto const axis = scene_editing::transform_direction(*world, axes[a]);
                if (axis.magnitude() > 1e-9)
                    axes[a] = axis.normalized();
            }
        return axes;
    }

    // (a world axis in the space of a node whose own axes are those given)
    vec3 scene_editor::local_axis(std::array<vec3, 3> const& aAxes, vec3 const& aWorldAxis)
    {
        vec3 const local{ aWorldAxis.dot(aAxes[0]), aWorldAxis.dot(aAxes[1]), aWorldAxis.dot(aAxes[2]) };
        return local.magnitude() > 1e-9 ? local.normalized() : vec3{ 0.0, 1.0, 0.0 };
    }

    // (which of the rotation gizmo's handles is at a position: an axis's ring (0-2; its near half before its far), the view ring, 
    // within the rings (FreeRotation), else none (-1))
    int scene_editor::rotation_handle_at(point const& aPosition, std::pair<vec3, std::array<vec3, 3>> const& aGizmo) const
    {
        auto const& origin = aGizmo.first;
        auto const radius = gizmo_length(origin);
        auto const centre = iViewport.project(origin);
        auto const screenRadius = screen_radius(origin, radius);
        if (!centre || !screenRadius)
            return -1;
        auto const toEye = iViewport.eye() - origin;
        scalar const reach = 8.0_dip;
        int nearest = -1;
        scalar nearestDistance = reach;
        for (int a = 0; a < 3; ++a)
        {
            auto const points = ring_points(origin, aGizmo.second[a], radius);
            for (std::size_t s = 1u; s < points.size(); ++s)
            {
                auto const from = iViewport.project(points[s - 1u]);
                auto const to = iViewport.project(points[s]);
                if (!from || !to)
                    continue;
                bool const nearSide = ((points[s - 1u] + points[s]) * 0.5 - origin).dot(toEye) >= 0.0;
                auto const distance = scene_editing::distance_to_segment(aPosition, *from, *to) + (nearSide ? 0.0 : reach / 2.0);
                if (distance < nearestDistance)
                {
                    nearest = a;
                    nearestDistance = distance;
                }
            }
        }
        if (nearest >= 0)
            return nearest;
        auto const fromCentre = (aPosition - *centre).magnitude();
        if (std::abs(fromCentre - *screenRadius * ViewRingScale) < reach)
            return ViewRing;
        if (fromCentre < *screenRadius)
            return FreeRotation;
        return -1;
    }

    // (a drag of the rotation gizmo begun)
    scene_editor::rotate_drag scene_editor::begin_rotate(int aHandle, std::pair<vec3, std::array<vec3, 3>> const& aGizmo, point const& aPosition) const
    {
        auto const& origin = aGizmo.first;
        auto const radius = gizmo_length(origin);
        auto const toEye = (iViewport.eye() - origin).normalized();
        rotate_drag r;
        r.handle = aHandle;
        r.startMouse = aPosition;
        r.centre = iViewport.project(origin).value_or(aPosition);
        r.radius = std::max(screen_radius(origin, radius).value_or(1.0), 1.0);
        r.right = camera_axis(0u);
        r.up = camera_axis(1u);
        r.axis = aHandle == ViewRing ? toEye : aHandle >= 0 && aHandle < 3 ? aGizmo.second[aHandle] : vec3{};
        r.lastAngle = std::atan2(aPosition.y - r.centre.y, aPosition.x - r.centre.x);
        if (aHandle >= 0 && aHandle < 3 && std::abs(r.axis.dot(toEye)) < 0.2)
        {
            // (edge on: the way the ring turns, on the screen, at the point on it nearest where it was grabbed)
            r.around = false;
            std::optional<vec3> grabbed;
            scalar nearest = std::numeric_limits<scalar>::max();
            for (auto const& p : ring_points(origin, r.axis, radius))
                if (auto const onScreen = iViewport.project(p))
                    if (auto const distance = (*onScreen - aPosition).magnitude(); distance < nearest)
                    {
                        nearest = distance;
                        grabbed = p;
                    }
            if (grabbed)
            {
                auto const from = iViewport.project(*grabbed);
                auto const to = iViewport.project(*grabbed + r.axis.cross(*grabbed - origin) * 0.01);
                if (from && to && (*to - *from).magnitude() > 1e-9)
                {
                    auto const way = *to - *from;
                    r.tangent = vec2{ way.x, way.y } / way.magnitude();
                }
            }
        }
        return r;
    }

    // (a drag of the rotation gizmo: the axis (world, unit) and angle turned through since it began)
    std::pair<vec3, scalar> scene_editor::rotate_dragged(rotate_drag& aDrag, point const& aPosition, vec3 const& aOrigin) const
    {
        if (aDrag.handle == FreeRotation)
        {
            // (a trackball: across, about the camera's up; up and down, about its right (a drag of the sphere's radius about a radian))
            auto const k = 1.0 / aDrag.radius;
            auto const q = scene_graph::scene_graph_3d::multiply(
                scene_graph::scene_graph_3d::axis_angle(aDrag.up, (aPosition.x - aDrag.startMouse.x) * k),
                scene_graph::scene_graph_3d::axis_angle(aDrag.right, (aPosition.y - aDrag.startMouse.y) * k));
            auto const w = std::clamp<scalar>(q[3], -1.0, 1.0);
            auto const s = std::sqrt(1.0 - w * w);
            if (s < 1e-9)
                return { aDrag.up, 0.0 };
            return { vec3{ q[0], q[1], q[2] } / s, 2.0 * std::acos(w) };
        }
        if (aDrag.around)
        {
            // (n.b. the screen's y is down: the mouse turning anticlockwise (as seen) about an axis towards the camera, positive)
            auto const angle = std::atan2(aPosition.y - aDrag.centre.y, aPosition.x - aDrag.centre.x);
            auto delta = angle - aDrag.lastAngle;
            if (delta > std::numbers::pi)
                delta -= 2.0 * std::numbers::pi;
            else if (delta < -std::numbers::pi)
                delta += 2.0 * std::numbers::pi;
            aDrag.lastAngle = angle;
            aDrag.angle += aDrag.axis.dot(iViewport.eye() - aOrigin) >= 0.0 ? -delta : delta;
        }
        else
            aDrag.angle = ((aPosition.x - aDrag.startMouse.x) * aDrag.tangent.x + (aPosition.y - aDrag.startMouse.y) * aDrag.tangent.y) / aDrag.radius;
        auto angle = aDrag.angle;
        if (snapping())
            angle = scene_editing::snapped(angle, to_rad(15.0));
        return { aDrag.axis, angle };
    }

    void scene_editor::left_pressed(point const& aPosition, key_modifier aModifiers)
    {
        iViewport.set_focus();
        if (iModelingState)
        {
            modeling_pressed(aPosition, aModifiers);
            return;
        }
        auto const handle = gizmo_handle_at(aPosition);
        if (handle >= 0)
        {
            // (Alt, or clone mode (the Duplicate button): the selection cloned (see clone_selection) once the handle is dragged (a
            // click clones nothing), and the copies (then the selection) dragged: one change, undone at once)
            bool const clone = (aModifiers & key_modifier::ALT) != key_modifier::None || iDuplicate.is_checked();
            auto const g = *gizmo();
            drag d;
            d.clone = clone;
            // (and Shift: copies painted: see drag_paint)
            d.paint = clone && iTool == tool::Move && (aModifiers & key_modifier::SHIFT) != key_modifier::None;
            d.axis = handle;
            capture_starts(d);
            d.origin = g.first;
            d.direction = handle < 3 ? g.second[handle] : vec3{};
            d.startMouse = aPosition;
            if (iTool == tool::Rotate)
            {
                d.rotation = begin_rotate(handle, g, aPosition);
                d.primaryAxes = g.second;
                for (auto n : iSelected)
                    d.startAxes.push_back(world_axes(n));
            }
            if (iTool == tool::Move)
                if (auto const span = selection_span(d.direction))
                    d.span = std::make_pair(span->first - d.origin.dot(d.direction), span->second - d.origin.dot(d.direction));
            if (auto const ray = iViewport.ray(aPosition))
                d.startParameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second).value_or(0.0);
            iDrag = d;
            return;
        }
        if (paint_mode())
        {
            begin_stroke((aModifiers & key_modifier::SHIFT) != key_modifier::None);
            paint_at(aPosition);
            return;
        }
        // (Ctrl or Shift: the picked node added to the selection (made its primary), or taken out of it if already in it)
        auto const picked = pick(aPosition);
        if ((aModifiers & (key_modifier::CTRL | key_modifier::SHIFT)) != key_modifier::None)
        {
            if (!picked)
                return;
            auto selection = iSelected;
            if (selected(*picked))
            {
                std::erase(selection, *picked);
                select(selection.empty() ? std::nullopt : std::optional<node_index>{ selection.back() }, selection, true);
            }
            else
            {
                selection.push_back(*picked);
                select(picked, selection, true);
            }
            return;
        }
        if (brush_mode())
        {
            place_brush(aPosition);
            return;
        }
        select(picked);
    }

    void scene_editor::left_dragged(point const& aPosition)
    {
        if (iModelingState)
        {
            modeling_dragged(aPosition);
            return;
        }
        if (iStroke)
        {
            paint_at(aPosition);
            return;
        }
        if (!iDrag || !iSelection)
            return;
        auto& d = *iDrag;
        // (a clone's click (Alt+click) not a drag (and no copies made), unless the mouse moves more than a little)
        if (d.paint)
        {
            if (!d.moved && (aPosition - d.startMouse).magnitude() < 4.0_dip)
                return;
            d.moved = true;
            drag_paint(d, aPosition);
            return;
        }
        if (d.clone && !d.moved)
        {
            if ((aPosition - d.startMouse).magnitude() < 4.0_dip)
                return;
            d.moved = true;
            clone_selection(d);
            if (!iSelection)
                return;
        }
        auto trs = d.start;
        // (the rest of the selection's: from their starts)
        std::function<scene_graph::i_node::trs_transform(node_index, std::size_t)> others;
        if (iTool == tool::Move || iTool == tool::Scale)
        {
            auto const ray = iViewport.ray(aPosition);
            if (!ray)
                return;
            auto const parameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second);
            if (!parameter)
                return;
            // (a world position to a node's parent's space)
            auto const to_parent = [&](node_index aNode, vec3 const& aWorldPosition)
            {
                auto const parent = parent_of(aNode);
                auto const parentWorld = parent ? world_of(*parent) : std::nullopt;
                auto const inverseParent = parentWorld ? scene_editing::inverse(*parentWorld) : std::nullopt;
                return inverseParent ? scene_editing::transform_point(*inverseParent, aWorldPosition) : aWorldPosition;
            };
            if (iTool == tool::Move)
            {
                auto amount = *parameter - d.startParameter;
                // (snapped: the axis's coordinate on the grid; a clone's (see clone_selection), by whole steps of the selection's 
                // length along the axis (at least one), so that the copies are beside the originals: no gap, no overlap)
                auto worldPosition = d.origin + d.direction * amount;
                if (snapping() && d.clone && d.step)
                {
                    auto const length = d.direction.magnitude();
                    auto steps = std::round(amount * length / *d.step);
                    if (steps == 0.0)
                        steps = amount < 0.0 ? -1.0 : 1.0;
                    worldPosition = d.origin + d.direction.normalized() * (steps * *d.step);
                }
                else if (snapping())
                {
                    // (whichever is put on the grid nearest where it would be: its origin, or the selection's near or far side along 
                    // the axis (so a selection whose size isn't a multiple of the grid's (e.g. resized while not snapping) can have its 
                    // sides on the grid))
                    auto& at = worldPosition[static_cast<std::uint32_t>(d.axis)];
                    auto best = scene_editing::snapped(at, grid());
                    if (d.span)
                        for (auto const side : { d.span->first, d.span->second })
                        {
                            auto const candidate = scene_editing::snapped(at + side, grid()) - side;
                            if (std::abs(candidate - at) < std::abs(best - at))
                                best = candidate;
                        }
                    at = best;
                }
                // (to the parent's space)
                trs.translation = to_parent(*iSelection, worldPosition);
                // (the rest of the selection moved as far)
                others = [&d, to_parent, moved = worldPosition - d.origin](node_index aNode, std::size_t aIndex)
                {
                    auto other = d.starts[aIndex];
                    other.translation = to_parent(aNode, d.startPositions[aIndex] + moved);
                    return other;
                };
            }
            else
            {
                // (the handle's length: the ratio of the distances along it from the origin)
                auto const from = std::abs(d.startParameter) > 1e-6 ? d.startParameter : gizmo_length(d.origin);
                auto factor = std::max(*parameter / from, 0.001);
                auto const scaled = [this, factor](scalar aStart)
                {
                    auto value = aStart * factor;
                    if (snapping())
                        value = std::max(scene_editing::snapped(value, 0.1), 0.1);
                    return std::max(value, 0.001);
                };
                trs.scale[static_cast<std::uint32_t>(d.axis)] = scaled(d.start.scale[static_cast<std::uint32_t>(d.axis)]);
                // (the rest of the selection scaled as much, along their own axes)
                others = [&d, scaled](node_index, std::size_t aIndex)
                {
                    auto other = d.starts[aIndex];
                    other.scale[static_cast<std::uint32_t>(d.axis)] = scaled(other.scale[static_cast<std::uint32_t>(d.axis)]);
                    return other;
                };
            }
        }
        else if (iTool == tool::Rotate)
        {
            if (!d.rotation)
                return;
            // (turned about the axis (world) through its own origin: the axis in its own space (its axes as it began))
            auto const [worldAxis, angle] = rotate_dragged(*d.rotation, aPosition, d.origin);
            trs.rotation = scene_graph::scene_graph_3d::multiply(d.start.rotation, 
                scene_graph::scene_graph_3d::axis_angle(local_axis(d.primaryAxes, worldAxis), angle));
            // (the rest of the selection turned as far, about their own origins)
            others = [&d, worldAxis, angle](node_index, std::size_t aIndex)
            {
                auto other = d.starts[aIndex];
                if (aIndex < d.startAxes.size())
                    other.rotation = scene_graph::scene_graph_3d::multiply(other.rotation, 
                        scene_graph::scene_graph_3d::axis_angle(local_axis(d.startAxes[aIndex], worldAxis), angle));
                return other;
            };
        }
        if (!d.changed)
        {
            begin_change();
            d.changed = true;
        }
        // (n.b. the nodes whose ancestors are selected move with them)
        auto const roots = selection_roots();
        auto const is_root = [&](node_index aNode) { return std::find(roots.begin(), roots.end(), aNode) != roots.end(); };
        // (a directional light (e.g. the sun) moved on its own is turned to keep shining at the same place)
        if (iTool == tool::Move && is_root(*iSelection) && roots.size() == 1u)
            aim_light(*iSelection, trs);
        if (is_root(*iSelection))
            iModel->node(*iSelection).set_trs(trs);
        if (others)
            for (std::size_t i = 0u; i < iSelected.size() && i < d.starts.size(); ++i)
                if (iSelected[i] != *iSelection && is_root(iSelected[i]))
                    iModel->node(iSelected[i]).set_trs(others(iSelected[i], i));
        update_inspector_transform();
        update_display(false);
        iViewport.update();
    }

    void scene_editor::left_released()
    {
        if (iModelingState)
        {
            modeling_released();
            return;
        }
        if (iStroke)
        {
            end_stroke();
            return;
        }
        if (!iDrag)
            return;
        bool const changed = iDrag->changed;
        iDrag = std::nullopt;
        if (changed)
            end_change(false);
    }

    bool scene_editor::is_directional_light(node_index aNode) const
    {
        auto const& node = iModel->node(aNode);
        return node.has_light() && node.light() < iModel->light_count() &&
            iModel->light(node.light()).type() == scene_graph::light_type::Directional;
    }

    // (where a light that shines along its -z shines on the ground (world), if it does)
    std::optional<vec3> scene_editor::light_target(node_index aNode) const
    {
        auto const world = world_of(aNode);
        if (!world)
            return {};
        auto const position = scene_editing::translation_of(*world);
        auto const facing = scene_editing::transform_direction(*world, vec3{ 0.0, 0.0, -1.0 }).normalized();
        if (facing.y >= -1e-3 || position.y <= 0.0)
            return {};
        return position + facing * (position.y / -facing.y);
    }

    // a directional light about to be moved (aMoved: its new transformation): turned to keep shining at the same place on the ground, as
    // where such a light is makes no difference to the scene, only which way it faces; false if not turned (it isn't such a light, or 
    // doesn't shine on the ground)
    bool scene_editor::aim_light(node_index aNode, scene_graph::i_node::trs_transform& aMoved)
    {
        if (!is_directional_light(aNode))
            return false;
        // (while it is moved again and again (dragged, or its position typed) the place is the one it began with, even if it has since been 
        // somewhere it can't be told from, e.g. on the ground)
        auto const before = scene_editing::node_trs(iModel->node(aNode));
        bool const again = iLightAim && iLightAim->node == aNode && iLightAim->turned.translation == before.translation && 
            iLightAim->turned.rotation == before.rotation;
        auto const target = again ? iLightAim->target : light_target(aNode);
        if (!target)
            return false;
        auto const parent = parent_of(aNode);
        auto const parentWorld = parent ? world_of(*parent) : std::nullopt;
        auto const inverseParent = parentWorld ? scene_editing::inverse(*parentWorld) : std::nullopt;
        auto const towards = (inverseParent ? scene_editing::transform_point(*inverseParent, *target) : *target) - aMoved.translation;
        if (towards.magnitude() > 1e-6)
        {
            auto const facing = towards.normalized();
            auto euler = scene_editing::to_euler(before.rotation);
            euler.x = std::asin(std::clamp(facing.y, -1.0, 1.0));
            // (straight down (or up): its yaw as it was)
            if (std::abs(facing.x) > 1e-6 || std::abs(facing.z) > 1e-6)
                euler.y = std::atan2(-facing.x, -facing.z);
            aMoved.rotation = scene_editing::from_euler(euler);
        }
        iLightAim = light_aim{ aNode, aMoved, *target };
        return true;
    }

    // (a drag's starts: the primary's transformation, and the selection's (local and world positions))
    void scene_editor::capture_starts(drag& aDrag) const
    {
        aDrag.start = scene_editing::node_trs(iModel->node(*iSelection));
        aDrag.starts.clear();
        aDrag.startPositions.clear();
        for (auto n : iSelected)
        {
            aDrag.starts.push_back(scene_editing::node_trs(iModel->node(n)));
            auto const world = world_of(n);
            aDrag.startPositions.push_back(world ? scene_editing::translation_of(*world) : vec3{});
        }
    }

    // (a clone's drag begun: the selection duplicated where it is (the copies the selection) as the 
    // drag's change begins, and the drag's starts the copies')
    // (Alt+Shift+drag on a gizmo handle (Move): copies of the selection painted along the handle's axis, each beside the one before
    // (by whole lengths of the selection along the axis: no gap, no overlap): as it is dragged, every place between the originals 
    // and the mouse (at least one length on) not yet painted given a copy, which stays (dragged back, none taken away; dragged past 
    // the originals, painted the other way too); the copy where the mouse is selected; one change, undone at once)
    void scene_editor::drag_paint(drag& aDrag, point const& aPosition)
    {
        if (!aDrag.painting)
        {
            // (the paint's start: the originals, and their length along the axis)
            aDrag.painting = true;
            aDrag.paintPrimary = iSelection;
            aDrag.paintOriginals = iSelected;
            if (auto const span = selection_span(aDrag.direction.normalized()); span && span->second - span->first > 1e-6)
                aDrag.step = span->second - span->first;
            begin_change();
            aDrag.changed = true;
        }
        if (!aDrag.step || aDrag.paintOriginals.empty())
            return;
        auto const ray = iViewport.ray(aPosition);
        if (!ray)
            return;
        auto const parameter = scene_editing::line_parameter(aDrag.origin, aDrag.direction, ray->first, ray->second);
        if (!parameter)
            return;
        auto const amount = (*parameter - aDrag.startParameter) * aDrag.direction.magnitude();
        int at = static_cast<int>(std::lround(amount / *aDrag.step));
        if (at == 0)
            at = amount < 0.0 ? -1 : 1;
        // (every place from the originals to the mouse painted: a copy of the originals, as many lengths on)
        for (int place = (at > 0 ? 1 : -1); ; place += (at > 0 ? 1 : -1))
        {
            if (!aDrag.painted.contains(place))
            {
                select(aDrag.paintPrimary, aDrag.paintOriginals, true);
                duplicate(false);
                if (!iSelection)
                    return;
                move_selection(aDrag.direction.normalized() * (*aDrag.step * static_cast<scalar>(place)));
                aDrag.painted[place] = iSelected;
            }
            if (place == at)
                break;
        }
        // (the copy where the mouse is selected)
        auto const& current = aDrag.painted[at];
        if (iSelected != current)
            select(current.front(), current, true);
        update_display(false);
        iViewport.update();
    }

    // (the selection (its roots) moved by a world offset: within a change)
    void scene_editor::move_selection(vec3 const& aOffset)
    {
        for (auto n : selection_roots())
        {
            auto const world = world_of(n);
            if (!world)
                continue;
            auto const position = scene_editing::translation_of(*world) + aOffset;
            auto const parent = parent_of(n);
            auto const parentWorld = parent ? world_of(*parent) : std::nullopt;
            auto const inverseParent = parentWorld ? scene_editing::inverse(*parentWorld) : std::nullopt;
            auto trs = scene_editing::node_trs(iModel->node(n));
            trs.translation = inverseParent ? scene_editing::transform_point(*inverseParent, position) : position;
            iModel->node(n).set_trs(trs);
        }
    }

    void scene_editor::clone_selection(drag& aDrag)
    {
        begin_change();
        aDrag.changed = true;
        duplicate(false);
        if (iSelection)
        {
            capture_starts(aDrag);
            if (auto const span = selection_span(aDrag.direction.normalized()); span && span->second - span->first > 1e-6)
                aDrag.step = span->second - span->first;
        }
    }

    bool scene_editor::key(key_code_e aKey, key_modifier aModifiers)
    {
        if (iModelingState && modeling_key(aKey, aModifiers))
            return true;
        bool const ctrl = (aModifiers & key_modifier::CTRL) != key_modifier::None;
        bool const shift = (aModifiers & key_modifier::SHIFT) != key_modifier::None;
        if (ctrl)
        {
            switch (aKey)
            {
            case KeyCode_z:
                shift ? redo() : undo();
                return true;
            case KeyCode_y:
                redo();
                return true;
            case KeyCode_d:
                duplicate();
                return true;
            case KeyCode_s:
                save();
                return true;
            default:
                return false;
            }
        }
        switch (aKey)
        {
        case KeyCode_1:
            iChooseTool(tool::Select);
            return true;
        case KeyCode_2:
            iChooseTool(tool::Move);
            return true;
        case KeyCode_3:
            iChooseTool(tool::Rotate);
            return true;
        case KeyCode_4:
            iChooseTool(tool::Scale);
            return true;
        case KeyCode_f:
            frame_selection();
            return true;
        case KeyCode_g:
            iShowGrid.set_checked(!iShowGrid.is_checked());
            iViewport.show_grid(iShowGrid.is_checked());
            return true;
        case KeyCode_DELETE:
            remove_selection();
            return true;
        case KeyCode_ESCAPE:
            // (brush or paint mode left, else the selection cleared)
            if (brush_mode())
                iAddBrush.set_checked(false);
            else if (paint_mode())
                iPaint.set_checked(false);
            else
                select(std::nullopt);
            return true;
        default:
            return false;
        }
    }

    // the overlay: selection, markers and gizmo, drawn over the scene (the grid is drawn with it: see scene_viewport) (n.b. the canvas's logical coordinates are y up)
    void scene_editor::paint_overlay(i_graphics_context& aGc) const
    {
        auto const height = iViewport.client_rect().extents().cy;
        auto const to_gc = [height](point const& aPoint) { return point{ aPoint.x, height - aPoint.y }; };
        auto const world_line = [&](vec3 const& aFrom, vec3 const& aTo, pen const& aPen)
        {
            // (clipped to in front of the camera)
            auto const camera = iViewport.camera_world();
            vec3 const back{ camera[2][0], camera[2][1], camera[2][2] };
            auto const eye = scene_editing::translation_of(camera);
            auto const nearPlane = iViewport.near_plane() * 1.01;
            auto depth = [&](vec3 const& p) { return -(p - eye).dot(back); };
            auto a = aFrom, b = aTo;
            auto const da = depth(a), db = depth(b);
            if (da < nearPlane && db < nearPlane)
                return;
            if (da < nearPlane)
                a = a + (b - a) * ((nearPlane - da) / (db - da));
            else if (db < nearPlane)
                b = b + (a - b) * ((nearPlane - db) / (da - db));
            auto const pa = iViewport.project(a);
            auto const pb = iViewport.project(b);
            if (pa && pb)
                aGc.draw_line(to_gc(*pa), to_gc(*pb), aPen);
        };
        auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
        color const selectionColor = color::Orange;
        // the skeletons' bones (see bones): each a marker (to be picked), joined by a line to the one it hangs from
        auto const bone = bones();
        if (!bone.empty())
        {
            std::vector<std::optional<node_index>> parents(iModel->node_count());
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                for (auto child : iModel->node(n).children())
                    if (child < parents.size())
                        parents[child] = n;
            for (node_index n = 0u; n < bone.size() && n < world.size(); ++n)
                if (bone[n] && world[n] && !hidden(n))
                    if (auto const parent = parents[n]; parent && bone[*parent] && *parent < world.size() && world[*parent])
                        world_line(scene_editing::translation_of(*world[*parent]), scene_editing::translation_of(*world[n]),
                            pen{ selected(n) ? selectionColor : color::LightGray.with_alpha(0.6), 1.0 });
            for (node_index n = 0u; n < bone.size() && n < world.size(); ++n)
                if (bone[n] && world[n] && !hidden(n))
                    if (auto const at = iViewport.project(scene_editing::translation_of(*world[n])))
                    {
                        bool const selected = this->selected(n);
                        aGc.draw_circle(to_gc(*at), selected ? 6.0_dip : 4.0_dip, pen{ selected ? selectionColor : color::LightGray, 1.5 }, brush{ color::LightGray.with_alpha(0.5) });
                    }
        }
        // markers: nodes without meshes (spawn points by team, lights, monster spawns, others; not bones, above)
        for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
        {
            if (!world[n] || !is_marker(n) || hidden(n) || (n < bone.size() && bone[n]))
                continue;
            auto const position = scene_editing::translation_of(*world[n]);
            auto const at = iViewport.project(position);
            if (!at)
                continue;
            auto const& node = iModel->node(n);
            color markerColor = color::LightGray;
            if (node.has_light())
                markerColor = color::Gold;
            else if (auto spawn = game::find_scene_component(node, "spawn_point"))
            {
                auto const team = spawn->text("team");
                markerColor = team == "red" ? color::Tomato : team == "blue" ? color::DeepSkyBlue : color::White;
            }
            else if (game::find_scene_component(node, "monster_spawn"))
                markerColor = color::MediumPurple;
            bool const selected = this->selected(n);
            aGc.draw_circle(to_gc(*at), selected ? 7.0_dip : 5.0_dip, pen{ selected ? selectionColor : markerColor, 2.0 }, brush{ markerColor.with_alpha(0.5) });
            // (facing: -z; a directional light (e.g. the sun), shining along it: its ray down to the ground)
            auto const facing = scene_editing::transform_direction(*world[n], vec3{ 0.0, 0.0, -1.0 }).normalized();
            bool const directional = is_directional_light(n);
            auto const target = directional ? light_target(n) : std::nullopt;
            world_line(position, target ? *target : position + facing * (directional ? 10.0 : 0.8), pen{ selected ? selectionColor : markerColor, directional ? 1.5 : 2.0 });
            if (auto monsters = game::find_scene_component(node, "monster_spawn"))
            {
                // (its radius on the ground)
                auto const radius = monsters->number("radius", 0.0);
                for (int s = 0; s < 32 && radius > 0.0; ++s)
                {
                    auto const a0 = s * std::numbers::pi / 16.0, a1 = (s + 1) * std::numbers::pi / 16.0;
                    world_line(position + vec3{ std::cos(a0), 0.0, std::sin(a0) } * radius, position + vec3{ std::cos(a1), 0.0, std::sin(a1) } * radius,
                        pen{ markerColor.with_alpha(0.6), 1.0 });
                }
            }
        }
        // the selection's boxes (a selected node referring to a model: one around the model, in the world's axes)
        std::map<node_index, std::pair<vec3, vec3>> modelBounds;
        for_each_model_mesh([&](node_index aOwner, mat44 const& aWorld, std::pair<vec3, vec3> const& aBounds)
        {
            if (!std::any_of(iSelected.begin(), iSelected.end(), [&](node_index s) { return is_self_or_descendant(aOwner, s); }))
                return;
            for (int corner = 0; corner < 8; ++corner)
            {
                auto const point = scene_editing::transform_point(aWorld, vec3{ (corner & 1) ? aBounds.second.x : aBounds.first.x,
                    (corner & 2) ? aBounds.second.y : aBounds.first.y, (corner & 4) ? aBounds.second.z : aBounds.first.z });
                auto [existing, added] = modelBounds.try_emplace(aOwner, point, point);
                for (std::uint32_t a = 0u; a < 3u; ++a)
                {
                    existing->second.first[a] = std::min(existing->second.first[a], point[a]);
                    existing->second.second[a] = std::max(existing->second.second[a], point[a]);
                }
            }
        });
        for (auto const& [owner, box] : modelBounds)
        {
            vec3 corners[8];
            for (int c = 0; c < 8; ++c)
                corners[c] = vec3{ (c & 1) ? box.second.x : box.first.x, (c & 2) ? box.second.y : box.first.y, (c & 4) ? box.second.z : box.first.z };
            static constexpr int sEdges[12][2] = { {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7} };
            for (auto const& edge : sEdges)
                world_line(corners[edge[0]], corners[edge[1]], pen{ selectionColor, 2.0 });
        }
        for (auto const s : iSelected)
        {
            if (s >= world.size() || !world[s] || !iModel->node(s).has_mesh())
                continue;
            if (auto const bounds = scene_editing::mesh_bounds(*iModel, iModel->node(s).mesh()))
            {
                vec3 corners[8];
                for (int c = 0; c < 8; ++c)
                    corners[c] = scene_editing::transform_point(*world[s], vec3{ (c & 1) ? bounds->second.x : bounds->first.x,
                        (c & 2) ? bounds->second.y : bounds->first.y, (c & 4) ? bounds->second.z : bounds->first.z });
                static constexpr int sEdges[12][2] = { {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7} };
                for (auto const& edge : sEdges)
                    world_line(corners[edge[0]], corners[edge[1]], pen{ selectionColor, 2.0 });
            }
        }
        // the hovered material slot's element's faces (their edges), highlighted
        if (iHoveredSlot && iSelection && *iSelection < world.size() && world[*iSelection])
            if (auto const mesh = selected_mesh(); mesh && (*iHoveredSlot == AllSlots || *iHoveredSlot < iModel->mesh(*mesh).primitive_count()))
            for (std::uint32_t e = 0u; e < iModel->mesh(*mesh).primitive_count(); ++e)
            {
                if (*iHoveredSlot != AllSlots && e != *iHoveredSlot)
                    continue;
                game::mesh faces;
                if (scene_graph::to_ecs_mesh(*iModel, iModel->mesh(*mesh).primitive(e), faces) && faces.faces.size() <= 5000u)
                {
                    pen const highlight{ color::Yellow, 1.5 };
                    auto const vertex = [&](std::uint32_t aIndex) { return scene_editing::transform_point(*world[*iSelection], faces.vertices[aIndex].as<scalar>()); };
                    for (auto const& face : faces.faces)
                        if (face[0] < faces.vertices.size() && face[1] < faces.vertices.size() && face[2] < faces.vertices.size())
                            for (int edge = 0; edge < 3; ++edge)
                                world_line(vertex(face[edge]), vertex(face[(edge + 1) % 3]), highlight);
                }
            }
        // the mesh being modelled
        if (iModelingState)
            iModelingState->paint(aGc, modeling_view_of(), to_gc);
        // the gizmo
        // (an arrow's head: a cone, its tip at aTip pointing along aAxis (world), its sides facing the camera shaded by how far they 
        // face it, its base (if seen) darker; drawn far parts first)
        auto const cone = [&](vec3 const& aTip, vec3 const& aAxis, scalar aLength, scalar aRadius, color const& aColor)
        {
            auto const tip = iViewport.project(aTip);
            if (!tip)
                return;
            auto const base = aTip - aAxis * aLength;
            auto const helper = std::abs(aAxis.x) < 0.9 ? vec3{ 1.0, 0.0, 0.0 } : vec3{ 0.0, 1.0, 0.0 };
            auto const u = aAxis.cross(helper).normalized();
            auto const v = aAxis.cross(u).normalized();
            auto const eye = iViewport.eye();
            std::uint32_t constexpr segments = 16u;
            std::vector<vec3> rim;
            std::vector<std::optional<point>> rimOnScreen;
            for (std::uint32_t s = 0u; s <= segments; ++s)
            {
                auto const t = 2.0 * std::numbers::pi * s / segments;
                rim.push_back(base + (u * std::cos(t) + v * std::sin(t)) * aRadius);
                rimOnScreen.push_back(iViewport.project(rim.back()));
            }
            auto const shade = [&](scalar aLight) { return aColor.darker(static_cast<std::uint8_t>(std::clamp((1.0 - aLight) * 160.0, 0.0, 255.0))); };
            auto const sides = [&]()
            {
                for (std::uint32_t s = 0u; s < segments; ++s)
                {
                    if (!rimOnScreen[s] || !rimOnScreen[s + 1u])
                        continue;
                    auto const radial = ((rim[s] + rim[s + 1u]) * 0.5 - base).normalized();
                    auto const normal = (radial * aLength + aAxis * aRadius).normalized();
                    auto const toEye = (eye - (rim[s] + rim[s + 1u] + aTip) * (1.0 / 3.0)).normalized();
                    auto const facing = normal.dot(toEye);
                    if (facing > 0.0)
                        aGc.fill_triangle(to_gc(*tip), to_gc(*rimOnScreen[s]), to_gc(*rimOnScreen[s + 1u]), brush{ shade(0.45 + 0.55 * facing) });
                }
            };
            bool const baseSeen = (-aAxis).dot(eye - base) > 0.0;
            if (baseSeen)
                sides();
            if (baseSeen)
                if (auto const centre = iViewport.project(base))
                    for (std::uint32_t s = 0u; s < segments; ++s)
                        if (rimOnScreen[s] && rimOnScreen[s + 1u])
                            aGc.fill_triangle(to_gc(*centre), to_gc(*rimOnScreen[s]), to_gc(*rimOnScreen[s + 1u]), brush{ shade(0.3) });
            if (!baseSeen)
                sides();
        };
        // (an axis: a line ending in a cone (an arrow))
        auto const arrow = [&](vec3 const& aOrigin, vec3 const& aAxis, scalar aLength, color const& aColor, scalar aWidth)
        {
            auto const head = aLength * 0.2;
            world_line(aOrigin, aOrigin + aAxis * (aLength - head), pen{ aColor, aWidth });
            cone(aOrigin + aAxis * aLength, aAxis, head, aLength * 0.06, aColor);
        };
        if (auto const g = gizmo(); g && iTool == tool::Rotate)
        {
            // (the rotation gizmo: the axes' rings (their far halves faint), the sphere's outline (turned freely within it) and the 
            // view ring around it; the one dragged yellow)
            auto const radius = gizmo_length(g->first);
            auto const toEye = iViewport.eye() - g->first;
            color const axisColors[3] = { color::Red, color::LimeGreen, color::DodgerBlue };
            int const active = iDrag ? iDrag->axis : iModelingDrag ? iModelingDrag->axis : -1;
            // (the axes too (as arrows, only shown: the rings are what is dragged))
            for (int a = 0; a < 3; ++a)
                arrow(g->first, g->second[a], radius * 0.85, axisColors[a].with_alpha(0.8), 1.5);
            for (int a = 0; a < 3; ++a)
            {
                auto const ringColor = active == a ? color::Yellow : axisColors[a];
                auto const points = ring_points(g->first, g->second[a], radius);
                for (std::size_t s = 1u; s < points.size(); ++s)
                {
                    bool const nearSide = ((points[s - 1u] + points[s]) * 0.5 - g->first).dot(toEye) >= 0.0;
                    world_line(points[s - 1u], points[s], nearSide ? pen{ ringColor, 2.5 } : pen{ ringColor.with_alpha(0.3), 1.5 });
                }
            }
            if (auto const centre = iViewport.project(g->first))
                if (auto const screenRadius = screen_radius(g->first, radius))
                {
                    aGc.draw_circle(to_gc(*centre), *screenRadius, pen{ active == FreeRotation ? color::Yellow : color::White.with_alpha(0.35), 1.0 });
                    aGc.draw_circle(to_gc(*centre), *screenRadius * ViewRingScale, pen{ active == ViewRing ? color::Yellow : color::White.with_alpha(0.8), 2.0 });
                }
        }
        else if (auto const g = gizmo())
        {
            auto const length = gizmo_length(g->first);
            color const axisColors[3] = { color::Red, color::LimeGreen, color::DodgerBlue };
            for (int a = 0; a < 3; ++a)
            {
                bool const active = (iDrag && iDrag->axis == a) || (iModelingDrag && iModelingDrag->axis == a);
                auto const axisColor = active ? color::Yellow : axisColors[a];
                auto const end = g->first + g->second[a] * length;
                if (iTool == tool::Scale)
                {
                    world_line(g->first, end, pen{ axisColor, 3.0 });
                    if (auto const tip = iViewport.project(end))
                        aGc.draw_rect(rect{ to_gc(*tip) - point{ 4.0, 4.0 }, size{ 8.0, 8.0 } }, pen{ axisColor, 1.0 }, brush{ axisColor });
                }
                else
                    arrow(g->first, g->second[a], length, axisColor, 3.0);
            }
        }
    }
}
