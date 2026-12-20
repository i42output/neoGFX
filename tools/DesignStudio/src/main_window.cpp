// main_window.cpp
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

#include <neogfx/gfx/utility.hpp>
#include <neogfx/tools/DesignStudio/DesignStudio.hpp>
#include <neogfx/tools/DesignStudio/context_menu.hpp>
#include <neogfx/tools/DesignStudio/i_node.hpp>
#include <neogfx/tools/DesignStudio/i_script_highlighter.hpp>
#include "main_window.hpp"
#include "../element_libraries/default/src/editor_panels.hpp"
#include "widget_caddy.hpp"
#include <neogfx/gui/dialog/color_dialog.hpp>
#include <neogfx/gui/dialog/font_dialog.hpp>
#include <neogfx/gui/dialog/gradient_dialog.hpp>
#include <neogfx/gui/widget/progress_bar.hpp>
#include <neogfx/gui/widget/i_skin_manager.hpp>
#include <neogfx/app/event_processing_context.hpp>
#include <cctype>
#include <algorithm>
#include <sstream>
#include <map>
#include <chrono>
#include <cmath>
#include <numbers>
#include <boost/algorithm/string/predicate.hpp>

namespace neogfx::DesignStudio
{
    namespace
    {
        // what a perspective shows: the GUI editors (an app), the scene editors (a game) or the code and script editors (Code)
        enum class perspective_kind { Gui, Scene, Code };
        perspective_kind perspective_kind_of(std::string_view aTool)
        {
            return aTool == "code" ? perspective_kind::Code : 
                aTool.find("game") != std::string_view::npos ? perspective_kind::Scene : perspective_kind::Gui;
        }
        // (an element whose editor is a code editor)
        bool is_code(i_element const& aElement)
        {
            return aElement.group() == element_group::SourceFile || aElement.group() == element_group::Script;
        }

        // loading .nrc files can take a while: a wait cursor and a splash showing progress whilst loading (it is modal (the rest of the 
        // user interface can't be used meanwhile) and events are processed as elements are loaded so that it is shown); the bar is a 
        // fixed width and the splash is sized to fit it and its text and kept centred
        class loading_popup
        {
        public:
            loading_popup(ng::i_window& aParent, i_project_manager& aProjectManager) :
                iCursor{ aParent, ng::mouse_system_cursor::Wait },
                iPopup{ aParent, ng::window_style::SplashScreen | ng::window_style::Modal },
                iProgress{ iPopup.client_layout() },
                iEpc{ "neogfx::DesignStudio::loading_popup" },
                iLastProcessed{ std::chrono::steady_clock::now() }
            {
                iPopup.client_layout().set_padding(ng::padding{ 16.0_dip });
                iProgress.set_text("Loading %pct%%%"_t);
                iProgress.text_label().set_size_hint(ng::size_hint{ "Loading 100%"_t }); // (so that the bar doesn't change size as the value does)
                iProgress.bar_widget().set_minimum_width(320.0_dip);
                iPopup.center_on_parent();
                iEpc.process_events();
                iSink = aProjectManager.project_loading([this](i_project&, std::uint32_t aElementsLoaded, std::uint32_t aElementCount)
                {
                    iProgress.set_value(std::round(aElementsLoaded * 100.0 / std::max(aElementCount, 1u)));
                    if (std::chrono::steady_clock::now() - iLastProcessed >= std::chrono::milliseconds{ 50 })
                    {
                        iPopup.center_on_parent(); // (sized to fit (e.g. its text being wider) and centred)
                        iEpc.process_events();
                        iLastProcessed = std::chrono::steady_clock::now();
                    }
                });
            }
        private:
            ng::scoped_mouse_cursor iCursor;
            ng::window iPopup;
            ng::progress_bar iProgress;
            ng::event_processing_context iEpc;
            std::chrono::steady_clock::time_point iLastProcessed;
            ng::sink iSink;
        };

        // a table's columns' widths as its header's section buttons are (they are resized (e.g. by the user dragging a separator) before 
        // the sections' widths are: see header_view::panes_resized); the first includes half the cell spacing (see header_view::section_width)
        std::vector<ng::dimension> column_widths(ng::table_view& aTable)
        {
            auto& header = aTable.column_header();
            std::vector<ng::dimension> result;
            for (std::uint32_t section = 0u; section < header.section_count() && section < header.layout().count(); ++section)
            {
                auto const& button = header.layout().get_widget_at(section);
                result.push_back(button.has_fixed_size() ? button.fixed_size().cx : button.extents().cx);
            }
            if (!result.empty())
                result[0] -= aTable.presentation_model().cell_spacing(aTable).cx / 2.0;
            return result;
        }

        // a table's columns' widths as saved: a two column table's as a size (the Properties toolbox's and Object Explorer's), others' as 
        // text (the widths separated by spaces, e.g. the Translations tab's)
        void save_column_widths(neolib::i_setting& aSaved, std::vector<ng::dimension> const& aWidths)
        {
            if (aWidths.size() == 2u)
                aSaved.set_value(ng::size{ aWidths[0], aWidths[1] });
            else
            {
                std::ostringstream text;
                for (std::size_t col = 0u; col < aWidths.size(); ++col)
                    text << (col != 0u ? " " : "") << aWidths[col];
                aSaved.set_value(ng::string{ text.str() });
            }
        }

        std::vector<ng::dimension> saved_column_widths(neolib::i_setting& aSaved, std::uint32_t aColumns)
        {
            if (aColumns == 2u)
            {
                auto const saved = aSaved.value<ng::size>();
                return { saved.cx, saved.cy };
            }
            std::vector<ng::dimension> result;
            std::istringstream text{ aSaved.value<ng::string>().to_std_string() };
            for (ng::dimension width; text >> width;)
                result.push_back(width);
            return result;
        }

        // whether a table's columns have been resized by the user since they were given the same width (aWidth)
        bool columns_resized(ng::table_view& aTable, std::optional<ng::dimension> const& aWidth)
        {
            if (!aWidth)
                return false;
            for (auto const width : column_widths(aTable))
                if (std::abs(width - *aWidth) > 1.0)
                    return true;
            return false;
        }

        // set while a table's columns are given their widths (see distribute_columns): not resized by the user
        thread_local bool tDistributingColumns = false;

        // a table's column widths, once the user has resized them, saved (hidden setting) for the next session as they change 
        // (see distribute_columns)
        void save_columns(ng::table_view& aTable, std::optional<ng::dimension> const& aWidth, bool& aResized, neolib::i_setting& aSaved)
        {
            if (tDistributingColumns || aTable.column_header().section_count() < 2u || (!aResized && !columns_resized(aTable, aWidth)))
                return;
            aResized = true;
            save_column_widths(aSaved, column_widths(aTable));
        }

        // a table's columns are given their initial widths, once (when the table has been laid out and is visible: false until then): as 
        // the user last left them (aSaved, see save_columns) or the same width (whatever the width of their contents) sharing the table's 
        // width; their widths are then saved as the user resizes them (aWidth: the width given them; aResized: set once the user has 
        // resized them (or they are as the user left them); aSink: their header's sections' buttons' sizes are watched)
        bool distribute_columns(ng::table_view& aTable, std::optional<ng::dimension>& aWidth, bool& aResized, neolib::i_setting& aSaved, 
            ng::sink& aSink)
        {
            auto& header = aTable.column_header();
            auto const columns = header.section_count();
            if (!aTable.effectively_visible() || columns < 2u || header.layout().count() < columns)
                return false;
            // (the header's total width (see header_view::total_width) is the columns' widths plus half a separator before the first 
            // column and a separator between each two)
            auto const width = std::floor((aTable.client_rect(false).cx - header.separator_width() * (columns - 0.5)) / columns);
            if (width <= 0.0)
                return false;
            {
                neolib::scoped_flag sf{ tDistributingColumns };
                if (!aSaved.is_default())
                {
                    auto const saved = saved_column_widths(aSaved, columns);
                    aResized = true;
                    for (std::uint32_t col = 0u; col < columns && col < saved.size(); ++col)
                        header.set_section_width(col, std::floor(saved[col]));
                }
                else
                {
                    aWidth = width;
                    for (std::uint32_t col = 0u; col < columns; ++col)
                        header.set_section_width(col, width);
                }
            }
            for (std::uint32_t col = 0u; col < columns; ++col)
                aSink += ng::get_property(header.layout().get_widget_at(col), "FixedSize").property_changed(
                    [&aTable, &aWidth, &aResized, &aSaved](ng::property_variant const&) { save_columns(aTable, aWidth, aResized, aSaved); });
            return true;
        }

        // (attributes and the object properties (and property components) associated with them: see nrc_attributes)
        using nrc_attributes::attribute_name_of;
        using nrc_attributes::property_name_of;
        using nrc_attributes::member_name_of;

        // the components (as .nrc attribute value items) of an unset geometry property as it effectively is: an unset maximum size is 
        // unbounded, an unset fixed size is the current size, the others are what the object has (e.g. its minimum size from its contents)
        std::vector<std::string> effective_geometry_items(i_geometry const& aGeometry, std::string const& aProperty)
        {
            std::string text;
            if (aProperty == "MaximumSize")
                return { "max", "max" };
            else if (aProperty == "MinimumSize")
                text = property_text(aGeometry.minimum_size());
            else if (aProperty == "FixedSize")
                text = property_text(aGeometry.extents());
            else if (aProperty == "Weight")
                text = property_text(aGeometry.weight());
            else if (aProperty == "Padding")
                text = property_text(aGeometry.padding());
            else if (aProperty == "SizePolicy")
                text = property_text(aGeometry.size_policy());
            std::vector<std::string> result;
            for (auto const& token : property_text_tokens(text, ','))
                result.push_back(token == "inf" ? "max" : token);
            return result;
        }

        // an .nrc attribute value's items (e.g. "[ 42px 3cm ]": "42px" and "3cm"; strings unquoted)
        std::vector<std::string> attribute_items(std::string const& aValue)
        {
            std::vector<std::string> result;
            for (auto const& item : nrc_attributes::items(aValue))
                result.push_back(nrc_attributes::unquote(item));
            return result;
        }

        // an .nrc attribute value from items (as entered: a length's units are kept, e.g. "42 px" is "42px"); strings are quoted
        std::string attribute_value(std::vector<std::string> const& aItems, bool aStrings)
        {
            std::vector<std::string> values;
            for (auto const& item : aItems)
            {
                std::string value;
                if (aStrings)
                {
                    value = "\"";
                    for (auto ch : item)
                        switch (ch)
                        {
                        case '\"': value += "\\\""; break;
                        case '\\': value += "\\\\"; break;
                        case '\n': value += "\\n"; break;
                        case '\r': value += "\\r"; break;
                        case '\t': value += "\\t"; break;
                        default: value += ch; break;
                        }
                    value += "\"";
                }
                else
                    for (auto ch : item)
                        if (ch != ' ' && ch != '\t')
                            value += ch;
                values.push_back(value);
            }
            if (values.size() == 1u)
                return values[0];
            std::string result = "[";
            for (auto const& value : values)
                result += " " + value;
            return result + " ]";
        }
    }

    class compact_tree_view : public ng::tree_view
    {
    public:
        using ng::tree_view::tree_view;
    public:
        size minimum_size(optional_size const& aAvailableSpace = {}) const override
        {
            return ng::tree_view::minimum_size(aAvailableSpace) + total_item_area(*this);
        }
    public:
        void model_changed() override
        {
            ng::tree_view::model_changed();
            update_layout(true, true);
        }
        void presentation_model_changed() override
        {
            ng::tree_view::presentation_model_changed();
            update_layout(true, true);
        }
        void tree_changed() override
        {
            ng::tree_view::tree_changed();
            update_layout(true, true);
        }
    };

    namespace
    {
        // a dock's width or height: if it is the default, which the settings (made before there is a window) scaled for the first display, 
        // scaled for the window's
        ng::size dock_size(ng::i_units_context const& aWindow, neolib::i_setting const& aSetting)
        {
            auto const extent = aSetting.value<double>();
            return ng::size{ !aSetting.is_default() ? extent : 
                std::round(extent * aWindow.dpi_scale_factor() / ng::service<ng::i_surface_manager>().display().dpi_scale_factor()) };
        }
    }

    main_window_ex::main_window_ex(main_app& aApp, settings& aSettings, project_manager& aProjectManager) :
        main_window{ aApp },
        iProjectManager{ aProjectManager },
        autoscaleDocks{ aSettings.setting("environment.windows_and_tabs.autoscale_docks"_s) },
        workspaceSize{ aSettings.setting("environment.windows_and_tabs.workspace_size"_s) },
        workspacePosition{ aSettings.setting("environment.windows_and_tabs.workspace_position"_s) },
        leftDockWidth{ aSettings.setting("environment.windows_and_tabs.left_dock_width"_s) },
        rightDockWidth{ aSettings.setting("environment.windows_and_tabs.right_dock_width"_s) },
        bottomDockHeight{ aSettings.setting("environment.windows_and_tabs.bottom_dock_height"_s) },
        hiddenPanes{ aSettings.setting("environment.windows_and_tabs.hidden_panes"_s) },
        paneLayout{ aSettings.setting("environment.windows_and_tabs.pane_layout"_s) },
        pulseModeIcons{ aSettings.setting("environment.toolbars.pulse_mode_icons"_s) },
        leftDockWeight{ aSettings.setting("environment.windows_and_tabs.left_dock_weight"_s) },
        rightDockWeight{ aSettings.setting("environment.windows_and_tabs.right_dock_weight"_s) },
        bottomDockWeight{ aSettings.setting("environment.windows_and_tabs.bottom_dock_weight"_s) },
        propertyColumnWidths{ aSettings.setting("environment.windows_and_tabs.property_column_widths"_s) },
        objectColumnWidths{ aSettings.setting("environment.windows_and_tabs.object_column_widths"_s) },
        translationColumnWidths{ aSettings.setting("environment.windows_and_tabs.translation_column_widths"_s) },
        workspaceFont{ aSettings.setting("environment.fonts_and_colors.workspace_font"_s) },
        subpixelRendering{ aSettings.setting("environment.fonts_and_colors.subpixel"_s) },
        toolbarIconSize{ aSettings.setting("environment.toolbars.icon_size"_s) },
        themeColor{ aSettings.setting("environment.fonts_and_colors.theme"_s) },
        widgetSkin{ aSettings.setting("environment.general.skin"_s) },
        workspaceGridType{ aSettings.setting("environment.workspace.grid_type"_s) },
        workspaceGridSize{ aSettings.setting("environment.workspace.grid_size"_s) },
        workspaceGridSubdivisions{ aSettings.setting("environment.workspace.grid_subdivisions"_s) },
        workspaceGridColor{ aSettings.setting("environment.workspace.grid_color"_s) },
        iLeftDock{ dock_layout(ng::dock_area::Left), ng::dock_area::Left, dock_size(*this, leftDockWidth), ng::size{ leftDockWeight.value<double>() } },
        iRightDock{ dock_layout(ng::dock_area::Right), ng::dock_area::Right, dock_size(*this, rightDockWidth), ng::size{ rightDockWeight.value<double>() } },
        iBottomDock{ dock_layout(ng::dock_area::Bottom), ng::dock_area::Bottom, dock_size(*this, bottomDockHeight), ng::size{ bottomDockWeight.value<double>() } },
        iAssets{ ng::make_dockable<ng::widget<>>("Assets"_t, ng::dock_area::Left) },
        iAssetsLayout{ iAssets.docked_widget<ng::widget<>>() },
        iToolbox{ ng::make_dockable<ng::widget<>>("Toolbox"_t, ng::dock_area::Left) },
        iToolboxLayout{ iToolbox.docked_widget<ng::widget<>>() },
        iToolboxTree{ iToolboxLayout, true, ng::frame_style::NoFrame },
        iSceneToolbox{ iToolboxLayout },
        iSceneToolboxLayout{ iSceneToolbox },
        iWorkflow{ ng::make_dockable<ng::list_view>("Workflow"_t, ng::dock_area::Left, true, ng::frame_style::NoFrame) },
        iObjects{ ng::make_dockable<ng::tab_page_container<>>("Explorer"_t, ng::dock_area::Right, false, ng::tab_container_style::TabAlignmentTop) },
        iObjectsTab{ iObjects.docked_widget<ng::tab_page_container<>>(), "Object"_t },
        iObjectsTabLayout{ iObjectsTab },
        iObjectTable{ iObjectsTabLayout, true, ng::frame_style::NoFrame },
        iSceneObjectsTab{ iObjects.docked_widget<ng::tab_page_container<>>(), "Scene"_t },
        iSceneObjectsTabLayout{ iSceneObjectsTab },
        iProperties{ ng::make_dockable<ng::tab_page_container<>>("Properties"_t, ng::dock_area::Right, false, ng::tab_container_style::TabAlignmentTop) },
        iOutput{ ng::make_dockable<ng::tab_page_container<>>("Output"_t, ng::dock_area::Bottom, false, ng::tab_container_style::TabAlignmentBottom) },
        iBuildOutputTab{ iOutput.docked_widget<ng::tab_page_container<>>(), "Build"_t },
        iBuildOutputTabLayout{ iBuildOutputTab },
        iBuildOutputText{ iBuildOutputTabLayout, ng::text_edit_caps::MultiLine, ng::frame_style::NoFrame },
        iProgramOutputTab{ iOutput.docked_widget<ng::tab_page_container<>>(), "App"_t },
        iProgramOutputTabLayout{ iProgramOutputTab },
        iProgramOutputText{ iProgramOutputTabLayout, ng::text_edit_caps::MultiLine, ng::frame_style::NoFrame },
        iPropertiesTab{ iProperties.docked_widget<ng::tab_page_container<>>(), "Object"_t },
        iPropertiesTabLayout{ iPropertiesTab },
        iPropertyTable{ iPropertiesTabLayout, true, ng::frame_style::NoFrame },
        iScenePropertiesTab{ iProperties.docked_widget<ng::tab_page_container<>>(), "Scene"_t },
        iScenePropertiesTabLayout{ iScenePropertiesTab },
        iSceneProperties{ iScenePropertiesTabLayout },
        iScenePropertiesLayout{ iSceneProperties },
        iTranslationsTab{ iProperties.docked_widget<ng::tab_page_container<>>(), "Translations"_t },
        iTranslationsTabLayout{ iTranslationsTab },
        iTranslationLanguageLayout{ iTranslationsTabLayout },
        iTranslationLanguage{ iTranslationLanguageLayout },
        iNewTranslationLanguage{ iTranslationLanguageLayout },
        iAddTranslationLanguage{ iTranslationLanguageLayout, "Add Language"_t },
        iTranslationTable{ iTranslationsTabLayout, true, ng::frame_style::NoFrame },
        iWorkspaceLayout{ client_layout() },
        iWorkspace{ iWorkspaceLayout },
        iBackgroundTexture1{ ng::image{ ":/neogfx/DesignStudio/resources/neoGFX.png" } },
        iBackgroundTexture2{ ng::image{ ":/neogfx/DesignStudio/resources/logo_i42.png" } },
        iToolboxPresentationModel{ aProjectManager },
        iWorkflowPresentationModel{ aProjectManager },
        iObjectPresentationModel{ aProjectManager }
    {
        hide();

        init_view_actions(aApp, aSettings);
        init_language_menu();
        init_docks();
        init_appearance();
        init_tool_views();
        init_object_explorer();
        init_properties();
        init_translations();
        init_workspace(aApp);
        init_window_menu(aApp);
        init_file_actions(aApp, aSettings, aProjectManager);

        activate();
    }

    // View menu: toolbar, status bar and layout icons
    void main_window_ex::init_view_actions(main_app& aApp, settings& aSettings)
    {
        aApp.actionShowStandardToolbar.checked([&]() { standardToolbar.show(); });
        aApp.actionShowStandardToolbar.unchecked([&]() { standardToolbar.hide(); });
        aApp.actionShowStatusBar.checked([&]() { statusBar.show(); });
        aApp.actionShowStatusBar.unchecked([&]() { statusBar.hide(); });

        auto& showLayoutIcons = aSettings.setting("environment.workspace.show_layout_icons"_s);
        aApp.actionShowLayoutIcons.set_checked(showLayoutIcons.value<bool>(true));
        aApp.actionShowLayoutIcons.checked([&showLayoutIcons]() { if (!showLayoutIcons.value<bool>(true)) showLayoutIcons.set_value(true); });
        aApp.actionShowLayoutIcons.unchecked([&showLayoutIcons]() { if (showLayoutIcons.value<bool>(true)) showLayoutIcons.set_value(false); });
        auto showLayoutIconsChanged = [&aApp, &showLayoutIcons]()
        {
            aApp.actionShowLayoutIcons.set_checked(showLayoutIcons.value<bool>(true));
        };
        showLayoutIcons.changing(showLayoutIconsChanged);
        showLayoutIcons.changed(showLayoutIconsChanged);
    }

    // View | Language: Design Studio's language (one it has translations (.xneol files beside it) into, or untranslated), changed at once
    void main_window_ex::init_language_menu()
    {
        // (the language translated into: the app's language or, failing that, its primary language (e.g. "de" for "de-AT"))
        auto update_checks = [this]()
        {
            std::string const current = ng::service<ng::i_app>().language().to_std_string();
            ng::action* checked = iLanguageActions[0].second.get();
            for (auto const& candidate : { current, current.substr(0, current.find('-')) })
            {
                auto const match = std::find_if(iLanguageActions.begin(), iLanguageActions.end(), [&](auto const& aLanguageAction)
                    { return !aLanguageAction.first.empty() && boost::iequals(aLanguageAction.first.to_std_string(), candidate); });
                if (match != iLanguageActions.end())
                {
                    checked = match->second.get();
                    break;
                }
            }
            for (auto& languageAction : iLanguageActions)
                languageAction.second->set_checked(languageAction.second.get() == checked);
        };
        auto add_language = [&](ng::string const& aLanguage, ng::string const& aText)
        {
            auto& languageAction = *iLanguageActions.emplace_back(aLanguage, std::make_unique<ng::action>(aText)).second;
            languageAction.set_checkable(true);
            menuLanguage.add_action(languageAction);
            iSink += languageAction.triggered([aLanguage, update_checks]()
            {
                ng::service<ng::i_app>().set_language(aLanguage);
                ng::service<ng::i_app>().save_language();
                update_checks();
            });
        };
        add_language(ng::string{}, "Untranslated"_t);
        for (auto const& language : ng::service<ng::i_app>().languages())
            add_language(ng::string{ language }, ng::string{ ng::language_name(language).to_std_string() + " [" + language.to_std_string() + "]" });
        iSink += ng::service<ng::i_app>().language_changed(update_checks);
        update_checks();
    }

    // the window's size and position, the docks and their dockables (with their sizes/weights saved in the settings)
    void main_window_ex::init_docks()
    {
        if (!workspaceSize.is_default())
            set_extents(workspaceSize.value<ng::size>());
        if (!workspacePosition.is_default())
            move(workspacePosition.value<ng::point>());
        else
            center(false);

        if (leftDockWidth.is_default())
            iNewDocks.push_back(&iLeftDock);
        if (rightDockWidth.is_default())
            iNewDocks.push_back(&iRightDock);

        // todo: tidier way of doing this...
        dock_layout(ng::layout_position::Center).set_weight(ng::size{ 1.0 } - iLeftDock.parent_layout().weight() - iRightDock.parent_layout().weight());
        // (the bottom dock is beneath the others (in the rows that they, with the workspace, are one of))
        auto& dockRow = dock_layout(ng::layout_position::Center).parent_layout();
        dockRow.set_weight(ng::size{ 1.0 } - iBottomDock.parent_layout().weight());
        iLeftDock.hide();
        iRightDock.hide();
        iBottomDock.hide();

        auto autoscaleDocksChanged = [&]()
        {
            dock_layout(ng::layout_position::Center).parent_layout().fix_weightings();
            dock_layout(ng::layout_position::Center).parent_layout().set_autoscale(autoscaleDocks.value<bool>(true) ? ng::autoscale::Active : ng::autoscale::Default);
            dock_layout(ng::layout_position::Center).parent_layout().parent_layout().fix_weightings();
            dock_layout(ng::layout_position::Center).parent_layout().parent_layout().set_autoscale(autoscaleDocks.value<bool>(true) ? ng::autoscale::Active : ng::autoscale::Default);
        };
        autoscaleDocks.changing(autoscaleDocksChanged);
        autoscaleDocks.changed(autoscaleDocksChanged);
        dockRow.set_autoscale(autoscaleDocks.value<bool>(true) ? ng::autoscale::Active : ng::autoscale::Default);
        dockRow.parent_layout().set_autoscale(autoscaleDocks.value<bool>(true) ? ng::autoscale::Active : ng::autoscale::Default);

        ng::get_property(mainWindow, "Size").property_changed([&](const ng::property_variant& aValue)
        {
            workspaceSize.set_value(std::get<ng::size>(aValue));
        });
        ng::get_property(mainWindow, "Position").property_changed([&](const ng::property_variant& aValue)
        {
            workspacePosition.set_value(std::get<ng::point>(aValue));
        });
        ng::get_property(iLeftDock.parent_layout(), "Size").property_changed([&](const ng::property_variant& aValue)
        {
            leftDockWidth.set_value(std::get<ng::size>(aValue).cx);
        });
        ng::get_property(iRightDock.parent_layout(), "Size").property_changed([&](const ng::property_variant& aValue)
        {
            rightDockWidth.set_value(std::get<ng::size>(aValue).cx);
        });
        ng::get_property(iBottomDock.parent_layout(), "Size").property_changed([&](const ng::property_variant& aValue)
        {
            bottomDockHeight.set_value(std::get<ng::size>(aValue).cy);
        });
        ng::get_property(iLeftDock.parent_layout(), "Weight").property_changed([&](const ng::property_variant& aValue)
        {
            if (aValue != ng::none)
                leftDockWeight.set_value(std::get<ng::size>(aValue).cx);
        });
        ng::get_property(iRightDock.parent_layout(), "Weight").property_changed([&](const ng::property_variant& aValue)
        {
            if (aValue != ng::none)
                rightDockWeight.set_value(std::get<ng::size>(aValue).cx);
        });
        ng::get_property(iBottomDock.parent_layout(), "Weight").property_changed([&](const ng::property_variant& aValue)
        {
            if (aValue != ng::none)
                bottomDockWeight.set_value(std::get<ng::size>(aValue).cy);
        });

        iAssets.set_weight(ng::size{ 2.0 });
        iToolbox.set_weight(ng::size{ 3.0 });
        iWorkflow.set_weight(ng::size{ 1.0 });

        iAssets.dock(iLeftDock);
        iToolbox.dock(iLeftDock);
        iWorkflow.dock(iLeftDock);
        iObjects.dock(iRightDock);
        iProperties.dock(iRightDock);
        iOutput.dock(iBottomDock);
        init_panes();

        // (its tabs, chosen as something is run (see show_output), don't take the focus from the editor)
        iOutput.docked_widget<ng::tab_page_container<>>().set_focus_policy(ng::focus_policy::NoFocus);
        iBuildOutputTabLayout.set_padding(ng::padding{});
        iProgramOutputTabLayout.set_padding(ng::padding{});
        for (auto* output : { &iBuildOutputText, &iProgramOutputText })
        {
            output->set_read_only(true);
            output->set_word_wrap(false);
            output->set_minimum_size(ng::size{ 128.0_dip, 48.0_dip });
        }
        auto& codingFont = ng::ref_ptr<ng::i_settings>{ ng::service<ng::i_app>() }->setting("environment.fonts_and_colors.coding_font"_s);
        auto codingFontChanged = [this, &codingFont]()
        {
            for (auto* output : { &iBuildOutputText, &iProgramOutputText })
                output->set_font(ng::font{ codingFont.value<ng::font_info>(true) });
        };
        iSink += codingFont.changing(codingFontChanged);
        iSink += codingFont.changed(codingFontChanged);
        codingFontChanged();

        iAssetsLayout.set_padding(ng::padding{});
        iToolboxLayout.set_padding(ng::padding{});
        iSceneToolboxLayout.set_padding(ng::padding{});
        iSceneToolbox.set_size_policy(ng::size_constraint::Expanding);
        // (the scene editor's tools scroll (a vertical scrollbar when they are taller than the Toolbox), so the Toolbox (and the docks 
        // beside it) doesn't change size with what they show)
        iSceneToolbox.set_minimum_size(ng::size{ 32.0_dip, 32.0_dip });
        iSceneToolbox.hide();
        iToolboxTree.enable_drag_drop_source();
        iWorkflow.docked_widget<ng::list_view>().enable_drag_drop_source();

        ng::i_layout& mainLayout = client_layout();
        mainLayout.set_padding(ng::padding{});
        mainLayout.set_spacing(ng::size{});
    }

    // appearance settings: font, subpixel rendering, toolbar icon size, theme colour and workspace grid
    void main_window_ex::init_appearance()
    {
        auto fontChanged = [&]()
        {
            ng::service<ng::i_app>().current_style().set_font_info(workspaceFont.value<ng::font_info>(true));
        };
        workspaceFont.changing(fontChanged);
        workspaceFont.changed(fontChanged);
        fontChanged();

        auto subpixelRenderingChanged = [&]()
        {
            if (subpixelRendering.value<bool>(true))
                ng::service<ng::i_rendering_engine>().subpixel_rendering_on();
            else
                ng::service<ng::i_rendering_engine>().subpixel_rendering_off();
        };
        subpixelRendering.changing(subpixelRenderingChanged);
        subpixelRendering.changed(subpixelRenderingChanged);
        subpixelRenderingChanged();

        auto toolbarIconSizeChanged = [&]()
        {
            switch (toolbarIconSize.value<toolbar_icon_size>(true))
            {
            case toolbar_icon_size::Size8x8:
                standardToolbar.set_button_image_extents(ng::size{ 8.0_dip, 8.0_dip });
                break;
            case toolbar_icon_size::Size16x16:
                standardToolbar.set_button_image_extents(ng::size{ 16.0_dip, 16.0_dip });
                break;
            case toolbar_icon_size::Size24x24:
                standardToolbar.set_button_image_extents(ng::size{ 24.0_dip, 24.0_dip });
                break;
            case toolbar_icon_size::Size32x32:
                standardToolbar.set_button_image_extents(ng::size{ 32.0_dip, 32.0_dip });
                break;
            case toolbar_icon_size::Size48x48:
                standardToolbar.set_button_image_extents(ng::size{ 48.0_dip, 48.0_dip });
                break;
            case toolbar_icon_size::Size64x64:
                standardToolbar.set_button_image_extents(ng::size{ 64.0_dip, 64.0_dip });
                break;
            }
        };
        toolbarIconSize.changing(toolbarIconSizeChanged);
        toolbarIconSize.changed(toolbarIconSizeChanged);
        toolbarIconSize.changed([this]() { update_perspective_icons(); });
        toolbarIconSizeChanged();

        auto themeColorChanged = [&]()
        {
            ng::service<ng::i_app>().current_style().set_palette_color(ng::color_role::Theme, themeColor.value<ng::color>(true));
            iWorkspace.view_stack().set_background_color(ng::service<ng::i_app>().current_style().palette().color(ng::color_role::Base));
            workspaceGridColor.set_default_value(ng::gradient{ ng::service<ng::i_app>().current_style().palette().color(ng::color_role::Background).with_alpha(0.25) });
        };
        themeColor.changing(themeColorChanged);
        themeColor.changed(themeColorChanged);
        themeColorChanged();

        auto widgetSkinChanged = [&]()
        {
            auto const skin = widgetSkin.value<widget_skin>(true);
            std::string const skinName = skin == widget_skin::Native ? "Native" : skin == widget_skin::Neotif ? "Neotif" : "Lunar";
            auto& skinManager = ng::service<ng::i_skin_manager>();
            for (std::uint32_t skinIndex = 0u; skinIndex < skinManager.skin_count(); ++skinIndex)
                if (skinManager.skin(skinIndex).name() == skinName)
                {
                    skinManager.activate_skin(skinManager.skin(skinIndex));
                    break;
                }
        };
        widgetSkin.changing(widgetSkinChanged);
        widgetSkin.changed(widgetSkinChanged);
        widgetSkinChanged();

        auto workspaceGridChanged = [&]()
        {
            iWorkspace.view_stack().update();
        };
        workspaceGridType.changing(workspaceGridChanged);
        workspaceGridType.changed(workspaceGridChanged);
        workspaceGridColor.changing(workspaceGridChanged);
        workspaceGridColor.changed(workspaceGridChanged);
        workspaceGridSize.changing(workspaceGridChanged);
        workspaceGridSize.changed(workspaceGridChanged);
        workspaceGridSubdivisions.changing(workspaceGridChanged);
        workspaceGridSubdivisions.changed(workspaceGridChanged);
    }

    // the perspectives, and the Toolbox and Workflow views
    void main_window_ex::init_tool_views()
    {
        // (the perspectives: icons, one chosen at a time, at the end of the standard toolbar (in its layout but not its buttons, so 
        // their icons keep their own size: see update_perspective_icons))
        standardToolbar.add_separator();
        for (auto const& plugin : ng::service<ng::i_app>().plugin_manager().plugins())
        {
            ng::ref_ptr<ds::i_element_library> elementLibrary;
            plugin->discover(elementLibrary);
            if (!elementLibrary)
                continue;
            // (its App elements, and 3D Game (not offered for new projects, so not one of its ordered elements: see the default 
            // library) before the 3D games that are: asked for only of a library with them (others would throw, not knowing it))
            std::vector<ng::string> tools;
            for (auto const& element : elementLibrary->elements_ordered())
                tools.emplace_back(element);
            if (std::find(tools.begin(), tools.end(), ng::string{ "3D_game" }) == tools.end() &&
                std::find(tools.begin(), tools.end(), ng::string{ "3D_FPS_game" }) != tools.end())
                try
                {
                    if (elementLibrary->element_group(ng::string{ "3D_game" }) == ds::element_group::App)
                        tools.insert(std::find(tools.begin(), tools.end(), ng::string{ "3D_FPS_game" }), ng::string{ "3D_game" });
                }
                catch (...)
                {
                    // (not one of its elements)
                }
            // (and Code, after App)
            if (auto const code = std::find(tools.begin(), tools.end(), ng::string{ "code" }); code != tools.end())
            {
                tools.erase(code);
                auto const app = std::find(tools.begin(), tools.end(), ng::string{ "app" });
                tools.insert(app != tools.end() ? std::next(app) : app, ng::string{ "code" });
            }
            for (auto const& tool : tools)
            {
                if (elementLibrary->element_group(tool) != ds::element_group::App && tool.to_std_string() != "code")
                    continue;
                // (no perspectives of their own: those of "App")
                if (tool.to_std_string() == "MVC_app" || tool.to_std_string() == "dialog_app")
                    continue;
                // ("3D_FPS_game" -> "3D FPS Game")
                std::string text;
                for (auto const& bit : neolib::tokens(tool.to_std_string(), std::string{ "_" }))
                {
                    if (!text.empty())
                        text += ' ';
                    text += static_cast<char>(std::toupper(static_cast<unsigned char>(bit[0])));
                    text += bit.substr(1);
                }
                // (first and third person view)
                if (tool.to_std_string() == "3D_FPS_game")
                    text = "3D 1PV Game";
                else if (tool.to_std_string() == "3D_top_down_game")
                    text = "3D 3PV Game";
                // (what each shows: see select_perspective)
                auto const kind = perspective_kind_of(tool.to_std_string_view());
                // (its icon; its name and what it does in its tooltip)
                std::string const camera = 
                    tool.to_std_string() == "3D_game" ? " (orbit camera)" :
                    tool.to_std_string() == "2.5D_game" ? " (isometric camera)" :
                    tool.to_std_string() == "3D_FPS_game" ? " (first person view camera)" :
                    tool.to_std_string() == "3D_top_down_game" ? " (third person view camera, showing the player)" : "";
                auto const toolTip = text + (kind == perspective_kind::Scene ? 
                    ": scene editors shown" + camera + ", GUI and code editors hidden" : kind == perspective_kind::Code ?
                    ": code and script editors and Output shown, GUI and scene editors hidden" :
                    ": GUI editors shown, scene and code editors hidden");
                // (its icon: see update_perspective_icons)
                iPerspectiveTools.emplace_back(tool);
                std::optional<ng::texture> svg;
                try
                {
                    ng::image const image{ ng::string{ ":/neogfx/DesignStudio/default_nel/resources/perspectives/" + tool.to_std_string() + ".svg" } };
                    if (!image.is_empty())
                        svg.emplace(image);
                }
                catch (...)
                {
                    // (not one of the default library's: its element icon)
                }
                iPerspectiveIcons.push_back(svg ? *svg : ng::texture{ elementLibrary->element_icon(tool) });
                iPerspectiveIconsOutlined.push_back(!svg);
                auto& action = *iPerspectiveActions.emplace_back(std::make_unique<ng::action>(ng::translate(ng::string{ text })));
                action.set_checkable();
                action.set_button_text(ng::string{});
                action.set_tool_tip_text(ng::translate(ng::string{ toolTip }));
                iPerspectiveButtons.emplace_back(std::make_unique<ng::toolbar_button>(standardToolbar.layout(), action));
                iSink += action.triggered([this, perspective = iPerspectiveButtons.size() - 1u]()
                {
                    select_perspective(perspective);
                });
            }
        }
        update_perspective_icons();
        // (the chosen one's glow drawn by the toolbar (before its buttons, so it may reach past the button's image, the buttons being 
        // the toolbar's others' size) centred on its button's image, pulsing (its alpha rising and falling once a second) unless 
        // turned off (a setting: as the scene editor's modes' icons' glows do), the timer having it drawn again)
        if (!iPerspectiveButtons.empty())
        {
            auto& toolbar = iPerspectiveButtons.front()->parent();
            iSink += toolbar.painting_children([this, &toolbar](ng::i_graphics_context& aGc)
            {
                ng::scoped_units su{ toolbar, ng::units::Pixels };
                for (std::size_t perspective = 0u; perspective < iPerspectiveButtons.size() && perspective < iPerspectiveGlows.size(); ++perspective)
                {
                    auto const& button = *iPerspectiveButtons[perspective];
                    if (!iPerspectiveActions[perspective]->is_checked() || !button.effectively_visible())
                        continue;
                    double alpha = 1.0;
                    if (pulseModeIcons.value<bool>(true))
                    {
                        auto const seconds = std::chrono::duration<double>{ std::chrono::steady_clock::now().time_since_epoch() }.count();
                        alpha = 0.15 + 0.85 * (0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * std::fmod(seconds, 1.0)));
                    }
                    auto const& image = button.image_widget();
                    ng::scoped_units su2{ image, ng::units::Pixels };
                    // (centred on the button's image (its icon drawn centred in it, its area perhaps not the icon's shape): the 
                    // image's size (see update_perspective_icons) and the glow's margin all round)
                    auto const where = toolbar.to_client_coordinates(image.to_window_coordinates(image.client_rect()));
                    auto const extents = ng::size{ iPerspectiveImageExtent + iPerspectiveGlowMargin * 2.0 };
                    aGc.draw_texture(ng::rect{ where.center() - ng::point{ extents.cx / 2.0, extents.cy / 2.0 }, extents },
                        iPerspectiveGlows[perspective], ng::color::White.with_alpha(alpha));
                }
            });
        }
        iGlowAnimator.emplace(*this, [this](ng::widget_timer& aTimer)
        {
            aTimer.again();
            if (pulseModeIcons.value<bool>(true) && !iPerspectiveButtons.empty())
                iPerspectiveButtons.front()->parent().update();
        }, std::chrono::milliseconds{ 10 });
        iSink += pulseModeIcons.changed([this]()
        {
            if (!iPerspectiveButtons.empty())
                iPerspectiveButtons.front()->parent().update();
        });
        // (to start with: App (see restore_perspective))
        if (!iPerspectiveButtons.empty())
        {
            auto const initial = find_perspective("app").value_or(0u);
            iPerspective = iPerspectiveTools[initial];
            iPerspectiveButtons[initial]->set_checked(true);
        }
        // (each project's as it was)
        iSink += iProjectManager.ProjectActivated([this](i_project& aProject) { restore_perspective(aProject); });

        populate_toolbox_model(iToolboxModel, iToolboxPresentationModel);
        auto& toolboxTree = iToolboxTree;
        toolboxTree.set_minimum_size(ng::size{ 128_dip, 32_dip });
        toolboxTree.set_presentation_model(iToolboxPresentationModel);
        toolboxTree.selection_model().set_mode(ng::item_selection_mode::SingleSelection);
        toolboxTree.set_focus_policy(ng::focus_policy::TabFocus);

        populate_workflow_model(iWorkflowModel, iWorkflowPresentationModel);
        iWorkflowPresentationModel.set_item_model(iWorkflowModel);
        iWorkflowPresentationModel.set_column_read_only(0u);
        auto& workflowTree = iWorkflow.docked_widget<ng::list_view>();
        workflowTree.set_minimum_size(ng::size{ 128_dip, 32_dip });
        workflowTree.set_presentation_model(iWorkflowPresentationModel);
        workflowTree.selection_model().set_mode(ng::item_selection_mode::NoSelection);
        workflowTree.set_focus_policy(ng::focus_policy::TabFocus);
    }

    // Object Explorer: the current/selected elements, moving elements by drag and drop, context menu and clipboard
    void main_window_ex::init_object_explorer()
    {
        iObjectModel.set_column_name(0u, "Object"_t);
        iObjectModel.set_column_name(1u, "Type"_t);

        iObjectPresentationModel.set_item_model(iObjectModel);
        iObjectPresentationModel.set_column_read_only(1u);
        iObjectPresentationModel.set_alternating_row_color(true);
        iObjectsTabLayout.set_padding(ng::padding{});
        iSceneObjectsTabLayout.set_padding(ng::padding{});
        auto& objectTree = iObjectTable;
        objectTree.set_minimum_size(ng::size{ 128_dip, 128_dip });
        objectTree.set_selection_model(iObjectPresentationModel.selection_model());
        iObjectPresentationModel.selection_model().set_mode(ng::item_selection_mode::ExtendedSelection);
        objectTree.set_presentation_model(iObjectPresentationModel);
        // (its columns' widths: see iPropertiesUpdater)
        iObjectPresentationModel.selection_model().current_index_changed([&](const optional_item_presentation_model_index& aCurrentIndex, const optional_item_presentation_model_index& aPreviousIndex)
        {
            if (aCurrentIndex)
            {
                auto& element = *iObjectModel.item(iObjectPresentationModel.to_item_model_index(*aCurrentIndex));
                element.set_mode(element_mode::Edit);
                // (a window or dialog (or one of their widgets) on the design surface: the App perspective, where they are shown)
                if (element.has_caddy())
                {
                    auto* topLevel = &element;
                    while (topLevel->has_parent() && topLevel->parent().has_caddy())
                        topLevel = &topLevel->parent();
                    iLastGuiEditor = weak_ref_ptr<i_element>{ *topLevel };
                    choose_perspective_for(element);
                }
                // (sticky notes are workflow annotations, consoles are tools and scripts, scenes and source files are files (and code groups 
                // them), not objects with properties: they aren't shown in the property explorer)
                if (element.type().to_std_string_view() != "sticky_note" && element.type().to_std_string_view() != "console" && 
                    element.group() != element_group::Script && element.group() != element_group::Scene && 
                    element.group() != element_group::Code && element.group() != element_group::SourceFile)
                    iPropertyElement = weak_ref_ptr<i_element>{ element };
                else
                    iPropertyElement = weak_ref_ptr<i_element>{};
            }
            else 
            {
                if (aPreviousIndex)
                {
                    auto& element = *iObjectModel.item(iObjectPresentationModel.to_item_model_index(*aPreviousIndex));
                    element.set_mode(element_mode::None);
                }
                iPropertyElement = weak_ref_ptr<i_element>{};
            }
            iPropertiesNeedUpdate = true;
        });
        iObjectPresentationModel.selection_model().selection_changed([&](const ng::item_selection& aCurrentSelection, const ng::item_selection& aPreviousSelection)
        {
            static bool inHere;
            if (inHere)
                return;
            neolib::scoped_flag sf{ inHere };
            for (auto row = row_begin(aCurrentSelection); row != row_end(aCurrentSelection); ++row)
            {
                auto& element = *iObjectModel.item(iObjectPresentationModel.to_item_model_index(*row));
                element.select(true, false);
            }
            for (auto row = row_begin(aPreviousSelection); row != row_end(aPreviousSelection); ++row)
            {
                if (!contains(aCurrentSelection, *row))
                {
                    auto& element = *iObjectModel.item(iObjectPresentationModel.to_item_model_index(*row));
                    element.select(false, false);
                }
            }
        });

        // double clicking a design element (e.g. a window, or a widget in one) opens the top level one on the design surface (a 
        // project's aren't opened when it is) or brings it to the front; double clicking an element whose own window opens in the 
        // workspace (it has no caddy: e.g. a script, whose window is its editor) opens its window again if it has been closed (as the 
        // main window's Open Script opens one), else activates it
        objectTree.cell_action([this, &objectTree](ng::item_presentation_model_index const& aIndex)
        {
            auto& element = *iObjectModel.item(iObjectPresentationModel.to_item_model_index(aIndex));
            if (element.group() == element_group::Code)
                return; // (expanded or collapsed)
            if (!preview_mode() && iProjectManager.project_active() && 
                create_caddy(iProjectManager.active_project(), element, iWorkspace.view_stack()))
            {
                objectTree.cell_action().accept();
                return;
            }
            if (element.needs_caddy() || (element.has_layout_item() && 
                (!element.layout_item().is_widget() || !element.layout_item().as_widget().is_root())))
                return;
            if (is_code(element))
                show_editor(element);
            if (!open_editor(element))
                return;
            // (given our focus as well as activated: were it left with this tree, a click on the tree would not take the keyboard back from it, 
            // e.g. Delete would edit the source file open in it instead of removing the element selected here)
            if (element.layout_item().as_widget().is_root())
                element.layout_item().as_widget().root().surface().as_surface_window().native_window_focus_gained();
            objectTree.cell_action().accept();
        });

        // dragging elements onto Object Explorer (from within it, from the Toolbox and from the design surface) moves them (or, from the 
        // Toolbox, adds them): onto a container (layout, window, group box, tab page) appends to it, onto any other element inserts before it, 
        // onto the project/user interface makes a widget top level (not from the Toolbox); an element opened beside the project (e.g. a 
        // script: Script|Open Script...) dropped onto the project is added to it; a source file or a group of 
        // them goes into the project's code or a group in it, or before another source file
        auto& toolboxTree = iToolboxTree;
        objectTree.enable_drag_drop_source();
        objectTree.enable_drag_drop_target();
        struct object_drop
        {
            i_element* container = nullptr;
            i_element const* before = nullptr;
            bool toCanvas = false;
            bool toProject = false;
        };
        auto is_code = [](i_element const& aElement)
        {
            return aElement.group() == element_group::SourceFile || 
                (aElement.group() == element_group::Code && aElement.has_parent() && aElement.parent().group() == element_group::Code);
        };
        // where an element dropped at a position in Object Explorer goes (aDragged: the element being moved, if any (a new element from the 
        // Toolbox has none yet))
        auto resolve_drop_at = [this, &objectTree, is_code](i_element* aDragged, point const& aPosition) -> object_drop
        {
            object_drop result;
            if (preview_mode() || !iProjectManager.project_active())
                return result;
            bool const besideProject = (aDragged != nullptr && !aDragged->project().in_project(*aDragged));
            bool const isCode = (aDragged != nullptr && is_code(*aDragged));
            if (aDragged != nullptr && !besideProject && !isCode && !can_be_moved(*aDragged))
                return result;
            auto const targetIndex = objectTree.item_at(aPosition);
            if (!targetIndex)
                return result;
            auto& target = *iObjectModel.item(iObjectPresentationModel.to_item_model_index(*targetIndex));
            if (besideProject)
            {
                if (target.group() == element_group::Project)
                {
                    result.container = &target;
                    result.toProject = true;
                }
                return result;
            }
            if (aDragged != nullptr)
            {
                if (&target == aDragged)
                    return result;
                for (i_element const* e = &target; e->has_parent(); e = &e->parent())
                    if (&e->parent() == aDragged)
                        return result; // can't move into itself
            }
            if (isCode)
            {
                if (target.group() == element_group::Code)
                    result.container = &target;
                else if (target.group() == element_group::SourceFile)
                {
                    result.container = &target.parent();
                    result.before = &target;
                }
                return result;
            }
            if (target.group() == element_group::Project || target.group() == element_group::UserInterface)
            {
                if (aDragged != nullptr && aDragged->group() == element_group::Widget && aDragged->is_nested())
                {
                    result.container = &target;
                    result.toCanvas = true;
                }
                return result;
            }
            if (target.has_child_layout())
                result.container = &target;
            else if (target.has_parent() && target.parent().has_child_layout())
            {
                result.container = &target.parent();
                result.before = &target;
            }
            return result;
        };
        // the element being dragged (from within Object Explorer) or, from the Toolbox, none (a new element); false if not an element
        auto dragged_element = [this, &toolboxTree](i_drag_drop_object const& aObject, i_element*& aElement) -> bool
        {
            aElement = nullptr;
            if (aObject.ddo_type() != i_drag_drop_item::otid())
                return false;
            auto const& item = static_cast<i_drag_drop_item const&>(aObject);
            if (&item.presentation_model() == static_cast<i_item_presentation_model const*>(&iObjectPresentationModel))
            {
                aElement = iObjectModel.item(iObjectPresentationModel.to_item_model_index(item.index()));
                return true;
            }
            if (&item.presentation_model() == &toolboxTree.presentation_model())
                return std::holds_alternative<element_tool_t>(iToolboxModel.item(iToolboxPresentationModel.to_item_model_index(item.index())));
            return false;
        };
        auto move_dropped = [this, is_code](i_element& aElement, object_drop const& aDrop)
        {
            auto& project = iProjectManager.active_project();
            try
            {
                if (is_code(aElement))
                {
                    project.move_element(aElement, *aDrop.container, aDrop.before);
                    // (still selected: Object Explorer is updated without a selection)
                    if (auto const modelIndex = iObjectModel.find_item_maybe(&aElement))
                    {
                        iObjectPresentationModel.expand_to(*modelIndex);
                        auto const index = iObjectPresentationModel.from_item_model_index(*modelIndex);
                        iObjectPresentationModel.selection_model().set_current_index(index);
                        iObjectPresentationModel.selection_model().select(index, ng::item_selection_operation::ClearAndSelect);
                    }
                    return;
                }
                // (an element moved from a window not yet opened is opened first: moving it moves its widget)
                if (!aDrop.toProject)
                    create_caddy(project, aElement, iWorkspace.view_stack());
                if (aDrop.toProject)
                    project.add_to_project(aElement);
                else if (aDrop.toCanvas)
                {
                    auto& workspace = iWorkspace.view_stack();
                    move_element_to_canvas(project, aElement, *aDrop.container, workspace, design_rect(workspace).top_left() + point{ 128.0_dip, 128.0_dip });
                }
                else
                    move_element_to_container(project, aElement, *aDrop.container, aDrop.before);
            }
            catch (...)
            {
                // not droppable there
            }
        };
        objectTree.object_acceptable([resolve_drop_at, dragged_element](i_drag_drop_object const& aObject, optional_point const& aDropPosition, drop_operation& aOperation)
        {
            i_element* dragged = nullptr;
            if (aDropPosition && dragged_element(aObject, dragged) && resolve_drop_at(dragged, *aDropPosition).container != nullptr)
                aOperation = drop_operation::Move;
        });
        // (a new element from the Toolbox is added by the Toolbox when it is dropped (just after this): where it goes is noted here for it)
        auto toolboxDrop = std::make_shared<std::optional<object_drop>>();
        objectTree.object_dropped([resolve_drop_at, dragged_element, move_dropped, toolboxDrop](i_drag_drop_object const& aObject, optional_point const& aDropPosition)
        {
            i_element* dragged = nullptr;
            if (!aDropPosition || !dragged_element(aObject, dragged))
                return;
            auto const drop = resolve_drop_at(dragged, *aDropPosition);
            if (drop.container == nullptr)
                return;
            if (dragged == nullptr)
                *toolboxDrop = drop;
            else
                move_dropped(*dragged, drop);
        });
        iToolboxPresentationModel.set_drop_resolver([&objectTree, toolboxDrop](i_drag_drop_target& aTarget) -> std::optional<std::pair<i_element*, i_element const*>>
        {
            if (!aTarget.is_widget() || &aTarget.as_widget() != static_cast<i_widget const*>(&objectTree))
                return {};
            std::pair<i_element*, i_element const*> result;
            if (*toolboxDrop)
                result = { (*toolboxDrop)->container, (*toolboxDrop)->before };
            *toolboxDrop = std::nullopt;
            return result;
        });
        // an element dragged on the design surface and released over Object Explorer
        set_external_element_drop([this, &objectTree, resolve_drop_at, move_dropped](i_element& aElement, point const& aPosition) -> bool
        {
            auto const position = objectTree.to_client_coordinates(aPosition - objectTree.root().window_position());
            if (objectTree.effectively_hidden() || !objectTree.client_rect().contains(position))
                return false;
            auto const drop = resolve_drop_at(&aElement, position);
            if (drop.container != nullptr)
                move_dropped(aElement, drop);
            return true; // (released over Object Explorer: not dropped on the design surface whether or not it was moved)
        });
        // what is dragged from Object Explorer is shown under the mouse: the element's icon and text
        iSink += iObjectPresentationModel.dragging_item_render_info([&objectTree](i_drag_drop_item const& aItem, bool& aCanRender, size& aExtents)
        {
            size const icon{ 16.0_dip, 16.0_dip };
            aCanRender = true;
            aExtents = size{ icon.cx * 1.25 + objectTree.font().height() * 8.0, std::max(icon.cy, objectTree.font().height()) };
        });
        iSink += iObjectPresentationModel.dragging_item_render([this, &objectTree](i_drag_drop_item const& aItem, i_graphics_context& aGc, point const& aPosition)
        {
            auto const& element = *iObjectModel.item(iObjectPresentationModel.to_item_model_index(aItem.index()));
            size const icon{ 16.0_dip, 16.0_dip };
            auto const position = aPosition + point{ icon * 0.75 }; // (beside the mouse pointer)
            aGc.draw_texture(rect{ position, icon }, element.library().element_icon(element.type()));
            aGc.draw_text(position + point{ icon.cx * 1.25, (icon.cy - objectTree.font().height()) / 2.0 }, iObjectModel.cell_data(iObjectPresentationModel.to_item_model_index(aItem.index()).with_column(0u)).to_string(), objectTree.font(),
                text_format{ service<i_app>().current_style().palette().color(color_role::Text), text_effect{ text_effect_type::Outline, 
                    service<i_app>().current_style().palette().color(color_role::Base), 2.0 } });
        });
        // while an element is dragged (from Object Explorer, the Toolbox or the design surface) where it would be dropped is shown: in 
        // Object Explorer the row it would go into (highlighted) or before (a line above it) and, for one from Object Explorer, on the 
        // design surface the layout it would go into and where (as when dragged on the design surface)
        struct drop_indicator
        {
            std::optional<item_presentation_model_index> row;
            bool before = false;
            ref_ptr<i_widget> designHighlight;
            std::optional<std::pair<i_element*, bool>> drag; // the drag in progress (if any): the element dragged (none: new, from the Toolbox) and aDesignSurface
        };
        auto indicator = std::make_shared<drop_indicator>();
        // (aPosition: the (screen) position being dragged over, if any (none: the drag has ended); aDesignSurface: also show it on the design surface)
        auto update_drop_indicators = [this, &objectTree, resolve_drop_at, indicator](i_element* aDragged, optional_point const& aPosition, bool aDesignSurface)
        {
            if (aPosition)
                indicator->drag.emplace(aDragged, aDesignSurface);
            else
                indicator->drag = std::nullopt;
            std::optional<item_presentation_model_index> row;
            bool before = false;
            if (aPosition && !objectTree.effectively_hidden())
            {
                auto const position = objectTree.to_client_coordinates(*aPosition - objectTree.root().window_position());
                if (objectTree.client_rect().contains(position))
                {
                    auto const drop = resolve_drop_at(aDragged, position);
                    if (drop.container != nullptr)
                    {
                        row = objectTree.item_at(position);
                        before = (drop.before != nullptr);
                    }
                }
            }
            if (row != indicator->row || before != indicator->before)
            {
                indicator->row = row;
                indicator->before = before;
                objectTree.update();
            }
            i_element* container = nullptr;
            if (aDesignSurface && aDragged != nullptr && aPosition && !row && iProjectManager.project_active() && can_be_moved(*aDragged))
            {
                auto& viewStack = iWorkspace.view_stack();
                if (viewStack.client_rect().contains(viewStack.to_client_coordinates(*aPosition - viewStack.root().window_position())))
                    container = find_drop_container(iProjectManager.active_project().root(), *aDragged, *aPosition);
            }
            if (container != nullptr)
            {
                try
                {
                    show_drop_highlight(*container, aDragged->type(), indicator->designHighlight, *aPosition, &aDragged->caddy());
                    return;
                }
                catch (...)
                {
                    // not droppable there
                }
            }
            // (only if it is shown: hiding it also stops the insertion line (there is one) shown by a drag on the design surface or from the Toolbox)
            if (indicator->designHighlight)
                hide_drop_highlight(indicator->designHighlight);
        };
        iSink += objectTree.painted([this, &objectTree, indicator](i_graphics_context& aGc)
        {
            if (!indicator->row)
                return;
            auto const lastColumn = iObjectPresentationModel.columns() - 1u;
            auto const rowRect = objectTree.cell_rect(indicator->row->with_column(0u), cell_part::Background).combined(
                objectTree.cell_rect(indicator->row->with_column(lastColumn), cell_part::Background));
            if (indicator->before)
                aGc.draw_line(rowRect.top_left(), rowRect.top_right(), pen{ color::Yellow, 2.0_dip });
            else
            {
                aGc.fill_rect(rowRect, color::Yellow.with_alpha(0.25));
                aGc.draw_rect(rowRect, pen{ color::Yellow, 1.0 });
            }
        });
        // (Object Explorer scrolled (e.g. by the mouse wheel) while dragging: the row under the mouse has changed)
        iSink += static_cast<ng::i_object&>(objectTree.vertical_scrollbar()).property_changed([&objectTree, indicator, update_drop_indicators](i_property const& aProperty)
        {
            if (!indicator->drag || aProperty.name().to_std_string_view() != "Position")
                return;
            auto const drag = *indicator->drag;
            update_drop_indicators(drag.first, objectTree.root().mouse_position() + objectTree.root().window_position(), drag.second);
        });
        // (dragging from Object Explorer or the Toolbox: these views capture the mouse while dragging)
        iSink += objectTree.mouse_event([&objectTree, dragged_element, update_drop_indicators](neogfx::mouse_event const& aEvent)
        {
            i_element* dragged = nullptr;
            if (aEvent.type() != mouse_event_type::Moved || !objectTree.drag_drop_active() || 
                !dragged_element(objectTree.object_being_dragged(), dragged) || dragged == nullptr)
                return;
            // (once dragged out of Object Explorer it is a design drag (as on the design surface): layouts there show where things can be dropped)
            auto const position = aEvent.position() - objectTree.origin();
            if (!design_drag_active() && can_be_moved(*dragged) && !objectTree.client_rect().contains(position))
                set_design_drag_active(true);
            update_drop_indicators(dragged, objectTree.to_window_coordinates(position) + objectTree.root().window_position(), true);
        });
        iSink += toolboxTree.mouse_event([&toolboxTree, dragged_element, update_drop_indicators](neogfx::mouse_event const& aEvent)
        {
            i_element* dragged = nullptr;
            if (aEvent.type() != mouse_event_type::Moved || !toolboxTree.drag_drop_active() || 
                !dragged_element(toolboxTree.object_being_dragged(), dragged))
                return;
            update_drop_indicators(nullptr, toolboxTree.to_window_coordinates(aEvent.position() - toolboxTree.origin()) + toolboxTree.root().window_position(), false);
        });
        set_external_element_drag([update_drop_indicators](i_element& aElement, optional_point const& aPosition)
        {
            update_drop_indicators(&aElement, aPosition, false);
        });
        iSink += iObjectPresentationModel.dragging_item_cancelled([update_drop_indicators](i_drag_drop_item const&)
        {
            update_drop_indicators(nullptr, {}, false);
            set_design_drag_active(false);
        });
        iSink += iObjectPresentationModel.item_dropped([update_drop_indicators](i_drag_drop_item const&, i_drag_drop_target&)
        {
            update_drop_indicators(nullptr, {}, false);
            set_design_drag_active(false); // (after the drop (so its insertion point is where it was shown))
        });
        iSink += iToolboxPresentationModel.dragging_item_cancelled([update_drop_indicators](i_drag_drop_item const&)
        {
            update_drop_indicators(nullptr, {}, false);
        });
        iSink += iToolboxPresentationModel.item_dropped([update_drop_indicators](i_drag_drop_item const&, i_drag_drop_target&)
        {
            update_drop_indicators(nullptr, {}, false);
        });

        objectTree.cell_context_menu([&](item_presentation_model_index const& aIndex)
        {
            auto& element = *iObjectModel.item(iObjectPresentationModel.to_item_model_index(aIndex));
            if (element.group() != element_group::Code && element.group() != element_group::SourceFile)
            {
                display_element_context_menu(objectTree, element);
                return;
            }
            // (source files and groups of them are added to the group (or the project's code), or beside the source file, clicked)
            auto& project = element.project();
            auto& code = element.group() == element_group::Code ? element : element.parent();
            bool const isGroup = element.group() == element_group::Code && element.parent().group() == element_group::Code;
            enum class chosen { None, AddFiles, NewGroup, Rename } choice = chosen::None;
            {
                ng::action actionAddFiles{ "Add Source Files..."_t };
                ng::action actionNewGroup{ "New Group"_t };
                ng::action actionRename{ "Rename"_t };
                actionAddFiles.triggered([&]() { choice = chosen::AddFiles; });
                actionNewGroup.triggered([&]() { choice = chosen::NewGroup; });
                actionRename.triggered([&]() { choice = chosen::Rename; });
                ng::sink sink = element.context_menu([&](i_menu& aMenu)
                {
                    aMenu.add_action(actionAddFiles);
                    aMenu.add_action(actionNewGroup);
                    if (isGroup)
                        aMenu.add_action(actionRename);
                    aMenu.add_separator();
                });
                display_element_context_menu(objectTree, element);
            }
            auto rename = [&](i_element& aGroup)
            {
                auto const modelIndex = iObjectModel.find_item_maybe(&aGroup);
                if (!modelIndex)
                    return;
                iObjectPresentationModel.expand_to(*modelIndex);
                auto const index = iObjectPresentationModel.from_item_model_index(*modelIndex);
                objectTree.make_visible(index);
                objectTree.edit(index);
                if (objectTree.editing() && objectTree.editor_has_text_edit())
                    objectTree.editor_text_edit().select_all();
            };
            switch (choice)
            {
            case chosen::None:
                break;
            case chosen::AddFiles:
                if (auto const files = ng::open_file_dialog(mainWindow, ng::file_dialog_spec{ "Add Source Files", {}, 
                    { "*.c", "*.cc", "*.cpp", "*.cxx", "*.h", "*.hh", "*.hpp", "*.hxx", "*.inl", "*.ipp" }, "Source Files" }, true))
                    for (auto const& file : *files)
                    {
                        // (one already in the project isn't added again)
                        bool existing = false;
                        project.root().visit([&](i_element& e)
                        {
                            std::error_code ec;
                            if (e.group() == element_group::SourceFile && std::filesystem::equivalent(
                                std::filesystem::path{ e.id().to_std_string() }, std::filesystem::path{ file }, ec) && !ec)
                                existing = true;
                        });
                        if (!existing)
                            project.create_element(code, "source_file"_s, ng::string{ file });
                    }
                break;
            case chosen::NewGroup:
                rename(project.create_element(code, "code_group"_s, "New Group"_t));
                break;
            case chosen::Rename:
                rename(element);
                break;
            }
        });

        // a group of source files renamed (its node's text edited)
        iSink += iObjectModel.item_changed([&](item_model_index const& aIndex)
        {
            auto& element = *iObjectModel.item(aIndex);
            if (aIndex.column() != 0u || element.group() != element_group::Code)
                return;
            auto const name = iObjectModel.cell_data(aIndex).to_string();
            if (name == element.id())
                return;
            if (name.empty())
            {
                iObjectModel.update_cell_data(aIndex, string{ element.id() });
                return;
            }
            element.set_id(name);
            element.project().set_dirty();
            element.project().set_element_modified(element);
        });

        objectTree.Focus([&](neogfx::focus_event aEvent, focus_reason aReason)
        {
            if (aEvent == neogfx::focus_event::FocusGained)
            {
                service<i_clipboard>().activate(*this);
            }
            else if (aEvent == neogfx::focus_event::FocusLost &&
                service<i_clipboard>().sink_active() && &service<i_clipboard>().active_sink() == this)
            {
                service<i_clipboard>().deactivate(*this);
            }
        });
    }

    // Properties toolbox: editing elements' .nrc attributes and their objects' properties (see update_properties)
    void main_window_ex::init_properties()
    {
        thread_local bool tUpdatingProperty = false;

        iPropertyModel.set_column_name(0u, "Property"_t);
        iPropertyModel.set_column_name(1u, "Value"_t);
        iPropertyPresentationModel.set_item_model(iPropertyModel);
        iPropertyPresentationModel.set_alternating_row_color(true);
        iPropertiesTabLayout.set_padding(ng::padding{});
        iScenePropertiesTabLayout.set_padding(ng::padding{});
        iScenePropertiesLayout.set_padding(ng::padding{});
        // (a scene editor's inspector scrolls (a vertical scrollbar when it is taller than the tab), as the Toolbox's scene tools do)
        iSceneProperties.set_size_policy(ng::size_constraint::Expanding);
        iSceneProperties.set_minimum_size(ng::size{ 32.0_dip, 32.0_dip });
        auto& propertyTable = iPropertyTable;
        propertyTable.set_minimum_size(ng::size{ 128_dip, 128_dip });
        propertyTable.set_presentation_model(iPropertyPresentationModel);
        propertyTable.column_header().set_expand_last_column(ng::last_column_expansion::ExpandToFitView);
        // (its columns' widths: see iPropertiesUpdater)
        // (each cell has a 1 pixel border: see property_presentation_model::cell_border)
        iSink += iPropertyModel.item_changed([&](item_model_index const& aIndex)
        {
            if (tUpdatingProperty || iUpdatingProperties || !iPropertyElement.valid() || !iProjectManager.project_active())
                return;
            neolib::scoped_flag sfUpdatingProperty{ tUpdatingProperty };
            auto& element = *iPropertyElement;
            auto cell_text = [&](item_model_index const& aCellIndex)
            {
                auto const& cellData = iPropertyModel.cell_data(aCellIndex);
                return std::holds_alternative<string>(cellData) ? std::get<string>(cellData) : string{};
            };
            auto const text = cell_text(aIndex);
            auto const& item = iPropertyModel.item(aIndex);
            if (std::holds_alternative<std::monostate>(item))
                return; // class node
            if (std::holds_alternative<i_property*>(item))
            {
                // object property
                if (aIndex.column() != 1u)
                    return;
                auto& property = *std::get<i_property*>(item);
                ng::scoped_units_context suc{ element.layout_item() }; // (lengths can have units, e.g. "42 px")
                // (a property with an associated .nrc attribute: the text as entered (e.g. with units) is the attribute's value)
                auto const value = property_value_from_string(property, text.to_std_string());
                if (value && !set_property_attribute(property, {}, text.to_std_string()))
                    property.set_from_variant(*value);
                // show the resulting value (not rebuilding the tree so expanded composite properties stay expanded)
                neolib::scoped_flag sf{ iUpdatingProperties };
                update_property_rows(property);
                return;
            }
            if (std::holds_alternative<property_component>(item))
            {
                // a component of a composite property (e.g. a size's width)
                if (aIndex.column() != 1u)
                    return;
                auto const& component = std::get<property_component>(item);
                ng::scoped_units_context suc{ element.layout_item() }; // (lengths can have units, e.g. "42 px")
                // (an empty text isn't a value (it can't be parsed) but clears the component's member of its attribute (if it has one))
                auto const value = property_component_from_string(*component.property, component.index, text.to_std_string());
                if (value || text.empty())
                    if (!set_property_attribute(*component.property, component.index, text.to_std_string()) && value)
                        component.property->set_from_variant(*value);
                neolib::scoped_flag sf{ iUpdatingProperties };
                update_property_rows(*component.property);
                return;
            }
            if (std::holds_alternative<member_attribute>(item))
            {
                // an .nrc attribute of a member element (e.g. ".text_widget"'s "text"): a member of the element's attribute's object value (an 
                // empty value removes it; with no members left the attribute is removed)
                if (aIndex.column() != 1u)
                    return;
                auto const& memberAttribute = std::get<member_attribute>(item);
                write_attribute(memberAttribute.name, text.to_std_string(), memberAttribute.member);
                element.apply_attributes(show_ids());
                if (element.has_caddy())
                    element.caddy().update_layout(true, true);
                iProjectManager.active_project().set_dirty();
                iProjectManager.active_project().set_element_modified(element);
                iPropertiesNeedUpdate = true; // (e.g. an attribute added: it is no longer one that can be added)
                return;
            }
            auto const attributeIndex = std::get<std::uint32_t>(item);
            if (attributeIndex == property_presentation_model::new_property_row)
            {
                // an attribute that can be added (a row of the "Attributes" node): added when given a value
                if (aIndex.column() != 1u || text.empty())
                    return;
                element.attributes().push_back(neolib::pair<string, string>{ cell_text(aIndex.with_column(0u)), text });
                iPropertiesNeedUpdate = true;
            }
            else if (aIndex.column() == 1u && attributeIndex < element.attributes().size())
                std::next(element.attributes().begin(), attributeIndex)->second() = text; // an empty value removes the property on save
            else
                return;
            element.apply_attributes(show_ids());
            iProjectManager.active_project().set_dirty();
            iProjectManager.active_project().set_element_modified(element);
        });
        // a property's row or one of its components' rows (a property and, for a component's row, the component)
        using property_row = std::pair<i_property*, std::optional<std::uint32_t>>;
        auto property_row_at = [this](ng::item_presentation_model_index const& aIndex) -> std::optional<property_row>
        {
            if (aIndex.row() >= iPropertyPresentationModel.rows())
                return std::nullopt;
            auto const& item = iPropertyModel.item(iPropertyPresentationModel.to_item_model_index(aIndex));
            if (std::holds_alternative<i_property*>(item))
                return property_row{ std::get<i_property*>(item), std::nullopt };
            if (std::holds_alternative<property_component>(item))
                return property_row{ std::get<property_component>(item).property, std::get<property_component>(item).index };
            return std::nullopt;
        };
        // which dialog (if any) a property's row (or a component's row) opens: a palette's components are colours
        auto dialog_for = [](property_row const& aRow)
        {
            if (aRow.second)
                return property_has_type<ng::palette>(*aRow.first) ? property_dialog::Color : property_dialog::None;
            return property_dialog_for(*aRow.first);
        };
        // a color or gradient property's gradient (if it is one)
        auto property_gradient = [](i_property const& aProperty) -> std::optional<ng::gradient>
        {
            if (auto const value = property_value_as<ng::color_or_gradient>(aProperty.get_as_variant()); value && std::holds_alternative<ng::gradient>(*value))
                return std::get<ng::gradient>(*value);
            if (auto const optionalValue = property_value_as<ng::optional<ng::color_or_gradient>>(aProperty.get_as_variant()); 
                optionalValue && *optionalValue && std::holds_alternative<ng::gradient>(**optionalValue))
                return std::get<ng::gradient>(**optionalValue);
            return std::nullopt;
        };
        // opens a dialog (color, gradient or font) for a property's (or palette colour's) row (its value column's cell); the result replaces the 
        // text of the cell's in-place editor (if it is being edited) and is committed, otherwise it is the cell's new text (which is committed 
        // as an edit of it is (see item_changed above)) or, for a gradient, the property's new value
        auto open_property_dialog = [this, &propertyTable, property_row_at, property_gradient](ng::item_presentation_model_index const& aCell, property_dialog aDialog)
        {
            auto const row = property_row_at(aCell);
            if (!row || iPropertyDialogOpen)
                return;
            auto const cell = aCell.with_column(1u);
            auto property = row->first;
            neolib::scoped_flag sf{ iPropertyDialogOpen }; // the buttons mustn't be destroyed while a click handler is running
            bool const editing = propertyTable.editing() == cell && propertyTable.editor_has_text_edit();
            std::string const text = editing ? propertyTable.editor_text_edit().text().to_std_string() : property_cell_text(*property, row->second);
            std::optional<std::string> newText;
            switch (aDialog)
            {
            case property_dialog::Color:
                {
                    auto const current = property_parse(text, static_cast<ng::color const*>(nullptr));
                    // (the dialogs are big objects: on the heap rather than this function's stack (a stack overflow))
                    auto dialog = std::make_unique<ng::color_dialog>(*this, current && text != "(none)" && !text.empty() ? *current : ng::color::Black);
                    if (dialog->exec() == ng::dialog_result::Accepted)
                        newText = property_text(dialog->selected_color());
                }
                break;
            case property_dialog::Gradient:
                {
                    // (a gradient has no text: the property's new value)
                    auto const current = property_gradient(*property);
                    auto dialog = std::make_unique<ng::gradient_dialog>(*this, current ? *current : ng::gradient{});
                    if (dialog->exec() == ng::dialog_result::Accepted)
                    {
                        if (editing)
                            propertyTable.end_edit(false);
                        property->set_from_variant(property_value_for(*property, ng::color_or_gradient{ dialog->gradient() }));
                    }
                    return;
                }
            case property_dialog::Font:
                {
                    auto const current = property_parse(text, static_cast<ng::font const*>(nullptr));
                    auto dialog = std::make_unique<ng::font_dialog>(*this, current ? *current : ng::font{});
                    if (dialog->exec() == ng::dialog_result::Accepted)
                        newText = property_text(dialog->selected_font());
                }
                break;
            default:
                break;
            }
            if (!newText || !iPropertyElement.valid())
                return;
            // (the result is committed as an edit of the cell's text is (see item_changed above) but directly rather than through the cell (which 
            // may no longer be being edited: the dialog took the focus) then the property's rows show it)
            if (propertyTable.editing() == cell)
                propertyTable.end_edit(false);
            ng::scoped_units_context suc{ (*iPropertyElement).layout_item() };
            if (row->second)
            {
                if (auto const value = property_component_from_string(*property, *row->second, *newText))
                    if (!set_property_attribute(*property, row->second, *newText))
                        property->set_from_variant(*value);
            }
            else if (auto const value = property_value_from_string(*property, *newText))
                if (!set_property_attribute(*property, {}, *newText))
                    property->set_from_variant(*value);
            neolib::scoped_flag sfUpdating{ iUpdatingProperties };
            update_property_rows(*property);
        };
        // right-clicking a color or gradient property's row: its colour or gradient can be selected
        propertyTable.cell_context_menu([this, &propertyTable, property_row_at, open_property_dialog](ng::item_presentation_model_index const& aIndex)
        {
            auto const row = property_row_at(aIndex);
            if (!row || row->second || !property_has_type<ng::color_or_gradient>(*row->first) || iPropertyDialogOpen)
                return;
            std::optional<property_dialog> chosen;
            {
                ng::context_menu menu{ propertyTable, propertyTable.root().mouse_position() + propertyTable.root().window_position() };
                ng::action actionSelectColor{ "Select Color..."_t };
                ng::action actionSelectGradient{ "Select Gradient..."_t };
                actionSelectColor.triggered([&]() { chosen = property_dialog::Color; });
                actionSelectGradient.triggered([&]() { chosen = property_dialog::Gradient; });
                menu.menu().add_action(actionSelectColor);
                menu.menu().add_action(actionSelectGradient);
                menu.exec();
            }
            if (chosen)
                open_property_dialog(aIndex, *chosen);
        });
        iPropertiesUpdater.emplace(*this, [this, &propertyTable, property_row_at, dialog_for, property_gradient, open_property_dialog](ng::widget_timer& aTimer)
        {
            aTimer.again();
            // the Properties toolbox's and Object Explorer's initial column widths (see distribute_columns), once each table has been laid 
            // out (here rather than as it is laid out: a header's sections resized while its table is being laid out may not be laid out 
            // again (the header then doesn't line up with the columns))
            if (!iPropertyColumnsDistributed)
                iPropertyColumnsDistributed = distribute_columns(propertyTable, iPropertyColumnWidth, iPropertyColumnsResized, propertyColumnWidths, iSink);
            if (!iObjectColumnsDistributed)
                iObjectColumnsDistributed = distribute_columns(iObjectTable, iObjectColumnWidth, iObjectColumnsResized, objectColumnWidths, iSink);
            if (!iTranslationColumnsDistributed)
                iTranslationColumnsDistributed = distribute_columns(iTranslationTable, iTranslationColumnWidth, iTranslationColumnsResized, translationColumnWidths, iSink);
            if (iPropertiesNeedUpdate || (!iPropertyElement.valid() && iPropertyModel.rows() != 0u))
            {
                iPropertiesNeedUpdate = false;
                update_properties();
            }
            else if (!iChangedProperties.empty())
            {
                // a batch update of the rows of the properties that have changed (see iChangedProperties) except one being edited
                std::optional<std::uint32_t> editingRow;
                if (propertyTable.editing())
                    editingRow = iPropertyPresentationModel.to_item_model_index(*propertyTable.editing()).row();
                neolib::scoped_flag sf{ iUpdatingProperties };
                neolib::scoped_flag sfUpdatingProperty{ tUpdatingProperty };
                {
                    // (cell by cell: a presentation model update (begin_update/end_update) resets all of its cell metadata (every cell's text 
                    // is then shaped again) and the view lays out all of its items again)
                    for (auto property : iChangedProperties)
                        update_property_rows(*property, editingRow);
                }
                for (auto property : iChangedProperties)
                    iPropertyPresentationModel.sync_cell_widgets(*property);
                iChangedProperties.clear();
            }
            // the design surface's texts in the design language once it (or a translation) has changed: on a later tick than the change 
            // (e.g. not while the language drop list's selection is being handled)
            if (iDesignSurfaceNeedsUpdate)
            {
                iDesignSurfaceNeedsUpdate = false;
                if (iProjectManager.project_active())
                    iProjectManager.active_project().root().visit([](i_element& aElement) { aElement.apply_attributes(show_ids()); });
            }
            // the Translations tab: the translations of the .nrc file the selected element is in (see update_translations)
            if (iTranslationsNeedUpdate || translation_file() != iTranslationFile)
            {
                iTranslationsNeedUpdate = false;
                update_translations();
            }
            else if (iTranslationRowNeeded)
            {
                iTranslationRowNeeded = false;
                add_translation_row();
            }
            // show a "..." button before the in-place editor of a color property's (or palette colour's) row being edited or, as a font 
            // property's row can't be edited (its components are), before the text of the current row if it is a font property's (its cell 
            // makes room for it: see property_presentation_model::cell_image_size)
            if (iPropertyDialogOpen)
                return;
            std::map<ng::item_presentation_model_index, ng::size> buttonCells;
            auto add_button_cell = [&](ng::item_presentation_model_index const& aCell)
            {
                auto const buttonSize = propertyTable.cell_rect(aCell, ng::cell_part::Editor).cy;
                // (the room made is only its width: a height would make the row taller (an in-place editor is taller than its row) and so the 
                // next button taller)
                buttonCells[aCell] = ng::size{ buttonSize, 0.0 };
            };
            if (propertyTable.editing() && propertyTable.editing()->column() == 1u)
                if (auto const row = property_row_at(*propertyTable.editing()); row && dialog_for(*row) != property_dialog::None)
                    add_button_cell(*propertyTable.editing());
            if (!propertyTable.editing() && propertyTable.selection_model().has_current_index())
            {
                auto const cell = propertyTable.selection_model().current_index().with_column(1u);
                if (auto const row = property_row_at(cell); row && !row->second && dialog_for(*row) == property_dialog::Font)
                    add_button_cell(cell);
            }
            if (iPropertyPresentationModel.set_dialog_button_cells(buttonCells))
            {
                // (cells' text (or in-place editor) moves to make room for a button, or back)
                propertyTable.update();
                if (propertyTable.editing())
                {
                    auto const editorRect = propertyTable.cell_rect(*propertyTable.editing(), ng::cell_part::Editor);
                    propertyTable.editor().move(editorRect.position());
                    propertyTable.editor().resize(editorRect.extents());
                }
            }
            for (auto existing = iPropertyDialogButtons.begin(); existing != iPropertyDialogButtons.end();)
                if (buttonCells.find(existing->first) == buttonCells.end())
                    existing = iPropertyDialogButtons.erase(existing);
                else
                    ++existing;
            for (auto const& [cell, buttonSize] : buttonCells)
            {
                auto& button = iPropertyDialogButtons[cell];
                if (!button)
                {
                    button = std::make_unique<ng::push_button>(propertyTable, ng::string{ "..." });
                    button->set_padding(ng::padding{}); // (a normal push button's padding leaves no room for its text at the size of a cell)
                    button->set_focus_policy(ng::focus_policy::NoFocus); // keep focus (and any edit) in the editor
                    button->Clicked([property_row_at, dialog_for, property_gradient, open_property_dialog, cell]()
                    {
                        // (a color or gradient property that is a gradient: the gradient dialog)
                        if (auto const row = property_row_at(cell))
                            open_property_dialog(cell, dialog_for(*row) == property_dialog::Color && !row->second && property_gradient(*row->first) ? 
                                property_dialog::Gradient : dialog_for(*row));
                    });
                }
                // (in the room before the cell's text or, if it is being edited, immediately before its editor)
                auto const editorRect = propertyTable.cell_rect(cell, ng::cell_part::Editor);
                auto const x = propertyTable.editing() == cell ? editorRect.x - buttonSize.cx : propertyTable.cell_rect(cell, ng::cell_part::Image).x;
                button->move(ng::point{ x, editorRect.y });
                button->resize(ng::size{ buttonSize.cx, editorRect.cy });
                button->bring_to_front();
            }
        }, std::chrono::milliseconds{ 20 });
    }

    // Properties toolbox's Translations tab: the translation tables of the .nrc file the selected element is in (the project's primary 
    // file if none is selected) ("<.nrc file stem>.<language>.xneol" files: see i_project), i.e. translations of the translatable strings 
    // (as in "foo"_t) of the user interface it defines into the language chosen; the last row is for adding a translation (one without a 
    // source is removed when the project is saved); a language is added by its IETF language tag (e.g. "de" or "de-DE"); the language 
    // chosen is also the one the design surface shows the user interface in ("(default)": untranslated)
    void main_window_ex::init_translations()
    {
        iTranslationsTabLayout.set_padding(ng::padding{});
        iTranslationLanguage.set_size_policy(ng::size_constraint::Expanding, ng::size_constraint::Minimum);
        iNewTranslationLanguage.set_size_hint(ng::size_hint{ "de-DE-xxx" });
        iNewTranslationLanguage.set_size_policy(ng::size_constraint::Minimum);
        iAddTranslationLanguage.disable();

        iTranslationModel.set_column_name(0u, "Source"_t);
        iTranslationModel.set_column_name(1u, "Translation"_t);
        iTranslationModel.set_column_name(2u, "Context"_t);
        iTranslationModel.set_column_name(3u, "Plurality"_t);
        iTranslationPresentationModel.set_item_model(iTranslationModel);
        iTranslationPresentationModel.set_alternating_row_color(true);
        iTranslationTable.set_minimum_size(ng::size{ 128_dip, 128_dip });
        iTranslationTable.set_presentation_model(iTranslationPresentationModel);
        iTranslationTable.column_header().set_expand_last_column(ng::last_column_expansion::ExpandToFitView);

        iSink += iTranslationLanguage.SelectionChanged([this](ng::optional_item_model_index const& aSelection)
        {
            // (the first row is "(default)": the user interface untranslated)
            if (iUpdatingTranslations || !aSelection || aSelection->row() > iTranslationLanguages.size())
                return;
            auto const selected = aSelection->row() == 0u ? std::optional<ng::string>{} : std::optional<ng::string>{ iTranslationLanguages[aSelection->row() - 1u] };
            if (selected == iTranslationLanguageShown)
                return; // (n.b. also (asynchronously) when update_translations selects the language shown)
            iTranslationLanguageChosen = selected.value_or(ng::string{}); // (an empty language: the default)
            iTranslationsNeedUpdate = true;
        });
        iSink += iNewTranslationLanguage.TextChanged([this]()
        {
            iAddTranslationLanguage.enable(!iNewTranslationLanguage.text().empty() && iTranslationFile.has_value());
        });
        iSink += iAddTranslationLanguage.Clicked([this]()
        {
            auto const file = translation_file();
            if (!file)
                return;
            // (letters, digits and hyphens (an underscore is taken to be a hyphen))
            std::string language = iNewTranslationLanguage.text().to_std_string();
            language.erase(0u, std::min(language.find_first_not_of(" \t"), language.size()));
            language.erase(std::min(language.find_last_not_of(" \t") + 1u, language.size()));
            std::replace(language.begin(), language.end(), '_', '-');
            bool const valid = !language.empty() && language.front() != '-' && language.back() != '-' &&
                std::all_of(language.begin(), language.end(), [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '-'; });
            if (!valid)
            {
                ng::service<ng::i_surface_manager>().display_error_message("Add Language"_t, 
                    ng::string{ "Not a language tag (e.g. \"de\" or \"de-DE\"): "_t.to_std_string() + language });
                return;
            }
            iProjectManager.active_project().add_translation_language(file->second, ng::string{ language });
            iTranslationLanguageChosen = ng::string{ language };
            iNewTranslationLanguage.set_text(ng::string{});
            iTranslationsNeedUpdate = true;
        });
        iSink += iTranslationModel.item_changed([this](ng::item_model_index const& aIndex)
        {
            if (iUpdatingTranslations || !iTranslationFile || !iTranslationLanguageShown || !iProjectManager.project_active() ||
                &iProjectManager.active_project() != iTranslationFile->first)
                return;
            auto& project = iProjectManager.active_project();
            auto const file = iTranslationFile->second;
            auto const& language = *iTranslationLanguageShown;
            bool fileHasLanguage = false;
            for (std::uint32_t i = 0u; !fileHasLanguage && i < project.translation_language_count(file); ++i)
                fileHasLanguage = (project.translation_language(file, i) == language);
            if (!fileHasLanguage)
                return; // (the table is about to be updated: see iPropertiesUpdater)
            auto const row = aIndex.row();
            auto const count = project.translation_count(file, language);
            if (row > count)
                return;
            auto cell_text = [&](std::uint32_t aColumn)
            {
                auto const& cellData = iTranslationModel.cell_data(ng::item_model_index{ row, aColumn });
                return std::holds_alternative<ng::string>(cellData) ? std::get<ng::string>(cellData) : ng::string{};
            };
            auto const source = cell_text(0u);
            auto const target = cell_text(1u);
            auto const context = cell_text(2u);
            auto const plurality = cell_text(3u);
            if (row == count && source.empty() && target.empty() && context.empty() && plurality.empty())
                return; // (the row for a new translation, still empty)
            project.set_translation(file, language, row, source, context, plurality, target);
            // (the design surface shows the translation (asynchronously: see iPropertiesUpdater) if its language's table is this one or, failing 
            // that, its primary language's (e.g. "de" for "de-AT"), as project::design_translation looks them up)
            std::string const designLanguage = project.design_language().to_std_string();
            if (!designLanguage.empty() && (boost::iequals(language.to_std_string(), designLanguage) || 
                boost::iequals(language.to_std_string(), designLanguage.substr(0, designLanguage.find('-')))))
                iDesignSurfaceNeedsUpdate = true;
            if (row == count)
                iTranslationRowNeeded = true; // (a row for another new translation: see iPropertiesUpdater)
        });
        iSink += iProjectManager.ProjectRemoved([this](i_project&) { iTranslationsNeedUpdate = true; });
        iSink += iProjectManager.ProjectActivated([this](i_project&) { iTranslationsNeedUpdate = true; });

        update_translations();
    }

    // the .nrc file whose translations the Translations tab shows: the selected element's (or the project's primary file)
    std::optional<std::pair<i_project const*, std::uint32_t>> main_window_ex::translation_file() const
    {
        if (!iProjectManager.project_active())
            return {};
        auto const& project = iProjectManager.active_project();
        return std::make_pair(&project, iPropertyElement.valid() ? project.element_file(*iPropertyElement) : 0u);
    }

    // the Translations tab: the languages (translation tables) of the translation file and the translations into the language chosen
    void main_window_ex::update_translations()
    {
        neolib::scoped_flag sf{ iUpdatingTranslations };
        iTranslationFile = translation_file();
        std::vector<ng::string> languages;
        if (iTranslationFile)
        {
            auto const& [project, file] = *iTranslationFile;
            for (std::uint32_t i = 0u; i < project->translation_language_count(file); ++i)
                languages.push_back(ng::string{ project->translation_language(file, i) });
        }
        if (languages != iTranslationLanguages || iTranslationLanguage.model().rows() == 0u)
        {
            iTranslationLanguages = languages;
            iTranslationLanguage.model().clear();
            iTranslationLanguage.model().insert_item(ng::item_model_index{ 0u }, ng::string{ "(default)"_t }); // (the user interface untranslated)
            for (std::uint32_t row = 0u; row < languages.size(); ++row)
                iTranslationLanguage.model().insert_item(ng::item_model_index{ row + 1u },
                    ng::string{ ng::language_name(languages[row]).to_std_string() + " [" + languages[row].to_std_string() + "]" });
        }
        // (the language chosen if the file has translations into it, otherwise its first, unless the default has been chosen (it is 
        // until a language is chosen))
        bool const defaultChosen = !iTranslationLanguageChosen || iTranslationLanguageChosen->empty();
        auto shown = iTranslationLanguageChosen ? std::find(languages.begin(), languages.end(), *iTranslationLanguageChosen) : languages.end();
        if (shown == languages.end() && !languages.empty() && !defaultChosen)
            shown = languages.begin();
        iTranslationLanguageShown = shown != languages.end() ? std::optional<ng::string>{ *shown } : std::nullopt;
        iTranslationLanguage.selection_model().set_current_index(iTranslationLanguage.presentation_model().from_item_model_index(
            ng::item_model_index{ shown != languages.end() ? static_cast<std::uint32_t>(std::distance(languages.begin(), shown)) + 1u : 0u }));
        iTranslationLanguage.accept_selection();
        // the design surface shows the user interface in the language chosen (or, if none has been, the one shown)
        if (iProjectManager.project_active())
        {
            auto& project = iProjectManager.active_project();
            ng::string const designLanguage = iTranslationLanguageChosen ? *iTranslationLanguageChosen : iTranslationLanguageShown.value_or(ng::string{});
            if (project.design_language().to_std_string_view() != designLanguage.to_std_string_view())
            {
                project.set_design_language(designLanguage);
                iDesignSurfaceNeedsUpdate = true; // (asynchronously: see iPropertiesUpdater)
            }
        }
        iTranslationLanguage.enable(!languages.empty());
        iNewTranslationLanguage.enable(iTranslationFile.has_value());
        iAddTranslationLanguage.enable(iTranslationFile.has_value() && !iNewTranslationLanguage.text().empty());
        iTranslationModel.clear();
        iTranslationRowNeeded = false;
        iTranslationTable.enable(iTranslationFile.has_value() && shown != languages.end());
        if (!iTranslationFile || shown == languages.end())
            return;
        auto const& [project, file] = *iTranslationFile;
        ng::string source;
        ng::string context;
        ng::string plurality;
        ng::string target;
        for (std::uint32_t i = 0u; i < project->translation_count(file, *shown); ++i)
        {
            project->translation(file, *shown, i, source, context, plurality, target);
            add_translation_row(source, target, context, plurality);
        }
        add_translation_row(); // (for a new translation)
    }

    void main_window_ex::add_translation_row(ng::string const& aSource, ng::string const& aTarget, ng::string const& aContext, ng::string const& aPlurality)
    {
        neolib::scoped_flag sf{ iUpdatingTranslations };
        auto const row = iTranslationModel.rows();
        iTranslationModel.insert_item(ng::item_model_index{ row }, aSource);
        iTranslationModel.insert_cell_data(ng::item_model_index{ row, 1u }, aTarget);
        iTranslationModel.insert_cell_data(ng::item_model_index{ row, 2u }, aContext);
        iTranslationModel.insert_cell_data(ng::item_model_index{ row, 3u }, aPlurality);
    }

    // the workspace (design surface): drops, painting, rubber band selection, context menu, keyboard, preview and display ids
    void main_window_ex::init_workspace(main_app& aApp)
    {
        auto& toolboxTree = iToolboxTree;
        auto& objectTree = iObjectTable;

        // an element dragged from Object Explorer (otherwise it is from the Toolbox or Workflow (which add it when it is dropped))
        auto object_explorer_element = [this](const ng::i_drag_drop_object& aObject) -> i_element*
        {
            if (aObject.ddo_type() != i_drag_drop_item::otid())
                return nullptr;
            auto const& item = static_cast<i_drag_drop_item const&>(aObject);
            if (&item.presentation_model() != static_cast<i_item_presentation_model const*>(&iObjectPresentationModel))
                return nullptr;
            return iObjectModel.item(iObjectPresentationModel.to_item_model_index(item.index()));
        };
        iWorkspace.view_stack().enable_drag_drop_target();
        iWorkspace.view_stack().object_acceptable([&, object_explorer_element](const ng::i_drag_drop_object& aObject, ng::optional_point const& aDropPosition, ng::drop_operation& aOperation)
        {
            auto const element = object_explorer_element(aObject);
            aOperation = preview_mode() || (element != nullptr && !can_be_moved(*element)) ? ng::drop_operation::None : ng::drop_operation::Move;
        });
        // an element dragged from Object Explorer onto the design surface: into the container there (as when dragged on the design surface) 
        // or, if none, a widget is made top level there
        iWorkspace.view_stack().object_dropped([&, object_explorer_element](const ng::i_drag_drop_object& aObject, ng::optional_point const& aDropPosition)
        {
            auto const element = object_explorer_element(aObject);
            if (element == nullptr || !aDropPosition || !iProjectManager.project_active())
                return;
            auto& project = iProjectManager.active_project();
            auto& viewStack = iWorkspace.view_stack();
            auto const designPosition = viewStack.to_window_coordinates(*aDropPosition) + viewStack.root().window_position();
            try
            {
                if (auto const container = find_drop_container(project.root(), *element, designPosition))
                    move_element_to(project, *element, *container, designPosition);
                else if (element->is_nested())
                    move_element_to_canvas(project, *element, project.root(), viewStack, designPosition);
            }
            catch (...)
            {
                // not droppable there
            }
        });
        iWorkspace.view_stack().set_focus_policy(ng::focus_policy::ClickFocus);

        thread_local optional_point tMouseSelectorAnchor;
        thread_local optional_point tMouseSelectorMousePos;

        // a tool selected in the Toolbox (by clicking it) is placed with a rubber band on the design surface (the mouse cursor a 
        // crosshair meanwhile; caddies ignoring the mouse, so the band can be drawn over a window being designed): released, what it 
        // makes is made there (see create_from_tool) and the tool deselected; it is also deselected by Escape (on the design surface 
        // or the Toolbox) or a click anywhere else in the main window
        auto const selected_tool = [this]() -> std::optional<element_tool_t>
        {
            auto const& selection = iToolboxTree.selection_model();
            if (selection.selection().empty() || !selection.has_current_index())
                return {};
            auto const& item = iToolboxModel.item(iToolboxPresentationModel.to_item_model_index(selection.current_index()));
            if (!std::holds_alternative<element_tool_t>(item))
                return {};
            return std::get<element_tool_t>(item);
        };
        // (the keyboard grabbed while placing (see tool_placement_keys))
        auto const grab_escape = [this](bool aGrab)
        {
            auto& keyboard = ng::service<ng::i_keyboard>();
            if (aGrab && !keyboard.is_keyboard_grabbed_by(iToolPlacementKeys))
                keyboard.grab_keyboard(iToolPlacementKeys);
            else if (!aGrab && keyboard.is_keyboard_grabbed_by(iToolPlacementKeys))
                keyboard.ungrab_keyboard(iToolPlacementKeys);
        };
        auto const deselect_tool = [this, grab_escape]()
        {
            if (!iToolboxTree.selection_model().selection().empty())
                iToolboxTree.selection_model().clear_selection();
            set_tool_placement_active(false);
            grab_escape(false);
        };
        iToolPlacementKeys.OnEscape = [this, deselect_tool]()
        {
            // (and the band, if one is being drawn, ended)
            tMouseSelectorAnchor = std::nullopt;
            tMouseSelectorMousePos = std::nullopt;
            deselect_tool();
            iWorkspace.view_stack().update();
        };
        iSink += iToolboxTree.selection_model().selection_changed([this, selected_tool, grab_escape](item_selection const&, item_selection const&)
        {
            set_tool_placement_active(selected_tool().has_value());
            grab_escape(tool_placement_active());
            iWorkspace.view_stack().update();
        });
        iSink += iToolboxTree.keyboard_event([deselect_tool](ng::keyboard_event const& aEvent)
        {
            if (aEvent.type() == ng::keyboard_event_type::KeyPressed && aEvent.scan_code() == ScanCode_ESCAPE && tool_placement_active())
                deselect_tool();
        });
        iSink += dismissing_children([this, deselect_tool](i_widget const* aClicked)
        {
            if (!tool_placement_active() || aClicked == nullptr)
                return;
            auto const within = [aClicked](i_widget const& aWidget) { return aClicked == &aWidget || aClicked->is_descendent_of(aWidget); };
            if (!within(iWorkspace.view_stack()) && !within(iToolboxTree))
                deselect_tool();
        });

        iWorkspace.view_stack().Painting([&](ng::i_graphics_context& aGc) 
        { 
            paint_workspace(aGc); 
        });

        iWorkspace.view_stack().Painted([&](ng::i_graphics_context& aGc)
        {
            if (tMouseSelectorAnchor)
            {
                aGc.draw_rect(rect{ tMouseSelectorAnchor->min(*tMouseSelectorMousePos), tMouseSelectorAnchor->max(*tMouseSelectorMousePos) },
                    service<i_app>().current_style().palette().color(color_role::Selection), service<i_app>().current_style().palette().color(color_role::Selection).with_alpha(0.25));
            }
        });

        iWorkspace.view_stack().Focus([&](neogfx::focus_event aEvent, focus_reason aReason)
        {
            if (aEvent == neogfx::focus_event::FocusGained)
            {
                service<i_clipboard>().activate(*this);
            }
            else if (aEvent == neogfx::focus_event::FocusLost &&
                service<i_clipboard>().sink_active() && &service<i_clipboard>().active_sink() == this)
            {
                service<i_clipboard>().deactivate(*this);
            }
        });

        iWorkspace.view_stack().set_focus();

        iWorkspace.view_stack().Mouse([&, selected_tool, deselect_tool](ng::mouse_event const& aEvent)
        {
            if (!iProjectManager.project_active() || preview_mode())
                return;
            auto const eventPos = aEvent.position() - iWorkspace.view_stack().origin();
            switch (aEvent.type())
            {
            case mouse_event_type::ButtonClicked:
                if (aEvent.is_left_button())
                {
                    // only a click on the empty canvas starts a rubber band (not one on an element, which its caddy handles)
                    auto const designPos = iWorkspace.view_stack().to_window_coordinates(eventPos) + iWorkspace.view_stack().root().window_position();
                    bool onElement = false;
                    if (!tool_placement_active())
                        iProjectManager.active_project().root().visit([&](i_element& aElement)
                        {
                            if (!onElement && aElement.has_caddy() && !aElement.caddy().effectively_hidden() && design_rect(aElement.caddy()).contains(designPos))
                                onElement = true;
                        });
                    if (onElement)
                        break;
                    iProjectManager.active_project().root().select(false, true);
                    iProjectManager.active_project().root().visit([&](i_element& aElement) { aElement.set_mode(element_mode::None); });
                    tMouseSelectorAnchor = eventPos;
                    tMouseSelectorMousePos = eventPos;
                    iWorkspace.view_stack().update();
                }
                break;
            case mouse_event_type::Moved:
                if (tMouseSelectorAnchor && tool_placement_active())
                {
                    // (placing a tool: the band only)
                    tMouseSelectorMousePos = eventPos;
                    iWorkspace.view_stack().update();
                }
                else if (tMouseSelectorAnchor)
                {
                    tMouseSelectorMousePos = eventPos;
                    // (positions compared as design positions so that elements in a window being designed (a nested window) are where they appear)
                    auto& viewStack = iWorkspace.view_stack();
                    auto const origin = viewStack.to_window_coordinates(point{}) + viewStack.root().window_position();
                    rect const band{ tMouseSelectorAnchor->min(*tMouseSelectorMousePos) + origin, tMouseSelectorAnchor->max(*tMouseSelectorMousePos) + origin };
                    iProjectManager.active_project().root().visit([&](i_element& aElement)
                    {
                        if (aElement.has_caddy() && !aElement.caddy().effectively_hidden() &&
                            (aElement.group() == element_group::Widget || aElement.group() == element_group::Layout))
                            aElement.select(band.contains(design_rect(aElement.caddy()).center()), false);
                    });
                    iWorkspace.view_stack().update();
                }
                break;
            case mouse_event_type::ButtonReleased:
                if (aEvent.is_left_button() && tMouseSelectorAnchor && tool_placement_active())
                {
                    // (placing a tool: made where the band is (design coordinates, as elements are compared))
                    auto& viewStack = iWorkspace.view_stack();
                    auto const origin = viewStack.to_window_coordinates(point{}) + viewStack.root().window_position();
                    rect const band{ tMouseSelectorAnchor->min(*tMouseSelectorMousePos) + origin, tMouseSelectorAnchor->max(*tMouseSelectorMousePos) + origin };
                    tMouseSelectorAnchor = std::nullopt;
                    tMouseSelectorMousePos = std::nullopt;
                    auto const tool = selected_tool();
                    deselect_tool();
                    if (tool)
                    {
                        try
                        {
                            iToolboxPresentationModel.create_from_tool(iProjectManager.active_project(), *tool, viewStack, band);
                        }
                        catch (...)
                        {
                            // can't be made there
                        }
                    }
                    viewStack.update();
                }
                else if (aEvent.is_left_button() && tMouseSelectorAnchor)
                {
                    tMouseSelectorAnchor = std::nullopt;
                    tMouseSelectorMousePos = std::nullopt;
                    iWorkspace.view_stack().update();
                }
                else if (aEvent.is_right_button())
                {
                    context_menu menu{ *this, root().mouse_position() + root().window_position() };
                    auto& actionCut = service<i_app>().action_cut();
                    auto& actionCopy = service<i_app>().action_copy();
                    auto& actionPaste = service<i_app>().action_paste();
                    auto& actionDelete = service<i_app>().action_delete();
                    auto& actionSelectAll = service<i_app>().action_select_all();
                    menu.menu().add_action(actionCut);
                    menu.menu().add_action(actionCopy);
                    menu.menu().add_action(actionPaste);
                    menu.menu().add_action(actionDelete);
                    menu.menu().add_separator();
                    menu.menu().add_action(actionSelectAll);
                    menu.exec();
                }
                break;
            }
        });

        iWorkspace.view_stack().QueryMouseCursor([&](ng::mouse_cursor& cursor)
        {
            if (cursor.is_system_cursor() && cursor.system_cursor() == ng::mouse_system_cursor::Arrow)
            {
                if (tool_placement_active())
                    cursor = ng::mouse_system_cursor::Crosshair;
            }
        });

        toolboxTree.presentation_model().dragging_item([&](i_drag_drop_item const&)
        {
            toolboxTree.selection_model().clear_selection();
        });

        // preview (off by default): widgets behave as in a running application; no editing
        aApp.actionPreview.set_checked(preview_mode());
        aApp.actionPreview.checked([&]() { set_preview_mode(true); });
        aApp.actionPreview.unchecked([&]() { set_preview_mode(false); });
        // display ids (off by default): the editor shows element ids rather than their text (never in preview)
        aApp.actionDisplayIds.set_checked(display_ids());
        aApp.actionDisplayIds.checked([&]() { set_display_ids(true); });
        aApp.actionDisplayIds.unchecked([&]() { set_display_ids(false); });
        iSink += preview_mode_changed()([&]()
        {
            toolboxTree.enable_drag_drop_source(!preview_mode());
            objectTree.enable_drag_drop_source(!preview_mode());
            iWorkspace.view_stack().update();
        });

        iWorkspace.view_stack().Keyboard([&, deselect_tool](const ng::keyboard_event& aEvent)
        {
            if (aEvent.type() != ng::keyboard_event_type::KeyPressed || aEvent.scan_code() != ScanCode_ESCAPE)
                return;
            // (placing a tool: Escape deselects it (and ends the band), else it deselects the design surface's elements)
            if (tool_placement_active())
            {
                tMouseSelectorAnchor = std::nullopt;
                tMouseSelectorMousePos = std::nullopt;
                deselect_tool();
                iWorkspace.view_stack().update();
            }
            else if (iProjectManager.project_active())
                iProjectManager.active_project().root().select(false, true);
        });
    }

    // File menu (new, open, add .nrc file, save, close, recent projects) and settings; enabling actions and docks for the active project
    void main_window_ex::init_panes()
    {
        // (View|Panes: a checkable item for each pane (checked: shown); a pane's close button hides it (unchecking its item); a dock 
        // with none of its panes shown is hidden (see update_docks); the panes hidden are remembered (a setting, by their names), as 
        // is where they are (docked (which dock and in what order) or floating (where)); the Output pane is hidden to start with: it is 
        // shown with the Code perspective (see select_perspective) and when something is run that writes to it (see show_output))
        struct pane_info
        {
            ng::dockable* pane;
            ng::translatable_string text;
            std::string name;
        };
        std::vector<pane_info> const panes{
            { &iAssets, "Assets"_t, "assets" },
            { &iToolbox, "Toolbox"_t, "toolbox" },
            { &iWorkflow, "Workflow"_t, "workflow" },
            { &iObjects, "Explorer"_t, "explorer" },
            { &iProperties, "Properties"_t, "properties" },
            { &iOutput, "Output"_t, "output" } };
        std::set<std::string> hidden{ "output" };
        {
            std::istringstream names{ hiddenPanes.value<ng::string>(true).to_std_string() };
            for (std::string name; names >> name; )
                hidden.insert(name);
        }
        auto const remember = [this, panes]()
        {
            std::string names;
            for (auto const& p : panes)
                if (!p.pane->visible() && p.pane != &iOutput)
                    names += (names.empty() ? "" : " ") + p.name;
            hiddenPanes.set_value(ng::string{ names });
        };
        {
            std::map<std::string, std::vector<std::string>> saved;
            std::istringstream entries{ paneLayout.value<ng::string>(true).to_std_string() };
            for (std::string entry; entries >> entry; )
            {
                std::vector<std::string> fields;
                std::istringstream parts{ entry };
                for (std::string field; std::getline(parts, field, ':'); )
                    fields.push_back(field);
                if (fields.size() >= 3u)
                    saved[fields[0]] = fields;
            }
            // (docked: in each dock in their saved order (those not saved staying first); floating: where they were)
            std::vector<std::pair<std::uint32_t, ng::dockable*>> left, right, bottom;
            for (auto const& p : panes)
                if (auto const s = saved.find(p.name); s != saved.end())
                    try
                    {
                        auto const& fields = s->second;
                        if (fields[1] == "L" || fields[1] == "R" || fields[1] == "B")
                            (fields[1] == "L" ? left : fields[1] == "R" ? right : bottom).emplace_back(static_cast<std::uint32_t>(std::stoul(fields[2])), p.pane);
                        else if (fields[1] == "F" && fields.size() == 6u)
                            p.pane->float_at(ng::rect{ ng::point{ std::stod(fields[2]), std::stod(fields[3]) }, ng::size{ std::stod(fields[4]), std::stod(fields[5]) } });
                    }
                    catch (std::exception const&) {}
            std::ranges::stable_sort(left, {}, &std::pair<std::uint32_t, ng::dockable*>::first);
            std::ranges::stable_sort(right, {}, &std::pair<std::uint32_t, ng::dockable*>::first);
            std::ranges::stable_sort(bottom, {}, &std::pair<std::uint32_t, ng::dockable*>::first);
            for (auto const& d : left)
                d.second->dock(iLeftDock);
            for (auto const& d : right)
                d.second->dock(iRightDock);
            for (auto const& d : bottom)
                d.second->dock(iBottomDock);
        }
        auto const rememberLayout = [this, panes]()
        {
            std::ostringstream entries;
            for (auto const& p : panes)
            {
                if (p.pane->is_floating())
                {
                    auto const geometry = p.pane->floating_geometry().value();
                    entries << (entries.tellp() > 0 ? " " : "") << p.name << ":F:" << geometry.x << ":" << geometry.y << ":" << geometry.cx << ":" << geometry.cy;
                }
                else if (p.pane->is_docked())
                {
                    auto const& dock = p.pane->which_dock();
                    auto const& items = dock.items();
                    std::uint32_t index = 0u;
                    while (index < items.size() && &*items[index] != static_cast<ng::i_dockable*>(p.pane))
                        ++index;
                    entries << (entries.tellp() > 0 ? " " : "") << p.name << ":" << (&dock == &iLeftDock ? "L" : &dock == &iRightDock ? "R" : "B") << ":" << index;
                }
            }
            paneLayout.set_value(ng::string{ entries.str() });
        };
        for (auto const& p : panes)
        {
            auto* const pane = p.pane;
            if (hidden.contains(p.name))
                pane->hide();
            auto& action = *iPaneActions.emplace_back(pane, std::make_unique<ng::action>(p.text)).second;
            action.set_checkable(true);
            action.set_checked(pane->visible());
            menuPanes.add_action(action);
            iSink += action.checked([pane]() { pane->show(); });
            iSink += action.unchecked([pane]() { pane->hide(); });
            iSink += pane->visibility_changed([this, pane, &action, remember]()
            {
                action.set_checked(pane->visible());
                remember();
                update_docks();
            });
            auto const placed = [this, rememberLayout]()
            {
                rememberLayout();
                update_docks();
            };
            iSink += pane->docked([placed](ng::i_dock&) { placed(); });
            iSink += pane->floating_changed(placed);
            iSink += pane->floating_geometry_changed(rememberLayout);
        }
    }

    void main_window_ex::update_docks()
    {
        // (a dock is shown if any of the panes docked in it are; a floating pane's window if it is)
        auto const any_shown = [](ng::dock const& aDock)
        {
            return std::any_of(aDock.items().begin(), aDock.items().end(), [](auto const& aPane) { return aPane->as_widget().visible(); });
        };
        bool const active = iProjectManager.project_active();
        iLeftDock.show(active && any_shown(iLeftDock));
        iRightDock.show(active && any_shown(iRightDock));
        iBottomDock.show(active && any_shown(iBottomDock));
        std::erase_if(iNewDocks, [](ng::dock* aDock)
        {
            if (!aDock->visible())
                return false;
            auto width = aDock->parent_layout().fixed_size().cx;
            for (auto const& pane : aDock->items())
                if (pane->as_widget().visible())
                    width = std::max(width, std::ceil(pane->docked_widget().minimum_size().cx + 
                        pane->as_widget().internal_spacing().size().cx + aDock->internal_spacing().size().cx));
            aDock->parent_layout().set_fixed_size(ng::size{ width });
            return true;
        });
        for (auto* pane : { &iAssets, &iToolbox, &iWorkflow, &iObjects, &iProperties, &iOutput })
            if (pane->is_floating())
                pane->floating_window().as_widget().show(active && pane->visible());
    }

    void main_window_ex::init_file_actions(main_app& aApp, settings& aSettings, project_manager& aProjectManager)
    {
        auto update_ui = [&]()
        {
            aApp.actionFileClose.enable(aProjectManager.project_active());
            aApp.actionFileAddNrc.enable(aProjectManager.project_active());
            aApp.actionFileSave.enable(aProjectManager.project_active() && aProjectManager.active_project().dirty());
            update_docks();
        };

        update_ui();

        auto open_files = [&](ng::file_paths const& aFiles)
        {
            std::optional<loading_popup> loadingPopup;
            loadingPopup.emplace(mainWindow, aProjectManager);
            std::vector<i_project*> opened;
            // .nrc files opened together form one project (the first being its primary file); a project file (.dsproj) lists them
            i_project* nrcProject = nullptr;
            for (auto const& file : aFiles)
            {
                std::filesystem::path const filePath{ file };
                if (filePath.extension() == ".dsproj")
                {
                    opened.push_back(&aProjectManager.open_project(file));
                }
                else if (filePath.extension() == ".nrc")
                {
                    try
                    {
                        if (nrcProject == nullptr)
                            opened.push_back(nrcProject = &aProjectManager.open_project(file));
                        else
                            nrcProject->add_file(ng::string{ file });
                    }
                    catch (std::exception const& e)
                    {
                        ng::service<ng::i_surface_manager>().display_error_message("Open Project"_t, ng::string{ e.what() });
                    }
                }
                else if (aProjectManager.project_active())
                    aProjectManager.active_project().create_element(aProjectManager.active_project().root(), "file"_s, ng::string{ file });
                else
                {
                    ng::sink sink = aProjectManager.project_added([&](i_project& aProject)
                    {
                        aProject.create_element(aProject.root(), "file"_s, ng::string{ file });
                    });
                    aApp.action_file_new().triggered()();
                }
            }
            // (its design elements (windows etc.) aren't opened: double-clicking one in Object Explorer opens it; its source file and script 
            // editors that were open when it was last closed are)
            loadingPopup.reset();
            for (auto* project : opened)
                restore_editors(*project);
        };

        // File | Recent Projects: the files of the projects most recently opened or saved (the most recent first; up to 10), as saved in 
        // the settings (separated by '|'); each of the menu's actions is in it while it has a file
        auto& recentProjects = aSettings.setting("environment.documents.recent_projects"_s);
        auto same_file = [](std::string const& aLhs, std::string const& aRhs)
        {
            std::error_code ec;
            return aLhs == aRhs || (std::filesystem::equivalent(std::filesystem::path{ aLhs }, std::filesystem::path{ aRhs }, ec) && !ec);
        };
        auto set_recent_projects = [this, &recentProjects](std::vector<std::string> const& aFiles)
        {
            while (menuRecentProjects.count() != 0u)
                menuRecentProjects.remove_at(0u);
            std::string saved;
            for (std::size_t i = 0u; i < iRecentProjects.size(); ++i)
            {
                iRecentProjects[i].first = i < aFiles.size() ? aFiles[i] : std::string{};
                if (i >= aFiles.size())
                    continue;
                iRecentProjects[i].second->set_text(ng::string{ aFiles[i] });
                menuRecentProjects.add_action(*iRecentProjects[i].second);
                saved += (i != 0u ? "|" : "") + aFiles[i];
            }
            if (recentProjects.value<ng::string>(true).to_std_string() != saved)
                recentProjects.set_value(ng::string{ saved });
        };
        // (a file becomes the most recent (aAdd), or is no longer one)
        auto add_recent_project = [this, same_file, set_recent_projects](std::string const& aFile, bool aAdd = true)
        {
            std::vector<std::string> files;
            if (aAdd)
                files.push_back(aFile);
            for (auto const& recent : iRecentProjects)
                if (!recent.first.empty() && !same_file(recent.first, aFile) && files.size() < iRecentProjects.size())
                    files.push_back(recent.first);
            set_recent_projects(files);
        };
        for (std::size_t i = 0u; i < 10u; ++i)
        {
            auto& recentAction = *iRecentProjects.emplace_back(std::string{}, std::make_unique<ng::action>(ng::string{})).second; // (with a text: not a separator)
            iSink += recentAction.triggered([&, i, same_file, open_files, add_recent_project]()
            {
                std::string const file = iRecentProjects[i].first;
                std::error_code ec;
                if (!std::filesystem::exists(std::filesystem::path{ file }, ec))
                {
                    ng::service<ng::i_surface_manager>().display_error_message("Open Project"_t, ng::string{ "File not found"_t.to_std_string() + ":\n" + file });
                    add_recent_project(file, false);
                    return;
                }
                // (a project that is already open is activated)
                for (auto const& project : aProjectManager.projects())
                    if (project->has_path() && same_file(project->path().to_std_string(), file))
                    {
                        aProjectManager.activate_project(*project);
                        add_recent_project(file);
                        return;
                    }
                open_files({ file });
            });
        }
        {
            std::vector<std::string> files;
            std::istringstream saved{ recentProjects.value<ng::string>(true).to_std_string() };
            for (std::string file; files.size() < iRecentProjects.size() && std::getline(saved, file, '|');)
                if (!file.empty())
                    files.push_back(file);
            set_recent_projects(files);
        }

        iSink += aProjectManager.ProjectAdded([&, update_ui, add_recent_project](i_project& aProject) 
        { 
            iSink += aProject.modified([update_ui]() { update_ui(); });
            if (aProject.has_path())
                add_recent_project(aProject.path().to_std_string());
            update_ui(); 
        });
        iSink += aProjectManager.ProjectRemoved([update_ui](i_project&) { update_ui(); });
        iSink += aProjectManager.ProjectActivated([update_ui](i_project&) { update_ui(); });

        iSink += aApp.actionFileClose.triggered([&]() 
        { 
            if (aProjectManager.project_active() && save_changes(aProjectManager.active_project()))
                close_active_project();
        });

        iSink += aApp.actionFileSave.triggered([&, update_ui, add_recent_project]()
        {
            if (!aProjectManager.project_active())
                return;
            auto& project = aProjectManager.active_project();
            std::string path;
            // a project of more than one .nrc file, or with source files, scripts or scenes (files) added to it, is saved as a project file 
            // (.dsproj) listing them
            bool needsProjectFile = project.file_count() > 1u;
            for (auto const& e : project.root().children())
                if ((e->group() == element_group::Script || e->group() == element_group::Scene) && project.in_project(*e) && 
                    std::filesystem::path{ e->id().to_std_string() }.is_absolute())
                    needsProjectFile = true;
                else if (e->group() == element_group::Code && !e->children().empty())
                    needsProjectFile = true;
            if (project.has_path() && (!needsProjectFile || std::filesystem::path{ project.path().to_std_string() }.extension() == ".dsproj"))
                path = project.path().to_std_string();
            else
            {
                auto const extension = needsProjectFile ? std::string{ ".dsproj" } : std::string{ ".nrc" };
                auto file = ng::save_file_dialog(mainWindow, ng::file_dialog_spec{ "Save Project", project.name().to_std_string() + extension, { "*" + extension }, "Project Files" });
                if (!file)
                    return;
                path = *file;
                if (std::filesystem::path{ path }.extension().empty())
                    path += extension;
            }
            try
            {
                project.save(ng::string{ path });
                add_recent_project(path);
            }
            catch (std::exception const& e)
            {
                ng::service<ng::i_surface_manager>().display_error_message("Save Project"_t, ng::string{ e.what() });
            }
            iTranslationsNeedUpdate = true; // (translations without a source aren't saved)
            update_ui();
        });

        aApp.action_file_open().triggered([&, open_files]()
        {
            auto files = ng::open_file_dialog(mainWindow, ng::file_dialog_spec{ "Open Project", {}, { "*.dsproj", "*.nrc" }, "Project Files" });
            if (files)
                open_files(files.value());
        });

        // adding .nrc files to the open project (e.g. one with resources it uses)
        aApp.actionFileAddNrc.triggered([&]()
        {
            if (!aProjectManager.project_active())
                return;
            auto files = ng::open_file_dialog(mainWindow, ng::file_dialog_spec{ "Add .nrc File to Project", {}, { "*.nrc" }, "Resource Files" });
            if (!files)
                return;
            loading_popup loadingPopup{ mainWindow, aProjectManager };
            auto& project = aProjectManager.active_project();
            for (auto const& file : files.value())
            {
                try
                {
                    project.add_file(ng::string{ file });
                }
                catch (std::exception const& e)
                {
                    ng::service<ng::i_surface_manager>().display_error_message("Add .nrc File to Project"_t, ng::string{ e.what() });
                }
            }
            iTranslationsNeedUpdate = true; // (the added files' translations)
            // elements already shown may use resources from the added files so apply their attributes again
            project.root().visit([](i_element& aElement) { aElement.apply_attributes(show_ids()); });
        });

        aApp.action_file_new().triggered([&, open_files]()
        {
            new_project_dialog_ex dialog{ mainWindow };
            if (dialog.exec() != ng::dialog_result::Accepted)
                return;
            try
            {
                open_files({ dialog.create_project() });
                if (!dialog.is_game())
                    return;
                // a game's first scene opened, in the game's perspective
                if (auto const perspective = find_perspective(dialog.perspective()))
                    select_perspective(*perspective);
                for (auto const& element : aProjectManager.active_project().root().children())
                {
                    if (element->group() != element_group::Scene)
                        continue;
                    auto& scene = *element;
                    auto& workspace = iWorkspace.view_stack();
                    auto scratch = ng::make_ref<ng::widget<>>(workspace.root().as_widget());
                    scene.create_layout_item(*scratch);
                    if (scene.has_layout_item() && scene.layout_item().is_widget())
                    {
                        auto window = ng::ref_ptr<ng::i_widget>{ scene.layout_item().as_widget() };
                        workspace.add(window);
                        window->move(ng::point{ 32.0_dip, 32.0_dip });
                        if (window->is_root() && window->root().is_nested())
                            ng::service<ng::i_surface_manager>().nest_for(workspace, ng::nest_type::MDI).add(window->root().native_window());
                    }
                    break;
                }
            }
            catch (std::exception const& e)
            {
                ng::service<ng::i_surface_manager>().display_error_message("New Project"_t, ng::string{ e.what() });
            }
        });

        aApp.actionSettings.triggered([&]()
        {
            ng::settings_dialog dialog{ mainWindow, aSettings };
            dialog.exec();
        });
    }

    // a project about to be closed: its changes that haven't been saved (if any; its editors' too), saved or not, as chosen (false: not 
    // to be closed)
    bool main_window_ex::save_changes(i_project const& aProject)
    {
        if (!aProject.dirty())
            return true;
        iProjectManager.activate_project(aProject);
        auto const result = editor_panels::ask_to_save(*this, aProject.has_path() ? ng::string{ aProject.path() } : ng::string{ aProject.name() });
        if (result == ng::standard_button::Save)
        {
            ng::service<ng::i_app>().action_file_save().triggered().sync_trigger();
            return !aProject.dirty();
        }
        return result == ng::standard_button::Discard;
    }

    void main_window_ex::close_active_project()
    {
        auto& project = iProjectManager.active_project();
        save_editors(project);
        project.set_clean(); // (what isn't saved has been asked about: its editors don't ask)
        std::vector<ng::i_window*> editors;
        project.root().visit([&](i_element& aElement)
        {
            if (!aElement.needs_caddy() && aElement.has_layout_item() && aElement.layout_item().is_widget() && 
                aElement.layout_item().as_widget().is_root() && !aElement.layout_item().as_widget().root().is_closed())
                editors.push_back(&aElement.layout_item().as_widget().root());
        });
        for (auto* editor : editors)
            editor->close();
        remove_caddies(project);
        iProjectManager.close_project(project);
    }

    void main_window_ex::close_projects()
    {
        while (iProjectManager.project_active())
            close_active_project();
    }

    // an element whose own window opens in the workspace (it has no caddy: e.g. a source file, whose window is its editor): its window 
    // opened, unless it is open (false: it has none)
    bool main_window_ex::open_editor(i_element& aElement)
    {
        if (aElement.has_layout_item() && !aElement.layout_item().as_widget().root().is_closed())
            return true;
        auto& workspace = iWorkspace.view_stack();
        auto scratch = ng::make_ref<ng::widget<>>(workspace.root().as_widget());
        aElement.create_layout_item(*scratch);
        if (!aElement.has_layout_item() || !aElement.layout_item().is_widget())
            return false;
        auto window = ng::ref_ptr<ng::i_widget>{ aElement.layout_item().as_widget() };
        workspace.add(window);
        // (placed, then nested: once nested, a window that remembers where it was (e.g. a script's editor) is put back there)
        window->move(ng::point{ 32.0_dip, 32.0_dip });
        if (window->is_root() && window->root().is_nested())
            ng::service<ng::i_surface_manager>().nest_for(workspace, ng::nest_type::MDI).add(window->root().native_window());
        return true;
    }

    // a project's source file and script editors that are open kept, for when it is next opened (see editor_panels::save_editors): as it is 
    // closed
    void main_window_ex::save_editors(i_project& aProject)
    {
        std::map<ng::i_window const*, i_element*> elements;
        aProject.root().visit([&](i_element& aElement)
        {
            if (is_code(aElement) && aElement.has_layout_item() && aElement.layout_item().is_widget() && 
                aElement.layout_item().as_widget().is_root() && !aElement.layout_item().as_widget().root().is_closed())
                elements[&aElement.layout_item().as_widget().root()] = &aElement;
        });
        editor_panels::open_editors open;
        for (auto const& editor : iEditorWindows)
            if (auto const e = elements.find(editor.window); e != elements.end())
            {
                auto const& element = *e->second;
                open.maximized = open.maximized || e->first->is_maximized();
                open.editors.push_back({ element.type().to_std_string(), iLastCodeEditor.valid() && &*iLastCodeEditor == &element, element.id().to_std_string() });
            }
        editor_panels::save_editors(aProject, open);
    }

    void main_window_ex::restore_editors(i_project& aProject)
    {
        auto const saved = editor_panels::load_editors(aProject);
        i_element* last = nullptr;
        {
            neolib::scoped_flag sf{ iSelectingPerspective }; // (the perspective stays the project's: see show_editor)
            for (auto const& editor : saved.editors)
            {
                std::error_code ec;
                if ((editor.type != "source_file" && editor.type != "script") || !std::filesystem::is_regular_file(std::filesystem::path{ editor.path }, ec))
                    continue;
                // (its element the project's, if it has one, else one beside the project, as it was)
                i_element* element = nullptr;
                aProject.root().visit([&](i_element& aElement)
                {
                    if (is_code(aElement) && aElement.id().to_std_string_view() == editor.path)
                        element = &aElement;
                });
                if (element == nullptr)
                    element = &aProject.open_element(ng::string{ editor.type }, ng::string{ editor.path });
                if (open_editor(*element) && (last == nullptr || editor.active))
                    last = element;
            }
        }
        if (last == nullptr)
            return;
        iLastCodeEditor = weak_ref_ptr<i_element>{ *last };
        if (saved.maximized)
            last->layout_item().as_widget().root().maximize(); // (and so the others: see nest::add)
        // (shown, and the last one active, if the project's perspective is Code, else hidden)
        if (auto const perspective = std::find(iPerspectiveTools.begin(), iPerspectiveTools.end(), iPerspective); perspective != iPerspectiveTools.end())
            select_perspective(static_cast<std::size_t>(perspective - iPerspectiveTools.begin()));
    }

    void main_window_ex::close()
    {
        close_projects();
        main_window::close();
    }

    void main_window_ex::add_action(uuid const& aMenuId, i_action& aAction)
    {
        if (aMenuId == id::MenuBar)
        {
            menuBar.insert_action_at(menuBar.find(menuTools), aAction);
        }
        else if (aMenuId == id::ToolsMenu)
        {
            menuTools.add_action(aAction);
        }
        else if (aMenuId == id::CodeToolbar)
        {
            auto const added = [this]()
            {
                auto& button = standardToolbar.button(standardToolbar.button_count() - 1u);
                button.show(perspective_kind_of(iPerspective.to_std_string_view()) == perspective_kind::Code);
                iCodeButtons.push_back(&button);
            };
            if (iCodeButtons.empty())
            {
                standardToolbar.add_separator();
                added();
            }
            standardToolbar.add_action(aAction);
            added();
        }
        else
        {
            menuBar.insert_action_at(menuBar.find_sub_menu(aMenuId), aAction);
        }
    }

    void main_window_ex::add_sub_menu(uuid const& aMenuId, i_menu& aSubMenu)
    {
        if (aMenuId == id::MenuBar)
        {
            menuBar.insert_sub_menu_at(menuBar.find(menuTools), aSubMenu);
        }
        else if (aMenuId == id::ToolsMenu)
        {
            menuTools.add_sub_menu(aSubMenu);
        }
        else
        {
            menuBar.insert_sub_menu_at(menuBar.find_sub_menu(aMenuId), aSubMenu);
        }
    }

    i_project_manager& main_window_ex::projects()
    {
        return iProjectManager;
    }

    i_widget& main_window_ex::workspace()
    {
        return iWorkspace.view_stack();
    }

    i_layout& main_window_ex::scene_explorer_layout()
    {
        return iSceneObjectsTabLayout;
    }

    i_layout& main_window_ex::scene_properties_layout()
    {
        return iScenePropertiesLayout;
    }

    i_layout& main_window_ex::scene_toolbox_layout()
    {
        return iSceneToolboxLayout;
    }

    i_layout& main_window_ex::asset_toolbox_layout()
    {
        return iAssetsLayout;
    }

    void main_window_ex::show_scene_tabs(bool aScene)
    {
        // (asked for by a scene editor as it is activated: the window it is)
        auto const& windowManager = ng::service<ng::i_window_manager>();
        iSceneWindow = aScene && windowManager.window_activated() ? &windowManager.active_window() : nullptr;
        select_scene_tabs(aScene);
        // (and a game perspective: its scene's game's)
        if (iSceneWindow && iProjectManager.project_active())
        {
            i_element const* sceneElement = nullptr;
            iProjectManager.active_project().root().visit([&](i_element& aElement)
            {
                if (!sceneElement && aElement.group() == element_group::Scene && aElement.has_layout_item() && aElement.layout_item().is_widget() &&
                    aElement.layout_item().as_widget().is_root() && &aElement.layout_item().as_widget().root() == iSceneWindow)
                    sceneElement = &aElement;
            });
            if (sceneElement)
            {
                iLastSceneEditor = weak_ref_ptr<i_element>{ const_cast<i_element&>(*sceneElement) };
                choose_perspective_for(*sceneElement);
            }
        }
    }

    i_string const& main_window_ex::perspective() const
    {
        return iPerspective;
    }

    std::optional<std::size_t> main_window_ex::find_perspective(std::string_view aTool) const
    {
        for (std::size_t perspective = 0u; perspective < iPerspectiveTools.size(); ++perspective)
            if (iPerspectiveTools[perspective].to_std_string_view() == aTool)
                return perspective;
        return {};
    }

    // (a perspective's App element type kept as a number: its hash (32 bits, so exactly a scalar))
    namespace
    {
        ng::scalar perspective_hash(std::string_view aTool)
        {
            std::uint32_t hash = 2166136261u; // (FNV-1a)
            for (unsigned char ch : aTool)
            {
                hash ^= ch;
                hash *= 16777619u;
            }
            return static_cast<ng::scalar>(hash);
        }
    }

    // a project's perspective as it was when it was last chosen (kept between sessions with the project's editors' numbers: see 
    // editor_panels), else App
    void main_window_ex::restore_perspective(i_project const& aProject)
    {
        std::optional<std::size_t> perspective;
        if (auto const saved = editor_panels::load(aProject, "perspective"); saved.size() == 1u)
            for (std::size_t p = 0u; !perspective && p < iPerspectiveTools.size(); ++p)
                if (perspective_hash(iPerspectiveTools[p].to_std_string_view()) == saved[0])
                    perspective = p;
        if (!perspective)
            perspective = find_perspective("app");
        if (perspective)
            select_perspective(*perspective);
    }

    // a perspective chosen (its button clicked, or see choose_perspective_for): its kind of editor shown and the others hidden: a game 
    // perspective: the scene editors; Code: the code (source file) and script editors (and the Output pane); an app perspective: the 
    // GUI editors (the windows and dialogs on the design surface)
    void main_window_ex::select_perspective(std::size_t aPerspective)
    {
        neolib::scoped_flag sf{ iSelectingPerspective }; // (editors activated as others are hidden don't choose theirs: see show_editor)
        auto const& chosen = iPerspectiveTools[aPerspective];
        auto const kind = perspective_kind_of(chosen.to_std_string_view());
        bool const game = (kind == perspective_kind::Scene);
        bool const code = (kind == perspective_kind::Code);
        bool const wasCode = (perspective_kind_of(iPerspective.to_std_string_view()) == perspective_kind::Code);
        for (std::size_t perspective = 0u; perspective < iPerspectiveButtons.size(); ++perspective)
            iPerspectiveButtons[perspective]->set_checked(perspective == aPerspective);
        // (e.g. the scene editors' cameras: see scene_editor::apply_perspective)
        if (iPerspective != chosen)
        {
            iPerspective = chosen;
            PerspectiveChanged();
        }
        // (Output comes and goes with Code; once in it, it stays as it is put)
        if (code != wasCode)
            iOutput.show(code);
        for (auto* button : iCodeButtons)
            button->show(code);
        if (!iProjectManager.project_active())
            return;
        // (the project's, kept: see restore_perspective)
        editor_panels::save(iProjectManager.active_project(), "perspective", { perspective_hash(chosen.to_std_string_view()) }, false);
        iProjectManager.active_project().root().visit([game, code](ds::i_element& aElement)
        {
            if (aElement.group() == ds::element_group::Scene || is_code(aElement))
            {
                if (aElement.has_layout_item() && aElement.layout_item().is_widget() &&
                    aElement.layout_item().as_widget().is_root() && !aElement.layout_item().as_widget().root().is_closed())
                    aElement.layout_item().as_widget().show(is_code(aElement) ? code : game);
            }
            else if (aElement.has_caddy() && aElement.has_parent() && !aElement.parent().has_caddy())
                aElement.caddy().show(!game && !code); // (a top-level one: in the workspace)
        });
        if (!game)
            select_scene_tabs(false);
        // (the editor last active in this perspective: active again)
        if (auto& last = (code ? iLastCodeEditor : iLastSceneEditor); (game || code) && last.valid())
        {
            auto& element = *last;
            if (element.has_layout_item() && element.layout_item().is_widget() && element.layout_item().as_widget().is_root() &&
                !element.layout_item().as_widget().root().is_closed())
                element.layout_item().as_widget().root().activate();
        }
        else if (!game && !code && iLastGuiEditor.valid())
        {
            auto& element = *iLastGuiEditor;
            if (element.has_caddy())
                element.caddy().set_focus();
        }
    }

    // the perspective switched to suit an editor opened (or activated) for aElement, if it doesn't already: a scene: a game 
    // perspective (its game's, else 3D Game's); a source file or script: Code; a window or dialog (or one of their widgets): the App 
    // perspective
    void main_window_ex::choose_perspective_for(i_element const& aElement)
    {
        auto const is_game = [](std::string const& aTool) { return perspective_kind_of(aTool) == perspective_kind::Scene; };
        bool const scene = aElement.group() == element_group::Scene;
        bool const code = is_code(aElement);
        if (!scene && !code && !aElement.has_caddy())
            return;
        if (perspective_kind_of(iPerspective.to_std_string_view()) == (scene ? perspective_kind::Scene : code ? perspective_kind::Code : perspective_kind::Gui))
            return;
        auto const find = [&](std::string const& aTool) { return find_perspective(aTool); };
        std::optional<std::size_t> perspective;
        if (scene)
        {
            // (the game it is part of: its App element)
            for (auto const* e = &aElement; !perspective && e->has_parent(); e = &e->parent())
                if (e->parent().group() == element_group::App && is_game(e->parent().type().to_std_string()))
                    perspective = find(e->parent().type().to_std_string());
            if (!perspective)
                perspective = find("3D_game");
            for (std::size_t p = 0u; !perspective && p < iPerspectiveTools.size(); ++p)
                if (is_game(iPerspectiveTools[p].to_std_string()))
                    perspective = p;
        }
        else
            perspective = find(code ? "code" : "app");
        if (perspective)
            select_perspective(*perspective);
    }

    void main_window_ex::show_editor(i_element& aElement)
    {
        if (iSelectingPerspective)
            return;
        if (is_code(aElement))
            iLastCodeEditor = weak_ref_ptr<i_element>{ aElement };
        choose_perspective_for(aElement);
    }

    // Window menu: Next Tab and Previous Tab (the menu's first items), then the editors' windows
    void main_window_ex::init_window_menu(main_app& aApp)
    {
        iSink += aApp.actionNextTab.triggered([this]() { activate_next_editor_window(true); });
        iSink += aApp.actionPreviousTab.triggered([this]() { activate_next_editor_window(false); });
        auto const changed = [this]()
        {
            auto const& projects = iProjectManager.projects();
            return !iExiting && std::any_of(projects.begin(), projects.end(), [](auto const& aProject) { return aProject->dirty(); });
        };
        iSink += window_event([this, changed](ng::window_event& aEvent)
        {
            if (aEvent.type() != ng::window_event_type::Close || !changed())
                return;
            window_event().accept();
            iExitAsked = true;
        });
        iSink += aApp.quit_requested([this, changed](int)
        {
            if (!changed())
            {
                // (closed now: as the app is destroyed the windows, which listen to the projects, have already gone)
                close_projects();
                return;
            }
            ng::service<ng::i_app>().cancel_quit();
            iExitAsked = true;
        });
        iEditorWindowsUpdater.emplace(*this, [this](ng::widget_timer& aTimer)
        {
            aTimer.again();
            // (asked here, rather than as the window is told to close (which it is then in the middle of))
            if (std::exchange(iExitAsked, false))
            {
                auto const projects = iProjectManager.projects();
                iExiting = std::all_of(projects.begin(), projects.end(), [this](auto const& aProject) { return save_changes(*aProject); });
                if (iExiting)
                {
                    ng::service<ng::i_app>().quit(0);
                    return;
                }
            }
            if (!update_editor_windows())
                return;
            // (it may have been closed since it was chosen)
            auto* const chosen = std::exchange(iEditorWindowChosen, nullptr);
            if (std::any_of(iEditorWindows.begin(), iEditorWindows.end(), [&](auto const& e) { return e.window == chosen; }))
                activate_editor_window(*chosen);
        }, std::chrono::milliseconds{ 50 });
    }

    // the Window menu's list of editors (those open, whether or not their perspective is chosen: a tick beside the active one's), and 
    // the workspace's tab bar: a tab for each code and script editor, only there when they are maximized (false: not updated, as the menu is open)
    bool main_window_ex::update_editor_windows()
    {
        std::vector<ng::i_window*> windows;
        bool maximized = false;
        auto const& surfaceManager = ng::service<ng::i_surface_manager>();
        for (std::size_t n = 0u; n < surfaceManager.nest_count(); ++n)
        {
            auto const& nest = surfaceManager.nest_at(n);
            if (nest.type() != ng::nest_type::MDI || &nest.widget() != static_cast<ng::i_widget*>(&iWorkspace.view_stack()))
                continue;
            for (std::size_t w = 0u; w < nest.nested_window_count(); ++w)
            {
                auto& window = nest.nested_window(w).surface_window().as_window();
                if (window.is_closed() || window.title_text().empty())
                    continue;
                windows.push_back(&window);
                maximized = maximized || (window.as_widget().visible() && window.is_maximized());
            }
        }
        auto const& windowManager = ng::service<ng::i_window_manager>();
        auto* const active = windowManager.window_activated() ? &windowManager.active_window() : nullptr;
        bool const tabs = maximized && perspective_kind_of(iPerspective.to_std_string_view()) == perspective_kind::Code;
        bool closed = false;
        auto const same_window = [](editor_window const& aLhs, ng::i_window const* aRhs) { return aLhs.window == aRhs; };
        if (!std::equal(iEditorWindows.begin(), iEditorWindows.end(), windows.begin(), windows.end(), same_window))
        {
            if (menuWindow.is_open())
                return false;
            closed = windows.size() < iEditorWindows.size();
            if (!iEditorWindows.empty())
                for (std::size_t item = 0u; item <= iEditorWindows.size(); ++item) // (and the separator before them)
                    menuWindow.remove_at(menuWindow.count() - 1u);
            iEditorWindows.clear();
            if (!windows.empty())
                menuWindow.add_separator();
            for (auto* window : windows)
            {
                auto& action = *iEditorWindows.emplace_back(window, std::make_unique<ng::action>(window->title_text()), false).action;
                action.set_checkable(true);
                menuWindow.add_action(action);
                action.triggered([this, window]() { iEditorWindowChosen = window; });
            }
        }
        std::uint32_t tabCount = 0u;
        for (auto& editor : iEditorWindows)
        {
            if (editor.action->text() != editor.window->title_text())
                editor.action->set_text(editor.window->title_text());
            bool const visible = editor.window->as_widget().visible();
            editor.action->set_checked(visible && editor.window == active);
            editor.tab = tabs && visible;
            if (!editor.tab)
                continue;
            neolib::scoped_flag sf{ iUpdatingEditorTabs };
            if (tabCount == iWorkspace.tab_count())
            {
                auto& newTab = iWorkspace.add_tab(editor.window->title_text());
                newTab.selected([this, &newTab]()
                {
                    if (iUpdatingEditorTabs)
                        return;
                    auto index = iWorkspace.index_of(newTab);
                    for (auto const& e : iEditorWindows)
                        if (e.tab && index-- == 0u)
                        {
                            iEditorWindowChosen = e.window;
                            break;
                        }
                });
            }
            auto& tab = iWorkspace.tab(tabCount++);
            if (tab.text() != editor.window->title_text())
                tab.set_text(editor.window->title_text());
            if (editor.window == active && !tab.is_selected())
                tab.select();
        }
        neolib::scoped_flag sf{ iUpdatingEditorTabs };
        while (iWorkspace.tab_count() > tabCount)
            iWorkspace.remove_tab(iWorkspace.tab_count() - 1u);
        // (the active one closed: the one whose tab is now selected takes its place)
        if (closed && iWorkspace.is_tab_selected() && 
            std::none_of(iEditorWindows.begin(), iEditorWindows.end(), [&](auto const& e) { return e.window == active; }))
        {
            auto index = iWorkspace.index_of(iWorkspace.selected_tab());
            for (auto const& editor : iEditorWindows)
                if (editor.tab && index-- == 0u)
                    iEditorWindowChosen = editor.window;
        }
        return true;
    }

    void main_window_ex::activate_editor_window(ng::i_window& aWindow)
    {
        // (its perspective chosen)
        i_element* element = nullptr;
        if (iProjectManager.project_active())
            iProjectManager.active_project().root().visit([&](i_element& aElement)
            {
                if ((aElement.group() == element_group::Scene || is_code(aElement)) && aElement.has_layout_item() && aElement.layout_item().is_widget() &&
                    aElement.layout_item().as_widget().is_root() && &aElement.layout_item().as_widget().root() == &aWindow)
                    element = &aElement;
            });
        if (element)
            show_editor(*element);
        aWindow.as_widget().show();
        aWindow.activate();
    }

    void main_window_ex::activate_next_editor_window(bool aForward)
    {
        if (!update_editor_windows())
            return;
        std::vector<ng::i_window*> windows;
        std::size_t current = 0u;
        for (auto const& editor : iEditorWindows)
            if (editor.window->as_widget().visible())
            {
                if (editor.action->is_checked() || (editor.tab && iWorkspace.tab(static_cast<std::uint32_t>(windows.size())).is_selected()))
                    current = windows.size();
                windows.push_back(editor.window);
            }
        if (!windows.empty())
            activate_editor_window(*windows[(current + (aForward ? 1u : windows.size() - 1u)) % windows.size()]);
    }

    void main_window_ex::show_output(output_tab aTab)
    {
        iOutput.show();
        (aTab == output_tab::Build ? iBuildOutputTab : iProgramOutputTab).tab().select();
    }

    void main_window_ex::clear_output(output_tab aTab)
    {
        (aTab == output_tab::Build ? iBuildOutputText : iProgramOutputText).clear();
    }

    void main_window_ex::write_output(output_tab aTab, i_string const& aText)
    {
        // (its end kept in view, unless its cursor has been moved from there; only so much is kept (its last), as the more there is the 
        // longer each addition takes)
        static constexpr ng::text_edit::position_type MaxLength = 250000;
        auto& output = (aTab == output_tab::Build ? iBuildOutputText : iProgramOutputText);
        bool const follow = (output.cursor().position() == output.document_length());
        output.append_text(aText, follow);
        if (auto const length = static_cast<ng::text_edit::position_type>(output.document_length()); length > MaxLength + MaxLength / 4)
            output.delete_text(0, length - MaxLength);
    }

    // the perspectives' icons: their SVGs, in their own colours, with a black outline (so seen on a light theme too), 16 dip (made 
    // for the window's DPI, so not scaled), with room for the chosen one's glow (made alone, drawn behind it: see init_tool_views) 
    // (else (not the default library's) their element icons, outlined already)
    void main_window_ex::update_perspective_icons()
    {
        static ng::color const GlowColor{ 0xFF, 0xE0, 0x82 };
        auto const dpiScale = dpi_scale_factor();
        // (the buttons' images the toolbar's icon size, as its others' are (so they line up when it wraps): the icon 16 dip (no 
        // bigger than that) in the middle)
        ng::scalar iconSize = 24.0;
        switch (toolbarIconSize.value<toolbar_icon_size>(true))
        {
        case toolbar_icon_size::Size8x8: iconSize = 8.0; break;
        case toolbar_icon_size::Size16x16: iconSize = 16.0; break;
        case toolbar_icon_size::Size24x24: iconSize = 24.0; break;
        case toolbar_icon_size::Size32x32: iconSize = 32.0; break;
        case toolbar_icon_size::Size48x48: iconSize = 48.0; break;
        case toolbar_icon_size::Size64x64: iconSize = 64.0; break;
        default: break;
        }
        ng::scalar const imageExtent = std::round(iconSize * dpiScale);
        ng::scalar const extent = std::min(std::round(16.0 * dpiScale), imageExtent);
        ng::scalar const outline = 1.5 * dpiScale;
        // (a small glow, made brighter; drawn by the toolbar around the button's image (see init), its margin beyond it)
        ng::scalar const glow = 2.5 * dpiScale;
        auto const margin = std::ceil(ng::blur_filter{ ng::rect{}, glow }.outset());
        iPerspectiveGlowMargin = margin;
        iPerspectiveImageExtent = imageExtent;
        ng::size const imageExtents{ imageExtent, imageExtent };
        ng::size const iconExtents{ extent, extent };
        // (the element icons' outline: colored_icon's default)
        auto const elementIconOutline = std::ceil(ng::blur_filter{ ng::rect{}, 4.0_dip }.outset());
        auto const icon = [&](std::size_t aPerspective, bool aGlow)
        {
            auto const& source = iPerspectiveIcons[aPerspective];
            bool const outlined = iPerspectiveIconsOutlined[aPerspective];
            auto const around = aGlow ? margin : 0.0;
            ng::texture result{ imageExtents + ng::size{ around * 2.0 }, dpiScale, ng::texture_sampling::Multisample };
            ng::graphics_context gc{ result };
            ng::scoped_render_target srt{ gc };
            ng::rect const all{ ng::point{}, result.extents() };
            auto const offset = around + (imageExtent - extent) / 2.0;
            ng::rect target{ ng::point{ offset, offset }, iconExtents };
            if (outlined)
            {
                // (the icon (within its outline) the size of the target: its outline around it)
                auto const outlineAround = elementIconOutline * extent / std::max<ng::scalar>(source.extents().cx - elementIconOutline * 2.0, 1.0);
                target = ng::rect{ ng::point{ offset - outlineAround, offset - outlineAround }, iconExtents + ng::size{ outlineAround * 2.0 } };
            }
            if (aGlow)
            {
                ng::scoped_filter sf{ gc, ng::blur_filter{ all, glow, ng::gain{ 2.0 } } };
                sf.front_buffer().draw_texture(target, source, GlowColor, ng::shader_effect::ColorizeAlpha);
                return result;
            }
            if (!outlined)
            {
                ng::scoped_filter sf{ gc, ng::blur_filter{ all, outline } };
                sf.front_buffer().draw_texture(target, source, ng::color::Black);
            }
            gc.draw_texture(target, source);
            return result;
        };
        iPerspectiveGlows.clear();
        for (std::size_t perspective = 0u; perspective < iPerspectiveActions.size(); ++perspective)
        {
            auto const plain = icon(perspective, false);
            iPerspectiveActions[perspective]->set_image(plain);
            iPerspectiveActions[perspective]->set_checked_image(plain);
            iPerspectiveGlows.push_back(icon(perspective, true));
            if (perspective < iPerspectiveButtons.size())
            {
                auto& image = iPerspectiveButtons[perspective]->image_widget();
                ng::scoped_units su{ image, ng::units::Pixels };
                image.set_fixed_size(imageExtents);
            }
        }
        if (!iPerspectiveButtons.empty())
            iPerspectiveButtons.front()->parent().update();
    }

    void main_window_ex::select_scene_tabs(bool aScene)
    {
        (aScene ? iSceneObjectsTab : iObjectsTab).tab().select();
        (aScene ? iScenePropertiesTab : iPropertiesTab).tab().select();
        iSceneTabs = aScene;
        update_scene_toolbox();
    }

    // the Toolbox: with the Scene tabs, the active scene editor's panels (its brushes in brush mode, else its selection's material: 
    // see scene_editor::update_toolbox) if one is shown, else its tree
    void main_window_ex::update_scene_toolbox()
    {
        bool scene = false;
        for (ng::layout_item_index item = 0u; iSceneTabs && !scene && item < iSceneToolboxLayout.count(); ++item)
            scene = iSceneToolboxLayout.item_at(item).visible();
        iToolboxTree.show(!scene);
        iSceneToolbox.show(scene);
    }

    void main_window_ex::set_focused_widget(ng::i_widget& aWidget, ng::focus_reason aFocusReason)
    {
        main_window::set_focused_widget(aWidget, aFocusReason);
        // (focus given, by a click, to something outside the workspace (e.g. a text box of a scene editor's inspector, in the Properties 
        // pane) while a window nested in the workspace (e.g. that scene editor) is active: that window deactivated, so that the keyboard 
        // is ours (keys go to the active window); n.b. a nested window is deactivated when it loses our focus, but our focus may not have 
        // been it (e.g. just after it was opened from the Explorer, whose tree had our focus))
        if (aFocusReason == ng::focus_reason::ClickClient && !aWidget.is_descendent_of(iWorkspace) && ng::service<ng::i_window_manager>().window_activated())
        {
            auto& active = ng::service<ng::i_window_manager>().active_window();
            if (&active != static_cast<ng::i_window*>(this) && active.is_nested() && active.as_widget().is_descendent_of(iWorkspace))
                active.deactivate();
        }
        // (focus gone to the workspace (a design surface, or a window nested in it): the Explorer and Properties show the project's
        // elements, unless it went to the scene editor that showed its Scene tabs (as it was activated: before it is given the focus 
        // when clicked))
        if (aWidget.is_descendent_of(iWorkspace))
        {
            auto const& window = aWidget.root();
            select_scene_tabs(&window != static_cast<ng::i_window const*>(this) && &window == iSceneWindow);
            // (a GUI editor (a top-level window or dialog on the design surface): the one last active)
            if (&window == static_cast<ng::i_window const*>(this) && iProjectManager.project_active())
                iProjectManager.active_project().root().visit([&](i_element& aElement)
                {
                    if (aElement.has_caddy() && aElement.has_parent() && !aElement.parent().has_caddy() &&
                        (&aWidget == static_cast<ng::i_widget const*>(&aElement.caddy()) || aWidget.is_descendent_of(aElement.caddy())))
                        iLastGuiEditor = weak_ref_ptr<i_element>{ aElement };
                });
        }
    }

    void main_window_ex::add_dockable(i_dockable& aDockable)
    {
        if (aDockable.can_dock(iRightDock))
            aDockable.dock(iRightDock);
        else if (aDockable.can_dock(iLeftDock))
            aDockable.dock(iLeftDock);
        else if (aDockable.can_dock(iBottomDock))
            aDockable.dock(iBottomDock);
    }

    bool main_window_ex::can_undo() const
    {
        // todo
        return false;
    }

    bool main_window_ex::can_redo() const
    {
        // todo
        return false;
    }

    bool main_window_ex::can_cut() const
    {
        // todo
        return false;
    }

    bool main_window_ex::can_copy() const
    {
        // todo
        return false;
    }

    bool main_window_ex::can_paste() const
    {
        // todo
        return false;
    }

    bool main_window_ex::can_delete_selected() const
    {
        if (!iProjectManager.project_active() || preview_mode())
            return false;
        bool someSelected = false;
        iProjectManager.active_project().root().visit([&](i_element& aElement)
        {
            if (aElement.is_selected())
                someSelected = true;
        });
        return someSelected;
    }

    bool main_window_ex::can_select_all() const
    {
        if (!iProjectManager.project_active() || preview_mode())
            return false;
        return !iProjectManager.active_project().root().children().empty();
    }

    void main_window_ex::undo(i_clipboard& aClipboard)
    {
        // todo
    }

    void main_window_ex::redo(i_clipboard& aClipboard)
    {
        // todo
    }

    void main_window_ex::cut(i_clipboard& aClipboard)
    {
        // todo
    }

    void main_window_ex::copy(i_clipboard& aClipboard)
    {
        // todo
    }

    void main_window_ex::paste(i_clipboard& aClipboard)
    {
        // todo
    }

    void main_window_ex::delete_selected()
    {
        if (!iProjectManager.project_active())
            return;
        thread_local std::vector<weak_ref_ptr<i_element>> tToDelete;
        iProjectManager.active_project().root().visit([&](i_element& aElement)
        {
            if (aElement.is_selected())
                tToDelete.push_back(aElement);
        });
        for (auto& e : tToDelete)
        {
            if (e.valid())
                iProjectManager.active_project().remove_element(*e);
        }
        tToDelete.clear();
    }

    void main_window_ex::select_all()
    {
        if (!iProjectManager.project_active())
            return;
        iProjectManager.active_project().root().visit([&](i_element& aElement)
        {
            if (aElement.has_layout_item())
                aElement.select(true, false);
        });
    }

    void main_window_ex::update_properties()
    {
        neolib::scoped_flag sf{ iUpdatingProperties };
        scoped_item_update siu{ iPropertyPresentationModel }; // (the rows are made in a batch)
        iPropertySink.clear();
        iPropertyRows.clear();
        iPropertyMembers.clear();
        iChangedProperties.clear();
        iPropertyPresentationModel.clear_cell_widgets();
        static_cast<void>(iPropertyPresentationModel.set_dialog_button_cells({})); // (the rows are made again)
        iPropertyModel.clear();
        if (!iPropertyElement.valid())
            return;
        auto& element = *iPropertyElement;
        // (its .nrc attributes changed elsewhere, e.g. default_size by resizing a window: shown again)
        iPropertySink += element.attributes_changed([this]()
        {
            iPropertiesNeedUpdate = true;
        });
        // the object's property names (an .nrc attribute that is an object property (e.g. "SizePolicy") or a component of one (e.g. 
        // "MaximumSize: { Width: 100 }") isn't shown as the property is shown instead: editing the property (or the component) sets the 
        // attribute, see set_property_attribute)
        std::set<std::string> propertyNames;
        if (element.has_layout_item())
            for (auto const& entry : std::as_const(element.layout_item().properties()).property_map())
                propertyNames.insert((*entry.second()).name().to_std_string());
        auto has_property = [&](std::string const& aAttribute)
        {
            return propertyNames.find(property_name_of(aAttribute)) != propertyNames.end();
        };
        // (member elements' attributes (e.g. ".text_widget: { ... }") are shown under a node for each one: see below)
        neolib::vector<string> memberElements;
        element.member_elements(memberElements);
        std::set<std::uint32_t> memberNodeRows;
        auto is_member_element = [&](std::string const& aAttribute)
        {
            return std::any_of(memberElements.begin(), memberElements.end(), [&](string const& aMember) { return aMember.to_std_string() == aAttribute; });
        };
        // .nrc attributes (saved to the project file)
        auto attributesNode = iPropertyModel.insert_item(iPropertyModel.send(), property_model_item{}, string{ element.type().to_std_string() + " (.nrc)" });
        std::uint32_t attributeIndex = 0u;
        for (auto const& attribute : element.attributes())
        {
            // skip metadata ('#' prefix), removed (empty) properties and those with an associated object property
            if (!attribute.first().empty() && attribute.first().to_std_string_view()[0] != '#' && !attribute.second().empty() && 
                !has_property(attribute.first().to_std_string()) && !is_member_element(attribute.first().to_std_string()))
            {
                auto row = iPropertyModel.append_item(attributesNode, property_model_item{ attributeIndex }, string{ attribute.first() });
                iPropertyModel.insert_cell_data(row, 1u, string{ attribute.second() });
            }
            ++attributeIndex;
        }
        // the attributes that can be added (those supported not already added) are rows of an "Attributes" node; giving one a value adds it
        // (except those with an associated object property)
        neolib::vector<string> available;
        element.available_attributes(available);
        std::vector<std::string> attributesToShow;
        for (auto const& name : available)
            if (!has_property(name.to_std_string()))
                attributesToShow.push_back(name.to_std_string());
        if (!attributesToShow.empty())
        {
            auto availableNode = iPropertyModel.append_item(attributesNode, property_model_item{}, string{ "Attributes" });
            for (auto const& name : attributesToShow)
                iPropertyModel.append_item(availableNode, property_model_item{ property_presentation_model::new_property_row }, string{ name });
        }
        // object properties grouped by class: derived classes first, base classes last
        if (!element.has_layout_item())
            return;
        auto& owner = element.layout_item();
        // show a property's new value when it changes (e.g. Size/Position changed with the mouse on the design surface) unless it is being edited
        // (noted here and their rows updated in a batch by iPropertiesUpdater: e.g. resizing a widget with the mouse changes properties at a high rate)
        iPropertySink += static_cast<ng::i_object&>(owner).property_changed([this](i_property const& aProperty)
        {
            if (iPropertyRows.find(&aProperty) != iPropertyRows.end())
                iChangedProperties.insert(&aProperty);
        });
        // (the properties shown are all the object's (or its member elements' widgets'): if it is destroyed they are too)
        iPropertySink += static_cast<ng::i_object&>(owner).destroyed([this]()
        {
            iChangedProperties.clear();
            iPropertyRows.clear();
            iPropertyMembers.clear();
        });
        std::map<std::string, std::vector<i_property*>> classes;
        for (auto const& entry : std::as_const(owner.properties()).property_map())
            classes[property_class_name(*entry.second())].push_back(entry.second());
        auto unqualified = [](std::string const& aName, std::string const& aSeparator)
        {
            auto const pos = aName.rfind(aSeparator);
            return pos == std::string::npos ? aName : aName.substr(pos + aSeparator.size());
        };
        std::vector<std::string> hierarchy; // class_names(): most derived first, e.g. "push_button:button:widget:layout_item:..."
        {
            std::istringstream names{ class_names(owner) };
            std::string name;
            while (std::getline(names, name, ':'))
                if (!name.empty())
                    hierarchy.push_back(unqualified(name, "--"));
        }
        auto rank = [&](std::string const& aClass)
        {
            auto const name = unqualified(aClass, "::");
            auto const existing = std::find(hierarchy.begin(), hierarchy.end(), name);
            return static_cast<std::size_t>(std::distance(hierarchy.begin(), existing));
        };
        std::vector<std::pair<std::size_t, std::string>> orderedClasses;
        for (auto const& c : classes)
            orderedClasses.emplace_back(rank(c.first), c.first);
        std::sort(orderedClasses.begin(), orderedClasses.end());
        // e.g. "neogfx::layout_item" -> "Layout Item"
        // e.g. "BorderColor" -> "Border Color", "DpiAutoScale" -> "Dpi Auto Scale", "RGBValue" -> "RGB Value"
        auto property_display_name = [](std::string const& aName)
        {
            std::string displayName;
            for (std::size_t i = 0u; i < aName.size(); ++i)
            {
                auto const is_upper = [&](std::size_t j) { return j < aName.size() && std::isupper(static_cast<unsigned char>(aName[j])); };
                auto const is_lower = [&](std::size_t j) { return j < aName.size() && std::islower(static_cast<unsigned char>(aName[j])); };
                if (i != 0u && is_upper(i) && (is_lower(i - 1u) || (is_upper(i - 1u) && is_lower(i + 1u))))
                    displayName += ' ';
                displayName += aName[i];
            }
            return displayName;
        };
        auto display_name = [&](std::string const& aName)
        {
            std::string displayName;
            for (auto const& word : neolib::tokens(unqualified(aName, "::"), "_"s))
            {
                if (word.empty())
                    continue;
                if (!displayName.empty())
                    displayName += ' ';
                displayName += static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
                displayName += word.substr(1);
            }
            return displayName;
        };
        // (categories in rank order: see property_category_rank)
        for (auto const& c : orderedClasses)
        {
            auto classNode = iPropertyModel.insert_item(iPropertyModel.send(), property_model_item{}, string{ display_name(c.second) });
            std::map<std::pair<std::size_t, std::string>, std::vector<i_property*>> categories;
            for (auto property : classes[c.second])
            {
                categories[{ property_category_rank(property->category()), property_class_name(property->category()) }].push_back(property);
            }
            for (auto& category : categories)
            {
                auto categoryNode = iPropertyModel.append_item(classNode, property_model_item{}, string{ display_name(category.first.second) });
                auto& properties = category.second;
                std::sort(properties.begin(), properties.end(), [](i_property const* lhs, i_property const* rhs) 
                { 
                    return lhs->name().to_std_string_view() < rhs->name().to_std_string_view(); 
                });
                for (auto property : properties)
                {
                    auto row = iPropertyModel.append_item(categoryNode, property_model_item{ property }, string{ property_display_name(property->name().to_std_string()) });
                    iPropertyModel.insert_cell_data(row, 1u, string{ property_cell_text(*property) });
                    // a composite property's components (e.g. a size's width and height) are edited individually
                    auto const components = property_components(*property);
                    for (std::uint32_t component = 0u; component < components.size(); ++component)
                    {
                        auto componentRow = iPropertyModel.append_item(row, property_model_item{ property_component{ property, component } }, string{ components[component] });
                        iPropertyModel.insert_cell_data(componentRow, 1u, string{ property_cell_text(*property, component) });
                    }
                }
            }
        }
        // a property's row (and its components' rows) under a node
        auto add_property_rows = [&](auto aNode, i_property* aProperty)
        {
            auto row = iPropertyModel.append_item(aNode, property_model_item{ aProperty }, string{ property_display_name(aProperty->name().to_std_string()) });
            iPropertyModel.insert_cell_data(row, 1u, string{ property_cell_text(*aProperty) });
            auto const components = property_components(*aProperty);
            for (std::uint32_t component = 0u; component < components.size(); ++component)
            {
                auto componentRow = iPropertyModel.append_item(row, property_model_item{ property_component{ aProperty, component } }, string{ components[component] });
                iPropertyModel.insert_cell_data(componentRow, 1u, string{ property_cell_text(*aProperty, component) });
            }
        };
        // member elements (e.g. a button's ".text_widget"): a node (under the .nrc attributes) for each one with its .nrc attributes (members of 
        // the element's attribute's object value, e.g. ".text_widget: { text: "Hello" }"), those that can be added and its widget's properties 
        // (editing which sets its attributes, as for the element's own properties)
        for (auto const& memberElement : memberElements)
        {
            auto const member = memberElement.to_std_string();
            auto const memberWidget = element.member_widget(memberElement);
            std::set<std::string> memberPropertyNames;
            if (memberWidget != nullptr)
                for (auto const& entry : std::as_const(memberWidget->properties()).property_map())
                    memberPropertyNames.insert((*entry.second()).name().to_std_string());
            auto member_has_property = [&](std::string const& aAttribute)
            {
                return memberPropertyNames.find(property_name_of(aAttribute)) != memberPropertyNames.end();
            };
            auto memberNode = iPropertyModel.append_item(attributesNode, property_model_item{}, string{ member });
            memberNodeRows.insert(iPropertyModel.iterator_to_index(memberNode).row()); // (rows added after it are its or later ones)
            std::set<std::string> memberAttributes;
            for (auto const& [name, value] : nrc_attributes::members(attribute_text(member)))
            {
                memberAttributes.insert(name);
                if (member_has_property(name))
                    continue;
                auto row = iPropertyModel.append_item(memberNode, property_model_item{ member_attribute{ member, name } }, string{ name });
                iPropertyModel.insert_cell_data(row, 1u, string{ value });
            }
            neolib::vector<string> memberAvailable;
            element.available_member_attributes(memberElement, memberAvailable);
            std::vector<std::string> memberAttributesToShow;
            for (auto const& name : memberAvailable)
                if (memberAttributes.find(name.to_std_string()) == memberAttributes.end() && !member_has_property(name.to_std_string()))
                    memberAttributesToShow.push_back(name.to_std_string());
            if (!memberAttributesToShow.empty())
            {
                auto availableNode = iPropertyModel.append_item(memberNode, property_model_item{}, string{ "Attributes" });
                for (auto const& name : memberAttributesToShow)
                    iPropertyModel.append_item(availableNode, property_model_item{ member_attribute{ member, name } }, string{ name });
            }
            if (memberWidget == nullptr)
                continue;
            iPropertySink += static_cast<ng::i_object&>(*memberWidget).property_changed([this](i_property const& aProperty)
            {
                if (iPropertyRows.find(&aProperty) != iPropertyRows.end())
                    iChangedProperties.insert(&aProperty);
            });
            std::map<std::pair<std::size_t, std::string>, std::vector<i_property*>> categories;
            for (auto const& entry : std::as_const(memberWidget->properties()).property_map())
            {
                iPropertyMembers[entry.second()] = member;
                categories[{ property_category_rank(entry.second()->category()), property_class_name(entry.second()->category()) }].push_back(entry.second());
            }
            for (auto& category : categories)
            {
                auto categoryNode = iPropertyModel.append_item(memberNode, property_model_item{}, string{ display_name(category.first.second) });
                auto& properties = category.second;
                std::sort(properties.begin(), properties.end(), [](i_property const* lhs, i_property const* rhs)
                {
                    return lhs->name().to_std_string_view() < rhs->name().to_std_string_view();
                });
                for (auto property : properties)
                    add_property_rows(categoryNode, property);
            }
        }
        // composite properties' components are initially hidden (expanding the property's row shows them); each property's rows are noted
        for (std::uint32_t propertyRow = 0u; propertyRow < iPropertyModel.rows(); ++propertyRow)
        {
            auto const& item = iPropertyModel.item(item_model_index{ propertyRow, 0u });
            if (std::holds_alternative<i_property*>(item))
                iPropertyRows[std::get<i_property*>(item)].push_back(propertyRow);
            else if (std::holds_alternative<property_component>(item))
                iPropertyRows[std::get<property_component>(item).property].push_back(propertyRow);
        }
        // member elements' nodes (and the nodes within them) are initially collapsed too (expanding one shows only its children); collapsed 
        // last row first so that a node's children are collapsed whilst it is still expanded
        auto in_member = [&](item_model_index aIndex)
        {
            for (;;)
            {
                if (memberNodeRows.find(aIndex.row()) != memberNodeRows.end())
                    return true;
                if (!iPropertyModel.has_parent(aIndex))
                    return false;
                aIndex = iPropertyModel.parent(aIndex);
            }
        };
        for (std::uint32_t propertyRow = iPropertyModel.rows(); propertyRow-- > 0u;)
        {
            item_model_index const index{ propertyRow, 0u };
            if (!iPropertyModel.has_children(index) || !iPropertyPresentationModel.has_item_model_index(index))
                continue;
            auto const& item = iPropertyModel.item(index);
            if ((std::holds_alternative<i_property*>(item) && !property_components(*std::get<i_property*>(item)).empty()) || in_member(index))
                iPropertyPresentationModel.collapse(iPropertyPresentationModel.from_item_model_index(index));
        }
    }

    // the .nrc attribute associated with a property of the element whose properties are shown, if it has one (one the element supports, see 
    // i_element::available_attributes, or has)
    std::optional<std::string> main_window_ex::property_attribute(i_property const& aProperty) const
    {
        if (!iPropertyElement.valid())
            return {};
        return element_attribute(attribute_name_of(aProperty.name().to_std_string()), property_member(aProperty));
    }

    // the member element (e.g. ".text_widget") whose widget a property shown is a property of, if it isn't the element's own
    std::optional<std::string> main_window_ex::property_member(i_property const& aProperty) const
    {
        if (auto const existing = iPropertyMembers.find(&aProperty); existing != iPropertyMembers.end())
            return existing->second;
        return std::nullopt;
    }

    // the member of the property's .nrc attribute's object value that is a component of a property of the element whose properties are 
    // shown, if it is edited as one: a palette's colours (e.g. Palette's Base: "Palette: { Base: Red }") or the components of a property 
    // whose attribute is an object (e.g. "MaximumSize: { Width: 100 }"); the others are items of its attribute's value (e.g. "[ 100 max ]")
    std::optional<std::string> main_window_ex::property_component_member(i_property const& aProperty, std::uint32_t aComponent) const
    {
        auto const components = property_components(aProperty);
        if (aComponent >= components.size())
            return {};
        auto const name = property_attribute(aProperty);
        if (!name)
            return {};
        // (a geometry property's components are members (e.g. "MaximumSize: { Width: 100 }") so that each can be set or cleared on its own 
        // (clearing all of them removes the attribute: the default); with all of them set the attribute is an array (see set_property_attribute))
        static std::set<std::string> const sMemberAttributes{ "Palette", "MinimumSize", "MaximumSize", "FixedSize", "Weight", "Padding", "SizePolicy" };
        if (sMemberAttributes.find(*name) == sMemberAttributes.end() && !nrc_attributes::is_object(attribute_text(*name, property_member(aProperty))))
            return {};
        return member_name_of(components[aComponent]);
    }

    // the value of the named .nrc attribute of the element whose properties are shown (the last of its entries is the one that applies) or, 
    // for a member element (e.g. ".text_widget"), of the member of that attribute's object value
    std::string main_window_ex::attribute_text(std::string const& aName, std::optional<std::string> const& aMember) const
    {
        std::string result;
        if (iPropertyElement.valid())
            for (auto const& attribute : (*iPropertyElement).attributes())
                if (attribute.first().to_std_string() == (aMember ? *aMember : aName) && !attribute.second().empty())
                    result = attribute.second().to_std_string();
        if (aMember)
            result = nrc_attributes::member(result, aName).value_or(std::string{});
        return result;
    }

    // the named .nrc attribute if the element whose properties are shown (or its member element) has it or accepts it (see 
    // i_element::accepts_attribute and i_element::accepts_member_attribute)
    std::optional<std::string> main_window_ex::element_attribute(std::string const& aName, std::optional<std::string> const& aMember) const
    {
        if (!iPropertyElement.valid() || aName.empty())
            return {};
        auto const& element = *iPropertyElement;
        if (aMember)
        {
            if (nrc_attributes::member(attribute_text(*aMember), aName) || element.accepts_member_attribute(string{ *aMember }, string{ aName }))
                return aName;
            return {};
        }
        for (auto const& attribute : element.attributes())
            if (attribute.first().to_std_string() == aName)
                return aName;
        if (element.accepts_attribute(string{ aName }))
            return aName;
        return {};
    }

    // sets the value of the named .nrc attribute of the element whose properties are shown (the last of its entries is the one that applies; 
    // an empty value removes the attribute on save) or, for a member element (e.g. ".text_widget"), of the member of that attribute's object 
    // value (an empty value removes the member)
    void main_window_ex::write_attribute(std::string const& aName, std::string const& aValue, std::optional<std::string> const& aMember)
    {
        if (!iPropertyElement.valid())
            return;
        auto& element = *iPropertyElement;
        auto const name = aMember ? *aMember : aName;
        auto const value = aMember ? nrc_attributes::with_member(attribute_text(*aMember), aName, aValue) : aValue;
        auto existing = element.attributes().end();
        for (auto attribute = element.attributes().begin(); attribute != element.attributes().end(); ++attribute)
            if (attribute->first().to_std_string() == name)
                existing = attribute;
        if (existing != element.attributes().end())
            existing->second() = string{ value };
        else if (!value.empty())
            element.attributes().push_back(neolib::pair<string, string>{ string{ name }, string{ value } });
    }

    // the text of a property's row (or of one of its components' rows): its .nrc attribute's value (as entered, e.g. with units) if it has 
    // one, otherwise its value
    std::string main_window_ex::property_cell_text(i_property const& aProperty, std::optional<std::uint32_t> aComponent) const
    {
        if (aComponent)
            if (auto const member = property_component_member(aProperty, *aComponent))
            {
                // (a component that is a member of its attribute's object value (e.g. Palette's Base: "Palette: { Base: Red }") or, if 
                // all of them are set, an item of its array value (e.g. "[ 4px 2px ]" padding: left/right 4px, top/bottom 2px))
                auto const value = attribute_text(*property_attribute(aProperty), property_member(aProperty));
                if (!value.empty() && !nrc_attributes::is_object(value))
                {
                    if (auto const items = attribute_items(value); !items.empty())
                        return items[*aComponent % items.size()];
                }
                else if (auto const text = nrc_attributes::member(value, *member); text && !text->empty())
                    return nrc_attributes::unquote(*text);
                // (a component that is not set of a property whose type has no default (a size policy): no value (what the object has for 
                // it is what it effectively had: not a value of the property's))
                if (!value.empty() && !property_type_has_default(aProperty))
                    return {};
                return property_component_to_string(aProperty, *aComponent);
            }
        if (auto const name = property_attribute(aProperty))
        {
            std::vector<std::string> items;
            auto const value = attribute_text(*name, property_member(aProperty));
            if (!nrc_attributes::is_object(value)) // (an object's members are its components: its value is shown)
                items = attribute_items(value);
            else if (!aComponent && !property_type_has_default(aProperty))
            {
                // (unless its type has no default: its components that are set)
                for (auto const& component : property_components(aProperty))
                    if (auto const text = nrc_attributes::member(value, member_name_of(component)); text && !text->empty())
                        items.push_back(nrc_attributes::unquote(*text));
                if (items.empty())
                    return {};
            }
            if (!items.empty())
            {
                if (aComponent)
                    return items[*aComponent % items.size()]; // (e.g. "[ 4px 2px ]" padding: left/right 4px, top/bottom 2px)
                std::string result;
                for (auto const& item : items)
                    result += (result.empty() ? "" : ", ") + item;
                return result;
            }
        }
        return aComponent ? property_component_to_string(aProperty, *aComponent) : property_value_to_string(aProperty);
    }

    // an edit of a property (or of one of its components) with an associated .nrc attribute: the text as entered (e.g. with units) becomes the 
    // attribute's value (which is applied to the object and saved); false if it has no associated attribute
    bool main_window_ex::set_property_attribute(i_property const& aProperty, std::optional<std::uint32_t> aComponent, std::string const& aText)
    {
        if (!iPropertyElement.valid())
            return false;
        auto& element = *iPropertyElement;
        std::optional<std::string> name;
        string value;
        // (a component that is a member of its attribute's object value (e.g. Palette's Base: "Palette: { Base: Red }"): the text as entered is 
        // the member's value (empty or "(none)": the member is removed))
        std::optional<std::string> member;
        if (aComponent)
            member = property_component_member(aProperty, *aComponent);
        if (member)
        {
            name = property_attribute(aProperty);
            auto current = attribute_text(*name, property_member(aProperty));
            if (!current.empty() && !nrc_attributes::is_object(current))
            {
                // (an array value (e.g. "[ 100 50 ]"): as an object (e.g. "{ Width: 100 Height: 50 }") so its other components are kept)
                auto const items = attribute_items(current);
                auto const components = property_components(aProperty);
                std::string object;
                for (std::size_t component = 0u; component < components.size() && !items.empty(); ++component)
                    object = nrc_attributes::with_member(object, member_name_of(components[component]), attribute_value({ items[component % items.size()] }, false));
                current = object;
            }
            value = string{ nrc_attributes::with_member(current, *member, aText.empty() || aText == "(none)" ? std::string{} : attribute_value({ aText }, false)) };
            if (*name != "Palette")
            {
                // (all of a minimum or maximum size's components set: as an array (e.g. "[ 100 50 ]") rather than an object)
                auto const components = property_components(aProperty);
                std::vector<std::string> items;
                for (auto const& component : components)
                    if (auto const memberValue = nrc_attributes::member(value.to_std_string(), member_name_of(component)))
                        items.push_back(*memberValue);
                if (!components.empty() && items.size() == components.size())
                    value = string{ attribute_value(items, false) };
            }
        }
        else
        {
            name = property_attribute(aProperty);
            if (!name)
                return false;
            bool const strings = property_has_type<ng::string>(aProperty);
            std::vector<std::string> items;
            if (aComponent)
            {
                // (the other components of an unset property (which have no text) are as it effectively is, e.g. an unset maximum size's 
                // other component is unbounded)
                std::vector<std::string> effective;
                if (property_value_unset(aProperty.get_as_variant()) && element.has_layout_item())
                    effective = effective_geometry_items(element.layout_item(), aProperty.name().to_std_string());
                auto const components = static_cast<std::uint32_t>(property_components(aProperty).size());
                for (std::uint32_t component = 0u; component < components; ++component)
                {
                    auto text = (component == *aComponent ? aText : property_cell_text(aProperty, component));
                    if (text.empty() && component < effective.size())
                        text = effective[component];
                    items.push_back(text);
                }
            }
            else if (strings)
                items.push_back(aText);
            else if (!(aProperty.optional() && (aText.empty() || aText == "(none)"))) // (unset: the attribute is removed)
                for (auto const& token : property_text_tokens(aText, ','))
                    items.push_back(token);
            value = string{ items.empty() ? std::string{} : attribute_value(items, strings) };
        }
        write_attribute(*name, value.to_std_string(), property_member(aProperty));
        element.apply_attributes(show_ids());
        // (e.g. a maximum size: what the element's caddy (if any) allows changes so the layout it is in lays out again)
        if (element.has_caddy())
            element.caddy().update_layout(true, true);
        iProjectManager.active_project().set_dirty();
        iProjectManager.active_project().set_element_modified(element);
        return true;
    }

    // show a property's value (or attribute value, see property_cell_text) in its rows
    void main_window_ex::update_property_rows(i_property const& aProperty, std::optional<std::uint32_t> aExceptRow)
    {
        auto const rows = iPropertyRows.find(&aProperty);
        if (rows == iPropertyRows.end())
            return;
        for (auto propertyRow : rows->second)
        {
            if (propertyRow == aExceptRow)
                continue;
            auto const& item = iPropertyModel.item(item_model_index{ propertyRow, 0u });
            auto const text = std::holds_alternative<property_component>(item) ?
                property_cell_text(aProperty, std::get<property_component>(item).index) : property_cell_text(aProperty);
            iPropertyModel.update_cell_data(item_model_index{ propertyRow, 1u }, string{ text });
        }
    }

    void main_window_ex::paint_workspace(ng::i_graphics_context& aGc)
    {
        auto const& scrollArea = iWorkspace.view_stack().scroll_area();
        if (iProjectManager.projects().empty())
        {
            aGc.draw_texture(
                ng::point{ (scrollArea.extents() - iBackgroundTexture1.extents()) / 2.0 },
                iBackgroundTexture1,
                ng::color::White.with_alpha(0.25));
            aGc.draw_texture(
                ng::rect{ ng::point{ scrollArea.bottom_right() - iBackgroundTexture2.extents() / 2.0 }, iBackgroundTexture2.extents() / 2.0 },
                iBackgroundTexture2,
                ng::color::White.with_alpha(0.25));
        }
        else
        {
            if (workspaceGridType.value<workspace_grid>(true) != workspace_grid::None)
            {
                auto const& gridSize = ng::from_dip(ng::basic_size<std::uint32_t>{
                    workspaceGridSize.value<std::uint32_t>(true) / workspaceGridSubdivisions.value<std::uint32_t>(true),
                        workspaceGridSize.value<std::uint32_t>(true) / workspaceGridSubdivisions.value<std::uint32_t>(true)});
                ng::basic_size<std::int32_t> const cells = ng::size{ scrollArea.cx / gridSize.cx, scrollArea.cy / gridSize.cy };
                aGc.set_gradient(workspaceGridColor.value<ng::gradient>(true), scrollArea);
                if (workspaceGridType.value<workspace_grid>(true) == workspace_grid::Lines)
                {
                    for (std::int32_t x = 0; x <= cells.cx; ++x)
                        aGc.draw_line(ng::point{ scrollArea.left() + x * gridSize.cx, scrollArea.top() }, ng::point{ scrollArea.left() + x * gridSize.cx, scrollArea.bottom() }, ng::color::White);
                    for (std::int32_t y = 0; y <= cells.cy; ++y)
                        aGc.draw_line(ng::point{ scrollArea.left(), scrollArea.top() + y * gridSize.cy }, ng::point{ scrollArea.right(), scrollArea.top() + y * gridSize.cy }, ng::color::White);
                }
                else if (workspaceGridType.value<workspace_grid>(true) == workspace_grid::Quads)
                {
                    for (std::int32_t x = 0; x <= cells.cx; ++x)
                        for (std::int32_t y = 0; y <= cells.cy; ++y)
                            if ((x + y) % 2 == 0)
                                aGc.fill_rect(ng::rect{ ng::point{ scrollArea.left() + x * gridSize.cx, scrollArea.top() + y * gridSize.cy }, gridSize }, ng::color::White);
                }
                else // Points
                {
                    for (std::int32_t x = 0; x <= cells.cx; ++x)
                        for (std::int32_t y = 0; y <= cells.cy; ++y)
                            aGc.draw_pixel(ng::point{ scrollArea.left() + x * gridSize.cx, scrollArea.top() + y * gridSize.cy }, ng::color::White);
                }
                aGc.clear_gradient();
                for (std::int32_t x = 0; x <= cells.cx; x += workspaceGridSubdivisions.value<std::uint32_t>(true))
                    aGc.draw_line(ng::point{ scrollArea.left() + x * gridSize.cx, scrollArea.top() }, ng::point{ scrollArea.left() + x * gridSize.cx, scrollArea.bottom() }, service<i_app>().current_style().palette().color(color_role::Void));
                for (std::int32_t y = 0; y <= cells.cy; y += workspaceGridSubdivisions.value<std::uint32_t>(true))
                    aGc.draw_line(ng::point{ scrollArea.left(), scrollArea.top() + y * gridSize.cy }, ng::point{ scrollArea.right(), scrollArea.top() + y * gridSize.cy }, service<i_app>().current_style().palette().color(color_role::Void));
            }            
        }
        if (iProjectManager.project_active())
        {
            for (auto& e : iProjectManager.active_project().root())
            {
                if (e->group() == element_group::Node)
                {
                    auto& node = static_cast<i_node&>(*e);
                    for (auto const& connection : node.connections())
                    {
                        if (&connection->source().get() == &node)
                        {
                            auto const& node0 = connection->source().get();
                            auto const& node1 = connection->destination().get();
                            auto const& pinWidget0 = connection->source().as_widget();
                            auto const& pinWidget1 = connection->destination().as_widget();
                            auto const nodeRect0 = iWorkspace.view_stack().to_client_coordinates(node0.widget().to_window_coordinates(node0.widget().client_rect()));
                            auto const nodeRect1 = iWorkspace.view_stack().to_client_coordinates(node1.widget().to_window_coordinates(node1.widget().client_rect()));
                            auto const pinRect0 = iWorkspace.view_stack().to_client_coordinates(pinWidget0.icon().to_window_coordinates(pinWidget0.icon().client_rect()));
                            auto const pinRect1 = iWorkspace.view_stack().to_client_coordinates(pinWidget1.icon().to_window_coordinates(pinWidget1.icon().client_rect()));
                            auto const placementRect = pinRect0.combined(pinRect1);
                            auto p0 = pinRect0.center();
                            auto p3 = pinRect1.center();
                            auto const bendRadius = 128.0_dip;
                            auto const negativeControlPoint = bendRadius * 2.0 + std::sqrt(placementRect.width());
                            bool const xPositive = (p3.x - p0.x > bendRadius / 4.0);
                            bool const yPositive = (p3.y >= p0.y);
                            auto p1 = point{ xPositive ? p0.mid(p3).x : nodeRect1.left() - negativeControlPoint, placementRect.top() };
                            auto p2 = point{ xPositive ? p0.mid(p3).x : nodeRect0.right() + negativeControlPoint, placementRect.bottom() };
                            if (xPositive)
                            {
                                if (!yPositive)
                                    std::swap(p1.y, p2.y);
                            }
                            else
                            {
                                std::swap(p0, p3);
                                if (!yPositive)
                                    std::swap(p1.y, p2.y);
                                if (std::abs(yPositive ? nodeRect1.top() - nodeRect0.bottom() : nodeRect0.top() - nodeRect1.bottom()) > bendRadius)
                                {
                                    p1.y = p0.mid(p3).y;
                                    p2.y = p0.mid(p3).y;
                                }
                            }
                            aGc.draw_cubic_bezier(p0, p1, p2, p3, pen{ connection->source().color(), 2.0_dip });
                            aGc.draw_cubic_bezier(p0, p1, p2, p3, pen{ color::Black, 4.0_dip });
                            aGc.draw_cubic_bezier(p0, p1, p2, p3, pen{ connection->source().color(), 2.0_dip });
                        }
                    }
                }
            }
        }
    }
}
