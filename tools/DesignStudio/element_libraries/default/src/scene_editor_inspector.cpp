// scene_editor_inspector.cpp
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

// (scene_editor: the inspector, with the materials and meshes of what is selected)
namespace neogfx::DesignStudio
{
    void scene_editor::init_inspector()
    {
        // (in its pane beside the view; not in the IDE's Scene tab, where it scrolls: a fixed minimum size there (its height 
        // too) would squeeze it to the tab's height, cutting it off, rather than it being as tall as it needs to be)
        if (!scene_editor_ide())
            iInspector.set_minimum_size(size{ 200.0_dip, 0.0 });
        iName.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
        for (auto* boxes : { &iTranslation, &iRotation, &iScale })
            for (auto& box : *boxes)
            {
                box.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
                box.set_minimum(-1e6);
                box.set_maximum(1e6);
                box.set_step(boxes == &iRotation ? 5.0 : 0.1);
            }
        for (auto& box : iScale)
            box.set_minimum(0.001);
        // (all the same width, whatever their ranges and steps)
        for (auto* boxes : { &iTranslation, &iRotation, &iScale })
            for (auto& box : *boxes)
                box.set_text_box_size_hint(size_hint{ string{ "-000.000" } }); // (narrower than they might hold: room for the inspector's scrollbar)
        // a vertical axis colour bar to the left of each box's text box: x red, y green and z blue
        {
            color const x{ 230, 64, 64 };
            color const y{ 96, 196, 64 };
            color const z{ 64, 128, 240 };
            auto add_axis_bar = [](inspector_spin_box& aBox, color const& aColor)
            {
                auto bar = make_ref<widget<>>();
                bar->set_background_color(aColor);
                bar->set_size_policy(size_constraint::Minimum, size_constraint::Expanding);
                bar->set_minimum_size(size{ 2.0_dip, 0.0 });
                bar->set_maximum_width(2.0_dip);
                bar->set_ignore_mouse_events(true);
                aBox.text_box().parent_layout().add_at(0, bar);
            };
            for (auto* boxes : { &iTranslation, &iRotation, &iScale })
            {
                add_axis_bar((*boxes)[0], x);
                add_axis_bar((*boxes)[1], y);
                add_axis_bar((*boxes)[2], z);
            }
        }
        iLightIntensity.set_minimum(0.0);
        iLightIntensity.set_maximum(1e6);
        iLightIntensity.set_step(1.0);
        // (the material inspector (its node in the inspector tree): the selection's material's (glTF's PBR) factors; changing one changes the 
        // material (so every mesh that uses it), undoably)
        iMaterialGrid.set_spacing(size{ 8.0_dip, 4.0_dip });
        // (the controls (the second column) take the column's full width)
        iMaterialGrid.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
        for (i_widget* control : std::initializer_list<i_widget*>{ &iBaseColor, &iMetallic, &iRoughness, &iEmissive, &iDoubleSided })
            control->set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
        // (clicking them leaves the focus with the editor (as its inspector's buttons): see set_buttons_no_focus)
        iBaseColor.set_focus_policy(focus_policy::NoFocus);
        iEmissive.set_focus_policy(focus_policy::NoFocus);
        iDoubleSided.set_focus_policy(focus_policy::NoFocus);
        for (auto* box : { &iMetallic, &iRoughness })
        {
            box->set_minimum(0.0);
            box->set_maximum(1.0);
            box->set_step(0.05);
        }
        // (aField: which of the material's factors: changes to the same one, one after another (e.g. as a colour dialog's 
        // selection changes), are one change (to undo))
        auto const edit_material = [this](int aField, auto aEdit)
        {
            if (iUpdatingInspector)
                return;
            // (all elements': every one of their materials)
            auto const materials = selected_materials();
            if (materials.empty())
                return;
            auto const material = materials[0];
            int const field = iAllSlots ? aField + 100 : aField;
            bool const continuing = iLastMaterialEdit == std::make_pair(material, field) && iChanges == iLastMaterialEditChange && 
                iUndo_.size() == iLastMaterialEditUndo && !iUndo_.empty() && iRedo_.empty();
            if (!continuing)
                begin_change();
            for (auto m : materials)
                aEdit(iModel->material(m));
            if (!iDrag && !iStroke)
                iInChange = false;
            iLastMaterialEdit = std::make_pair(material, field);
            iLastMaterialEditUndo = iUndo_.size();
            iLastMaterialEditChange = iChanges;
            for (auto m : materials)
                material_changed(m);
        };
        iSink += iBaseColor.ColorChanged([this, edit_material]()
        {
            edit_material(0, [this](scene_graph::material& aMaterial)
            {
                // (glTF's colour factors are linear; its alpha: blended if less than 1 (unless masked))
                auto const color = iBaseColor.color();
                auto const linear = color.to_linear();
                aMaterial.pbr_metallic_roughness().set_base_color_factor(
                    vec4{ linear.red<scalar>(), linear.green<scalar>(), linear.blue<scalar>(), color.alpha<scalar>() });
                if (aMaterial.alpha_mode() != scene_graph::alpha_mode::Mask)
                    aMaterial.set_alpha_mode(color.alpha() != 0xFF ? scene_graph::alpha_mode::Blend : scene_graph::alpha_mode::Opaque);
            });
        });
        iSink += iMetallic.ValueChanged([this, edit_material]()
        {
            edit_material(1, [this](scene_graph::material& aMaterial) { aMaterial.pbr_metallic_roughness().set_metallic_factor(iMetallic.value()); });
        });
        iSink += iRoughness.ValueChanged([this, edit_material]()
        {
            edit_material(2, [this](scene_graph::material& aMaterial) { aMaterial.pbr_metallic_roughness().set_roughness_factor(iRoughness.value()); });
        });
        iSink += iEmissive.ColorChanged([this, edit_material]()
        {
            edit_material(3, [this](scene_graph::material& aMaterial)
            {
                auto const linear = iEmissive.color().to_linear();
                aMaterial.set_emissive_factor(vec3{ linear.red<scalar>(), linear.green<scalar>(), linear.blue<scalar>() });
            });
        });
        // (n.b. a check box's Toggled comes later (queued), so also once iUpdatingInspector is over: ignored if it only shows what is so)
        iSink += iDoubleSided.Toggled([this, edit_material]()
        {
            auto const material = selected_material();
            if (material && iModel->material(*material).double_sided() == iDoubleSided.is_checked())
                return;
            edit_material(4, [this](scene_graph::material& aMaterial) { aMaterial.set_double_sided(iDoubleSided.is_checked()); });
        });
        iMakeUnique.set_focus_policy(focus_policy::NoFocus);
        iMakeUniqueMesh.set_focus_policy(focus_policy::NoFocus);
        iMakeUniqueMesh.set_checked(true);
        iMakeUniqueRow.add_spacer();
        iSink += iMakeUnique.Clicked([this]() { make_materials_unique(); });
        iMakeMeshUnique.set_focus_policy(focus_policy::NoFocus);
        iMakeVerticesUnique.set_focus_policy(focus_policy::NoFocus);
        iMakeVerticesUnique.set_checked(true);
        iSink += iMakeVerticesUnique.Toggled([this]() { update_make_unique(); });
        iMakeMeshUniqueRow.add_spacer();
        iSink += iMakeMeshUnique.Clicked([this]() { make_mesh_unique(); });
        iSink += iMakeUniqueMesh.Toggled([this]() { update_make_unique(); });
        iComponents.set_size_policy(size_constraint::Expanding);
        iComponents.set_minimum_size(size{ 0.0, 120.0_dip });
        iSink += iName.TextChanged([this]()
        {
            if (iUpdatingInspector || !iSelection)
                return;
            begin_change();
            iModel->node(*iSelection).set_name(iName.text().to_std_string());
            end_change(false);
            update_hierarchy_names();
        });
        // (aMoved: its position changed)
        auto transform_changed = [this](bool aMoved)
        {
            if (iUpdatingInspector || !iSelection)
                return;
            begin_change();
            auto const before = scene_editing::node_trs(iModel->node(*iSelection));
            vec3 const eulerBefore = scene_editing::to_euler(before.rotation);
            scene_graph::i_node::trs_transform trs;
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                trs.translation[a] = iTranslation[a].value();
                trs.scale[a] = iScale[a].value();
            }
            vec3 const euler{ to_rad(iRotation[0].value()), to_rad(iRotation[1].value()), to_rad(iRotation[2].value()) };
            trs.rotation = scene_editing::from_euler(euler);
            // (a directional light (e.g. the sun) moved on its own is turned to keep shining at the same place)
            if (aMoved && selection_roots().size() == 1u && aim_light(*iSelection, trs))
            {
                auto const turned = scene_editing::to_euler(trs.rotation);
                for (std::uint32_t a = 0u; a < 3u; ++a)
                    iRotation[a].set_value(to_deg(a == 0u ? turned.x : a == 1u ? turned.y : turned.z), false);
            }
            iModel->node(*iSelection).set_trs(trs);
            // the rest of the selection: the same change (moved, turned (about their own origins) and scaled by as much)
            for (auto n : selection_roots())
            {
                if (n == *iSelection)
                    continue;
                auto other = scene_editing::node_trs(iModel->node(n));
                other.translation = other.translation + (trs.translation - before.translation);
                other.rotation = scene_editing::from_euler(scene_editing::to_euler(other.rotation) + (euler - eulerBefore));
                for (std::uint32_t a = 0u; a < 3u; ++a)
                    if (trs.scale[a] != before.scale[a])
                        other.scale[a] = std::abs(before.scale[a]) > 1e-9 ? other.scale[a] * trs.scale[a] / before.scale[a] : trs.scale[a];
                iModel->node(n).set_trs(other);
            }
            end_change(false);
        };
        // (a locked box's step: the other locked boxes of its row stepped as much)
        auto box_changed = [this, transform_changed](std::array<inspector_spin_box, 3>& aRow, std::uint32_t aAxis)
        {
            if (iUpdatingInspector || !iSelection)
                return;
            auto const row = &aRow == &iTranslation ? 0u : &aRow == &iRotation ? 1u : 2u;
            auto const step = aRow[aAxis].value() - iShownTransform[row][aAxis];
            if (aRow[aAxis].wheel_locked() && aRow[aAxis].stepping() && step != 0.0)
                for (std::uint32_t a = 0u; a < 3u; ++a)
                    if (a != aAxis && aRow[a].wheel_locked())
                        aRow[a].set_value(aRow[a].value() + step, false);
            transform_changed(row == 0u);
            remember_transform_boxes();
        };
        for (auto* boxes : { &iTranslation, &iRotation, &iScale })
            for (std::uint32_t a = 0u; a < 3u; ++a)
                iSink += (*boxes)[a].ValueChanged([box_changed, boxes, a]() { box_changed(*boxes, a); });
        iSink += iLightIntensity.ValueChanged([this]()
        {
            if (iUpdatingInspector || !iSelection || !iModel->node(*iSelection).has_light())
                return;
            begin_change();
            iModel->light(iModel->node(*iSelection).light()).set_intensity(iLightIntensity.value());
            end_change(false);
        });
        // (the selection's "collider" game components: see game_scene::level)
        iSink += iColliderMesh.Toggled([this]()
        {
            if (iUpdatingInspector || !iSelection || iSelected.empty())
                return;
            bool const collider = iColliderMesh.is_checked();
            if (game::find_scene_component(iModel->node(*iSelection), "collider").has_value() == collider)
                return;
            begin_change();
            for (auto const n : iSelected)
                iModel->node(n).set_extensions(string{ game::with_scene_component(iModel->node(n).extensions().to_std_string(), "collider", collider) });
            end_change(false);
            update_inspector();
            update_selection_info();
        });
        // (the selection's models' own colliders: see game::model_component)
        iSink += iColliderModel.Toggled([this]()
        {
            if (iUpdatingInspector || !iSelection || iSelected.empty())
                return;
            bool const colliders = iColliderModel.is_checked();
            auto const shown = game::find_scene_component(iModel->node(*iSelection), game::model_component);
            if ((shown && model_has_colliders(*iSelection) && shown->boolean("colliders", true)) == colliders)
                return;
            begin_change();
            for (auto const n : iSelected)
            {
                auto const reference = game::find_scene_component(iModel->node(n), game::model_component);
                if (!reference || !model_has_colliders(n))
                    continue;
                auto const properties = "{\"uri\":" + game::to_json_string(reference->text("uri")) + (colliders ? "" : ",\"colliders\":false") + "}";
                auto extensions = game::with_scene_component(iModel->node(n).extensions().to_std_string(), game::model_component, false);
                iModel->node(n).set_extensions(string{ game::with_scene_component(extensions, game::model_component, true, properties) });
            }
            // (structural: the models are read again, with or without their colliders)
            end_change(true);
            update_inspector();
        });
        iSink += iApplyComponents.Clicked([this]() { apply_components(); });
    }

    // does a node refer to a model with colliders of its own (as last read: see update_display)?
    bool scene_editor::model_has_colliders(node_index aNode) const
    {
        return std::find(iModelsWithColliders.begin(), iModelsWithColliders.end(), aNode) != iModelsWithColliders.end();
    }

    // the meshes the models referred to are shown with (see update_display): each's referring node, world transformation 
    // and (local) bounds
    void scene_editor::for_each_model_mesh(std::function<void(node_index, mat44 const&, std::pair<vec3, vec3> const&)> const& aFunction) const
    {
        if (!iDisplay || iDisplay == iModel || iDisplayOwners.empty())
            return;
        auto const world = scene_graph::world_transformations(*iDisplay, iDisplay->active_scene());
        for (std::size_t i = 0u; i < iDisplayOwners.size(); ++i)
        {
            auto const n = static_cast<node_index>(iDisplayFirst + i);
            if (n >= world.size() || !world[n] || !iDisplay->node(n).has_mesh())
                continue;
            if (auto const bounds = scene_editing::mesh_bounds(*iDisplay, iDisplay->node(n).mesh()))
                aFunction(iDisplayOwners[i], *world[n], *bounds);
        }
    }

    // inspector
    void scene_editor::update_inspector()
    {
        iUpdatingInspector = true;
        bool const selected = iSelection.has_value();
        iName.enable(selected);
        for (auto* boxes : { &iTranslation, &iRotation, &iScale })
            for (auto& box : *boxes)
                box.enable(selected);
        iComponents.enable(selected);
        iApplyComponents.enable(selected);
        iColliderMesh.enable(selected);
        if (selected)
        {
            auto const& node = iModel->node(*iSelection);
            iName.set_text(string{ node.name().has_value() ? node.name().value().to_std_string() : std::string{} });
            auto const trs = scene_editing::node_trs(node);
            auto const euler = scene_editing::to_euler(trs.rotation);
            for (std::uint32_t a = 0u; a < 3u; ++a)
            {
                iTranslation[a].set_value(trs.translation[a], false);
                iScale[a].set_value(trs.scale[a], false);
            }
            iRotation[0].set_value(to_deg(euler.x), false);
            iRotation[1].set_value(to_deg(euler.y), false);
            iRotation[2].set_value(to_deg(euler.z), false);
            remember_transform_boxes();
            bool const light = node.has_light() && node.light() < iModel->light_count();
            iLightIntensity.enable(light);
            iLightIntensity.set_value(light ? iModel->light(node.light()).intensity() : 0.0, false);
            iComponents.set_text(string{ pretty_json(node.extensions().to_std_string()) });
            iColliderMesh.set_checked(game::find_scene_component(node, "collider").has_value());
            // (a model's own colliders: only if it has some)
            auto const reference = game::find_scene_component(node, game::model_component);
            bool const modelColliders = reference && model_has_colliders(*iSelection);
            iColliderModel.enable(modelColliders);
            iColliderModel.set_checked(modelColliders && reference->boolean("colliders", true));
        }
        else
        {
            iName.set_text(string{});
            for (auto* boxes : { &iTranslation, &iRotation, &iScale })
                for (auto& box : *boxes)
                    box.text_box().set_text(string{});
            iLightIntensity.enable(false);
            iComponents.set_text(string{});
            iColliderMesh.set_checked(false);
            iColliderModel.enable(false);
            iColliderModel.set_checked(false);
        }
        update_material_inspector();
        update_actions();
        iUpdatingInspector = false;
        update_toolbox();
    }

    // the selection's mesh, if it has one
    std::optional<scene_graph::index> scene_editor::selected_mesh() const
    {
        if (!iSelection || *iSelection >= iModel->node_count())
            return {};
        auto const& node = iModel->node(*iSelection);
        if (!node.has_mesh() || node.mesh() >= iModel->mesh_count())
            return {};
        return node.mesh();
    }

    // the selection's materials: its mesh's current element's (see iSlot), if it has one, or (all elements: see iAllSlots) all its 
    // elements' (each once)
    std::vector<scene_graph::index> scene_editor::selected_materials() const
    {
        std::vector<scene_graph::index> result;
        auto const mesh = selected_mesh();
        if (!mesh)
            return result;
        auto const& m = iModel->mesh(*mesh);
        for (std::uint32_t e = 0u; e < m.primitive_count(); ++e)
            if ((iAllSlots || e == iSlot) && m.primitive(e).has_material() && m.primitive(e).material() < iModel->material_count() &&
                std::find(result.begin(), result.end(), m.primitive(e).material()) == result.end())
                result.push_back(m.primitive(e).material());
        return result;
    }

    // the selection's material (the first of its materials (see selected_materials): its factors shown), if any
    std::optional<scene_graph::index> scene_editor::selected_material() const
    {
        auto const materials = selected_materials();
        if (materials.empty())
            return {};
        return materials[0];
    }

    // (an element of the selection's mesh (or, std::nullopt, all of them) given another material (or none): undoably; n.b. the 
    // mesh's, so every node's that uses it)
    void scene_editor::assign_material(std::optional<std::uint32_t> aElement, scene_graph::index aMaterial)
    {
        auto const mesh = selected_mesh();
        if (!mesh || (aElement && *aElement >= iModel->mesh(*mesh).primitive_count()))
            return;
        auto& primitives = iModel->mesh(*mesh).primitives();
        if (std::all_of(primitives.begin(), primitives.end(), [&](auto const& p) { return (aElement && &p != &primitives[*aElement]) || p.material() == aMaterial; }))
            return;
        begin_change();
        for (std::uint32_t e = 0u; e < primitives.size(); ++e)
            if (!aElement || e == *aElement)
                primitives[e].set_material(aMaterial);
        iAllSlots = !aElement;
        if (aElement)
            iSlot = *aElement;
        end_change(true);
        update_inspector();
    }

    // the selection's mesh's materials that other meshes use too
    std::vector<scene_graph::index> scene_editor::shared_materials() const
    {
        std::vector<scene_graph::index> result;
        auto const mesh = selected_mesh();
        if (!mesh)
            return result;
        for (std::uint32_t e = 0u; e < iModel->mesh(*mesh).primitive_count(); ++e)
        {
            auto const& primitive = iModel->mesh(*mesh).primitive(e);
            if (!primitive.has_material() || primitive.material() >= iModel->material_count() ||
                std::find(result.begin(), result.end(), primitive.material()) != result.end())
                continue;
            bool shared = false;
            for (scene_graph::index other = 0u; other < iModel->mesh_count() && !shared; ++other)
                if (other != *mesh)
                    for (std::uint32_t p = 0u; p < iModel->mesh(other).primitive_count() && !shared; ++p)
                        shared = iModel->mesh(other).primitive(p).has_material() && iModel->mesh(other).primitive(p).material() == primitive.material();
            if (shared)
                result.push_back(primitive.material());
        }
        return result;
    }

    // whether other nodes use the selection's mesh too
    bool scene_editor::mesh_shared() const
    {
        auto const mesh = selected_mesh();
        if (!mesh)
            return false;
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            if (n != *iSelection && iModel->node(n).has_mesh() && iModel->node(n).mesh() == *mesh)
                return true;
        return false;
    }

    // (the selection given a copy of its mesh (its geometry (accessors) shared), named as it with " (unique)": within a change)
    void scene_editor::copy_mesh()
    {
        scene_graph::mesh copy = iModel->mesh(*selected_mesh());
        copy.set_name((copy.name().has_value() ? copy.name().value().to_std_string() : "Mesh " + std::to_string(*selected_mesh())) + " (unique)");
        iModel->node(*iSelection).set_mesh(iModel->add(copy));
    }

    // the accessors of a mesh's primitives (their attributes', indices' and morph targets')
    std::vector<scene_graph::index> scene_editor::mesh_accessors(scene_graph::index aMesh) const
    {
        std::vector<scene_graph::index> result;
        auto const add = [&](scene_graph::index aAccessor)
        {
            if (aAccessor != scene_graph::invalid_index && aAccessor < iModel->accessor_count() && std::find(result.begin(), result.end(), aAccessor) == result.end())
                result.push_back(aAccessor);
        };
        auto const add_attributes = [&](scene_graph::attributes const& aAttributes)
        {
            for (std::uint32_t a = 0u; a < static_cast<std::uint32_t>(scene_graph::vertex_attribute::COUNT); ++a)
                add(aAttributes.attribute(static_cast<scene_graph::vertex_attribute>(a)));
        };
        auto const& mesh = iModel->mesh(aMesh);
        for (std::uint32_t p = 0u; p < mesh.primitive_count(); ++p)
        {
            auto const& primitive = mesh.primitive(p);
            if (primitive.has_indices())
                add(primitive.indices());
            add_attributes(primitive.attributes());
            for (std::uint32_t t = 0u; t < primitive.morph_target_count(); ++t)
                add_attributes(primitive.morph_target(t));
        }
        return result;
    }

    // whether other meshes use the selection's mesh's geometry (its accessors or their buffer views) too
    bool scene_editor::geometry_shared() const
    {
        auto const mesh = selected_mesh();
        if (!mesh)
            return false;
        auto const mine = mesh_accessors(*mesh);
        auto const view_of = [&](scene_graph::index aAccessor)
        {
            auto const& accessor = iModel->accessor(aAccessor);
            return accessor.has_buffer_view() ? accessor.buffer_view() : scene_graph::invalid_index;
        };
        std::set<scene_graph::index> myViews;
        for (auto a : mine)
            if (view_of(a) != scene_graph::invalid_index)
                myViews.insert(view_of(a));
        for (scene_graph::index other = 0u; other < iModel->mesh_count(); ++other)
            if (other != *mesh)
                for (auto a : mesh_accessors(other))
                    if (std::find(mine.begin(), mine.end(), a) != mine.end() || myViews.contains(view_of(a)))
                        return true;
        return false;
    }

    // (the selection's mesh given its own geometry: a copy of each of its accessors, each referring to a copy of its buffer view 
    // (its data copied; views shared by its accessors (e.g. interleaved) copied once); an accessor whose data isn't here (e.g. 
    // its buffer not loaded) shared still: within a change; n.b. sparse accessors' indices and values shared still)
    void scene_editor::copy_geometry()
    {
        auto const mesh = *selected_mesh();
        std::map<scene_graph::index, scene_graph::index> accessors;
        std::map<scene_graph::index, scene_graph::index> views;
        for (auto a : mesh_accessors(mesh))
        {
            scene_graph::accessor copy = iModel->accessor(a);
            if (copy.has_buffer_view())
            {
                auto existing = views.find(copy.buffer_view());
                if (existing == views.end() && copy.buffer_view() < iModel->buffer_view_count())
                {
                    auto const& view = std::as_const(*iModel).buffer_view(copy.buffer_view());
                    auto const& buffers = std::as_const(*iModel);
                    if (view.buffer() < iModel->buffer_count() && view.byte_offset() + view.byte_length() <= buffers.buffer(view.buffer()).byte_length())
                    {
                        // (n.b. a copy of the data first: adding a view may move the buffer's; read (const) so as not to make a 
                        // shared buffer's data its own (see scene_graph::buffer))
                        auto const* data = static_cast<std::byte const*>(buffers.buffer(view.buffer()).data()) + view.byte_offset();
                        std::vector<std::byte> const bytes{ data, data + view.byte_length() };
                        existing = views.emplace(copy.buffer_view(), iModel->add_buffer_view(bytes.data(), bytes.size(), view.target(), view.byte_stride())).first;
                    }
                }
                if (existing == views.end())
                    continue;
                copy.set_buffer_view(existing->second);
            }
            accessors[a] = iModel->add(copy);
        }
        auto const remap = [&](scene_graph::index aAccessor)
        {
            auto const copy = accessors.find(aAccessor);
            return copy != accessors.end() ? copy->second : aAccessor;
        };
        auto const remap_attributes = [&](scene_graph::attributes& aAttributes)
        {
            for (std::uint32_t a = 0u; a < static_cast<std::uint32_t>(scene_graph::vertex_attribute::COUNT); ++a)
            {
                auto const attribute = static_cast<scene_graph::vertex_attribute>(a);
                if (aAttributes.has_attribute(attribute))
                    aAttributes.set_attribute(attribute, remap(aAttributes.attribute(attribute)));
            }
        };
        for (auto& primitive : iModel->mesh(mesh).primitives())
        {
            if (primitive.has_indices())
                primitive.set_indices(remap(primitive.indices()));
            remap_attributes(primitive.attributes());
            for (auto& target : primitive.morph_targets())
                remap_attributes(target);
        }
    }

    // (Geometry's Make unique: the selection's mesh made its own (a copy, if other nodes use it; its materials still shared) and,
    // with Vertices checked, its geometry too (see copy_geometry): undoably)
    void scene_editor::make_mesh_unique()
    {
        bool const copyMesh = mesh_shared();
        bool const copyVertices = iMakeVerticesUnique.is_checked() && geometry_shared();
        if (!copyMesh && !copyVertices)
            return;
        begin_change();
        if (copyMesh)
            copy_mesh();
        if (iMakeVerticesUnique.is_checked() && geometry_shared())
            copy_geometry();
        end_change(true);
        update_inspector();
    }

    // (Make unique: enabled if it would copy anything; its Mesh check box if the mesh is shared)
    void scene_editor::update_make_unique()
    {
        bool const meshShared = mesh_shared();
        bool const geometryShared = geometry_shared();
        iMakeVerticesUnique.enable(geometryShared);
        iMakeMeshUnique.enable(meshShared || (geometryShared && iMakeVerticesUnique.is_checked()));
        iMakeUniqueMesh.enable(meshShared);
        iMakeUnique.enable(!shared_materials().empty() || (meshShared && iMakeUniqueMesh.is_checked()));
    }

    // (the selection's mesh's materials made its own: a copy of each that other meshes use too, its elements given the copies 
    // (elements sharing one sharing its copy); with Mesh checked, first the mesh made the selection's own (a copy, if other 
    // nodes use it; its geometry (accessors) shared): undoably)
    void scene_editor::make_materials_unique()
    {
        if (!selected_mesh())
            return;
        bool const copyMesh = iMakeUniqueMesh.is_checked() && mesh_shared();
        if (!copyMesh && shared_materials().empty())
            return;
        begin_change();
        if (copyMesh)
            copy_mesh();
        auto const mesh = selected_mesh();
        auto const shared = shared_materials();
        std::map<scene_graph::index, scene_graph::index> copies;
        for (auto original : shared)
        {
            scene_graph::material copy = iModel->material(original);
            copy.set_name((copy.name().has_value() ? copy.name().value().to_std_string() : "Material " + std::to_string(original)) + " (unique)");
            auto const index = iModel->add_material(color::White);
            iModel->material(index) = copy;
            copies[original] = index;
        }
        for (auto& primitive : iModel->mesh(*mesh).primitives())
            if (auto const copy = copies.find(primitive.material()); copy != copies.end())
                primitive.set_material(copy->second);
        end_change(true);
        update_inspector();
    }

    // the material slots' rows: made again if the selection's mesh (or its number of elements) changed; then their materials 
    // (n.b. while iUpdatingInspector: their buttons and lists set, not changed)
    void scene_editor::update_material_slots()
    {
        auto const mesh = selected_mesh();
        std::optional<std::pair<node_index, scene_graph::index>> slotsMesh;
        std::uint32_t elements = 0u;
        if (mesh)
        {
            slotsMesh.emplace(*iSelection, *mesh);
            elements = iModel->mesh(*mesh).primitive_count();
        }
        // (a row for all elements, then one for each)
        std::uint32_t const rows = elements > 0u ? elements + 1u : 0u;
        if (slotsMesh != iSlotsMesh || rows != iSlotButtons.size())
        {
            iSlotSink.clear();
            iHoveredSlot = std::nullopt;
            iSlotButtons.clear();
            iSlotMaterials.clear();
            iMaterialSlots.remove_all();
            iMaterialSlots.set_dimensions(elements + 1u, 2u);
            iSlotsMesh = slotsMesh;
            iSlotNames.clear();
            // (the current element: the first with a material)
            iSlot = 0u;
            iAllSlots = false;
            for (std::uint32_t e = 0u; e < elements; ++e)
                if (iModel->mesh(*mesh).primitive(e).has_material())
                {
                    iSlot = e;
                    break;
                }
            // (the rows: first all elements' (e AllSlots), then each element's)
            for (std::uint32_t row = 0u; row < rows; ++row)
            {
                std::uint32_t const e = row == 0u ? AllSlots : row - 1u;
                auto& button = *iSlotButtons.emplace_back(std::make_unique<radio_button>(iMaterialSlots, 
                    e == AllSlots ? string{ "All elements"_t } : string{ "Element " + std::to_string(e) }));
                auto& list = *iSlotMaterials.emplace_back(std::make_unique<drop_list>(iMaterialSlots));
                button.set_focus_policy(focus_policy::NoFocus);
                list.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
                iSlotSink += button.On([this, e]()
                {
                    if (iUpdatingInspector)
                        return;
                    iAllSlots = e == AllSlots;
                    if (e != AllSlots)
                        iSlot = e;
                    iUpdatingInspector = true;
                    update_material_inspector();
                    iUpdatingInspector = false;
                });
                iSlotSink += button.MouseEntered([this, e](point const&)
                {
                    iHoveredSlot = e;
                    iViewport.update();
                });
                iSlotSink += button.MouseLeft([this, e]()
                {
                    if (iHoveredSlot == e)
                        iHoveredSlot = std::nullopt;
                    iViewport.update();
                });
                iSlotSink += list.SelectionChanged([this, e](optional_item_model_index const& aSelection)
                {
                    // (n.b. all elements': "(several)", its last item, assigns nothing)
                    if (iUpdatingInspector || !aSelection || aSelection->row() >= iSlotNames.size())
                        return;
                    assign_material(e == AllSlots ? std::optional<std::uint32_t>{} : std::optional<std::uint32_t>{ e }, 
                        aSelection->row() == 0u ? scene_graph::invalid_index : static_cast<scene_graph::index>(aSelection->row() - 1u));
                });
            }
        }
        if (!mesh)
            return;
        std::vector<std::string> names{ string{ "(none)"_t }.to_std_string() };
        for (scene_graph::index m = 0u; m < iModel->material_count(); ++m)
            names.push_back(iModel->material(m).name().has_value() ? iModel->material(m).name().value().to_std_string() : "Material " + std::to_string(m));
        if (names != iSlotNames)
        {
            iSlotNames = names;
            for (auto& list : iSlotMaterials)
            {
                list->model().clear();
                for (std::uint32_t row = 0u; row < names.size(); ++row)
                    list->model().insert_item(item_model_index{ row }, string{ names[row] });
                if (list == iSlotMaterials[0])
                    list->model().insert_item(item_model_index{ static_cast<std::uint32_t>(names.size()) }, string{ "(several)"_t });
            }
        }
        // (an element's list's row: its material's (or "(none)"'s))
        auto const material_row = [&](std::uint32_t aElement) -> std::uint32_t
        {
            auto const& primitive = iModel->mesh(*mesh).primitive(aElement);
            return primitive.has_material() && primitive.material() < iModel->material_count() ? 
                static_cast<std::uint32_t>(primitive.material()) + 1u : 0u;
        };
        for (std::uint32_t r = 0u; r < iSlotButtons.size(); ++r)
        {
            bool const on = r == 0u ? iAllSlots : !iAllSlots && r - 1u == iSlot;
            if (on && !iSlotButtons[r]->is_on())
                iSlotButtons[r]->set_on();
            std::uint32_t row = 0u;
            if (r == 0u)
            {
                row = material_row(0u);
                for (std::uint32_t e = 1u; e < elements; ++e)
                    if (material_row(e) != row)
                        row = static_cast<std::uint32_t>(names.size()); // ("(several)")
            }
            else
                row = material_row(r - 1u);
            auto& list = *iSlotMaterials[r];
            if (!list.has_selection() || list.selection().row() != row)
            {
                list.selection_model().set_current_index(list.presentation_model().from_item_model_index(item_model_index{ row }));
                list.accept_selection();
            }
        }
    }

    // (a material changed: not structural (no rebuild, a copy of the scene or the hierarchy made again), so quick enough to show 
    // as a colour dialog's selection changes: the displayed scene (a copy, if it has models) given it, and the viewport's entities 
    // of the meshes that use it made again)
    void scene_editor::material_changed(scene_graph::index aMaterial)
    {
        if (iDisplay && iDisplay != iModel && aMaterial < iDisplay->material_count())
            iDisplay->material(aMaterial) = iModel->material(aMaterial);
        modified();
        update_actions();
        iViewport.material_changed(aMaterial);
    }

    // (n.b. while iUpdatingInspector: its boxes set, not changed)
    void scene_editor::update_material_inspector()
    {
        update_material_slots();
        iMaterial.show(selected_mesh().has_value());
        update_make_unique();
        // (the current element's material's factors: none (disabled) if it has none)
        auto const material = selected_material();
        for (i_widget* factor : std::initializer_list<i_widget*>{ &iMaterialName, &iBaseColorLabel, &iBaseColor, &iMetallicLabel, &iMetallic, 
            &iRoughnessLabel, &iRoughness, &iEmissiveLabel, &iEmissive, &iDoubleSidedLabel, &iDoubleSided })
            factor->enable(material.has_value());
        std::string const element = iAllSlots ? string{ "All elements"_t }.to_std_string() : "Element " + std::to_string(iSlot);
        if (!material)
        {
            iMaterialName.set_text(string{ element + ": " + string{ "(none)"_t }.to_std_string() });
            return;
        }
        auto const& m = iModel->material(*material);
        iMaterialName.set_text(string{ element + ": " + (selected_materials().size() > 1u ? string{ "(several)"_t }.to_std_string() :
            m.name().has_value() ? m.name().value().to_std_string() : "Material " + std::to_string(*material)) });
        auto const& base = m.pbr_metallic_roughness().base_color_factor();
        iBaseColor.set_color(color::from_linear(linear_color{ vec4{ base[0], base[1], base[2], 1.0 } }).with_alpha(std::clamp(base[3], 0.0, 1.0)));
        iMetallic.set_value(m.pbr_metallic_roughness().metallic_factor(), false);
        iRoughness.set_value(m.pbr_metallic_roughness().roughness_factor(), false);
        auto const& emissive = m.emissive_factor();
        iEmissive.set_color(color::from_linear(linear_color{ vec4{ emissive[0], emissive[1], emissive[2], 1.0 } }));
        iDoubleSided.set_checked(m.double_sided());
    }

    // (the transformation boxes, as a gizmo is dragged)
    void scene_editor::update_inspector_transform()
    {
        if (!iSelection)
            return;
        iUpdatingInspector = true;
        auto const trs = scene_editing::node_trs(iModel->node(*iSelection));
        auto const euler = scene_editing::to_euler(trs.rotation);
        for (std::uint32_t a = 0u; a < 3u; ++a)
        {
            iTranslation[a].set_value(trs.translation[a], false);
            iScale[a].set_value(trs.scale[a], false);
        }
        iRotation[0].set_value(to_deg(euler.x), false);
        iRotation[1].set_value(to_deg(euler.y), false);
        iRotation[2].set_value(to_deg(euler.z), false);
        remember_transform_boxes();
        iUpdatingInspector = false;
    }

    void scene_editor::remember_transform_boxes()
    {
        std::uint32_t row = 0u;
        for (auto* boxes : { &iTranslation, &iRotation, &iScale })
        {
            for (std::uint32_t a = 0u; a < 3u; ++a)
                iShownTransform[row][a] = (*boxes)[a].value();
            ++row;
        }
    }

    void scene_editor::apply_components()
    {
        if (!iSelection)
            return;
        auto text = iComponents.plain_text().to_std_string();
        auto const first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos)
            text.clear();
        else
        {
            neolib::json document;
            std::istringstream input{ text };
            if (!document.read(input) || !document.has_root() || document.root().type() != neolib::json_type::Object)
            {
                status_bar().set_message(string{ "Game components: not a JSON object" + (document.error_text().empty() ? std::string{} : ": " + document.error_text()) });
                return;
            }
        }
        begin_change();
        iModel->node(*iSelection).set_extensions(string{ text });
        // (structural: a component may refer to a model (see update_display))
        end_change(true);
        status_bar().set_message("Game components applied"_t);
        // (the scene's "editor" component's grid and shadows, if they were changed)
        update_grid();
        update_shadows();
        iViewport.update();
    }

    std::string scene_editor::pretty_json(std::string const& aJson)
    {
        if (aJson.empty())
            return {};
        neolib::json document;
        std::istringstream input{ aJson };
        if (!document.read(input) || !document.has_root())
            return aJson;
        std::ostringstream output;
        document.write(output, "  ");
        return output.str();
    }
}
