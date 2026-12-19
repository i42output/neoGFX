// new_project_dialog.cpp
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
#include <algorithm>
#include <fstream>
#include <regex>
#include <stdexcept>
#include <neolib/file/file.hpp>
#include <neogfx/app/file_dialog.hpp>
#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>
#include <neogfx/tools/DesignStudio/scene_template.hpp>
#include "new_project_dialog.hpp"

namespace neogfx::DesignStudio
{
    namespace
    {
        // a project is named after its folder and its files
        bool valid_project_name(std::string const& aName)
        {
            return !aName.empty() && aName.find_first_of("\\/:*?\"<>|") == std::string::npos && 
                aName.front() != ' ' && aName.back() != ' ' && aName.back() != '.' &&
                std::none_of(aName.begin(), aName.end(), [](char ch) { return static_cast<unsigned char>(ch) < 32u; });
        }

        bool valid_namespace(std::string const& aNamespace)
        {
            static std::regex const sNamespace{ "[A-Za-z_][A-Za-z0-9_]*(::[A-Za-z_][A-Za-z0-9_]*)*" };
            return std::regex_match(aNamespace, sNamespace);
        }

        // a template's text with its placeholders replaced: "%NAME%" by aValues' "NAME" and, e.g., "%class:main window%" by a name 
        // in the naming convention chosen
        std::string expand_template(std::string const& aText, std::map<std::string, std::string> const& aValues, naming_convention aNamingConvention)
        {
            static std::map<std::string, named_entity> const sEntities
            {
                { "class", named_entity::Class },
                { "function", named_entity::Function },
                { "local", named_entity::LocalVariable },
                { "param", named_entity::ParameterVariable },
                { "member", named_entity::MemberVariable }
            };
            static std::regex const sPlaceholder{ "%(?:([A-Z_]+)|([a-z]+):([a-z ]+))%" };
            std::string result;
            auto next = aText.cbegin();
            for (std::sregex_iterator match{ aText.begin(), aText.end(), sPlaceholder }; match != std::sregex_iterator{}; ++match)
            {
                result.append(next, (*match)[0].first);
                next = (*match)[0].second;
                if ((*match)[1].matched)
                    result += aValues.at((*match)[1].str());
                else
                    result += to_symbol_name((*match)[3].str(), aNamingConvention, sEntities.at((*match)[2].str()));
            }
            return result.append(next, aText.cend());
        }

        // aFile: relative to resources/templates
        std::string template_text(std::string const& aFile)
        {
            auto const resource = service<i_resource_manager>().load_resource(":/neogfx/DesignStudio/resources/templates/" + aFile);
            return std::string{ static_cast<char const*>(resource->cdata()), resource->size() };
        }

        void write_file(std::filesystem::path const& aPath, std::string const& aContents)
        {
            std::filesystem::create_directories(aPath.parent_path());
            std::ofstream file{ aPath, std::ios::out | std::ios::trunc | std::ios::binary };
            file << aContents;
            file.close();
            if (!file)
                throw std::runtime_error{ "neogfx::DesignStudio::new_project_dialog_ex: error writing file: " + aPath.string() };
        }
    }

    new_project_dialog_ex::new_project_dialog_ex(i_widget& aParent) :
        new_project_dialog{ aParent },
        namingConvention{ naming_convention::Neogfx }
    {
        projectLocation.set_text(string{ neolib::user_documents_directory() });
        browseProjectLocation.Clicked([&]()
        {
            auto newLocation = neogfx::select_folder_dialog(*this, "Project Location"_t, projectLocation.text().to_std_string());
            if (newLocation)
                projectLocation.set_text(string{ *newLocation });
        });
        auto updateNamespace = [this]()
        {
            projectNamespace.set_text(to_symbol_name(projectName.text(), namingConvention, named_entity::Namespace));
        };
        projectName.TextChanged([=]()
        {
            updateNamespace();
        });
        namingLowerCaseSnake.checked([=]() { namingConvention = naming_convention::LowerCaseSnake; updateNamespace(); });
        namingMixedCaseSnake.checked([=]() { namingConvention = naming_convention::MixedCaseSnake; updateNamespace(); });
        namingUpperCamelCase.checked([=]() { namingConvention = naming_convention::UpperCamelCase; updateNamespace(); });
        namingLowerCamelCase.checked([=]() { namingConvention = naming_convention::LowerCamelCase; updateNamespace(); });
        namingNeogfx.checked([=]() { namingConvention = naming_convention::Neogfx; updateNamespace(); });
        TryAccept([this](bool& aCanAccept, bool aQueryOnly)
        {
            if (!valid_project_name(projectName.text().to_std_string()))
            {
                aCanAccept = false;
                if (!aQueryOnly)
                    projectName.set_focus();
            }
            else if (!valid_namespace(projectNamespace.text().to_std_string()))
            {
                aCanAccept = false;
                if (!aQueryOnly)
                    projectNamespace.set_focus();
            }
            else if (!aQueryOnly)
            {
                // (nothing is overwritten)
                auto files = project_files();
                if (is_game())
                    files.emplace_back(scene_file(), std::string{});
                for (auto const& file : files)
                {
                    std::error_code ec;
                    auto const path = project_folder() / file.first;
                    if (!std::filesystem::exists(path, ec))
                        continue;
                    aCanAccept = false;
                    message_box::stop(*this, "New Project"_t, string{ "File already exists"_t.to_std_string() + ":\n" + path.string() });
                    projectName.set_focus();
                    break;
                }
            }
        });
        namingNeogfx.set_on(); // (the default: see namingConvention)
        projectName.set_text("Project1"_s);
        projectName.select_all();
    }

    new_project_dialog_ex::~new_project_dialog_ex()
    {
    }

    std::string new_project_dialog_ex::create_project() const
    {
        auto const folder = project_folder();
        auto const files = project_files();
        for (auto const& file : files)
            write_file(folder / file.first, file.second);
        if (is_game())
        {
            auto const scenePath = folder / scene_file();
            std::filesystem::create_directories(scenePath.parent_path());
            neogfx::file::gltf::write(*make_scene(scene_template::Game, projectName.text().to_std_string()), scenePath.string());
        }
        return (folder / files.front().first).string();
    }

    bool new_project_dialog_ex::is_game() const
    {
        return type2DGame.is_checked() || type25DGame.is_checked() || type3DFPSGame.is_checked() || type3DTopDownGame.is_checked();
    }

    std::string new_project_dialog_ex::perspective() const
    {
        return 
            type2DGame.is_checked() ? "2D_game" :
            type25DGame.is_checked() ? "2.5D_game" :
            type3DFPSGame.is_checked() ? "3D_FPS_game" :
            type3DTopDownGame.is_checked() ? "3D_top_down_game" : "app";
    }

    std::filesystem::path new_project_dialog_ex::project_folder() const
    {
        return (std::filesystem::path{ projectLocation.text().to_std_string() } / projectName.text().to_std_string()).lexically_normal();
    }

    std::map<std::string, std::string> new_project_dialog_ex::template_values() const
    {
        std::map<std::string, std::string> result;
        result["NAME"] = projectName.text().to_std_string();
        result["NAMESPACE"] = projectNamespace.text().to_std_string();
        // the program (its CMake target), its .nrc file and scene: the project's name as an identifier
        std::string target = to_symbol_name(projectName.text(), namingConvention, named_entity::Namespace).to_std_string();
        auto const is_alnum = [](char ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'); };
        if (std::none_of(target.begin(), target.end(), is_alnum))
            target = "app"; // (e.g. a name in Chinese)
        std::replace_if(target.begin(), target.end(), [&](char ch) { return !is_alnum(ch); }, '_');
        if (target.front() >= '0' && target.front() <= '9')
            target = "_" + target;
        result["TARGET"] = target;
        // the camera of a game that looks at its scene from a fixed direction
        result["CAMERA_YAW"] = type25DGame.is_checked() ? "45.0" : "0.0";
        result["CAMERA_PITCH"] = type2DGame.is_checked() ? "0.0" : type25DGame.is_checked() ? "-35.264" : "-55.0";
        result["CAMERA_HALF_HEIGHT"] = type3DTopDownGame.is_checked() ? "std::nullopt" : "3.0";
        return result;
    }

    std::vector<std::pair<std::filesystem::path, std::string>> new_project_dialog_ex::project_files() const
    {
        // (template, what it is written as (with placeholders as in the templates); the project file first)
        std::vector<std::pair<std::string, std::string>> files;
        files.emplace_back(is_game() ? "game/project.dsproj" : "project.dsproj", "%NAME%.dsproj");
        files.emplace_back("CMakeLists.txt", "CMakeLists.txt");
        std::string const type = 
            is_game() ? "game" : 
            typeMVCApp.is_checked() ? "mvc_app" : 
            typeDialogApp.is_checked() ? "dialog_app" :
            typeApp.is_checked() ? "app" : "empty";
        files.emplace_back(type + "/project.nrc", "src/%TARGET%.nrc");
        files.emplace_back(type + "/main.cpp", "src/main.cpp");
        if (is_game())
        {
            std::string const view = type3DFPSGame.is_checked() ? "fps_game" : "game";
            files.emplace_back(view + "/game_view.cpp", "src/%class:game view%.cpp");
            files.emplace_back(view + "/game_view.hpp", "src/%class:game view%.hpp");
        }
        else if (typeMVCApp.is_checked())
        {
            files.emplace_back("mvc_app/item_controller.cpp", "src/%class:item controller%.cpp");
            files.emplace_back("mvc_app/item_list.cpp", "src/%class:item list%.cpp");
            files.emplace_back("mvc_app/item_controller.hpp", "src/%class:item controller%.hpp");
            files.emplace_back("mvc_app/item_list.hpp", "src/%class:item list%.hpp");
        }
        auto values = template_values();
        std::string headers, sources;
        for (auto& file : files)
        {
            file.second = expand_template(file.second, values, namingConvention);
            if (file.second.ends_with(".hpp"))
                headers += "\n                \"" + file.second + "\"";
            else if (file.second.ends_with(".cpp"))
                sources += "\n                \"" + file.second + "\"";
        }
        // (for the project file: in the groups that source files are added to)
        for (auto const& [name, list] : { std::pair{ "Header Files", headers }, std::pair{ "Source Files", sources } })
            if (!list.empty())
                values["SOURCES"] += std::string{ "\n        {\n            group: \"" } + name + "\"\n            code: [" + list + "\n            ]\n        }";
        std::vector<std::pair<std::filesystem::path, std::string>> result;
        for (auto const& file : files)
            result.emplace_back(file.second, expand_template(template_text(file.first), values, namingConvention));
        return result;
    }

    std::filesystem::path new_project_dialog_ex::scene_file() const
    {
        return std::filesystem::path{ "assets" } / (template_values().at("TARGET") + ".gltf");
    }
}