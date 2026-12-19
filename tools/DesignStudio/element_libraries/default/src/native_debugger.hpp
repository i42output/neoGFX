// native_debugger.hpp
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
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace neogfx::DesignStudio
{
    struct debug_breakpoint
    {
        std::uint32_t id = 0u;
        std::string file;
        std::uint32_t line = 0u;
        std::string condition;              ///< (an expression; empty: none)
        bool enabled = true;
        std::uint32_t hits = 0u;
        std::optional<std::uint32_t> at;    ///< (the line that it is at, once found (the first with code from the one asked for))
    };

    struct debug_frame
    {
        std::string function;
        std::string file;                   ///< (empty: its source isn't known)
        std::uint32_t line = 0u;
    };

    struct debug_thread
    {
        std::uint32_t id = 0u;
        std::string name;
        std::string location;
    };

    struct debug_value
    {
        std::string name;
        std::string type;
        std::string text;
        std::vector<debug_value> parts;
    };

    enum class debug_action
    {
        Continue,
        StepInto,
        StepOver,
        StepOut
    };

    struct debug_stop
    {
        enum class reason { Entry, Breakpoint, Step, Pause, Exception, Ended };
        reason why = reason::Pause;
        std::uint32_t thread = 0u;
        std::string message;                ///< (an exception (or signal)'s description; how it ended)
    };

    // a program debugged with the platform's debugger: Windows: its debugger engine (DbgEng: that of WinDbg, part of Windows), the 
    // program's symbols read from its .pdb; else gdb (driven through its machine interface). Made, and used (and so destroyed, 
    // ending the program if it hasn't), on one thread; all throw std::runtime_error on failure
    class native_debugger
    {
    public:
        // (aOutput: given what the program writes, on our thread or (DbgEng) another; aStop: set (by another thread) to have what the 
        // debugger is doing, if it is something that can take long (gdb reading symbols; DbgEng waiting for the program, which is ended), 
        // abandoned; aPause: whether the program is to be paused, asked (on another thread) while it is waited for (DbgEng: see wait))
        native_debugger(std::function<void(std::string const&)> const& aOutput, std::atomic<bool> const& aStop, std::function<bool()> const& aPause);
        ~native_debugger();
    public:
        // the program started: run until a breakpoint (or, aStopOnEntry, its main function) is reached: see wait
        void start(std::filesystem::path const& aProgram, std::vector<debug_breakpoint>& aBreakpoints, bool aStopOnEntry);
        // the program, running, waited for: why it has stopped (none: it hasn't yet; DbgEng: not until it has, whatever aTimeout is)
        std::optional<debug_stop> wait(std::chrono::milliseconds aTimeout);
        // the program, running, asked to stop (wait then gives a Pause, unless it stops for something else first)
        void pause();
        // the program, stopped: resumed; its breakpoints made those given (which are updated: where they are, their hits); examined: 
        // a thread's frames (innermost first), a frame's variables, an expression's value (its text the error, its type empty, if it has none)
        void resume(debug_action aAction);
        void set_breakpoints(std::vector<debug_breakpoint>& aBreakpoints);
        void update_breakpoints(std::vector<debug_breakpoint>& aBreakpoints);
        std::vector<debug_thread> threads();
        std::vector<debug_frame> frames(std::uint32_t aThread);
        std::vector<debug_value> locals(std::uint32_t aThread, std::uint32_t aFrame);
        debug_value evaluate(std::uint32_t aThread, std::uint32_t aFrame, std::string const& aExpression);
    private:
        struct implementation;
        std::unique_ptr<implementation> iImplementation;
    };
}
