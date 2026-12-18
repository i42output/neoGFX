// new_project_dialog.hpp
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

#pragma once

#include <neogfx/tools/DesignStudio/DesignStudio.hpp>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include <neogfx/gui/dialog/dialog.hpp>
#include <neogfx/gui/widget/radio_button.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/group_box.hpp>
#include <neogfx/tools/DesignStudio/symbol.hpp>
#include "DesignStudio.ui.hpp"

namespace neogfx::DesignStudio
{
    class new_project_dialog_ex : public new_project_dialog
    {
    public:
        enum result_code_e
        {
            Accepted,
            Rejected
        };
    public:
        new_project_dialog_ex(i_widget& aParent);
        ~new_project_dialog_ex();
    public:
        // the new project's files made from the project type's template (resources/templates) in a folder of its name in its location 
        // (n.b. none of them is there already: see TryAccept): its project file (.dsproj), CMakeLists.txt, .nrc file and source code 
        // and, for a game, its first scene; returns the path of the project file
        std::string create_project() const;
        bool is_game() const;
        // the project type's perspective (its App element type: see main_window_ex::find_perspective)
        std::string perspective() const;
    private:
        std::filesystem::path project_folder() const;
        std::map<std::string, std::string> template_values() const;
        // the template's files: what they are written as (in the project's folder) and their contents
        std::vector<std::pair<std::filesystem::path, std::string>> project_files() const;
        std::filesystem::path scene_file() const;
    public:
        naming_convention namingConvention;
    };
}