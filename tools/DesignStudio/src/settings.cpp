// settings.cpp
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
#include <neogfx/app/i_app.hpp>
#include <neogfx/gfx/text/i_font_manager.hpp>
#include <neogfx/tools/DesignStudio/settings.hpp>

namespace neogfx::DesignStudio
{
    settings::settings() :
        base_type{}
    {
        register_category("environment"_s, "Environment"_t);
        register_group("environment.general"_s, "General"_t);
        register_group("environment.accounts_and_licensing"_s, "Accounts and Licensing"_t);
        register_group("environment.documents"_s, "Documents"_t);
        register_group("environment.fonts_and_colors"_s, "Fonts and Colors"_t);
        register_group("environment.workspace"_s, "Workspace"_t);
        register_group("environment.keyboard"_s, "Keyboard"_t);
        register_group("environment.windows_and_tabs"_s, "Windows and Tabs"_t);
        register_group("environment.toolbars"_s, "Toolbars"_t);
        register_category("text_editor"_s, "Text Editor"_t);
        register_group("text_editor.general"_s, "General"_t);
        register_group("text_editor.advanced"_s, "Advanced"_t);
        register_group("text_editor.tabs_and_indentation"_s, "Tabs and Indentation"_t);
        register_group("text_editor.syntax_highlighting"_s, "Syntax Highlighting"_t);
        register_category("node_editor"_s, "Node Editor"_t);
        register_category("scene_editor"_s, "Scene Editor"_t);
        register_group("scene_editor.general"_s, "General"_t);
        register_category("scripting"_s, "Scripting"_t);
        register_category("debugging"_s, "Debugging"_t);
        register_category("projects"_s, "Projects"_t);
        register_group("projects.build"_s, "Build"_t);
        register_category("source_control"_s, "Source Control"_t);
        register_category("team"_s, "Team"_t);
        register_category("plugins"_s, "Plugins"_t);

        auto& widgetSkin = register_setting<widget_skin>("environment.general.skin"_s, widget_skin::Default, "Widget skin: %?%"_t);
        register_friendly_text(widgetSkin, "Default"_s, "Lunar"_s);
        register_friendly_text(widgetSkin, "Native"_s, "Native (operating system)"_s);
        register_friendly_text(widgetSkin, "Neotif"_s, "Neotif"_s);
        auto& toolbarIconSize = register_setting<toolbar_icon_size>("environment.toolbars.icon_size"_s, toolbar_icon_size::Size16x16, "Icon size: %?%"_t);
        register_friendly_text(toolbarIconSize, "Size8x8"_s, "8dp x 8dp"_s);
        register_friendly_text(toolbarIconSize, "Size16x16"_s, "16dp x 16dp"_s);
        register_friendly_text(toolbarIconSize, "Size24x24"_s, "24dp x 24dp"_s);
        register_friendly_text(toolbarIconSize, "Size32x32"_s, "32dp x 32dp"_s);
        register_friendly_text(toolbarIconSize, "Size48x48"_s, "48dp x 48dp"_s);
        register_friendly_text(toolbarIconSize, "Size64x64"_s, "64dp x 64dp"_s);
        auto& scriptEditorIconSize = register_setting<toolbar_icon_size>("environment.toolbars.script_editor_icon_size"_s, toolbar_icon_size::Size16x16, "Script editor icon size: %?%"_t);
        register_friendly_text(scriptEditorIconSize, "Size8x8"_s, "8dp x 8dp"_s);
        register_friendly_text(scriptEditorIconSize, "Size16x16"_s, "16dp x 16dp"_s);
        register_friendly_text(scriptEditorIconSize, "Size24x24"_s, "24dp x 24dp"_s);
        register_friendly_text(scriptEditorIconSize, "Size32x32"_s, "32dp x 32dp"_s);
        register_friendly_text(scriptEditorIconSize, "Size48x48"_s, "48dp x 48dp"_s);
        register_friendly_text(scriptEditorIconSize, "Size64x64"_s, "64dp x 64dp"_s);
        register_setting<bool>("environment.toolbars.pulse_mode_icons"_s, true, "Pulse active mode icons: %?%"_t); // (the glow of an active mode's toolbar icon (e.g. a perspective's) pulsing, else steady)
        register_setting<bool>("environment.windows_and_tabs.autoscale_docks"_s, false, "Autoscale docks: %?%"_t);
        register_setting<bool>("text_editor.tabs_and_indentation.insert_spaces"_s, true, "Insert spaces (not tabs): %?%"_t); // (what the Tab key inserts in the script editors)
        register_setting<std::uint32_t>("text_editor.tabs_and_indentation.tab_size"_s, 4, ng::setting_constraints<std::uint32_t>{ false, false, 1, 16, 1 }, "Tab size (spaces): %?%"_t);
        // (Code | Build: the CMake build folder (relative to that of the project's top-level CMakeLists.txt, or a full path: used for the projects that it is 
        // the build folder of), the configuration built and the options given to CMake (e.g. -DNAME=value, separated by spaces); (the n's: how wide 
        // their text fields are))
        register_setting<ng::string>("projects.build.folder"_s, {}, "Build folder (blank: beside the project's, its name + -build): %?nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn%"_t);
        register_setting<ng::string>("projects.build.configuration"_s, "Debug"_s, "Configuration: %?nnnnnnnnnnnnnnnn%"_t);
        register_setting<ng::string>("projects.build.cmake_options"_s, {}, "CMake options: %?nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn%"_t);
        register_setting<double>("scene_editor.general.grid_size"_s, 1.0, "Default grid size (m): %?%"_t); // (the scene editors' grid (shown, and snapped to) unless the scene has its own (its "editor" component's "grid"))
        // (the physics engines available: see available_physics_engines)
        auto& physicsEngine = register_setting<physics_engine>("scene_editor.general.physics_engine"_s, physics_engine::NeoGfx, 
            "Physics engine (first and third person views): %?%"_t);
        register_friendly_text(physicsEngine, "NeoGfx"_s, "neoGFX"_s);
#ifdef NEOGFX_PHYSICS_JOLT
        register_friendly_text(physicsEngine, "Jolt"_s, "Jolt Physics"_s);
#endif
#ifdef NEOGFX_PHYSICS_BULLET
        register_friendly_text(physicsEngine, "Bullet"_s, "Bullet"_s);
#endif
#ifdef NEOGFX_PHYSICS_PHYSX
        register_friendly_text(physicsEngine, "PhysX"_s, "PhysX"_s);
#endif
#ifdef NEOGFX_PHYSICS_BOX3D
        register_friendly_text(physicsEngine, "Box3D"_s, "Box3D"_s);
#endif
        register_setting<ng::size>("environment.windows_and_tabs.workspace_size"_s, {});
        register_setting<ng::point>("environment.windows_and_tabs.workspace_position"_s, {});
        register_setting<double>("environment.windows_and_tabs.left_dock_width"_s, 192.0_dip);
        register_setting<double>("environment.windows_and_tabs.right_dock_width"_s, 256.0_dip);
        register_setting<double>("environment.windows_and_tabs.bottom_dock_height"_s, 144.0_dip);
        register_setting<double>("environment.windows_and_tabs.left_dock_weight"_s, 0.3);
        register_setting<double>("environment.windows_and_tabs.right_dock_weight"_s, 0.3);
        register_setting<double>("environment.windows_and_tabs.bottom_dock_weight"_s, 0.25);
        register_setting<ng::string>("environment.windows_and_tabs.hidden_panes"_s, {}); // (View | Panes: the panes hidden (their names, e.g. "assets", separated by spaces))
        register_setting<ng::string>("environment.windows_and_tabs.pane_layout"_s, {}); // (where the panes are: e.g. "assets:L:0" (docked: left/right/bottom dock (L, R or B) and order) or "workflow:F:x:y:cx:cy" (floating), separated by spaces)
        register_setting<ng::size>("environment.windows_and_tabs.property_column_widths"_s, {}); // (default: evenly distributed)
        register_setting<ng::size>("environment.windows_and_tabs.object_column_widths"_s, {}); // (default: evenly distributed)
        register_setting<ng::string>("environment.windows_and_tabs.translation_column_widths"_s, {}); // (the widths separated by spaces; default: evenly distributed)
        register_setting<ng::string>("environment.documents.recent_projects"_s, {}); // (File | Recent Projects: the projects' files (the most recent first) separated by '|')
        register_setting<color>("environment.fonts_and_colors.theme"_s, service<i_app>().current_style().palette().color(color_role::Theme), "Theme color: %?%"_t);
        register_setting<font_info>("environment.fonts_and_colors.workspace_font"_s, service<i_app>().current_style().font_info(), "Workspace font: %?%"_t);
        register_setting<extended_font>("environment.fonts_and_colors.editor_font"_s, extended_font{ service<i_app>().current_style().font_info(), text_format{} }, "Editor font: %?%"_t);
        // (the coding font (the script editors'): by default a monospaced family that is installed (else the workspace's), the 
        // workspace's size)
        auto const default_coding_font = []() -> font_info
        {
            auto const& workspaceFont = service<i_app>().current_style().font_info();
            auto const& fontManager = service<i_font_manager>();
            for (auto const candidate : { "Consolas", "Cascadia Mono", "DejaVu Sans Mono", "Liberation Mono", "Menlo", "Courier New" })
                for (std::uint32_t familyIndex = 0; familyIndex < fontManager.font_family_count(); ++familyIndex)
                    if (fontManager.font_family(familyIndex).to_std_string_view() == candidate)
                        return font_info{ string{ candidate }, font_style::Normal, workspaceFont.size() };
            return workspaceFont;
        };
        register_setting<font_info>("environment.fonts_and_colors.coding_font"_s, default_coding_font(), "Coding font: %?%"_t);
        register_setting<extended_font>("environment.fonts_and_colors.console_font"_s, extended_font{ service<i_app>().current_style().font_info(), text_format{} }, "Console font: %?%"_t);
        register_setting<bool>("environment.fonts_and_colors.subpixel"_s, false, "Subpixel text rendering: %?%"_t);
        register_setting<workspace_grid>("environment.workspace.grid_type"_s, workspace_grid::Lines, "Grid type: %?%\nGrid size: %environment.workspace.grid_size:?%\nGrid subdivisions: %environment.workspace.grid_subdivisions:?%"_t);
        register_setting<std::uint32_t>("environment.workspace.grid_size"_s, 64, ng::setting_constraints<std::uint32_t>{ false, false, 2, 256, 2 });
        register_setting<std::uint32_t>("environment.workspace.grid_subdivisions"_s, 8, ng::setting_constraints<std::uint32_t>{ false, false, 2, 32, 2 });
        register_setting<bool>("environment.workspace.show_layout_icons"_s, false, "Show layout icons: %?%"_t);
        register_setting<gradient>("environment.workspace.grid_color"_s, gradient{ service<i_app>().current_style().palette().color(color_role::Theme).with_alpha(0.25) }, { true }, "Grid color: %?%"_t);

        if (modified())
            apply_changes();
    }

    settings::~settings()
    {
        apply_changes();
    }
}