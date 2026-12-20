// scene_editor.cpp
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
    inspector_node::inspector_node(i_layout& aLayout, i_string const& aTitle, bool aExpanding) :
        widget<>{ aLayout },
        iLayout{ *this },
        iHeader{ iLayout, aTitle, push_button_style::Toolbar },
        iContent{ iLayout },
        iContentLayout{ iContent }
    {
        set_size_policy(size_constraint::Expanding, aExpanding ? size_constraint::Expanding : size_constraint::Minimum);
        iContent.set_size_policy(size_constraint::Expanding, aExpanding ? size_constraint::Expanding : size_constraint::Minimum);
        iLayout.set_padding(neogfx::padding{});
        iLayout.set_spacing(size{ 2.0_dip });
        iContentLayout.set_padding(neogfx::padding{ 16.0_dip, 0.0, 0.0, 2.0_dip });
        iContentLayout.set_spacing(size{ 4.0_dip });
        iHeader.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
        iHeader.set_focus_policy(focus_policy::NoFocus);
        iHeader.set_image_extents(size{ 12.0_dip, 12.0_dip });
        iHeader.label().layout().set_alignment(alignment::Left | alignment::VCenter);
        iHeader.label().text_widget().set_alignment(alignment::Left | alignment::VCenter);
        iSink += iHeader.Clicked([this]() { set_expanded(!expanded()); });
        set_expanded(true);
    }

    i_layout& inspector_node::content()
    {
        return iContentLayout;
    }

    bool inspector_node::expanded() const
    {
        return iContent.visible();
    }

    void inspector_node::set_expanded(bool aExpanded)
    {
        iContent.show(aExpanded);
        iHeader.set_image(image{ string{ aExpanded ? 
            ":/neogfx/DesignStudio/default_nel/resources/scene_editor/tree_expanded.svg" :
            ":/neogfx/DesignStudio/default_nel/resources/scene_editor/tree_collapsed.svg" } });
    }

    inspector_spin_box::inspector_spin_box(i_layout& aLayout) :
        double_spin_box{ aLayout }
    {
        iLock = make_ref<push_button>(push_button_style::Toolbar);
        iLock->set_checkable();
        iLock->set_image_extents(size{ 12.0_dip, 12.0_dip });
        iLock->set_size_policy(size_constraint::Minimum, size_constraint::Expanding);
        // (after its text box: before its step buttons)
        text_box().parent_layout().add_at(1, iLock);
        iSink += iLock->Toggled([this]() { update_lock(); });
        update_lock();
        set_buttons_no_focus(text_box().parent_layout());
    }

    bool inspector_spin_box::wheel_locked() const
    {
        return iLock->is_checked();
    }

    // is the box being stepped (by the wheel, a step button (held) or an arrow key)? (else its value is being typed or set)
    bool inspector_spin_box::stepping() const
    {
        if (iStepping)
            return true;
        auto const& layout = text_box().parent_layout();
        if (layout.count() == 0u || !layout.item_at(layout.count() - 1u).is_layout())
            return false;
        auto const& buttons = layout.item_at(layout.count() - 1u).as_layout();
        for (layout_item_index b = 0u; b < buttons.count(); ++b)
            if (auto const button = dynamic_cast<i_button const*>(&buttons.get_widget_at(b)); button && button->is_pressed())
                return true;
        return false;
    }

    bool inspector_spin_box::mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier)
    {
        if (aWheel == mouse_wheel::Vertical && !wheel_locked())
            return framed_widget<>::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
        neolib::scoped_flag stepping{ iStepping };
        return double_spin_box::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
    }

    bool inspector_spin_box::key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier)
    {
        neolib::scoped_flag stepping{ iStepping };
        return double_spin_box::key_pressed(aScanCode, aKeyCode, aKeyModifier);
    }

    void inspector_spin_box::update_lock()
    {
        iLock->set_image(string{ wheel_locked() ? 
            ":/neogfx/DesignStudio/default_nel/resources/scene_editor/wheel_locked.svg" : 
            ":/neogfx/DesignStudio/default_nel/resources/scene_editor/wheel_unlocked.svg" });
    }

    opening_progress::opening_progress(i_window& aParent) :
        iParent{ aParent },
        iCursor{ aParent, mouse_system_cursor::Wait },
        iEpc{ "neogfx::DesignStudio::opening_progress" },
        iStarted{ std::chrono::steady_clock::now() }
    {
    }

    // (aFraction: of the whole, 0 to 1)
    void opening_progress::set(double aFraction)
    {
        auto const now = std::chrono::steady_clock::now();
        if (!iPopup)
        {
            if (now - iStarted < std::chrono::milliseconds{ 250 })
                return;
            iPopup.emplace(iParent, window_style::SplashScreen | window_style::Modal);
            iPopup->client_layout().set_padding(padding{ 16.0_dip });
            iProgress.emplace(iPopup->client_layout());
            iProgress->set_text("Opening %pct%%%"_t);
            iProgress->text_label().set_size_hint(size_hint{ "Opening 100%"_t }); // (so that the bar doesn't change size as the value does)
            iProgress->bar_widget().set_minimum_width(320.0_dip);
            iLastProcessed = {}; // (shown now)
        }
        iProgress->set_value(std::round(std::clamp(aFraction, 0.0, 1.0) * 100.0));
        if (now - iLastProcessed >= std::chrono::milliseconds{ 50 })
        {
            iPopup->center_on_parent(); // (sized to fit and centred)
            iEpc.process_events();
            iLastProcessed = std::chrono::steady_clock::now();
        }
    }

    // (aFrom: the share of the bar already filled)
    void opening_progress::build(scene_graph_canvas& aCanvas, double aFrom)
    {
        set(aFrom);
        sink building;
        building += aCanvas.building([&](std::uint32_t aDone, std::uint32_t aTotal)
        {
            set(aFrom + (1.0 - aFrom) * aDone / std::max(aTotal, 1u));
        });
        aCanvas.build_entities();
    }

    // (the hierarchy's and inspector's layouts: the IDE's Scene tabs', else the editor's splitter's)
    i_layout& scene_editor::panel_layout(splitter& aSplitter, i_layout& (i_ide::*aLayout)())
    {
        return scene_editor_ide() ? (scene_editor_ide()->*aLayout)() : aSplitter.layout();
    }

    // (the open editors, with an IDE)
    std::vector<scene_editor*>& scene_editor::editors()
    {
        static std::vector<scene_editor*> sEditors;
        return sEditors;
    }

    // (the Toolbox: see update_toolbox)
    void scene_editor::show_panels(bool aShow)
    {
        iHierarchy.show(aShow);
        iInspector.show(aShow);
        iBrushes.show(aShow && brush_mode());
        iPaintPanel.show(aShow && paint_mode());
        if (iModelingPanel)
            iModelingPanel->show(aShow && modeling());
    }

    // (clicked, even if already active and focused: the Explorer and Properties show its Scene tabs)
    void scene_editor::update_click_focus(i_widget& aCandidateWidget, const point& aClickPos)
    {
        if (!iUpdatingClickFocus)
            if (auto const ide = scene_editor_ide())
                ide->show_scene_tabs(true);
        neolib::scoped_flag updating{ iUpdatingClickFocus };
        base_type::update_click_focus(aCandidateWidget, aClickPos);
    }

    scene_editor::scene_editor(i_element& aElement, i_widget& aParent, window_style aStyle) :
        window{ aParent, window_placement{ rect{ point{}, size{ 1280.0_dip, 760.0_dip } } }, aStyle },
        iElement{ aElement },
        iPath{ aElement.id().to_std_string() },
        iToolbar{ client_layout() },
        iSplitter{ client_layout(), splitter_style::Horizontal | splitter_style::DrawGrip },
        iHierarchy{ panel_layout(iSplitter, &i_ide::scene_explorer_layout) },
        iViewport{ iSplitter.layout() },
        iInspector{ panel_layout(iSplitter, &i_ide::scene_properties_layout) },
        iInspectorLayout{ iInspector },
        iBrushes{ panel_layout(iSplitter, &i_ide::scene_toolbox_layout) },
        iBrushesLayout{ iBrushes, 7u, 3u, alignment::Left | alignment::Top },
        iPaintPanel{ panel_layout(iSplitter, &i_ide::scene_toolbox_layout) },
        iPaintLayout{ iPaintPanel },
        iPaintbrushName{ iPaintLayout },
        iPaintGrid{ iPaintLayout, 4u, 2u, alignment::Left | alignment::VCenter },
        iPaintSpacingLabel{ iPaintGrid, "Spacing (widths)"_t },
        iPaintSpacing{ iPaintGrid },
        iPaintScaleLabel{ iPaintGrid, "Scale (least, most)"_t },
        iPaintScaleRow{ iPaintGrid },
        iPaintScaleLeast{ iPaintScaleRow },
        iPaintScaleMost{ iPaintScaleRow },
        iPaintTurnLabel{ iPaintGrid, "Turn at random"_t },
        iPaintTurn{ iPaintGrid, "On"_t },
        iPaintAlignLabel{ iPaintGrid, "Align to surface"_t },
        iPaintAlign{ iPaintGrid, "On"_t },
        iPaintHint{ iPaintLayout, "Drag to paint; Shift+drag to erase"_t },
        iNameRow{ iInspectorLayout },
        iNameLabel{ iNameRow, "Name"_t },
        iName{ iNameRow },
        iGeometry{ iInspectorLayout, "Geometry"_t },
        iMakeMeshUniqueRow{ iGeometry.content() },
        iMakeMeshUnique{ iMakeMeshUniqueRow, "Make unique"_t },
        iMakeVerticesUnique{ iMakeMeshUniqueRow, "Vertices"_t },
        iTransformation{ iGeometry.content(), "Transformation"_t },
        iTranslationLabel{ iTransformation.content(), "Position (m)"_t },
        iTranslationRow{ iTransformation.content() },
        iTranslation{ { inspector_spin_box{ iTranslationRow }, inspector_spin_box{ iTranslationRow }, inspector_spin_box{ iTranslationRow } } },
        iRotationLabel{ iTransformation.content(), "Rotation (degrees: pitch x, yaw y, roll z)"_t },
        iRotationRow{ iTransformation.content() },
        iRotation{ { inspector_spin_box{ iRotationRow }, inspector_spin_box{ iRotationRow }, inspector_spin_box{ iRotationRow } } },
        iScaleLabel{ iTransformation.content(), "Scale (m)"_t },
        iScaleRow{ iTransformation.content() },
        iScale{ { inspector_spin_box{ iScaleRow }, inspector_spin_box{ iScaleRow }, inspector_spin_box{ iScaleRow } } },
        iMaterial{ iInspectorLayout, "Material"_t },
        iMaterialSlots{ iMaterial.content(), 1u, 2u, alignment::Left | alignment::VCenter },
        iMakeUniqueRow{ iMaterial.content() },
        iMakeUnique{ iMakeUniqueRow, "Make unique"_t },
        iMakeUniqueMesh{ iMakeUniqueRow, "Mesh"_t },
        iMaterialName{ iMaterial.content() },
        iMaterialGrid{ iMaterial.content(), 5u, 2u, alignment::Left | alignment::VCenter },
        iBaseColorLabel{ iMaterialGrid, "Base colour"_t },
        iBaseColor{ iMaterialGrid },
        iMetallicLabel{ iMaterialGrid, "Metallic"_t },
        iMetallic{ iMaterialGrid },
        iRoughnessLabel{ iMaterialGrid, "Roughness"_t },
        iRoughness{ iMaterialGrid },
        iEmissiveLabel{ iMaterialGrid, "Emissive colour"_t },
        iEmissive{ iMaterialGrid },
        iDoubleSidedLabel{ iMaterialGrid, "Double sided"_t },
        iDoubleSided{ iMaterialGrid, "On"_t },
        iLighting{ iInspectorLayout, "Lighting"_t },
        iLightRow{ iLighting.content() },
        iLightLabel{ iLightRow, "Light intensity"_t },
        iLightIntensity{ iLightRow },
        iPhysics{ iInspectorLayout, "Physics"_t },
        iColliderGroup{ iPhysics.content(), "Collider"_t },
        iColliderMesh{ iColliderGroup.item_layout(), "Mesh On"_t },
        iColliderModel{ iColliderGroup.item_layout(), "Model On"_t },
        iComponentsNode{ iInspectorLayout, "Components"_t, true },
        iComponents{ iComponentsNode.content() },
        iApplyComponents{ iComponentsNode.content(), "Apply"_t },
        iSave{ "Save"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/save.svg" },
        iUndo{ "Undo"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/undo.svg" },
        iRedo{ "Redo"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/redo.svg" },
        iRevert{ "Revert"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/revert.svg" },
        iSelectTool{ "Select"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/select.svg" },
        iMoveTool{ "Move"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/move.svg" },
        iRotateTool{ "Rotate"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/rotate.svg" },
        iScaleTool{ "Scale"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/scale.svg" },
        iSnap{ "Snap"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/snap.svg" },
        iShowGrid{ "Grid"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/grid.svg" },
        iShadows{ "Shadows"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/shadows_cascaded.svg" },
        iCameraMode{ "Orbit"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/orbit.svg" },
        iFrame{ "Frame"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/frame.svg" },
        iResetPlayer{ "Reset player"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/spawn_point.svg" },
        iAddBrush{ "Brush"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/brush.svg" },
        iPaint{ "Paint"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/paint.svg" },
        iModeling{ "Model"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/modeling.svg" },
        iAddSpawn{ "Spawn Point"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/spawn_point.svg" },
        iAddLight{ "Light"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/light.svg" },
        iAddEmpty{ "Empty"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/empty.svg" },
        iAddModel{ "Model"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/model.svg" },
        iDuplicate{ "Duplicate"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/duplicate.svg" },
        iDelete{ "Delete"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/delete.svg" },
        iCollapseAll{ "Collapse All"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/collapse_all.svg" },
        iExpandAll{ "Expand All"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/expand_all.svg" }
    {
        set_minimum_size(size{ 320.0_dip, 320.0_dip });
        title_bar().set_icon(aElement.library().element_icon(aElement.type()));
        create_status_bar<neogfx::status_bar>(neogfx::status_bar::style::DisplayMessage | neogfx::status_bar::style::DisplaySizeGrip |
            neogfx::status_bar::style::BackgroundAsWindowBorder);
        iSelectionInfo = status_bar().add_permanent_widget<text_widget>();
        iCameraInfo = status_bar().add_permanent_widget<text_widget>();
        iSelectionInfo->set_font_role(font_role::StatusBar);
        iCameraInfo->set_font_role(font_role::StatusBar);
        // (once nested (MDI) in the workspace it is sized to most of it)
        if (has_native_window())
            iSink += native_window().added_to_nest([this]()
            {
                auto& nest = service<i_surface_manager>().find_nest(native_window());
                if (nest.type() != nest_type::MDI || iSizedToWorkspace)
                    return;
                iSizedToWorkspace = true;
                editor_panels::place_editor(*this, nest.widget().client_rect(false).extents() * 0.85, {});
            });

        init_toolbar();
        init_inspector();
        init_hierarchy();
        init_viewport();

        iSplitter.set_size_policy(size_constraint::Expanding);
        iHierarchy.set_weight(size{ 0.18, 1.0 });
        iViewport.set_weight(size{ 0.57, 1.0 });
        iInspector.set_weight(size{ 0.25, 1.0 });
        // the panes' widths as they were when the project's scene editors' panes were last resized (or one was last closed)
        iPanels = editor_panels::locate(aElement.project());
        if (auto const widths = editor_panels::load(iPanels, "scene"); widths.size() == 3u && !scene_editor_ide())
        {
            iHierarchy.set_weight(size{ widths[0], 1.0 });
            iViewport.set_weight(size{ widths[1], 1.0 });
            iInspector.set_weight(size{ widths[2], 1.0 });
        }
        iSink += iSplitter.Mouse([this](neogfx::mouse_event const& aEvent)
        {
            if (aEvent.type() == neogfx::mouse_event_type::ButtonReleased)
            {
                iPanels = editor_panels::locate(iElement.project());
                save_panel_widths();
            }
        });
        // (when closed, possibly after the project (and this editor's element) have gone, e.g. as the app closes: so only what 
        // the editor keeps itself is used (see iPanels), and as these are only conveniences, nothing they throw is let out)
        iSink += closed([this]()
        {
            try
            {
                save_panel_widths();
                save_camera();
            }
            catch (...) {}
        });
        // (with an IDE: the active editor's hierarchy and inspector are shown in its Scene tabs, and those tabs are shown, (see 
        // main_window_ex::set_focused_widget for when they aren't); clicking them (other than their text boxes) leaves the focus 
        // with the editor)
        if (auto const ide = scene_editor_ide())
        {
            editors().push_back(this);
            show_panels(false);
            iHierarchy.set_size_policy(size_constraint::Expanding);
            iInspector.set_size_policy(size_constraint::Expanding);
            iBrushes.set_size_policy(size_constraint::Expanding);
            iPaintPanel.set_size_policy(size_constraint::Expanding);
            iSink += activated([this, ide]()
            {
                for (auto* editor : editors())
                    editor->show_panels(editor == this);
                ide->show_scene_tabs(true);
                if (active() != this)
                {
                    active() = this;
                    notify_assets_changed();
                }
            });
            iSink += ide->perspective_changed([this]() { apply_perspective(); });
            iSink += closed([this, ide]()
            {
                show_panels(false);
                std::erase(editors(), this);
                if (active() == this)
                {
                    active() = editors().empty() ? nullptr : editors().back();
                    notify_assets_changed();
                }
                if (editors().empty())
                    ide->show_scene_tabs(false);
            });
        }
        iModelingPanel = std::make_unique<modeling_panel>(panel_layout(iSplitter, &i_ide::scene_toolbox_layout));
        iModelingPanel->hide();
        iModelingPanel->OnTool = [this](std::string const& aTool) { modeling_tool(aTool); };
        iModelingPanel->OnMode = [this](mesh_element_mode aMode)
        {
            if (iModelingState)
            {
                iModelingState->set_mode(aMode);
                iViewport.update();
            }
        };
        iHierarchy.set_focus_policy(focus_policy::NoFocus);
        iColliderMesh.set_focus_policy(focus_policy::NoFocus);
        iColliderModel.set_focus_policy(focus_policy::NoFocus);
        iApplyComponents.set_focus_policy(focus_policy::NoFocus);
        set_buttons_no_focus(iLightIntensity.text_box().parent_layout());

        load();

        // (the project's File|Save saves it too)
        iSink += service<i_app>().action_file_save().triggered([this]()
        {
            if (iModified)
                save();
        });
    }

    // (as a script's editor: see script_widget::close)
    void scene_editor::close()
    {
        if (iModified)
            switch (editor_panels::ask_to_save(*this, iElement.project(), iPath))
            {
            case standard_button::Save:
                if (!save())
                    return;
                break;
            case standard_button::Discard:
                iModified = false;
                if (service<i_app>().in_exec())
                    update_title();
                break;
            default:
                return;
            }
        base_type::close();
    }

    scene_graph::scene_graph_3d const& scene_editor::scene() const
    {
        return *iModel;
    }

    // the active editor (the last activated: its assets are the asset toolbox's Scene assets, see asset_toolbox)
    scene_editor*& scene_editor::active()
    {
        static scene_editor* sActive = nullptr;
        return sActive;
    }

    std::filesystem::path scene_editor::folder() const
    {
        return std::filesystem::path{ iPath }.parent_path();
    }

    std::string const& scene_editor::path() const
    {
        return iPath;
    }

    std::optional<scene_editor::node_index> const& scene_editor::selection() const
    {
        return iSelection;
    }

    void scene_editor::select(std::optional<node_index> const& aNode)
    {
        if (aNode && *aNode >= iModel->node_count())
            return;
        select(aNode, aNode ? std::vector<node_index>{ *aNode } : std::vector<node_index>{}, true);
    }

    // several (aPrimary: the inspector's; aUpdateHierarchy: false when selected in the hierarchy)
    void scene_editor::select(std::optional<node_index> aPrimary, std::vector<node_index> aSelected, bool aUpdateHierarchy)
    {
        std::erase_if(aSelected, [&](node_index n) { return n >= iModel->node_count(); });
        if (aPrimary && *aPrimary >= iModel->node_count())
            aPrimary = std::nullopt;
        if (aPrimary && std::find(aSelected.begin(), aSelected.end(), *aPrimary) == aSelected.end())
            aSelected.push_back(*aPrimary);
        if (!aPrimary && !aSelected.empty())
            aPrimary = aSelected.back();
        iSelection = aPrimary;
        iSelected = std::move(aSelected);
        update_inspector();
        if (aUpdateHierarchy)
            update_hierarchy_selection();
        update_selection_info();
        update_actions();
        iViewport.update();
    }

    bool scene_editor::selected(node_index aNode) const
    {
        return std::find(iSelected.begin(), iSelected.end(), aNode) != iSelected.end();
    }

    // the selection without the nodes whose ancestors are selected (they move with them)
    std::vector<scene_editor::node_index> scene_editor::selection_roots() const
    {
        std::vector<node_index> result;
        for (auto n : iSelected)
            if (std::none_of(iSelected.begin(), iSelected.end(), [&](node_index other) { return other != n && is_self_or_descendant(n, other); }))
                result.push_back(n);
        return result;
    }

    bool scene_editor::save()
    {
        try
        {
            std::error_code ec;
            std::filesystem::create_directories(std::filesystem::path{ iPath }.parent_path(), ec);
            neogfx::file::gltf::write(*iModel, iPath);
            iModified = false;
            update_title();
            status_bar().set_message(string{ "Saved " + iPath });
            iPanels = editor_panels::locate(iElement.project());
            save_camera();
            return true;
        }
        catch (std::exception const& e)
        {
            service<i_surface_manager>().display_error_message("Save Scene"_t, string{ e.what() });
            iElement.project().set_dirty(); // (still not saved)
            return false;
        }
    }

    void scene_editor::undo()
    {
        if (iUndo_.empty())
            return;
        iRedo_.push_back(*iModel);
        *iModel = std::move(iUndo_.back());
        iUndo_.pop_back();
        restored();
    }

    void scene_editor::redo()
    {
        if (iRedo_.empty())
            return;
        iUndo_.push_back(*iModel);
        *iModel = std::move(iRedo_.back());
        iRedo_.pop_back();
        restored();
    }

    // the scene as last saved (its file), as a change (so it can be undone)
    void scene_editor::revert()
    {
        if (!iModified || !std::filesystem::exists(iPath))
            return;
        try
        {
            neogfx::file::gltf file{ iPath };
            scene_graph::scene_graph_3d saved{ scene_graph::scene_graph_model{ file.model() } };
            for (auto const& warning : file.warnings())
                status_bar().set_message(string{ warning });
            if (saved.active_scene() == scene_graph::invalid_index)
                saved.add_scene("scene", {});
            iUndo_.push_back(*iModel);
            if (iUndo_.size() > MaxUndo)
                iUndo_.erase(iUndo_.begin());
            iRedo_.clear();
            *iModel = std::move(saved);
            restored();
            // (as saved: not changed)
            iModified = false;
            update_title();
            status_bar().set_message(string{ "Reverted to " + iPath });
        }
        catch (std::exception const& e)
        {
            service<i_surface_manager>().display_error_message("Revert Scene"_t, string{ e.what() });
        }
    }

    // the scene's file, else a new scene (empty: the New Scene command writes its template first)
    void scene_editor::load()
    {
        // (its file read and the scene set up (the editor isn't drawable until it is), then its view built)
        std::optional<opening_progress> progress;
        std::shared_ptr<scene_graph::scene_graph_3d> model;
        if (std::filesystem::exists(iPath))
        {
            progress.emplace(progress_parent());
            try
            {
                neogfx::file::gltf file{ iPath };
                model = std::make_shared<scene_graph::scene_graph_3d>(scene_graph::scene_graph_model{ file.model() });
                for (auto const& warning : file.warnings())
                    status_bar().set_message(string{ warning });
            }
            catch (std::exception const& e)
            {
                progress = std::nullopt;
                service<i_surface_manager>().display_error_message("Open Scene"_t, string{ e.what() });
            }
        }
        if (!model)
        {
            model = make_scene(scene_template::Empty, std::filesystem::path{ iPath }.stem().string());
            iModified = true;
        }
        iModel = model;
        if (iModel->active_scene() == scene_graph::invalid_index)
            iModel->add_scene("scene", {});
        iDisplay = nullptr;
        update_display(true);
        iViewport.set_lighting(true);
        apply_editor_component();
        restore_camera();
        apply_perspective();
        rebuild_hierarchy();
        select(std::nullopt);
        update_title();
        if (progress)
            progress->build(iViewport, 0.3);
    }

    // (the window a progress bar (see opening_progress) is shown over: the one the editor is in, if it is in one)
    i_window& scene_editor::progress_parent()
    {
        return has_parent_window() ? parent_window() : static_cast<i_window&>(*this);
    }

    void scene_editor::save_panel_widths()
    {
        if (scene_editor_ide())
            return;
        editor_panels::save(iPanels, "scene", { iHierarchy.extents().cx, iViewport.extents().cx, iInspector.extents().cx });
    }

    // the scene's "editor" component (on its first root node)
    std::optional<game::scene_component> scene_editor::editor_component() const
    {
        if (!iModel || iModel->scene_count() == 0u)
            return {};
        auto const& scene = iModel->scene(iModel->active_scene());
        if (!scene.nodes().empty() && scene.nodes()[0] < iModel->node_count())
            return game::find_scene_component(iModel->node(scene.nodes()[0]), "editor");
        return {};
    }

    // the scene's "editor" component (on its first root node): the camera and grid to start with
    void scene_editor::apply_editor_component()
    {
        auto const editor = editor_component();
        update_grid();
        update_shadows();
        if (editor && editor->text("camera") == "fly")
        {
            // at eye height at the scene's first spawn point, if it has one, else at the edge of the scene looking in
            for (node_index n : game::nodes_with_scene_component(*iModel, "spawn_point"))
            {
                auto const world = world_of(n);
                if (!world)
                    continue;
                auto const forward = scene_editing::transform_direction(*world, vec3{ 0.0, 0.0, -1.0 });
                iViewport.set_fly(scene_editing::translation_of(*world) + vec3{ 0.0, 1.7, 0.0 }, std::atan2(-forward.x, -forward.z), -0.1);
                update_camera_mode();
                return;
            }
            iViewport.set_fly(vec3{ 0.0, 1.7, 15.0 }, 0.0, -0.1);
            update_camera_mode();
        }
        else
        {
            auto const pitch = editor ? to_rad(editor->number("pitch", 35.0)) : to_rad(35.0);
            iViewport.set_orbit(vec3{}, 30.0, std::numbers::pi / 4.0, pitch);
            frame_selection();
            update_camera_mode();
        }
    }

    void scene_editor::init_toolbar()
    {
        // (its icons in the toolbars' icon size (a setting))
        ref_ptr<i_settings> settings{ iElement.library().application() };
        auto& iconSize = settings->setting("environment.toolbars.icon_size"_s);
        auto icon_size_changed = [this, &iconSize]()
        {
            switch (iconSize.value<toolbar_icon_size>(true))
            {
            case toolbar_icon_size::Size8x8:
                iToolbar.set_button_image_extents(size{ 8.0_dip, 8.0_dip });
                break;
            case toolbar_icon_size::Size16x16:
                iToolbar.set_button_image_extents(size{ 16.0_dip, 16.0_dip });
                break;
            case toolbar_icon_size::Size24x24:
            default:
                iToolbar.set_button_image_extents(size{ 24.0_dip, 24.0_dip });
                break;
            case toolbar_icon_size::Size32x32:
                iToolbar.set_button_image_extents(size{ 32.0_dip, 32.0_dip });
                break;
            case toolbar_icon_size::Size48x48:
                iToolbar.set_button_image_extents(size{ 48.0_dip, 48.0_dip });
                break;
            case toolbar_icon_size::Size64x64:
                iToolbar.set_button_image_extents(size{ 64.0_dip, 64.0_dip });
                break;
            }
            update_mode_icons();
        };
        iSink += iconSize.changing(icon_size_changed);
        iSink += iconSize.changed(icon_size_changed);
        icon_size_changed();
        // (the grid's size (shown, and snapped to): the scene's, else the default (a setting): see update_grid)
        iGridSize = &settings->setting("scene_editor.general.grid_size"_s);
        iSink += iGridSize->changed([this]() { update_grid(); });
        update_grid();
        // (the physics engine that the player (1PV and 3PV) is kept out of the scene's colliders by: a setting)
        auto& physicsEngine = settings->setting("scene_editor.general.physics_engine"_s);
        auto physics_engine_changed = [this, &physicsEngine]()
        {
            iViewport.set_physics_engine(physicsEngine.value<physics_engine>(true));
        };
        iSink += physicsEngine.changed(physics_engine_changed);
        physics_engine_changed();
        for (auto* toolAction : { &iSelectTool, &iMoveTool, &iRotateTool, &iScaleTool })
            toolAction->set_checkable(true);
        iMoveTool.set_checked(true);
        iSnap.set_checkable(true);
        iSnap.set_checked(true);
        iShowGrid.set_checkable(true);
        iShowGrid.set_checked(true);
        // (the keys that do the same)
        iSave.set_tool_tip_text("Save (Ctrl+S)"_t);
        iUndo.set_tool_tip_text("Undo (Ctrl+Z)"_t);
        iRedo.set_tool_tip_text("Redo (Ctrl+Y)"_t);
        iRevert.set_tool_tip_text("Revert to the scene as last saved (undoable)"_t);
        iSelectTool.set_tool_tip_text("Select (1)"_t);
        iMoveTool.set_tool_tip_text("Move (2)"_t);
        iRotateTool.set_tool_tip_text("Rotate (3)"_t);
        iScaleTool.set_tool_tip_text("Scale (4)"_t);
        iSnap.set_tool_tip_text("Snap to the grid (and to 15 degrees, and to tenths of a scale)"_t);
        iShowGrid.set_tool_tip_text("Show the grid (G)"_t);
        iFrame.set_tool_tip_text("Frame the selection (F)"_t);
        iResetPlayer.set_tool_tip_text("Reset player: back to the perspective's camera (1PV or 3PV), the player put at the scene's first spawn point (else where the view is looking), on the ground"_t);
        iPaint.set_tool_tip_text("Paint mode: the selection becomes the paintbrush; drag over surfaces to paint copies of it there, upright, spaced so as not to overlap, turned at random (Esc: leave paint mode)"_t);
        iAddBrush.set_tool_tip_text("Brush mode: click in the scene to put a brush (a shape with a collider) there; its shape is chosen in the Toolbox (Esc: leave brush mode)"_t);
        iAddSpawn.set_tool_tip_text("Add a spawn point"_t);
        iAddLight.set_tool_tip_text("Add a point light"_t);
        iAddEmpty.set_tool_tip_text("Add an empty node"_t);
        iAddModel.set_tool_tip_text("Add a model (a node referring to a .gltf or .glb file)"_t);
        iDuplicate.set_checkable(true);
        iDuplicate.set_tool_tip_text("Clone mode: dragging a gizmo handle clones the selection (the copies dragged), as Alt+drag does; Ctrl+D duplicates at once"_t);
        iDelete.set_tool_tip_text("Delete (Delete)"_t);
        iCollapseAll.set_tool_tip_text("Collapse the hierarchy"_t);
        iExpandAll.set_tool_tip_text("Expand the hierarchy"_t);
        iToolbar.add_action(iCollapseAll);
        iToolbar.add_action(iExpandAll);
        iToolbar.add_separator();
        iToolbar.add_action(iSave);
        iToolbar.add_separator();
        iToolbar.add_action(iUndo);
        iToolbar.add_action(iRedo);
        iToolbar.add_action(iRevert);
        iToolbar.add_separator();
        iToolbar.add_action(iSelectTool);
        iToolbar.add_action(iMoveTool);
        iToolbar.add_action(iRotateTool);
        iToolbar.add_action(iScaleTool);
        iToolbar.add_action(iSnap);
        iToolbar.add_action(iShowGrid);
        iToolbar.add_action(iShadows);
        iToolbar.add_separator();
        iToolbar.add_action(iCameraMode);
        iToolbar.add_action(iFrame);
        iToolbar.add_action(iResetPlayer);
        iToolbar.add_separator();
        iToolbar.add_action(iAddBrush);
        iToolbar.add_action(iPaint);
        iToolbar.add_action(iModeling);
        iToolbar.add_action(iAddSpawn);
        iToolbar.add_action(iAddLight);
        iToolbar.add_action(iAddEmpty);
        iToolbar.add_action(iAddModel);
        iToolbar.add_separator();
        iToolbar.add_action(iDuplicate);
        iToolbar.add_action(iDelete);
        iSink += iSave.triggered([this]() { save(); });
        iSink += iUndo.triggered([this]() { undo(); });
        iSink += iRedo.triggered([this]() { redo(); });
        iSink += iRevert.triggered([this]() { revert(); });
        auto choose = [this](tool aTool)
        {
            iTool = aTool;
            iSelectTool.set_checked(aTool == tool::Select);
            iMoveTool.set_checked(aTool == tool::Move);
            iRotateTool.set_checked(aTool == tool::Rotate);
            iScaleTool.set_checked(aTool == tool::Scale);
            iViewport.update();
        };
        iSink += iSelectTool.triggered([choose]() { choose(tool::Select); });
        iSink += iMoveTool.triggered([choose]() { choose(tool::Move); });
        iSink += iRotateTool.triggered([choose]() { choose(tool::Rotate); });
        iSink += iScaleTool.triggered([choose]() { choose(tool::Scale); });
        iChooseTool = choose;
        iSink += iSnap.triggered([this]() { iViewport.update(); });
        iSink += iShowGrid.triggered([this]() { iViewport.show_grid(iShowGrid.is_checked()); });
        iSink += iShadows.triggered([this]()
        {
            // (cascaded, camera, scene, off, and round again)
            if (!iViewport.shadows())
            {
                iViewport.set_shadows(true);
                iViewport.set_shadow_algorithm(game::scene_shadow_algorithm::Cascaded);
            }
            else if (iViewport.shadow_algorithm() == game::scene_shadow_algorithm::Cascaded)
                iViewport.set_shadow_algorithm(game::scene_shadow_algorithm::Camera);
            else if (iViewport.shadow_algorithm() == game::scene_shadow_algorithm::Camera)
                iViewport.set_shadow_algorithm(game::scene_shadow_algorithm::Scene);
            else
                iViewport.set_shadows(false);
            update_shadows_button();
            iViewport.update();
        });
        update_shadows_button();
        iSink += iCameraMode.triggered([this]()
        {
            // (fly, and back to the perspective's camera (orbit if it has none): 1PV, 3PV, isometric or orbit)
            iViewport.set_mode(iViewport.mode() == scene_viewport::camera_mode::Fly ? 
                perspective_mode().value_or(scene_viewport::camera_mode::Orbit) : scene_viewport::camera_mode::Fly);
            update_camera_mode();
            iViewport.set_focus();
        });
        update_camera_mode();
        iSink += iFrame.triggered([this]() { frame_selection(); });
        iSink += iResetPlayer.triggered([this]() { reset_player(); iViewport.set_focus(); });
        // (brush mode; its shapes (in the Toolbox: see i_ide::scene_toolbox_layout))
        iAddBrush.set_checkable(true);
        // (the brushes in the Toolbox while in brush mode: see update_toolbox)
        iSink += iAddBrush.checked([this]() { iPaint.set_checked(false); iModeling.set_checked(false); update_toolbox(); });
        // (modeling mode: the selected node's mesh edited; its tools in the Toolbox (see modeling_panel))
        iModeling.set_checkable(true);
        iModeling.set_tool_tip_text("Model: edit the selected node's mesh (its vertices, edges and faces, with the tools in the Toolbox) (Esc: done)"_t);
        iSink += iModeling.checked([this]() { start_modeling(); });
        iSink += iModeling.unchecked([this]() { stop_modeling(); });
        // (paint mode: the selection the paintbrush; its settings in the Toolbox)
        iPaint.set_checkable(true);
        iPaintLayout.set_padding(neogfx::padding{ 4.0_dip });
        iPaintLayout.set_spacing(size{ 4.0_dip });
        iPaintGrid.set_spacing(size{ 8.0_dip, 4.0_dip });
        iPaintScaleRow.set_spacing(size{ 4.0_dip });
        iPaintSpacing.set_minimum(0.1);
        iPaintSpacing.set_maximum(20.0);
        iPaintSpacing.set_step(0.1);
        iPaintSpacing.set_value(1.0);
        for (auto* box : { &iPaintScaleLeast, &iPaintScaleMost })
        {
            box->set_minimum(0.01);
            box->set_maximum(100.0);
            box->set_step(0.1);
            box->set_value(1.0);
        }
        iPaintTurn.set_checked(true);
        for (i_widget* control : std::initializer_list<i_widget*>{ &iPaintTurn, &iPaintAlign })
            control->set_focus_policy(focus_policy::NoFocus);
        iPaintPanel.hide();
        iSink += iPaint.checked([this]() { iModeling.set_checked(false); start_painting(); update_toolbox(); });
        iSink += iPaint.unchecked([this]() { if (iStroke) end_stroke(); stop_glow(iPaint); update_toolbox(); iViewport.update(); });
        iSink += iAddBrush.unchecked([this]() { stop_glow(iAddBrush); update_toolbox(); });
        iBrushesLayout.set_padding(neogfx::padding{ 4.0_dip });
        iBrushesLayout.set_spacing(size{ 2.0_dip });
        for (auto const& shape : scene_template_detail::brush_shapes())
        {
            // (its icon: rendered (128 pixels, see resources/scene_editor/README.md) at a DPI scale of 4: 32 dip)
            neogfx::image const icon{ string{ std::string{ ":/neogfx/DesignStudio/default_nel/resources/scene_editor/brush_" } + shape.name + ".png" }, 4.0 };
            auto& button = *iBrushButtons.emplace_back(std::make_unique<push_button>(iBrushesLayout, translate(string{ shape.title }),
                icon, push_button_style::Toolbar));
            button.set_checkable();
            // (its icon plain, or glowing if chosen (see choose_brush): sized in pixels, as made)
            auto const& icons = iBrushIcons.emplace_back(brush_icons(icon));
            button.set_image(icons.first);
            {
                scoped_units su{ button.image_widget(), units::Pixels };
                button.image_widget().set_fixed_size(icons.first.extents());
            }
            // (its name centred below its icon)
            button.label().layout().set_alignment(alignment::Center | alignment::VCenter);
            button.label().text_widget().set_alignment(alignment::Center | alignment::VCenter);
            button.label().set_placement(label_placement::ImageTextVertical);
            button.set_focus_policy(focus_policy::NoFocus);
            iSink += button.clicked([this, aShape = shape.shape]()
            {
                choose_brush(aShape);
                iAddBrush.set_checked(true);
            });
        }
        size_brush_buttons();
        choose_brush(iBrushShape);
        iSink += iAddSpawn.triggered([this]() { add_marker("spawn point", "\"spawn_point\":{}"); });
        iSink += iAddLight.triggered([this]() { add_light(); });
        iSink += iAddEmpty.triggered([this]() { add_marker("node", {}); });
        iSink += iAddModel.triggered([this]() { add_models(); });
        iSink += iDelete.triggered([this]() { remove_selection(); });
        iSink += iCollapseAll.triggered([this]() { collapse_hierarchy(); });
        iSink += iExpandAll.triggered([this]() { expand_hierarchy(); });
        update_actions();
        // (the modes' icons with room for their glows; the glows pulsing, unless turned off (a setting: the app's))
        update_mode_icons();
        iPulseModeIcons = &settings->setting("environment.toolbars.pulse_mode_icons"_s);
        iSink += iPulseModeIcons->changed([this]() { iToolbar.update(); });
    }

    // undo: the scene as it was before a change (a change made by dragging or typing is one change until it ends)
    void scene_editor::begin_change()
    {
        if (iInChange)
            return;
        iInChange = true;
        ++iChanges;
        iUndo_.push_back(*iModel);
        if (iUndo_.size() > MaxUndo)
            iUndo_.erase(iUndo_.begin());
        iRedo_.clear();
    }

    void scene_editor::end_change(bool aStructural)
    {
        if (!iDrag && !iStroke && !iModelingDrag)
            iInChange = false;
        modified();
        update_display(aStructural);
        if (aStructural)
            rebuild_hierarchy();
        update_actions();
        iViewport.update();
        notify_assets_changed();
    }

    // (the active editor's assets (see asset_toolbox) changed)
    void scene_editor::notify_assets_changed()
    {
        if (active() == this && scene_assets_changed())
            scene_assets_changed()();
    }

    void scene_editor::restored()
    {
        notify_assets_changed();
        if (iModelingState)
        {
            auto const node = iModelingState->node();
            if (node < iModel->node_count() && iModel->node(node).has_mesh() && iModel->node(node).mesh() == iModelingState->mesh_index() &&
                iModelingState->mesh_index() < iModel->mesh_count())
                iModelingState->reload(*iModel);
            else
                iModeling.set_checked(false);
        }
        if (iSelection && *iSelection >= iModel->node_count())
            iSelection = std::nullopt;
        std::erase_if(iSelected, [&](node_index n) { return n >= iModel->node_count(); });
        update_display(true);
        iViewport.rebuild();
        rebuild_hierarchy();
        modified();
        update_actions();
        select(iSelection, iSelected, true);
    }

    // The viewport's graph: the scene itself or, if it refers to models (see game::model_component), a copy with them; made 
    // again when the scene's structure (or its components, e.g. a reference) changes, else kept in step: its nodes' 
    // transformations and lights copied.
    void scene_editor::update_display(bool aStructural)
    {
        if (aStructural || !iDisplay)
        {
            std::shared_ptr<scene_graph::scene_graph_3d> display = iModel;
            iDisplayFirst = iModel->node_count();
            iDisplayOwners.clear();
            iModelsWithColliders.clear();
            if (!game::nodes_with_scene_component(*iModel, game::model_component).empty())
            {
                display = std::make_shared<scene_graph::scene_graph_3d>(*iModel);
                std::vector<std::string> warnings;
                iDisplayOwners = game::resolve_model_references(*display, std::filesystem::path{ iPath }.parent_path(), &warnings, &iModelCache, 
                    &iModelsWithColliders);
                if (!warnings.empty())
                    status_bar().set_message(string{ warnings.back() });
            }
            if (display != iDisplay)
            {
                iDisplay = display;
                iViewport.set_graph(std::static_pointer_cast<scene_graph::i_scene_graph>(iDisplay));
            }
            update_hidden();
            return;
        }
        if (iDisplay == iModel)
            return;
        for (node_index n = 0u; n < iModel->node_count() && n < iDisplayFirst; ++n)
            iDisplay->node(n).set_trs(scene_editing::node_trs(iModel->node(n)));
        for (scene_graph::index l = 0u; l < iModel->light_count() && l < iDisplay->light_count(); ++l)
            iDisplay->light(l).set_intensity(iModel->light(l).intensity());
    }

    void scene_editor::modified()
    {
        if (!iModified)
        {
            iModified = true;
            update_title();
        }
        if (!iElement.project().dirty())
            iElement.project().set_dirty();
    }

    void scene_editor::update_title()
    {
        set_title_text(string{ std::filesystem::path{ iPath }.filename().string() + (iModified ? " *" : "") });
        // (Object Explorer shows it changed)
        iElement.project().set_element_modified(iElement, iModified);
        // (revert: to a saved scene that has changed)
        iRevert.enable(iModified && std::filesystem::exists(iPath));
    }

    void scene_editor::update_actions()
    {
        iUndo.enable(!iUndo_.empty());
        iRedo.enable(!iRedo_.empty());
        iDelete.enable(iSelection.has_value());
    }

    scalar scene_editor::grid() const
    {
        return iGrid > 0.0 ? iGrid : 1.0;
    }

    bool scene_editor::snapping() const
    {
        return iSnap.is_checked();
    }

    // the Toolbox (with an IDE, while this is the active editor (its panels are shown)): the brushes in brush mode, else the 
    // IDE's own (see main_window_ex::update_scene_toolbox)
    void scene_editor::update_toolbox()
    {
        iViewport.set_cursor(brush_mode() || paint_mode() ? brush_cursor() : std::nullopt);
        auto const ide = scene_editor_ide();
        if (!ide || !iHierarchy.visible())
            return;
        iBrushes.show(brush_mode());
        iPaintPanel.show(paint_mode());
        if (iModelingPanel)
            iModelingPanel->show(modeling());
        ide->update_scene_toolbox();
    }

    void scene_editor::update_selection_info()
    {
        if (!iSelection)
        {
            iSelectionInfo->set_text(string{ std::to_string(iModel->node_count()) + " nodes" });
            return;
        }
        auto const& node = iModel->node(*iSelection);
        std::string info = node.name().has_value() ? node.name().value().to_std_string() : "node " + std::to_string(*iSelection);
        for (auto const& component : game::scene_components(node))
            info += " [" + component.name() + "]";
        if (iSelected.size() > 1u)
            info += " (+" + std::to_string(iSelected.size() - 1u) + " selected)";
        iSelectionInfo->set_text(string{ info });
    }
}
