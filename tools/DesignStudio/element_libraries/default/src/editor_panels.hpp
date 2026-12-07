// editor_panels.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2026 Leigh Johnston
  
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

#include <neogfx/neogfx.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <neogfx/app/i_app.hpp>
#include <neogfx/tools/DesignStudio/i_project.hpp>

namespace neogfx::DesignStudio::editor_panels
{
    // The widths of an editor's panes (e.g. the scene editor's hierarchy, viewport and inspector), as they were when an editor of
    // that kind was last closed, for each project: kept between sessions in a file of the project's own in the app's data folder (by 
    // the project's path), as lines: a header, the project's path, then for each kind of editor its name and its panes' widths. A 
    // project that hasn't been saved (it has no path yet) has none. (If the file cannot be written the widths are not kept: they 
    // are only a convenience.) Other numbers an editor keeps between sessions (e.g. a scene editor's camera, for each scene: see 
    // key) are kept the same way.
    static constexpr std::string_view Header = "DesignStudio editor panels 1";

    inline std::string project_path(i_project const& aProject)
    {
        std::error_code ec;
        auto const path = std::filesystem::path{ aProject.path().to_std_string() };
        auto const canonical = std::filesystem::canonical(path, ec);
        auto const result = (ec ? path : canonical).generic_u8string();
        return std::string{ result.begin(), result.end() };
    }

    inline std::optional<std::filesystem::path> file(i_project const& aProject)
    {
        if (!aProject.has_path() || aProject.path().empty())
            return {};
        std::uint64_t hash = 14695981039346656037ull; // (FNV-1a: the same in every build)
        for (unsigned char ch : project_path(aProject))
        {
            hash ^= ch;
            hash *= 1099511628211ull;
        }
        std::ostringstream name;
        name << std::hex << hash << ".panels";
        return std::filesystem::path{ service<i_app>().info().data_folder().to_std_string() } / "projects" / name.str();
    }

    // a name (without spaces) for what aPrefix names for aText (e.g. a scene's camera, for the scene's path)
    inline std::string key(std::string_view aPrefix, std::string_view aText)
    {
        std::uint64_t hash = 14695981039346656037ull; // (FNV-1a: the same in every build)
        for (unsigned char ch : aText)
        {
            hash ^= ch;
            hash *= 1099511628211ull;
        }
        std::ostringstream name;
        name << aPrefix << '-' << std::hex << hash;
        return name.str();
    }

    // where a project's editors' numbers are kept (the file and the project's path), found while the project is open: an editor 
    // keeps it so that it can save its numbers when it is closed after its project (and its element) have gone (e.g. as the app closes)
    struct location
    {
        std::filesystem::path file;
        std::string projectPath;
    };

    inline std::optional<location> locate(i_project const& aProject)
    {
        auto const panelsFile = file(aProject);
        if (!panelsFile)
            return {};
        return location{ *panelsFile, project_path(aProject) };
    }

    // (each line after the project's path: an editor's name and its panes' widths)
    inline std::vector<std::pair<std::string, std::vector<scalar>>> read(std::filesystem::path const& aFile, std::string const& aProjectPath)
    {
        std::vector<std::pair<std::string, std::vector<scalar>>> result;
        std::ifstream input{ aFile, std::ios::binary };
        std::string line;
        if (!std::getline(input, line) || line != Header || !std::getline(input, line) || line != aProjectPath)
            return result;
        while (std::getline(input, line))
        {
            std::istringstream entry{ line };
            entry.imbue(std::locale::classic());
            std::string editor;
            if (!(entry >> editor))
                continue;
            std::vector<scalar> widths;
            for (scalar width; entry >> width;)
                widths.push_back(width);
            result.emplace_back(editor, widths);
        }
        return result;
    }

    // the widths of an editor's panes (empty if they aren't known)
    inline std::vector<scalar> load(std::optional<location> const& aLocation, std::string_view aEditor)
    {
        if (!aLocation)
            return {};
        for (auto const& [editor, widths] : read(aLocation->file, aLocation->projectPath))
            if (editor == aEditor)
                return widths;
        return {};
    }

    inline std::vector<scalar> load(i_project const& aProject, std::string_view aEditor)
    {
        return load(locate(aProject), aEditor);
    }

    // (aWidths: widths, so not kept unless all are positive (else the editor wasn't laid out); else any numbers)
    inline void save(std::optional<location> const& aLocation, std::string_view aEditor, std::vector<scalar> const& aWidths, bool aAreWidths = true)
    {
        if (!aLocation)
            return;
        for (auto width : aWidths)
            if (aAreWidths ? !(width > 0.0) : !std::isfinite(width))
                return; // (not laid out)
        auto const* const panelsFile = &aLocation->file;
        auto const& projectPath = aLocation->projectPath;
        auto entries = read(*panelsFile, projectPath);
        auto existing = std::find_if(entries.begin(), entries.end(), [&](auto const& aEntry) { return aEntry.first == aEditor; });
        if (existing != entries.end())
            existing->second = aWidths;
        else
            entries.emplace_back(std::string{ aEditor }, aWidths);
        std::error_code ec;
        std::filesystem::create_directories(panelsFile->parent_path(), ec);
        std::ofstream output{ *panelsFile, std::ios::binary | std::ios::trunc };
        output.imbue(std::locale::classic());
        output.precision(10);
        output << Header << '\n' << projectPath << '\n';
        for (auto const& [editor, widths] : entries)
        {
            output << editor;
            for (auto width : widths)
                output << ' ' << width;
            output << '\n';
        }
    }

    inline void save(i_project const& aProject, std::string_view aEditor, std::vector<scalar> const& aWidths, bool aAreWidths = true)
    {
        save(locate(aProject), aEditor, aWidths, aAreWidths);
    }
}
