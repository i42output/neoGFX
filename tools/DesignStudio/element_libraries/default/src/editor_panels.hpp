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
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <neogfx/app/i_app.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/hid/i_surface_window.hpp>
#include <neogfx/hid/i_window_manager.hpp>
#include <neogfx/gui/window/window.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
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

    // a project's source file and script editors that were open when it was last closed: kept between sessions as the numbers above 
    // are, in a file beside theirs, as lines: a header, the project's path, "maximized" or "normal" (the workspace's windows are 
    // maximized together), then for each editor (in the order they were opened in) its element's type, 1 if it was the one last active 
    // (else 0) and its file's path. (Where each is, and its size, it keeps itself: see script_widget::save_placement.)
    static constexpr std::string_view EditorsHeader = "DesignStudio editors 1";

    struct open_editors
    {
        struct editor
        {
            std::string type;
            bool active;
            std::string path;
        };
        bool maximized = false;
        std::vector<editor> editors;
    };

    inline open_editors load_editors(i_project const& aProject)
    {
        open_editors result;
        auto const panels = locate(aProject);
        if (!panels)
            return result;
        std::ifstream input{ std::filesystem::path{ panels->file }.replace_extension(".editors"), std::ios::binary };
        std::string line;
        if (!std::getline(input, line) || line != EditorsHeader || !std::getline(input, line) || line != panels->projectPath || !std::getline(input, line))
            return result;
        result.maximized = (line == "maximized");
        while (std::getline(input, line))
        {
            std::istringstream entry{ line };
            open_editors::editor editor;
            if (entry >> editor.type >> editor.active && entry.get() == ' ' && std::getline(entry, editor.path))
                result.editors.push_back(editor);
        }
        return result;
    }

    inline void save_editors(i_project const& aProject, open_editors const& aEditors)
    {
        auto const panels = locate(aProject);
        if (!panels)
            return;
        auto const editorsFile = std::filesystem::path{ panels->file }.replace_extension(".editors");
        std::error_code ec;
        if (aEditors.editors.empty())
        {
            std::filesystem::remove(editorsFile, ec);
            return;
        }
        std::filesystem::create_directories(editorsFile.parent_path(), ec);
        std::ofstream output{ editorsFile, std::ios::binary | std::ios::trunc };
        output << EditorsHeader << '\n' << panels->projectPath << '\n' << (aEditors.maximized ? "maximized" : "normal") << '\n';
        for (auto const& editor : aEditors.editors)
            output << editor.type << ' ' << editor.active << ' ' << editor.path << '\n';
    }

    // where an editor opened in the workspace (its MDI nest) goes: aAt (where it was when it was last closed, if that is kept) or, if 
    // another editor is there, as far down and to the right of it as it takes for there not to be one, by 16 dip at a time; and its size 
    // (no larger than the workspace). If it is maximized (as the others in the workspace are), that is where, and the size, it is restored 
    // to. (The result: where it was put, and its size.)
    inline rect place_editor(window& aEditor, size const& aExtents, optional_point const& aAt)
    {
        // (where each was put, for those that have since been maximized)
        static std::map<i_native_window const*, point> sPlaced;
        auto& nativeWindow = aEditor.native_window();
        auto const& nest = service<i_surface_manager>().find_nest(nativeWindow);
        auto const workspace = nest.widget().client_rect(false).extents();
        std::map<i_native_window const*, point> others;
        for (std::size_t n = 0u; n < nest.nested_window_count(); ++n)
            if (auto const* const other = &nest.nested_window(n); other != &nativeWindow)
            {
                auto const placed = sPlaced.find(other);
                if (!other->is_maximized())
                    others[other] = other->surface_window().as_widget().position();
                else if (placed != sPlaced.end())
                    others[other] = placed->second;
            }
        sPlaced = others;
        dimension const step = 16.0_dip;
        dimension const reach = 64.0_dip;
        auto const base = point{ 32.0_dip, 32.0_dip };
        auto at = aAt.value_or(base);
        at = point{ std::clamp(at.x, 0.0, std::max(workspace.cx - reach, 0.0)), std::clamp(at.y, 0.0, std::max(workspace.cy - reach, 0.0)) };
        auto const taken = [&](auto const& aOther)
            { return std::abs(aOther.second.x - at.x) < step / 2.0 && std::abs(aOther.second.y - at.y) < step / 2.0; };
        for (std::size_t n = 0u; n < others.size() && std::any_of(others.begin(), others.end(), taken); ++n)
            at = (at.x + step > workspace.cx - reach || at.y + step > workspace.cy - reach ? base : at + point{ step, step });
        sPlaced[&nativeWindow] = at;
        // (moved once resized: a window that is resized is centred (see window::resized))
        aEditor.resize(aExtents.min(workspace));
        if (!nativeWindow.is_maximized())
            aEditor.move(at);
        else
            nativeWindow.move_surface(at); // (only where it is restored to: the widget isn't moved, as the nest would put it back first)
        return rect{ at, aExtents.min(workspace) };
    }

    // what is to be done with changes that haven't been saved, as what they are to (aWhat: a file, or a project) is closed: Save, Discard or 
    // Cancel
    inline standard_button ask_to_save(i_widget& aParent, string const& aWhat)
    {
        return message_box::question(aParent, "Unsaved Changes"_t, "Save the changes before closing?"_t, aWhat, 
            standard_button::Save | standard_button::Discard | standard_button::Cancel);
    }

    // (an editor being closed: asked unless it is closed with its project or the main window (see main_window_ex::save_changes))
    inline standard_button ask_to_save(i_window& aEditor, i_project const& aProject, std::string const& aPath)
    {
        auto& mainWindow = service<i_window_manager>().hosting_window(aEditor);
        if (aEditor.is_closed() || &mainWindow == &aEditor || mainWindow.is_closed() || mainWindow.surface().as_surface_window().is_closing() || 
            !service<i_app>().in_exec() || !aProject.dirty())
            return standard_button::Discard;
        auto const result = ask_to_save(mainWindow.as_widget(), string{ aPath });
        if (result == standard_button::Cancel)
            aEditor.activate(); // (carried on with)
        return result;
    }
}
