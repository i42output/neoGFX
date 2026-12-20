// main_window.hpp
/*
neoGFX Design Studio
Copyright(C) 2020 Leigh Johnston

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

#include <neogfx/tools/DesignStudio/DesignStudio.hpp>

#include <map>

#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/mvc/view_container.hpp>
#include <neogfx/gui/widget/dock.hpp>
#include <neogfx/gui/widget/dockable.hpp>
#include <neogfx/gui/widget/scrollable_widget.hpp>
#include <neogfx/gui/widget/table_view.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/toolbar_button.hpp>
#include <neogfx/gui/widget/tab_page_container.hpp>
#include <neogfx/gui/widget/tab_page.hpp>
#include <neogfx/gui/widget/drop_list.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>
#include <neogfx/app/action.hpp>
#include <neogfx/core/style_sheet.hpp>
#include <neogfx/gui/dialog/settings_dialog.hpp>
#include <neogfx/app/file_dialog.hpp>
#include <neogfx/app/i_clipboard.hpp>
#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/tools/DesignStudio/project_manager.hpp>
#include <neogfx/tools/DesignStudio/project.hpp>
#include <neogfx/tools/DesignStudio/settings.hpp>
#include <neogfx/tools/DesignStudio/i_ide.hpp>
#include "new_project_dialog.hpp"
#include "project_model.hpp"
#include "toolbox_model.hpp"
#include "workflow_model.hpp"
#include "object_model.hpp"
#include <unordered_map>
#include <set>
#include "property_model.hpp"
#include "DesignStudio.ui.hpp"

namespace neogfx::DesignStudio
{
    class main_window_ex : public main_window, public reference_counted<i_ide>, private i_clipboard_sink
    {
    public:
        neolib::i_setting& autoscaleDocks;
        neolib::i_setting& workspaceSize;
        neolib::i_setting& workspacePosition;
        neolib::i_setting& leftDockWidth;
        neolib::i_setting& rightDockWidth;
        neolib::i_setting& bottomDockHeight;
        neolib::i_setting& hiddenPanes;
        neolib::i_setting& paneLayout;
        neolib::i_setting& pulseModeIcons;
        neolib::i_setting& leftDockWeight;
        neolib::i_setting& rightDockWeight;
        neolib::i_setting& bottomDockWeight;
        neolib::i_setting& propertyColumnWidths;
        neolib::i_setting& objectColumnWidths;
        neolib::i_setting& translationColumnWidths;
        neolib::i_setting& workspaceFont;
        neolib::i_setting& subpixelRendering;
        neolib::i_setting& toolbarIconSize;
        neolib::i_setting& themeColor;
        neolib::i_setting& widgetSkin;
        neolib::i_setting& workspaceGridType;
        neolib::i_setting& workspaceGridSize;
        neolib::i_setting& workspaceGridSubdivisions;
        neolib::i_setting& workspaceGridColor;
    public:
        main_window_ex(main_app& aApp, settings& aSettings, project_manager& aProjectManager);
    protected:
        void close() override;
    protected:
        void add_action(uuid const& aMenuId, i_action& aAction) override;
        void add_sub_menu(uuid const& aMenuId, i_menu& aSubMenu) override;
        void add_dockable(i_dockable& aDockable) override;
        i_project_manager& projects() override;
        i_widget& workspace() override;
        i_layout& scene_explorer_layout() override;
        i_layout& scene_properties_layout() override;
        i_layout& scene_toolbox_layout() override;
        i_layout& asset_toolbox_layout() override;
        void show_scene_tabs(bool aScene) override;
        void update_scene_toolbox() override;
    public:
        define_declared_event(PerspectiveChanged, perspective_changed)
        i_string const& perspective() const override;
        void show_editor(i_element& aElement) override;
        void show_output(output_tab aTab) override;
        void clear_output(output_tab aTab) override;
        void write_output(output_tab aTab, i_string const& aText) override;
    private:
        void update_perspective_icons();
        std::optional<std::size_t> find_perspective(std::string_view aTool) const;
        void select_perspective(std::size_t aPerspective);
        void choose_perspective_for(i_element const& aElement);
        void restore_perspective(i_project const& aProject);
    public:
        void set_focused_widget(ng::i_widget& aWidget, ng::focus_reason aFocusReason) override;
    private:
        void select_scene_tabs(bool aScene);
    protected:
        bool can_undo() const override;
        bool can_redo() const override;
        bool can_cut() const override;
        bool can_copy() const override;
        bool can_paste() const override;
        bool can_delete_selected() const override;
        bool can_select_all() const override;
        void undo(i_clipboard& aClipboard) override;
        void redo(i_clipboard& aClipboard) override;
        void cut(i_clipboard& aClipboard) override;
        void copy(i_clipboard& aClipboard) override;
        void paste(i_clipboard& aClipboard) override;
        void delete_selected() override;
        void select_all() override;
    private:
        void init_view_actions(main_app& aApp, settings& aSettings);
        void init_language_menu();
        void init_docks();
        void init_appearance();
        void init_tool_views();
        void init_object_explorer();
        void init_properties();
        void init_translations();
        void init_workspace(main_app& aApp);
        void init_file_actions(main_app& aApp, settings& aSettings, project_manager& aProjectManager);
        void init_panes();
        void init_window_menu(main_app& aApp);
        bool update_editor_windows();
        void activate_editor_window(ng::i_window& aWindow);
        void activate_next_editor_window(bool aForward);
        bool save_changes(i_project const& aProject);
        void close_active_project();
        void close_projects();
        bool open_editor(i_element& aElement);
        void save_editors(i_project& aProject);
        void restore_editors(i_project& aProject);
        void update_docks();
    private:
        void paint_workspace(ng::i_graphics_context& aGc);
        void update_properties();
        std::optional<std::pair<i_project const*, std::uint32_t>> translation_file() const;
        void update_translations();
        void add_translation_row(ng::string const& aSource = {}, ng::string const& aTarget = {}, ng::string const& aContext = {}, ng::string const& aPlurality = {});
        std::optional<std::string> property_attribute(i_property const& aProperty) const;
        std::optional<std::string> property_component_member(i_property const& aProperty, std::uint32_t aComponent) const;
        std::optional<std::string> property_member(i_property const& aProperty) const;
        std::string attribute_text(std::string const& aName, std::optional<std::string> const& aMember = {}) const;
        std::optional<std::string> element_attribute(std::string const& aName, std::optional<std::string> const& aMember = {}) const;
        void write_attribute(std::string const& aName, std::string const& aValue, std::optional<std::string> const& aMember = {});
        std::string property_cell_text(i_property const& aProperty, std::optional<std::uint32_t> aComponent = {}) const;
        bool set_property_attribute(i_property const& aProperty, std::optional<std::uint32_t> aComponent, std::string const& aText);
        void update_property_rows(i_property const& aProperty, std::optional<std::uint32_t> aExceptRow = {});
    private:
        project_manager& iProjectManager;
        ng::dock iLeftDock;
        ng::dock iRightDock;
        ng::dock iBottomDock;
        std::vector<ng::dock*> iNewDocks; // (those of the default size: as first shown, made no narrower than their contents: see update_docks)
        ng::dockable iAssets; // (the asset toolbox (see i_ide::asset_toolbox_layout): above the Toolbox)
        ng::vertical_layout iAssetsLayout;
        ng::dockable iToolbox; // (the elements' tools (the tree), or while a scene editor is active its tools (see show_scene_tabs))
        ng::vertical_layout iToolboxLayout;
        ng::tree_view iToolboxTree;
        ng::layout_manager<ng::scrollable_widget<>> iSceneToolbox; // (scrolled: its size isn't its contents')
        ng::vertical_layout iSceneToolboxLayout;
        ng::dockable iWorkflow;
        ng::dockable iObjects; // Explorer (tabs: Object (the object table: the project's elements) and Scene (a scene editor's hierarchy))
        ng::tab_page iObjectsTab;
        ng::vertical_layout iObjectsTabLayout;
        ng::table_view iObjectTable;
        ng::tab_page iSceneObjectsTab;
        ng::vertical_layout iSceneObjectsTabLayout;
        ng::dockable iProperties; // (tabs: Object (the property table), Scene (a scene editor's inspector) and Translations (the translation table))
        ng::dockable iOutput; // (tabs: Build (a build's) and App (a program's) (see i_ide::write_output): shown with the Code perspective)
        ng::tab_page iBuildOutputTab;
        ng::vertical_layout iBuildOutputTabLayout;
        ng::text_edit iBuildOutputText;
        ng::tab_page iProgramOutputTab;
        ng::vertical_layout iProgramOutputTabLayout;
        ng::text_edit iProgramOutputText;
        std::vector<std::pair<ng::dockable*, std::unique_ptr<ng::action>>> iPaneActions; // (View|Panes: each pane shown or hidden)
        ng::tab_page iPropertiesTab;
        ng::vertical_layout iPropertiesTabLayout;
        ng::table_view iPropertyTable;
        ng::tab_page iScenePropertiesTab;
        ng::vertical_layout iScenePropertiesTabLayout;
        ng::layout_manager<ng::scrollable_widget<>> iSceneProperties; // (scrolled: its size isn't its contents' (see scene_properties_layout))
        ng::vertical_layout iScenePropertiesLayout;
        ng::i_window const* iSceneWindow = nullptr; // (the window that last showed the Scene tabs (a scene editor, as it was activated))
        ng::tab_page iTranslationsTab;
        ng::vertical_layout iTranslationsTabLayout;
        ng::horizontal_layout iTranslationLanguageLayout;
        ng::drop_list iTranslationLanguage;
        ng::line_edit iNewTranslationLanguage;
        ng::push_button iAddTranslationLanguage;
        ng::table_view iTranslationTable;
        ng::horizontal_layout iWorkspaceLayout;
        ng::mvc::scrollable_view_container iWorkspace;
        ng::texture iBackgroundTexture1;
        ng::texture iBackgroundTexture2;
        // the perspectives (the element libraries' App elements: an app or a game of each kind; and Code), one chosen at a time: toolbar 
        // buttons (icons; their tooltips say what they do) at the end of the standard toolbar, after a separator (see init_tool_views)
        std::vector<ng::string> iPerspectiveTools; // (their App element types; Code: "code")
        std::vector<ng::texture> iPerspectiveIcons; // (their SVGs, else their (outlined) element icons: see update_perspective_icons)
        std::vector<bool> iPerspectiveIconsOutlined;
        // (the editors last active: a scene editor (its scene), a code (or script) editor (its source file or script) and a GUI editor 
        // (a top-level window or dialog on the design surface): 
        // made active again when their perspective is chosen again)
        weak_ref_ptr<i_element> iLastSceneEditor;
        weak_ref_ptr<i_element> iLastCodeEditor;
        weak_ref_ptr<i_element> iLastGuiEditor;
        bool iSceneTabs = false; // (see select_scene_tabs)
        bool iSelectingPerspective = false; // (see select_perspective)
        std::vector<std::unique_ptr<ng::action>> iPerspectiveActions;
        std::vector<std::unique_ptr<ng::toolbar_button>> iPerspectiveButtons;
        std::vector<ng::toolbar_button*> iCodeButtons; // (the toolbar's, shown with the Code perspective: see id::CodeToolbar)
        std::vector<ng::texture> iPerspectiveGlows; // (the chosen one's icon's glow, drawn around it: see update_perspective_icons)
        ng::scalar iPerspectiveGlowMargin = 0.0; // (the glows' margin around the buttons' images (pixels))
        ng::scalar iPerspectiveImageExtent = 0.0; // (the buttons' images' size (pixels))
        std::optional<ng::widget_timer> iGlowAnimator; // (the chosen perspective's glow pulsing (unless turned off: a setting))
        // (placing a tool from the Toolbox: the keyboard grabbed, so that Escape deselects it wherever the focus is (in any window))
        struct tool_placement_keys : ng::i_keyboard_handler
        {
            std::function<void()> OnEscape;
            ~tool_placement_keys()
            {
                if (ng::service<ng::i_keyboard>().is_keyboard_grabbed_by(*this))
                    ng::service<ng::i_keyboard>().ungrab_keyboard(*this);
            }
            bool key_pressed(ng::scan_code_e aScanCode, ng::key_code_e, ng::key_modifier) override
            {
                if (aScanCode != ng::ScanCode_ESCAPE || !OnEscape)
                    return false;
                OnEscape();
                return true;
            }
            bool key_released(ng::scan_code_e, ng::key_code_e, ng::key_modifier) override { return false; }
            bool text_input(ng::i_string const&) override { return false; }
            bool sys_text_input(ng::i_string const&) override { return false; }
        } iToolPlacementKeys;
        ng::string iPerspective;
        toolbox_model iToolboxModel;
        toolbox_presentation_model iToolboxPresentationModel;
        workflow_model iWorkflowModel;
        workflow_presentation_model iWorkflowPresentationModel;
        object_model iObjectModel;
        object_presentation_model iObjectPresentationModel;
        property_model iPropertyModel;
        property_presentation_model iPropertyPresentationModel;
        weak_ref_ptr<i_element> iPropertyElement;
        bool iUpdatingProperties = false;
        bool iPropertiesNeedUpdate = false;
        bool iPropertyDialogOpen = false;
        std::map<ng::item_presentation_model_index, std::unique_ptr<ng::push_button>> iPropertyDialogButtons; // "..." before the text (or in-place editor) of a font property's row or a color or font property's row being edited
        std::optional<ng::widget_timer> iPropertiesUpdater;
        // the editors' windows (nested in the workspace): listed by the Window menu (the last of its items) and, the code and script 
        // editors, when maximized, by the workspace's tab bar (see update_editor_windows)
        struct editor_window
        {
            ng::i_window* window;
            std::unique_ptr<ng::action> action;
            bool tab; // (it has a tab: the tabs are in the same order)
        };
        std::vector<editor_window> iEditorWindows;
        bool iUpdatingEditorTabs = false; // (a tab selected by us, not by a click)
        ng::i_window* iEditorWindowChosen = nullptr; // (by the Window menu or a tab: activated once that is done with)
        std::optional<ng::widget_timer> iEditorWindowsUpdater;
        // (the window closed, or File|Exit, with changes that haven't been saved: not until what to do with them has been asked)
        bool iExitAsked = false;
        bool iExiting = false;
        ng::sink iSink;
        ng::sink iPropertySink; // property_changed of the properties shown in the Properties toolbox
        std::unordered_map<i_property const*, std::vector<std::uint32_t>> iPropertyRows; // the rows (item model) showing each property's value (its own and its components')
        std::optional<ng::dimension> iPropertyColumnWidth; // the Properties toolbox's columns' width when evenly distributed (see distribute_columns)
        bool iPropertyColumnsResized = false;
        bool iPropertyColumnsDistributed = false;
        std::optional<ng::dimension> iObjectColumnWidth; // Object Explorer's columns' width when evenly distributed (see distribute_columns)
        bool iObjectColumnsResized = false;
        bool iObjectColumnsDistributed = false;
        std::optional<ng::dimension> iTranslationColumnWidth; // the Translations tab's columns' width when evenly distributed (see distribute_columns)
        bool iTranslationColumnsResized = false;
        bool iTranslationColumnsDistributed = false;
        std::unordered_map<i_property const*, std::string> iPropertyMembers; // the member element (e.g. ".text_widget") whose widget a property shown is a property of (if it isn't the element's own)
        ng::item_model iTranslationModel; // (columns: source, translation, context, plurality; the last row is for a new translation)
        ng::item_presentation_model iTranslationPresentationModel;
        std::optional<std::pair<i_project const*, std::uint32_t>> iTranslationFile; // the .nrc file whose translations are shown (the selected element's)
        std::vector<ng::string> iTranslationLanguages; // (the language drop list's)
        std::optional<ng::string> iTranslationLanguageChosen; // (shown if the file has translations into it)
        std::optional<ng::string> iTranslationLanguageShown; // (the language whose translations the table shows)
        bool iUpdatingTranslations = false;
        bool iTranslationsNeedUpdate = false;
        bool iTranslationRowNeeded = false;
        bool iDesignSurfaceNeedsUpdate = false; // (its texts in the project's design language: see update_translations)
        std::vector<std::pair<ng::string, std::unique_ptr<ng::action>>> iLanguageActions; // (View | Language)
        std::vector<std::pair<std::string, std::unique_ptr<ng::action>>> iRecentProjects; // (File | Recent Projects: each's file (none: not in the menu) and its action)
        std::set<i_property const*> iChangedProperties; // changed since their rows were last updated (a batch update every 20ms: see iPropertiesUpdater); emptied if their object is destroyed before then
    };
}

