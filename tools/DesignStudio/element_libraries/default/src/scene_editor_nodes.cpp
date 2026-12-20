// scene_editor_nodes.cpp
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

// (scene_editor: the scene's nodes and assets added, copied and removed, and the hierarchy)
namespace neogfx::DesignStudio
{
    // ---- assets (see asset_toolbox): each a change ----
    scene_graph::index scene_editor::new_material()
    {
        begin_change();
        auto const material = iModel->add_material(color::White, false, unique_asset_name(asset_kind::Material, "material"));
        end_change(false);
        update_material_slots();
        return material;
    }

    void scene_editor::rename_asset(asset_ref const& aAsset, std::string const& aName)
    {
        if (aAsset.inProject || aName.empty())
            return;
        begin_change();
        switch (aAsset.kind)
        {
        case asset_kind::Material:
            iModel->material(aAsset.index).set_name(aName);
            break;
        case asset_kind::Mesh:
            iModel->mesh(aAsset.index).set_name(aName);
            break;
        case asset_kind::Texture:
            iModel->texture(aAsset.index).set_name(aName);
            break;
        }
        end_change(false);
        update_material_slots();
    }

    void scene_editor::duplicate_asset(asset_ref const& aAsset)
    {
        if (aAsset.inProject)
            return;
        begin_change();
        auto const copy_name = [&](auto const& aName)
        {
            return unique_asset_name(aAsset.kind, (aName ? aName->to_std_string() : std::string{ "asset" }) + " copy");
        };
        switch (aAsset.kind)
        {
        case asset_kind::Material:
            {
                auto copy = iModel->material(aAsset.index);
                copy.set_name(copy_name(copy.name()));
                iModel->add(copy);
            }
            break;
        case asset_kind::Mesh:
            {
                auto copy = iModel->mesh(aAsset.index);
                copy.set_name(copy_name(copy.name()));
                iModel->add(copy);
            }
            break;
        case asset_kind::Texture:
            {
                auto copy = iModel->texture(aAsset.index);
                copy.set_name(copy_name(copy.name()));
                iModel->add(copy);
            }
            break;
        }
        end_change(false);
        update_material_slots();
    }

    // (only if nothing uses it (else why not))
    bool scene_editor::delete_asset(asset_ref const& aAsset, std::string& aWhy)
    {
        if (aAsset.inProject)
            return false;
        auto const name_of = [](auto const& aThing, std::string const& aKind, std::size_t aIndex)
        {
            return aThing.name() ? aThing.name()->to_std_string() : aKind + " " + std::to_string(aIndex);
        };
        switch (aAsset.kind)
        {
        case asset_kind::Material:
            for (scene_graph::index m = 0u; m < iModel->mesh_count(); ++m)
                for (std::uint32_t p = 0u; p < iModel->mesh(m).primitive_count(); ++p)
                    if (iModel->mesh(m).primitive(p).material() == aAsset.index)
                        return aWhy = "it is used by the mesh " + name_of(iModel->mesh(m), "mesh", m), false;
            break;
        case asset_kind::Mesh:
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (iModel->node(n).has_mesh() && iModel->node(n).mesh() == aAsset.index)
                    return aWhy = "it is used by the node " + name_of(iModel->node(n), "node", n), false;
            break;
        case asset_kind::Texture:
            for (scene_graph::index m = 0u; m < iModel->material_count(); ++m)
            {
                auto const& material = iModel->material(m);
                for (auto const* reference : { static_cast<scene_graph::i_texture_reference const*>(&material.pbr_metallic_roughness().base_color_texture()),
                    static_cast<scene_graph::i_texture_reference const*>(&material.pbr_metallic_roughness().metallic_roughness_texture()) })
                    if (reference->has_texture() && reference->texture() == aAsset.index)
                        return aWhy = "it is used by the material " + name_of(material, "material", m), false;
                if ((material.normal_texture().has_texture() && material.normal_texture().texture() == aAsset.index) ||
                    (material.occlusion_texture().has_texture() && material.occlusion_texture().texture() == aAsset.index) ||
                    (material.emissive_texture().has_texture() && material.emissive_texture().texture() == aAsset.index))
                    return aWhy = "it is used by the material " + name_of(material, "material", m), false;
            }
            break;
        }
        iModeling.set_checked(false);
        begin_change();
        if (aAsset.kind == asset_kind::Material)
            iModel->remove_material(aAsset.index);
        else if (aAsset.kind == asset_kind::Mesh)
            iModel->remove_mesh(aAsset.index);
        else
            iModel->remove_texture(aAsset.index);
        end_change(true);
        iViewport.rebuild();
        update_material_slots();
        return true;
    }

    std::string scene_editor::unique_asset_name(asset_kind aKind, std::string const& aBase) const
    {
        auto const taken = [&](std::string const& aName)
        {
            auto const count = aKind == asset_kind::Material ? iModel->material_count() : aKind == asset_kind::Mesh ? iModel->mesh_count() : iModel->texture_count();
            for (scene_graph::index i = 0u; i < count; ++i)
            {
                auto const& name = aKind == asset_kind::Material ? iModel->material(i).name() : aKind == asset_kind::Mesh ? iModel->mesh(i).name() : iModel->texture(i).name();
                if (name && name->to_std_string() == aName)
                    return true;
            }
            return false;
        };
        if (!taken(aBase))
            return aBase;
        for (std::size_t n = 2u;; ++n)
            if (!taken(aBase + " " + std::to_string(n)))
                return aBase + " " + std::to_string(n);
    }

    // (where a drop puts something: on a surface, else on the ground)
    vec3 scene_editor::drop_position(point const& aPosition) const
    {
        if (auto const surface = pick_surface(aPosition, {}))
            return surface->first;
        if (auto const ray = iViewport.ray(aPosition))
            if (std::abs(ray->second.y) > 1e-9)
            {
                auto const t = -ray->first.y / ray->second.y;
                if (t > 0.0 && t < 10000.0)
                    return ray->first + ray->second * t;
            }
        return new_node_position();
    }

    bool scene_editor::can_drop_asset(asset_ref const& aAsset, point const& aPosition) const
    {
        if (aAsset.kind == asset_kind::Mesh)
            return true;
        return pick_element(aPosition).has_value() || (iModelingState && iModelingState->any_face_selected());
    }

    // A dropped asset: a mesh a new node (a project's model file referred to: see add_models) where it was dropped; a material 
    // given to the element dropped on (modeling, with faces selected: to them); a texture made the base colour of that element's
    // material. A project's file is brought into the scene first (a material's file's material and its textures; an image file 
    // embedded).
    void scene_editor::drop_asset(asset_ref const& aAsset, point const& aPosition)
    {
        auto const target = pick_element(aPosition);
        auto const revision = iModel->revision();
        begin_change();
        bool structural = false;
        try
        {
            if (aAsset.kind == asset_kind::Mesh)
            {
                auto const at = drop_position(aPosition);
                node_index n;
                if (aAsset.inProject)
                {
                    std::filesystem::path const file{ aAsset.path };
                    std::error_code ec;
                    auto const relative = std::filesystem::relative(file, folder(), ec);
                    auto const uri = (ec || relative.empty() ? file : relative).generic_string();
                    n = iModel->add_node(unique_name(file.stem().string()), at, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, new_node_parent());
                    iModel->node(n).set_extensions(scene_template_detail::components("\"model\":{\"uri\":" + game::to_json_string(uri) + "}"));
                    iModel->node(n).set_extensions(string{ game::with_scene_component(iModel->node(n).extensions().to_std_string(), "collider", true) });
                }
                else
                {
                    auto const& mesh = iModel->mesh(aAsset.index);
                    n = iModel->add_node(unique_name(mesh.name() ? mesh.name()->to_std_string() : std::string{ "mesh" }), at, vec4{ 0.0, 0.0, 0.0, 1.0 }, 
                        vec3{ 1.0, 1.0, 1.0 }, new_node_parent(), aAsset.index);
                    // (its base on the surface)
                    if (auto const bounds = scene_editing::mesh_bounds(*iModel, aAsset.index))
                    {
                        auto trs = scene_editing::node_trs(iModel->node(n));
                        trs.translation.y -= bounds->first.y;
                        iModel->node(n).set_trs(trs);
                    }
                }
                attach_root(n);
                end_nodes_added(revision, { n });
                select(n);
                return;
            }
            scene_graph::index index = aAsset.index;
            if (aAsset.inProject)
            {
                if (aAsset.kind == asset_kind::Material)
                {
                    neogfx::file::gltf file{ aAsset.path };
                    auto const before = iModel->material_count();
                    iModel->append(scene_graph::scene_graph_model{ file.model() });
                    if (iModel->material_count() == before)
                        throw std::runtime_error{ "the file has no material" };
                    index = before;
                }
                else
                {
                    std::ifstream input{ aAsset.path, std::ios::binary };
                    std::vector<char> data{ std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{} };
                    auto const extension = std::filesystem::path{ aAsset.path }.extension().string();
                    auto const mime = extension == ".jpg" || extension == ".jpeg" || extension == ".JPG" ? "image/jpeg" : "image/png";
                    auto const image = iModel->add_image(data.data(), data.size(), mime, std::filesystem::path{ aAsset.path }.stem().string());
                    index = iModel->add_texture(image, {}, std::filesystem::path{ aAsset.path }.stem().string());
                }
                structural = true;
            }
            // (the faces being modelled, if some are selected and it is a material)
            if (aAsset.kind == asset_kind::Material && iModelingState && iModelingState->any_face_selected())
            {
                auto& m = *iModelingState;
                auto& poly = m.mesh();
                std::optional<std::uint32_t> element;
                for (std::uint32_t e = 0u; e < poly.elements.size(); ++e)
                    if (poly.elements[e].material == index)
                        element = e;
                if (!element)
                {
                    element = static_cast<std::uint32_t>(poly.elements.size());
                    poly.elements.push_back(me::element_info{ index });
                }
                me::assign_element(poly, m.selected_faces(), *element);
                me::regroup_coplanar(poly, m.selected_faces());
                m.store(*iModel);
                end_change(true);
                modeling_geometry_changed();
                update_material_slots();
                return;
            }
            if (!target)
            {
                end_change(structural);
                return;
            }
            auto& mesh = iModel->mesh(iModel->node(target->first).mesh());
            if (target->second >= mesh.primitives().size())
            {
                end_change(structural);
                return;
            }
            auto& primitive = mesh.primitives()[target->second];
            if (aAsset.kind == asset_kind::Material)
                primitive.set_material(index);
            else
            {
                if (!primitive.has_material())
                    primitive.set_material(iModel->add_material(color::White));
                iModel->material(primitive.material()).pbr_metallic_roughness().base_color_texture().set_texture(index);
            }
            iModel->touch();
            end_change(true);
            iViewport.rebuild();
            select(target->first);
            update_material_slots();
        }
        catch (std::exception const& e)
        {
            end_change(structural);
            status_bar().set_message(string{ std::string{ "Drop: " } + e.what() });
        }
    }

    scene_editor::node_index scene_editor::add_marker(std::string const& aName, std::string const& aComponents)
    {
        begin_change();
        auto const n = iModel->add_node(unique_name(aName), new_node_position(), vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, new_node_parent());
        if (!aComponents.empty())
            iModel->node(n).set_extensions(scene_template_detail::components(aComponents));
        attach_root(n);
        end_change(true);
        select(n);
        return n;
    }

    // nodes referring to models (.gltf or .glb files: see game::model_component), chosen in a dialog, side by side at the 
    // focus of the view, made the selection
    void scene_editor::add_models()
    {
        auto const folder = std::filesystem::path{ iPath }.parent_path();
        auto const files = open_file_dialog(*this, file_dialog_spec{ "Add Model", folder.string() + "/", { "*.gltf", "*.glb" }, "Models (glTF)" }, true);
        if (!files || files->empty())
            return;
        // (the models read (see update_display), then the view built)
        opening_progress progress{ progress_parent() };
        begin_change();
        auto at = new_node_position();
        std::vector<node_index> added;
        for (auto const& file : *files)
        {
            // (relative to the scene's file, if it can be)
            std::filesystem::path const path{ file };
            std::error_code ec;
            auto const relative = std::filesystem::relative(path, folder, ec);
            auto const uri = (ec || relative.empty() ? path : relative).generic_string();
            auto const n = iModel->add_node(unique_name(path.stem().string()), at, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, new_node_parent());
            iModel->node(n).set_extensions(scene_template_detail::components("\"model\":{\"uri\":" + game::to_json_string(uri) + "}"));
            attach_root(n);
            added.push_back(n);
            at.x += std::max(grid(), 1.0) * 4.0;
        }
        end_change(true);
        // (solid: by the model's own colliders, if it has them (read by end_change: see update_display), else (as a brush 
        // is) by its meshes, as boxes (see game_scene::level))
        for (auto const n : added)
            if (!model_has_colliders(n))
                iModel->node(n).set_extensions(string{ game::with_scene_component(iModel->node(n).extensions().to_std_string(), "collider", true) });
        select(added.back(), added, true);
        progress.build(iViewport, 0.3);
    }

    scene_editor::node_index scene_editor::add_light()
    {
        begin_change();
        scene_graph::light newLight{ scene_graph::light_type::Point, vec3{ 1.0, 0.9, 0.75 }, 40.0, 12.0 };
        auto const name = unique_name("light");
        newLight.set_name(name);
        auto const light = iModel->add(newLight);
        auto const at = new_node_position();
        auto const n = iModel->add_node(name, vec3{ at.x, at.y + 3.0, at.z }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, new_node_parent());
        iModel->node(n).set_light(light);
        attach_root(n);
        end_change(true);
        select(n);
        return n;
    }

    // (beside: the copies a grid square (or a metre) along x; else where the originals are)
    void scene_editor::duplicate(bool aBeside)
    {
        if (!iSelection)
            return;
        auto const revision = iModel->revision();
        begin_change();
        // (each of the selection's, the primary's copy the primary)
        std::optional<node_index> primary;
        std::vector<node_index> copies;
        for (auto n : selection_roots())
        {
            auto const parent = parent_of(n);
            auto const copy = copy_node(n, parent ? *parent : scene_graph::invalid_index);
            if (!parent)
                attach_root(copy);
            // (beside it)
            if (aBeside)
            {
                auto trs = scene_editing::node_trs(iModel->node(copy));
                trs.translation.x += std::max(grid(), 1.0);
                iModel->node(copy).set_trs(trs);
            }
            copies.push_back(copy);
            if (is_self_or_descendant(*iSelection, n))
                primary = copy;
        }
        end_nodes_added(revision, copies);
        select(primary, copies, true);
    }

    void scene_editor::remove_selection()
    {
        if (!iSelection)
            return;
        auto const revision = iModel->revision();
        // (all the nodes removed, as they are numbered now: see end_nodes_removed)
        auto remaining = selection_roots();
        std::vector<node_index> removedAll;
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            if (std::any_of(remaining.begin(), remaining.end(), [&](node_index aRoot) { return is_self_or_descendant(n, aRoot); }))
                removedAll.push_back(n);
        begin_change();
        // (one at a time: removing a node (and its descendants) renumbers the nodes after them)
        while (!remaining.empty())
        {
            auto const node = remaining.back();
            remaining.pop_back();
            std::vector<node_index> removed;
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (is_self_or_descendant(n, node))
                    removed.push_back(n);
            iModel->remove_node(node);
            for (auto& n : remaining)
                n -= static_cast<node_index>(std::count_if(removed.begin(), removed.end(), [&](node_index r) { return r < n; }));
        }
        iSelection = std::nullopt;
        iSelected.clear();
        end_nodes_removed(revision, removedAll);
        select(std::nullopt);
    }

    void scene_editor::init_hierarchy()
    {
        iHierarchy.set_minimum_size(size{ 128.0_dip, 0.0 });
        iHierarchyModel.set_column_name(0u, "Node"_t);
        iHierarchyModel.set_column_name(1u, string{});
        iHierarchyModel.set_column_name(2u, string{});
        iHierarchyPresentationModel.Hidden = [this](node_index aNode) { return hidden(aNode); };
        iHierarchyPresentationModel.Locked = [this](node_index aNode) { return locked(aNode); };
        iHierarchy.OnToggleClicked = [this](item_presentation_model_index const& aIndex)
        {
            toggle_flag(iHierarchyModel.item(iHierarchyPresentationModel.to_item_model_index(aIndex)), 
                aIndex.column() == 1u ? HiddenInEditor : LockedInEditor);
        };
        iHierarchyPresentationModel.set_item_model(iHierarchyModel);
        iHierarchyPresentationModel.set_column_read_only(0u);
        iHierarchy.set_presentation_model(iHierarchyPresentationModel);
        // (several: Ctrl+click)
        iHierarchy.selection_model().set_mode(item_selection_mode::ExtendedSelection);
        iSink += iHierarchy.selection_model().selection_changed([this](item_selection const&, item_selection const&)
        {
            if (iUpdatingHierarchy)
                return;
            auto const& selectionModel = iHierarchy.selection_model();
            std::vector<node_index> selected;
            for (std::uint32_t row = 0u; row < iHierarchyPresentationModel.rows(); ++row)
            {
                item_presentation_model_index const index{ row, 0u };
                if (selectionModel.is_selected(index))
                    selected.push_back(iHierarchyModel.item(iHierarchyPresentationModel.to_item_model_index(index)));
            }
            // (the primary: the current row (the one clicked), if selected)
            std::optional<node_index> primary;
            if (selectionModel.has_current_index() && selectionModel.is_selected(selectionModel.current_index()))
                primary = iHierarchyModel.item(iHierarchyPresentationModel.to_item_model_index(selectionModel.current_index()));
            select(primary, selected, false);
        });
    }

    // (a change that only added nodes (aRoots and their descendants, appended; aRevision: the model's before): as end_change, but
    // only they made in the view (unless it shows a copy of the model, with its models resolved: then all, see update_display) and 
    // added to the hierarchy, not all made again)
    void scene_editor::end_nodes_added(std::uint64_t aRevision, std::vector<node_index> const& aRoots)
    {
        if (!iDrag && !iStroke)
            iInChange = false;
        modified();
        update_display(true);
        if (iDisplay == iModel)
            iViewport.nodes_added(aRevision);
        for (auto root : aRoots)
            add_to_hierarchy(root);
        update_actions();
        iViewport.update();
    }

    // (a change that only removed nodes (aRemoved: as they were numbered, ascending; the others renumbered, in order; aRevision: 
    // the model's before): as end_change, but only their entities destroyed in the view (unless it shows a copy of the model, with
    // its models resolved: then all made again, see update_display) and their rows removed from the hierarchy (the others' 
    // renumbered), not all made again)
    void scene_editor::end_nodes_removed(std::uint64_t aRevision, std::vector<node_index> const& aRemoved)
    {
        if (!iDrag && !iStroke)
            iInChange = false;
        modified();
        update_display(true);
        if (iDisplay == iModel)
            iViewport.nodes_removed(aRevision, aRemoved);
        remove_from_hierarchy(aRemoved);
        update_actions();
        iViewport.update();
    }

    // structure
    std::optional<scene_editor::node_index> scene_editor::parent_of(node_index aNode) const
    {
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            for (auto child : iModel->node(n).children())
                if (child == aNode)
                    return n;
        return {};
    }

    bool scene_editor::is_self_or_descendant(node_index aNode, node_index aAncestor) const
    {
        for (std::optional<node_index> n = aNode; n; n = parent_of(*n))
            if (*n == aAncestor)
                return true;
        return false;
    }

    std::optional<mat44> scene_editor::world_of(node_index aNode) const
    {
        auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
        return aNode < world.size() ? world[aNode] : std::nullopt;
    }

    // new nodes go in the scene's (first) root node, if it has one with no mesh (a group, as made by New Scene), else at the root
    scene_editor::node_index scene_editor::new_node_parent() const
    {
        auto const& scene = iModel->scene(iModel->active_scene());
        if (scene.nodes().size() == 1u && scene.nodes()[0] < iModel->node_count() && !iModel->node(scene.nodes()[0]).has_mesh())
            return scene.nodes()[0];
        return scene_graph::invalid_index;
    }

    void scene_editor::attach_root(node_index aNode)
    {
        if (parent_of(aNode))
            return;
        auto& roots = iModel->scene(iModel->active_scene()).nodes();
        if (std::find(roots.begin(), roots.end(), aNode) == roots.end())
            roots.push_back(aNode);
        iModel->touch();
    }

    scene_editor::node_index scene_editor::copy_node(node_index aNode, node_index aParent)
    {
        // (n.b. the source is copied first: adding nodes may move them)
        auto const source = iModel->node(aNode);
        auto const copy = iModel->add_node(source.name().has_value() ? std::optional<std::string>{ unique_name(source.name().value().to_std_string()) } : std::nullopt,
            scene_editing::node_trs(source), aParent, source.has_mesh() ? source.mesh() : scene_graph::invalid_index);
        auto& target = iModel->node(copy);
        target.set_extensions(source.extensions());
        target.set_extras(source.extras());
        if (source.has_light())
            target.set_light(source.light());
        if (source.has_camera())
            target.set_camera(source.camera());
        std::vector<node_index> const children{ source.children().begin(), source.children().end() };
        for (auto child : children)
            copy_node(child, copy);
        return copy;
    }

    std::string scene_editor::unique_name(std::string const& aBase) const
    {
        auto taken = [&](std::string const& aName)
        {
            for (node_index n = 0u; n < iModel->node_count(); ++n)
                if (iModel->node(n).name().has_value() && iModel->node(n).name().value().to_std_string() == aName)
                    return true;
            return false;
        };
        // ("brush 3" -> "brush 4")
        auto stem = aBase;
        auto const space = stem.find_last_of(' ');
        if (space != std::string::npos && space + 1 < stem.size() && std::all_of(stem.begin() + space + 1, stem.end(), [](char c) { return c >= '0' && c <= '9'; }))
            stem = stem.substr(0, space);
        if (!taken(stem))
            return stem;
        for (int i = 2;; ++i)
            if (!taken(stem + " " + std::to_string(i)))
                return stem + " " + std::to_string(i);
    }

    // where to put a new node: where the view's centre meets the ground (y = 0), else in front of the camera; on the grid
    vec3 scene_editor::new_node_position() const
    {
        auto const extents = iViewport.client_rect().extents();
        auto const ray = iViewport.ray(point{ extents.cx / 2.0, extents.cy / 2.0 });
        vec3 at = iViewport.focus();
        if (ray && ray->second.y < -1e-3)
        {
            auto const t = -ray->first.y / ray->second.y;
            if (t > 0.0 && t < 500.0)
                at = ray->first + ray->second * t;
        }
        at.y = std::max(at.y, 0.0);
        return vec3{ scene_editing::snapped(at.x, grid()), scene_editing::snapped(at.y, grid()), scene_editing::snapped(at.z, grid()) };
    }

    // hierarchy
    void scene_editor::rebuild_hierarchy()
    {
        iUpdatingHierarchy = true;
        iHierarchyModel.clear();
        auto const sceneIndex = iModel->active_scene();
        if (sceneIndex != scene_graph::invalid_index)
        {
            std::function<void(i_item_model::const_iterator, node_index)> add = [&](i_item_model::const_iterator aParent, node_index aNode)
            {
                if (aNode >= iModel->node_count())
                    return;
                auto const& node = iModel->node(aNode);
                auto const name = string{ node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(aNode) };
                auto const item = iHierarchyModel.append_item(aParent, aNode, name);
                iHierarchyModel.insert_cell_data(item, 1u, string{});
                iHierarchyModel.insert_cell_data(item, 2u, string{});
                for (auto child : node.children())
                    add(item, child);
            };
            for (auto root : iModel->scene(sceneIndex).nodes())
            {
                if (root >= iModel->node_count())
                    continue;
                auto const& node = iModel->node(root);
                auto const name = string{ node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(root) };
                auto const item = iHierarchyModel.insert_item(iHierarchyModel.send(), root, name);
                iHierarchyModel.insert_cell_data(item, 1u, string{});
                iHierarchyModel.insert_cell_data(item, 2u, string{});
                for (auto child : node.children())
                    add(item, child);
            }
        }
        // (all expanded)
        for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
            iHierarchyPresentationModel.expand_to(item_model_index{ row });
        iUpdatingHierarchy = false;
        update_hierarchy_selection();
    }

    void scene_editor::update_hierarchy_names()
    {
        for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
        {
            auto const n = iHierarchyModel.item(item_model_index{ row });
            if (n < iModel->node_count() && iModel->node(n).name().has_value())
                iHierarchyModel.update_cell_data(item_model_index{ row }, string{ iModel->node(n).name().value().to_std_string() });
        }
    }

    void scene_editor::collapse_hierarchy()
    {
        // (from the last row up: collapsing a row moves the rows after it; the selection stays (shown again by Expand All))
        iUpdatingHierarchy = true;
        iHierarchy.selection_model().clear_current_index();
        iHierarchy.selection_model().clear_selection();
        for (auto row = iHierarchyPresentationModel.rows(); row-- > 0u;)
            iHierarchyPresentationModel.collapse(item_presentation_model_index{ row, 0u });
        iUpdatingHierarchy = false;
    }

    void scene_editor::expand_hierarchy()
    {
        for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
            iHierarchyPresentationModel.expand_to(item_model_index{ row });
        update_hierarchy_selection();
    }

    // (a node (and its descendants) added to the hierarchy: under its parent's row (its last child), else last; shown expanded)
    void scene_editor::add_to_hierarchy(node_index aNode)
    {
        if (aNode >= iModel->node_count())
            return;
        iUpdatingHierarchy = true;
        std::function<void(i_item_model::const_iterator, node_index)> add = [&](i_item_model::const_iterator aParent, node_index aChild)
        {
            if (aChild >= iModel->node_count())
                return;
            auto const& node = iModel->node(aChild);
            auto const name = string{ node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(aChild) };
            auto const item = iHierarchyModel.append_item(aParent, aChild, name);
            iHierarchyModel.insert_cell_data(item, 1u, string{});
                iHierarchyModel.insert_cell_data(item, 2u, string{});
            for (auto child : node.children())
                add(item, child);
        };
        auto const& node = iModel->node(aNode);
        auto const name = string{ node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(aNode) };
        std::optional<i_item_model::iterator> item;
        if (auto const parent = parent_of(aNode))
        {
            for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
                if (iHierarchyModel.item(item_model_index{ row }) == *parent)
                {
                    item = iHierarchyModel.append_item(iHierarchyModel.index_to_iterator(item_model_index{ row }), aNode, name);
                    break;
                }
        }
        else
            item = iHierarchyModel.insert_item(iHierarchyModel.send(), aNode, name);
        if (item)
        {
            iHierarchyModel.insert_cell_data(*item, 1u, string{});
            iHierarchyModel.insert_cell_data(*item, 2u, string{});
            for (auto child : node.children())
                add(*item, child);
            for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
                if (is_self_or_descendant(iHierarchyModel.item(item_model_index{ row }), aNode))
                    iHierarchyPresentationModel.expand_to(item_model_index{ row });
        }
        iUpdatingHierarchy = false;
        if (!item)
            rebuild_hierarchy();
    }

    // (removed nodes' rows removed from the hierarchy (aRemoved: as they were numbered, ascending), the others' renumbered)
    void scene_editor::remove_from_hierarchy(std::vector<node_index> const& aRemoved)
    {
        iUpdatingHierarchy = true;
        // (last first: a row's children (after it) removed before it)
        for (std::uint32_t row = iHierarchyModel.rows(); row-- > 0u;)
            if (std::binary_search(aRemoved.begin(), aRemoved.end(), iHierarchyModel.item(item_model_index{ row })))
                iHierarchyModel.erase(item_model_index{ row });
        for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
        {
            auto& node = iHierarchyModel.item(item_model_index{ row });
            auto const shift = static_cast<node_index>(std::lower_bound(aRemoved.begin(), aRemoved.end(), node) - aRemoved.begin());
            if (shift == 0u)
                continue;
            node -= shift;
            // (an unnamed node's row: named by its index (see rebuild_hierarchy))
            if (node < iModel->node_count() && !iModel->node(node).name().has_value())
                iHierarchyModel.update_cell_data(item_model_index{ row }, string{ "node " + std::to_string(node) });
        }
        iUpdatingHierarchy = false;
    }

    void scene_editor::update_hierarchy_selection()
    {
        iUpdatingHierarchy = true;
        // the selection's rows selected (highlighted), the primary's current (which scrolls it into view), as clicks on them make them
        iHierarchy.selection_model().clear_selection();
        // (shown first: expanding moves the rows after)
        for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
            if (selected(iHierarchyModel.item(item_model_index{ row })))
                iHierarchyPresentationModel.expand_to(item_model_index{ row });
        std::optional<item_presentation_model_index> current;
        for (std::uint32_t row = 0u; row < iHierarchyModel.rows(); ++row)
        {
            auto const n = iHierarchyModel.item(item_model_index{ row });
            if (!selected(n))
                continue;
            auto const index = iHierarchyPresentationModel.from_item_model_index(item_model_index{ row });
            iHierarchy.selection_model().select(index, item_selection_operation::Select);
            if (iSelection && n == *iSelection)
                current = index;
        }
        if (current)
            iHierarchy.selection_model().set_current_index(*current);
        else
            iHierarchy.selection_model().clear_current_index();
        iUpdatingHierarchy = false;
    }

    bool scene_editor::flag(node_index aNode, char const* aFlag) const
    {
        if (aNode >= iModel->node_count())
            return false;
        auto const extras = iModel->node(aNode).extras().to_std_string();
        return game::with_scene_component(extras, aFlag, false) != extras;
    }

    // whether a node is hidden or locked (its own flag, or an ancestor's): of the displayed scene (a model's nodes after the scene's)
    bool scene_editor::hidden(node_index aNode) const
    {
        return aNode < iHiddenNodes.size() && iHiddenNodes[aNode];
    }

    bool scene_editor::locked(node_index aNode) const
    {
        return aNode < iLockedNodes.size() && iLockedNodes[aNode];
    }

    // (the nodes flagged, or with a flagged ancestor)
    std::vector<bool> scene_editor::flagged(char const* aFlag) const
    {
        auto const& display = iDisplay ? *iDisplay : *iModel;
        std::vector<node_index> parents(display.node_count(), scene_graph::invalid_index);
        for (node_index n = 0u; n < display.node_count(); ++n)
            for (auto child : display.node(n).children())
                if (child < parents.size())
                    parents[child] = n;
        std::vector<std::optional<bool>> known(display.node_count());
        std::function<bool(node_index)> is_flagged = [&](node_index aNode) -> bool
        {
            if (known[aNode])
                return *known[aNode];
            // (n.b. a model's nodes (after the scene's) have no flags of their own)
            known[aNode] = (aNode < iModel->node_count() && aNode < iDisplayFirst && flag(aNode, aFlag)) || 
                (parents[aNode] != scene_graph::invalid_index && is_flagged(parents[aNode]));
            return *known[aNode];
        };
        std::vector<bool> result(display.node_count(), false);
        for (node_index n = 0u; n < display.node_count(); ++n)
            result[n] = is_flagged(n);
        return result;
    }

    void scene_editor::update_hidden()
    {
        auto hiddenNodes = flagged(HiddenInEditor);
        auto lockedNodes = flagged(LockedInEditor);
        if (hiddenNodes != iHiddenNodes || lockedNodes != iLockedNodes)
        {
            iHiddenNodes = std::move(hiddenNodes);
            iLockedNodes = std::move(lockedNodes);
            iViewport.set_hidden_nodes(iHiddenNodes);
            iHierarchy.update();
            iViewport.update();
        }
    }

    // (a toggle clicked: the node (the selection, if it is in it) and its descendants flagged, or not if it is: undoably)
    void scene_editor::toggle_flag(node_index aNode, char const* aFlag)
    {
        if (aNode >= iModel->node_count())
            return;
        bool const set = !(aFlag == HiddenInEditor ? hidden(aNode) : locked(aNode));
        std::vector<node_index> targets = selected(aNode) ? iSelected : std::vector<node_index>{ aNode };
        begin_change();
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            if (std::any_of(targets.begin(), targets.end(), [&](node_index aTarget) { return is_self_or_descendant(n, aTarget); }))
                iModel->node(n).set_extras(string{ game::with_scene_component(iModel->node(n).extras().to_std_string(), aFlag, set) });
        end_change(false);
        update_hidden();
        update_actions();
        iViewport.update();
    }
}
