// child_process.hpp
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

namespace neogfx::DesignStudio
{
    // a program (its path, or its name (found on the PATH)) and its arguments (UTF-8)
    using command_line = std::vector<std::string>;

    // runs a program (with no console window) in a folder and waits for it to end (so on a worker thread), its output (its standard 
    // output and error, as UTF-8) given to aOutput (on this thread) as it comes; aStop set: waits no longer: the program (and those it
    // has started) ended if aEndWhenStopped, else left running. Returns its exit code (-1: stopped); throws std::runtime_error if it 
    // cannot be run
    int run_program(command_line const& aCommand, std::filesystem::path const& aFolder, std::function<void(std::string const&)> const& aOutput, 
        std::atomic<bool> const& aStop, bool aEndWhenStopped = true);

    // text in UTF-8: as it is, if it is valid UTF-8, else (Windows) converted from the console's code page
    std::string to_utf8(std::string const& aText);
}
