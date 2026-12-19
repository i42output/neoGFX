// cmake_build.hpp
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

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "child_process.hpp"

namespace neogfx::DesignStudio
{
    // a project built with CMake (see Code | Build)
    struct cmake_project
    {
        std::filesystem::path folder;           ///< (the project's: its CMakeLists.txt's)
        std::string name;                       ///< (its program's target is the one of this name, if the folder has more than one)
        std::filesystem::path source;           ///< (the top-level CMakeLists.txt's folder: the project's own, or that of what it is part of)
        std::filesystem::path build;            ///< (the build folder: by default beside the source folder, with its name and "-build")
        std::string configuration;
        std::vector<std::string> options;       ///< (given to CMake)

        // throws std::runtime_error if the project has no CMakeLists.txt; aBuildFolder: relative to the source folder, or a full path: used if 
        // it is this project's build folder, else the default is
        cmake_project(std::filesystem::path const& aProjectFile, std::filesystem::path const& aBuildFolder, std::string const& aConfiguration, std::string const& aOptions);

        bool part_of_another() const { return source != folder; }
        bool configured() const;
    };

    // CMake run and then the project built (all of it or, if it is part of another, its program), on this (worker) thread, the output 
    // given to aOutput; returns the program built (none: the project makes no program); throws std::runtime_error if it fails (or is stopped)
    std::filesystem::path build(cmake_project const& aProject, std::function<void(std::string const&)> const& aOutput, std::atomic<bool> const& aStop);
}
