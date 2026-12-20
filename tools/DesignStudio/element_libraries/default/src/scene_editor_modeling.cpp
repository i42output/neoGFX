// scene_editor_modeling.cpp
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

// (scene_editor: modeling mode)
namespace neogfx::DesignStudio
{
    // a mesh edited (modeling mode) on the first node that has it (selected)
    void scene_editor::edit_mesh(scene_graph::index aMesh)
    {
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            if (iModel->node(n).has_mesh() && iModel->node(n).mesh() == aMesh)
            {
                iModeling.set_checked(false);
                select(n);
                iModeling.set_checked(true);
                return;
            }
        status_bar().set_message(string{ "No node has that mesh: drag it into the scene first" });
    }

    // (the mesh editor: a scene editor opened on a model file, modeling its first node with a mesh)
    void scene_editor::model_first_mesh()
    {
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            if (iModel->node(n).has_mesh())
            {
                select(n);
                iModeling.set_checked(true);
                return;
            }
    }

    // ---- modeling mode ----
    bool scene_editor::modeling() const
    {
        return iModelingState.has_value();
    }

    modeling_view scene_editor::modeling_view_of() const
    {
        return modeling_view{
            [this](vec3 const& aPoint) { return iViewport.project(aPoint); },
            [this](point const& aPosition) { return iViewport.ray(aPosition); },
            [this]() { return iViewport.eye(); } };
    }

    // (modeling begun: the selected node's mesh read; none (no node with a mesh selected): not begun)
    void scene_editor::start_modeling()
    {
        if (iModelingState)
            return;
        auto const fail = [this](std::string const& aMessage)
        {
            status_bar().set_message(string{ aMessage });
            iModeling.set_checked(false);
        };
        if (!iSelection || !iModel->node(*iSelection).has_mesh() || iModel->node(*iSelection).mesh() >= iModel->mesh_count())
            return fail("Model: select a node with a mesh first");
        if (locked(*iSelection))
            return fail("Model: the node is locked");
        auto const world = world_of(*iSelection);
        if (!world)
            return fail("Model: the node isn't in the scene");
        iAddBrush.set_checked(false);
        iPaint.set_checked(false);
        // (the mesh read, then its edges found (see mesh_modeling::feature_edges), not as it is first drawn)
        opening_progress progress{ progress_parent() };
        iModelingState.emplace(*iModel, *iSelection, iModel->node(*iSelection).mesh(), *world);
        iModelingState->set_mode(mesh_element_mode::Face);
        iModelingPanel->set_mode(mesh_element_mode::Face);
        update_modeling_nodes();
        update_toolbox();
        progress.set(0.5);
        iModelingState->feature_edges();
        progress.set(1.0);
        iViewport.update();
    }

    void scene_editor::stop_modeling()
    {
        if (!iModelingState)
            return;
        if (iModelingState->has_lattice())
            modeling_tool("lattice_apply");
        iModelingState = std::nullopt;
        iModelingDrag = std::nullopt;
        if (iModelingPanel->sculpt->is_checked())
            iModelingPanel->sculpt->set_checked(false);
        update_toolbox();
        iViewport.update();
    }

    // (the other nodes with meshes: for Boolean and Merge with)
    void scene_editor::update_modeling_nodes()
    {
        std::vector<std::pair<scene_graph::index, std::string>> nodes;
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            if (iModelingState && n != iModelingState->node() && iModel->node(n).has_mesh())
                nodes.emplace_back(n, iModel->node(n).name().has_value() ? iModel->node(n).name().value().to_std_string() : "node " + std::to_string(n));
        iModelingPanel->set_other_nodes(nodes);
    }

    // (the mesh's geometry changed: the view's made again)
    void scene_editor::modeling_geometry_changed()
    {
        iPickGeometry = std::nullopt;
        update_display(true);
        if (iDisplay == iModel)
            iViewport.rebuild();
        iViewport.update();
    }

    // (during a drag or a sculpting stroke: only the edited mesh's vertices moved, the scene not touched, so only that mesh's 
    // entities made again (not the whole scene, and its textures kept); the rest (colliders, a scene shown with models resolved) 
    // when it ends (see modeling_released))
    void scene_editor::modeling_positions_changed()
    {
        if (iDisplay != iModel)
        {
            modeling_geometry_changed();
            return;
        }
        iPickGeometry = std::nullopt;
        iViewport.mesh_changed(iModelingState->mesh_index());
    }

    std::optional<std::pair<vec3, std::array<vec3, 3>>> scene_editor::modeling_gizmo() const
    {
        if (iModelingPanel->sculpt->is_checked() || iTool == tool::Select)
            return {};
        auto const center = iModelingState->has_lattice() ? iModelingState->lattice_selection_center() : iModelingState->selection_center();
        if (!center)
            return {};
        return std::make_pair(*center, std::array<vec3, 3>{ vec3{ 1.0, 0.0, 0.0 }, vec3{ 0.0, 1.0, 0.0 }, vec3{ 0.0, 0.0, 1.0 } });
    }

    void scene_editor::modeling_pressed(point const& aPosition, key_modifier aModifiers)
    {
        auto& m = *iModelingState;
        bool const toggle = (aModifiers & (key_modifier::CTRL | key_modifier::SHIFT)) != key_modifier::None;
        if (iModelingPanel->sculpt->is_checked())
        {
            modeling_drag d;
            d.sculpt = true;
            d.startMouse = aPosition;
            iModelingDrag = d;
            sculpt_at(aPosition);
            return;
        }
        auto const handle = gizmo_handle_at(aPosition);
        if (handle >= 0 && iTool != tool::Select)
        {
            auto const g = *modeling_gizmo();
            modeling_drag d;
            d.axis = handle;
            d.origin = g.first;
            d.direction = handle < 3 ? g.second[handle] : vec3{};
            d.startMouse = aPosition;
            if (iTool == tool::Rotate)
                d.rotation = begin_rotate(handle, g, aPosition);
            if (auto const ray = iViewport.ray(aPosition))
                d.startParameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second).value_or(0.0);
            m.begin_transform();
            iModelingDrag = d;
            return;
        }
        if (m.has_lattice())
            m.pick_lattice_point(modeling_view_of(), aPosition, toggle);
        else
            m.pick(modeling_view_of(), aPosition, toggle);
        iViewport.update();
    }

    void scene_editor::modeling_dragged(point const& aPosition)
    {
        if (!iModelingDrag)
            return;
        auto& d = *iModelingDrag;
        auto& m = *iModelingState;
        if (d.sculpt)
        {
            sculpt_at(aPosition);
            return;
        }
        mat44 transformation = mat44::identity();
        if (iTool == tool::Move || iTool == tool::Scale)
        {
            auto const ray = iViewport.ray(aPosition);
            if (!ray)
                return;
            auto const parameter = scene_editing::line_parameter(d.origin, d.direction, ray->first, ray->second);
            if (!parameter)
                return;
            if (iTool == tool::Move)
            {
                auto amount = *parameter - d.startParameter;
                if (snapping())
                    amount = scene_editing::snapped(amount, grid());
                for (std::uint32_t r = 0u; r < 3u; ++r)
                    transformation[3][r] = d.direction[r] * amount;
            }
            else
            {
                auto const from = std::abs(d.startParameter) > 1e-6 ? d.startParameter : gizmo_length(d.origin);
                auto factor = *parameter / from;
                if (snapping())
                    factor = scene_editing::snapped(factor, 0.1);
                // (about the origin, along the axis: I + (f - 1) a a^T)
                for (std::uint32_t c = 0u; c < 3u; ++c)
                    for (std::uint32_t r = 0u; r < 3u; ++r)
                        transformation[c][r] = (c == r ? 1.0 : 0.0) + (factor - 1.0) * d.direction[r] * d.direction[c];
                for (std::uint32_t r = 0u; r < 3u; ++r)
                {
                    scalar moved = 0.0;
                    for (std::uint32_t c = 0u; c < 3u; ++c)
                        moved += transformation[c][r] * d.origin[c];
                    transformation[3][r] = d.origin[r] - moved;
                }
            }
        }
        else if (iTool == tool::Rotate)
        {
            if (!d.rotation)
                return;
            auto const [a, angle] = rotate_dragged(*d.rotation, aPosition, d.origin);
            // (about the axis through the origin: Rodrigues' formula)
            auto const c = std::cos(angle), sn = std::sin(angle), t = 1.0 - c;
            scalar const R[3][3] = {
                { t * a.x * a.x + c,       t * a.x * a.y - sn * a.z, t * a.x * a.z + sn * a.y },
                { t * a.x * a.y + sn * a.z, t * a.y * a.y + c,       t * a.y * a.z - sn * a.x },
                { t * a.x * a.z - sn * a.y, t * a.y * a.z + sn * a.x, t * a.z * a.z + c } };
            for (std::uint32_t row = 0u; row < 3u; ++row)
                for (std::uint32_t col = 0u; col < 3u; ++col)
                    transformation[col][row] = R[row][col];
            for (std::uint32_t row = 0u; row < 3u; ++row)
                transformation[3][row] = d.origin[row] - (R[row][0] * d.origin.x + R[row][1] * d.origin.y + R[row][2] * d.origin.z);
        }
        else
            return;
        if (!d.changed)
        {
            begin_change();
            d.changed = true;
        }
        m.transform(transformation);
        store_modeling_positions(m);
    }

    // (the moved vertices written to the scene: if only their positions changed, without touching it (see 
    // modeling_positions_changed); else (its topology changed) all of it stored, as usual)
    void scene_editor::store_modeling_positions(mesh_modeling& aState)
    {
        auto const revision = iModel->revision();
        aState.store_positions(*iModel, iDisplay != iModel);
        if (iModel->revision() == revision)
            modeling_positions_changed();
        else
            modeling_geometry_changed();
    }

    void scene_editor::modeling_released()
    {
        if (!iModelingDrag)
            return;
        bool const changed = iModelingDrag->changed;
        bool const sculpted = iModelingDrag->sculpt;
        iModelingDrag = std::nullopt;
        if (!changed)
            return;
        auto& m = *iModelingState;
        if (sculpted)
            me::recompute_normals(m.mesh(), to_rad(60.0));
        else
            m.end_transform();
        m.store(*iModel);
        end_change(false);
        modeling_geometry_changed();
    }

    // a dab of the sculpting brush where the mouse is (on the mesh)
    void scene_editor::sculpt_at(point const& aPosition)
    {
        auto& d = *iModelingDrag;
        auto& m = *iModelingState;
        auto& panel = *iModelingPanel;
        me::sculpt_stroke stroke;
        stroke.brush = static_cast<me::sculpt_brush>(modeling_panel::row_of(*panel.sculptBrush));
        stroke.radius = panel.sculptRadius->value();
        stroke.strength = panel.sculptStrength->value();
        stroke.symmetry = panel.sculptSymmetry->is_checked();
        vec3 delta{};
        vec3 at, normal;
        if (stroke.brush == me::sculpt_brush::Grab)
        {
            // (grabbed where first pressed; then moved across the view, in the plane facing it)
            auto const ray = iViewport.ray(aPosition);
            if (!ray)
                return;
            if (!d.grabbed)
            {
                auto const hit = m.pick_face(modeling_view_of(), aPosition);
                if (!hit)
                    return;
                d.grabbed = m.to_world(hit->second);
                return;
            }
            auto const facing = (iViewport.eye() - *d.grabbed).normalized();
            auto const denominator = ray->second.dot(facing);
            if (std::abs(denominator) < 1e-12)
                return;
            auto const now = ray->first + ray->second * ((*d.grabbed - ray->first).dot(facing) / denominator);
            delta = m.to_local_direction(now - *d.grabbed);
            at = m.to_local(*d.grabbed);
            normal = m.to_local_direction(facing);
            d.grabbed = now;
        }
        else
        {
            auto const hit = m.pick_face(modeling_view_of(), aPosition);
            if (!hit)
                return;
            at = hit->second;
            normal = m.mesh().face_normal(hit->first);
        }
        if (!d.changed)
        {
            begin_change();
            d.changed = true;
        }
        me::sculpt(m.mesh(), m.topology(), stroke, at, normal, delta);
        store_modeling_positions(m);
    }

    bool scene_editor::modeling_key(key_code_e aKey, key_modifier aModifiers)
    {
        bool const ctrl = (aModifiers & key_modifier::CTRL) != key_modifier::None;
        auto const mode = [this](mesh_element_mode aMode)
        {
            iModelingPanel->set_mode(aMode);
            iModelingState->set_mode(aMode);
            iViewport.update();
            return true;
        };
        if (ctrl && aKey == KeyCode_a)
        {
            modeling_tool("select_all");
            return true;
        }
        if (ctrl)
            return false;
        switch (aKey)
        {
        case KeyCode_1:
            return mode(mesh_element_mode::Vertex);
        case KeyCode_2:
            return mode(mesh_element_mode::Edge);
        case KeyCode_3:
            return mode(mesh_element_mode::Face);
        case KeyCode_DELETE:
            modeling_tool("delete");
            return true;
        case KeyCode_ESCAPE:
            if (iModelingState->has_selection())
                modeling_tool("select_none");
            else
                iModeling.set_checked(false);
            return true;
        default:
            return false;
        }
    }

    // A tool of the Modeling panel used (see modeling_panel): one change (undone at once); the selection (where the tool makes 
    // new faces) made them
    void scene_editor::modeling_tool(std::string const& aTool)
    {
        if (!iModelingState)
            return;
        auto& m = *iModelingState;
        auto& poly = m.mesh();
        auto& panel = *iModelingPanel;
        if (aTool == "select_all" || aTool == "select_none")
        {
            aTool == "select_all" ? m.select_all() : m.clear_selection();
            iViewport.update();
            return;
        }
        if (aTool == "done")
        {
            iModeling.set_checked(false);
            return;
        }
        if (aTool == "sculpt_on" || aTool == "sculpt_off")
        {
            iViewport.update();
            return;
        }
        auto const faces = m.selected_faces();
        auto const anyFaces = std::find(faces.begin(), faces.end(), true) != faces.end();
        auto const facesOrAll = anyFaces ? faces : std::vector<bool>{};
        auto const edges = m.selected_edges();
        auto const vertices = m.selected_vertices();
        auto const axis_of = [](drop_list const& aList) { return modeling_panel::row_of(aList); };
        auto const center = [&]()
        {
            if (!vertices.empty())
            {
                vec3 sum{};
                for (auto const v : vertices)
                    sum += poly.position(v);
                return sum / static_cast<scalar>(vertices.size());
            }
            auto const bounds = poly.bounds();
            return bounds.empty() ? vec3{} : bounds.center();
        };
        auto const need = [this](bool aOk, std::string const& aMessage)
        {
            if (!aOk)
                status_bar().set_message(string{ aMessage });
            return aOk;
        };
        std::optional<std::vector<bool>> newSelection;
        bool structural = false;
        begin_change();
        try
        {
            if (aTool == "extrude")
            {
                if (need(anyFaces, "Extrude: select faces"))
                    newSelection = me::extrude_faces(poly, faces, panel.extrudeDistance->value(), 
                        panel.extrudeShell->is_checked() ? me::extrude_direction::VertexNormals : me::extrude_direction::Normal);
            }
            else if (aTool == "inset")
            {
                if (need(anyFaces, "Inset: select faces"))
                    newSelection = me::inset_faces(poly, faces, panel.insetDistance->value(), panel.insetIndividual->is_checked());
            }
            else if (aTool == "bevel")
            {
                if (m.mode() == mesh_element_mode::Face)
                {
                    if (need(anyFaces, "Bevel: select faces or edges"))
                        me::bevel_faces(poly, faces, panel.bevelDistance->value());
                }
                else if (need(!edges.empty(), "Bevel: select edges"))
                    newSelection = me::bevel_edges(poly, edges, panel.bevelDistance->value());
            }
            else if (aTool == "bridge")
            {
                if (need(me::edge_chains(edges).size() == 2u, "Bridge: select two chains of edges"))
                    newSelection = me::bridge_edges(poly, edges);
            }
            else if (aTool == "fill")
                newSelection = me::fill_holes(poly, edges);
            else if (aTool == "flip")
                me::flip_faces(poly, anyFaces ? faces : std::vector<bool>(poly.faces.size(), true));
            else if (aTool == "weld")
            {
                if (need(vertices.size() >= 2u, "Weld: select two or more vertices"))
                    me::weld_vertices(poly, vertices);
            }
            else if (aTool == "weld_distance")
                status_bar().set_message(string{ "Welded " + std::to_string(me::weld_by_distance(poly, panel.weldDistance->value(), vertices)) + " vertices" });
            else if (aTool == "delete")
            {
                if (m.mode() == mesh_element_mode::Face)
                    me::delete_faces(poly, faces);
                else if (m.mode() == mesh_element_mode::Edge)
                    me::dissolve_edges(poly, edges);
                else
                    me::delete_vertices(poly, vertices);
            }
            else if (aTool == "dissolve")
                me::dissolve_edges(poly, edges);
            else if (aTool == "merge_groups")
            {
                if (need(anyFaces, "Join faces: select faces"))
                    me::merge_groups(poly, faces);
            }
            else if (aTool == "cut")
            {
                vec3 normal{};
                normal[axis_of(*panel.cutAxis)] = 1.0;
                me::cut_faces(poly, facesOrAll, me::plane3{ center(), normal });
            }
            else if (aTool == "subdivide")
                me::subdivide_faces(poly, facesOrAll, panel.subdivideSmooth->is_checked());
            else if (aTool == "hard" || aTool == "soft")
            {
                if (need(!edges.empty(), "Select edges"))
                    me::set_hard_edges(poly, edges, aTool == "hard", to_rad(panel.normalsAngle->value()));
            }
            else if (aTool == "smooth")
                me::smooth(poly, vertices, panel.smoothStrength->value(), static_cast<std::uint32_t>(panel.smoothIterations->value()), panel.smoothVolume->is_checked());
            else if (aTool == "lattice")
            {
                auto const r = static_cast<std::uint32_t>(panel.latticeResolution->value());
                m.begin_lattice({ r, r, r });
                status_bar().set_message(string{ "Lattice: click its points, drag them with the gizmo; then Apply (or Cancel)" });
            }
            else if (aTool == "lattice_apply" || aTool == "lattice_cancel")
                m.end_lattice(aTool == "lattice_apply");
            else if (aTool == "bend" || aTool == "twist" || aTool == "taper")
            {
                auto const axis = axis_of(*panel.warpAxis);
                auto const amount = panel.warpAmount->value();
                if (aTool == "taper")
                    me::warp(poly, vertices, me::warp_kind::Taper, axis, amount / 100.0);
                else
                    me::warp(poly, vertices, aTool == "bend" ? me::warp_kind::Bend : me::warp_kind::Twist, axis, to_rad(amount), (axis + 2u) % 3u);
            }
            else if (aTool == "displace")
                me::displace(poly, vertices, panel.displaceAmount->value(), panel.displaceFrequency->value(), static_cast<std::uint32_t>(panel.displaceSeed->value()));
            else if (aTool == "boolean" || aTool == "merge")
            {
                auto const other = panel.other_node();
                if (need(other.has_value(), "Choose the other node"))
                {
                    auto const otherWorld = world_of(*other);
                    auto const otherMesh = me::from_scene(*iModel, iModel->node(*other).mesh());
                    auto const toThis = scene_editing::inverse(m.world());
                    if (otherWorld && toThis)
                    {
                        auto const transformation = *toThis * *otherWorld;
                        if (aTool == "merge")
                            me::append_mesh(poly, otherMesh, transformation);
                        else
                            poly = me::boolean(poly, otherMesh, static_cast<me::boolean_operation>(modeling_panel::row_of(*panel.booleanOperation)), transformation);
                        if (panel.removeOther->is_checked())
                        {
                            // (the other node removed: the nodes after it renumbered, so the state made again for this one's new number)
                            auto const node = m.node();
                            auto const meshIndex = m.mesh_index();
                            auto const world = m.world();
                            auto result = poly;
                            iModel->remove_node(*other);
                            structural = true;
                            auto const renumbered = node > *other ? node - 1u : node;
                            iModelingState.emplace(*iModel, renumbered, meshIndex, world);
                            iModelingState->mesh() = std::move(result);
                            iSelection = renumbered;
                            iSelected = { renumbered };
                        }
                    }
                }
            }
            else if (aTool == "separate" || aTool == "separate_parts")
            {
                std::vector<std::vector<bool>> parts;
                if (aTool == "separate")
                {
                    if (need(anyFaces, "Separate: select faces"))
                        parts.push_back(faces);
                }
                else
                {
                    parts = me::connected_parts(poly);
                    if (!parts.empty())
                        parts.erase(parts.begin());
                }
                if (!parts.empty())
                {
                    std::vector<bool> taken(poly.faces.size(), false);
                    auto const trs = scene_editing::node_trs(iModel->node(m.node()));
                    auto const parent = parent_of(m.node());
                    auto const baseName = iModel->node(m.node()).name().has_value() ? iModel->node(m.node()).name().value().to_std_string() : std::string{ "part" };
                    for (auto const& part : parts)
                    {
                        auto const newMesh = me::add_to_scene(me::extract_faces(poly, part), *iModel, unique_name(baseName + " part"));
                        auto const n = iModel->add_node(unique_name(baseName + " part"), trs, parent ? *parent : scene_graph::invalid_index, newMesh);
                        if (!parent)
                            attach_root(n);
                        for (std::size_t f = 0u; f < part.size(); ++f)
                            taken[f] = taken[f] || part[f];
                    }
                    me::delete_faces(poly, taken);
                    structural = true;
                }
            }
            else if (aTool == "remesh")
                poly = me::voxel_remesh(poly, panel.remeshCell->value(), static_cast<std::uint32_t>(panel.remeshSmoothing->value()));
            else if (aTool == "simplify")
                me::simplify(poly, static_cast<std::size_t>(poly.faces.size() * panel.simplifyPercent->value() / 100.0));
            else if (aTool == "mirror")
                me::mirror(poly, facesOrAll, axis_of(*panel.mirrorAxis), 0.0, true, panel.mirrorWeld->is_checked());
            else if (aTool == "plane_cut")
            {
                vec3 normal{};
                normal[axis_of(*panel.planeCutAxis)] = 1.0;
                me::plane_cut(poly, me::plane3{ center(), normal }, static_cast<me::plane_cut_keep>(modeling_panel::row_of(*panel.planeCutKeep)), panel.planeCutFill->is_checked());
            }
            else if (aTool == "project_uv")
            {
                auto const scale = panel.uvScale->value();
                me::project_uvs(poly, static_cast<me::uv_projection>(modeling_panel::row_of(*panel.uvProjection)), axis_of(*panel.uvAxis), vec2{ scale, scale }, vec2{}, facesOrAll);
            }
            else if (aTool == "unwrap")
                status_bar().set_message(string{ std::to_string(me::unwrap_uvs(poly, to_rad(panel.unwrapAngle->value()), true, 0.01, facesOrAll)) + " charts" });
            else if (aTool == "normals")
                me::recompute_normals(poly, to_rad(panel.normalsAngle->value()), facesOrAll);
            else if (aTool == "hard_by_angle")
                me::hard_edges_by_angle(poly, to_rad(panel.normalsAngle->value()));
            else if (aTool == "tangents")
                me::recompute_tangents(poly);
        }
        catch (std::exception const& e)
        {
            status_bar().set_message(string{ aTool + ": " + e.what() });
        }
        m.store(*iModel);
        if (newSelection)
            m.select_faces(*newSelection);
        end_change(structural);
        modeling_geometry_changed();
        if (structural)
            update_modeling_nodes();
    }
}
