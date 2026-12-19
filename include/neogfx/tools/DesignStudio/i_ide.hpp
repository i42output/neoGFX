// i_ide.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2021 Leigh Johnston
  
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

#pragma once

#include <neogfx/app/i_action.hpp>
#include <neogfx/gui/widget/i_menu.hpp>
#include <neogfx/gui/widget/i_dockable.hpp>
#include <neogfx/gui/layout/i_layout.hpp>
#include <neogfx/tools/DesignStudio/i_project_manager.hpp>
#include <neogfx/tools/DesignStudio/i_element.hpp>
#include <neogfx/tools/DesignStudio/DesignStudio.hpp>

namespace neogfx::DesignStudio
{
    namespace id
    {
        uuid constexpr MenuBar{ 0x8e46be79, 0x7a87, 0x403b, 0x9c5f, { 0xb5, 0xc0, 0x3e, 0x2b, 0xb8, 0x99 } };
        uuid constexpr ToolsMenu{ 0x486a96f9, 0x397e, 0x4005, 0x80c9, { 0xa7, 0xb8, 0xeb, 0x29, 0xf5, 0x9a } };
        // (the end of the toolbar, after the perspectives: shown with the Code perspective only)
        uuid constexpr CodeToolbar{ 0x6a0f3c52, 0x91de, 0x4b7a, 0x9e35, { 0x1c, 0x84, 0xd2, 0x6f, 0x07, 0xbb } };
    }

    enum class output_tab { Build, Program };

    class i_ide : public ng::i_reference_counted
    {
    public:
        typedef i_ide abstract_type;
    public:
        virtual void add_action(uuid const& aMenuId, i_action& aAction) = 0;
        virtual void add_sub_menu(uuid const& aMenuId, i_menu& aSubMenu) = 0;
        // a pane (e.g. a debugger's) docked in the first of the main window's docks (right, then left) that it can be docked in
        virtual void add_dockable(i_dockable& aDockable) = 0;
        // the IDE's projects (its project manager: e.g. the active project, that a library's action opens a script in)
        virtual i_project_manager& projects() = 0;
        // the workspace: where a library's windows (e.g. a script's editor) are opened, nested (MDI) in it
        virtual i_widget& workspace() = 0;
        // the Explorer's and Properties' Scene tabs' layouts: where a scene editor puts its hierarchy and its inspector (showing its
        // own while it is active)
        virtual i_layout& scene_explorer_layout() = 0;
        virtual i_layout& scene_properties_layout() = 0;
        // the Toolbox's while it shows a scene editor's tools (its brushes): where a scene editor puts them (showing its own while it 
        // is active)
        virtual i_layout& scene_toolbox_layout() = 0;
        // the Assets pane's (above the Toolbox): where the asset toolbox (textures, materials and meshes: the active scene's and the 
        // project's) is put
        virtual i_layout& asset_toolbox_layout() = 0;
        // the Explorer and Properties showing their Scene tabs, and the Toolbox a scene editor's tools (else their Object tabs: the 
        // project's elements, and the Toolbox the elements' tools)
        virtual void show_scene_tabs(bool aScene) = 0;
        // (the active scene editor's Toolbox panels (its brushes, its selection's material) shown or hidden: the Toolbox shows 
        // whichever is shown, else its own tree)
        virtual void update_scene_toolbox() = 0;
    public:
        declare_event(perspective_changed)
        // the perspective chosen (in the title bar): its App element type (e.g. "3D_FPS_game"), or "code"
        virtual i_string const& perspective() const = 0;
        // an element's editor opened or activated (e.g. a source file's): the perspective switched to one that shows it, if need be
        virtual void show_editor(i_element& aElement) = 0;
    public:
        // the Output pane's tabs (in the bottom dock): Build (a build's output), and App (that of the program being run or debugged): 
        // shown; emptied; text added to its end (GUI thread)
        virtual void show_output(output_tab aTab) = 0;
        virtual void clear_output(output_tab aTab) = 0;
        virtual void write_output(output_tab aTab, i_string const& aText) = 0;
    public:
        static uuid const& iid() { static uuid const sIid{ 0x7ca9ec87, 0xda34, 0x4c28, 0xb843, { 0xc1, 0x3e, 0x93, 0x81, 0xe0, 0xcf } }; return sIid; }
    };
}
