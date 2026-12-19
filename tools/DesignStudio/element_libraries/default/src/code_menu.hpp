// code_menu.hpp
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

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <neolib/task/timer.hpp>

#include <neogfx/app/action.hpp>
#include <neogfx/app/settings.hpp>
#include <neogfx/gui/widget/menu.hpp>
#include <neogfx/tools/DesignStudio/i_ide.hpp>
#include "code_debugger.hpp"

namespace neogfx::DesignStudio
{
    // the Code menu: the project's source files (see the source_file element), built with CMake and the program that they make run, or 
    // debugged (see code_debugger). What a build, or the program, writes is shown in the IDE's Output pane
    class code_menu
    {
    public:
        code_menu(uuid const& aGroup);
        ~code_menu();
    public:
        void ide_ready(i_ide& aIde, i_settings& aSettings);
        // (a source file's or script's editor has been opened or activated)
        static void editor_activated(i_element& aElement);
    private:
        // what a thread (a build's, or a program's that is being run) has for the GUI thread
        struct job
        {
            std::thread thread;
            std::atomic<bool> stop = false;
            std::mutex mutex;
            std::string output;
            std::size_t shown = 0u;         ///< (how much of a build's output has been shown: see take_output)
            std::optional<std::string> omitted; ///< (the end of what hasn't)
            bool done = false;
            bool succeeded = false;
            std::filesystem::path program;  ///< (built)
        };
        enum class after_build { Nothing, Debug, DebugFromEntry, Run };
        void new_source_file();
        void open_source_files();
        void add_source_files();
        void add(std::string const& aFile);
        void open(std::string const& aFile);
        void set_configuration(string const& aConfiguration);
        void build(after_build aAfter);
        void run(std::filesystem::path const& aProgram);
        void step(i_script_debugger::command aCommand);
        void poll();
        void update_actions();
        static bool take_output(job& aJob, std::string& aOutput, bool aIsBuild);
    private:
        code_debugger iDebugger;
        action iSeparator;
        action iNewFile;
        action iOpenFile;
        action iAddFile;
        action iDebugConfiguration;
        action iReleaseConfiguration;
        action iRelWithDebInfoConfiguration;
        action iBuild;
        action iCancelBuild;
        action iStartDebugging;
        action iStartWithoutDebugging;
        action iBreakAll;
        action iStopDebugging;
        action iStepInto;
        action iStepOver;
        action iStepOut;
        action iToggleBreakpoint;
        action iNewBreakpoint;
        action iDeleteAllBreakpoints;
        action iDisableAllBreakpoints;
        menu iConfigurationMenu;            ///< (the configuration built: the setting projects.build.configuration)
        menu iMenu;
        std::vector<std::pair<action*, std::string>> iShortcuts;
        bool iShortcutsSet = false;
        bool iInScript = false;             ///< (the editor last active is a script's: the shortcuts are the Script menu's)
        i_ide* iIde = nullptr;
        i_settings* iSettings = nullptr;
        std::unique_ptr<job> iBuilding;
        std::chrono::steady_clock::time_point iBuildStarted;
        after_build iAfterBuild = after_build::Nothing;
        std::vector<std::unique_ptr<job>> iRunning;
        std::string iBuildOutput;           ///< (to be written to the Output pane's tabs, when it is next time to: see poll)
        std::string iOutput;
        std::chrono::steady_clock::time_point iNextWrite;
        std::optional<neolib::callback_timer> iPoller;
        sink iSink;
    };
}
