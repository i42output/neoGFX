// code_debugger.hpp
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
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <neogfx/gui/widget/dockable.hpp>
#include <neogfx/tools/DesignStudio/i_ide.hpp>
#include <neogfx/tools/DesignStudio/i_script_debugger.hpp>
#include "native_debugger.hpp"

namespace neogfx::DesignStudio
{
    class code_debug_pane;

    // the debugging of the program that a project's code makes (see Code in the menu bar), with the platform's debugger (see 
    // native_debugger); for the source files' editors, what a script's debugger is for a script's (the same interface, but not 
    // registered as a service: that is scripts'). The program is debugged on a thread of its own, which examines it whenever it stops; 
    // the GUI thread polls (see poll) for what that has found, and tells it what to do next, waiting for neither
    class code_debugger : public i_script_debugger
    {
    public:
        define_declared_event(Requested, requested, request)
        define_declared_event(BreakpointsChanged, breakpoints_changed)
        define_declared_event(LocationChanged, location_changed)
    public:
        code_debugger();
        ~code_debugger();
    public:
        // (the one: the library's)
        static code_debugger* instance();
    public:
        // (the GUI is ready: its pane docked (hidden until a program is debugged))
        void ide_ready(i_ide& aIde);
        // (aOutput: what the program has written since is added to it)
        void poll(std::string& aOutput);
    public:
        void set_active_script(neolib::i_string const& aPath) override;
        neolib::i_string const& active_script() const override;
        bool debugging() const override;
        bool stopped() const override;
        breakpoint_state breakpoint_at(neolib::i_string const& aPath, std::uint32_t aLine, std::uint32_t aColumn) const override;
        void toggle_breakpoint(neolib::i_string const& aPath, std::uint32_t aLine, std::uint32_t aColumn) override;
        bool location(neolib::i_string& aPath, std::uint32_t& aLine, std::uint32_t& aColumn, std::uint32_t& aEndLine, std::uint32_t& aEndColumn, bool& aTop) const override;
        void execute(command aCommand) override;
        void enable_shortcuts(bool) override {} // (the Code menu's: see code_menu::update_actions)
    public:
        void start(std::filesystem::path const& aProgram, bool aStopOnEntry);
        void stop_debugging();
        void break_all();
        void toggle_breakpoint();
        void new_breakpoint();
        void delete_all_breakpoints();
        void disable_all_breakpoints();
        std::vector<debug_breakpoint> const& breakpoints() const { return iBreakpoints; }
    private:
        // what the program was doing when it stopped, as shown: a thread's frames, and a frame's variables and the watches
        struct snapshot
        {
            debug_stop stop;
            std::vector<debug_thread> threads;
            std::uint32_t thread = 0u;
            std::vector<debug_frame> frames;
            std::uint32_t frame = 0u;
            std::vector<debug_value> locals;
            std::vector<debug_value> watches;
            bool complete = false;              ///< (else its variables and watches are yet to come)
        };
        // the GUI thread's and the program's thread's: what each has for the other
        struct shared_state
        {
            std::mutex mutex;
            std::condition_variable changed;
            // (for the program's thread)
            std::optional<debug_action> action;
            std::optional<std::pair<std::uint32_t, std::uint32_t>> examine; ///< (the thread and frame to be shown)
            std::optional<std::vector<debug_breakpoint>> breakpoints;
            std::vector<std::string> watches;
            bool pause = false;
            std::atomic<bool> end = false;
            // (for the GUI thread)
            std::string output;
            std::optional<snapshot> stopped;
            std::optional<std::vector<debug_breakpoint>> found;
            std::optional<std::string> ended;                               ///< (why)
        };
        static void debug(std::shared_ptr<shared_state> aShared, std::filesystem::path aProgram, bool aStopOnEntry, std::vector<debug_breakpoint> aBreakpoints);
    private:
        code_debug_pane& pane();
        void tell(std::function<void(shared_state&)> const& aWhat);
        void resume(debug_action aAction);
        void examine(std::uint32_t aThread, std::uint32_t aFrame);
        void update_breakpoints();
        void show_watches();
        void add_breakpoint(std::string const& aText);
        static std::string canonical(std::string const& aPath);
    private:
        i_ide* iIde = nullptr;
        std::optional<dockable> iPane;
        neolib::string iActiveScript;
        std::uint32_t iNextId = 0u;
        std::vector<debug_breakpoint> iBreakpoints;
        std::vector<std::string> iWatches;
        std::shared_ptr<shared_state> iShared;                              ///< (none: no program is being debugged)
        std::thread iThread;
        std::optional<snapshot> iStop;                                      ///< (none: it is running)
        mutable std::pair<std::string, std::string> iCanonical;             ///< (the last path asked of breakpoint_at)
        sink iSink;
    };
}
