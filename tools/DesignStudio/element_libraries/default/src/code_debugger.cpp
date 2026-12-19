// code_debugger.cpp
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

#include <neogfx/neogfx.hpp>

#include <algorithm>
#include <chrono>
#include <utility>

#include <neogfx/app/i_basic_services.hpp>
#include "code_debugger.hpp"
#include "code_debug_pane.hpp"

namespace neogfx::DesignStudio
{
    namespace
    {
        code_debugger*& the_code_debugger()
        {
            static code_debugger* sInstance = nullptr;
            return sInstance;
        }

        std::filesystem::path path_of(std::string const& aText)
        {
            return std::filesystem::path{ std::u8string{ aText.begin(), aText.end() } };
        }
    }

    code_debugger::code_debugger()
    {
        the_code_debugger() = this;
    }

    code_debugger::~code_debugger()
    {
        the_code_debugger() = nullptr;
        tell([](shared_state& aShared) { aShared.end = true; });
        if (iThread.joinable())
            iThread.join();
    }

    code_debugger* code_debugger::instance()
    {
        return the_code_debugger();
    }

    code_debug_pane& code_debugger::pane()
    {
        return iPane->docked_widget<code_debug_pane>();
    }

    void code_debugger::ide_ready(i_ide& aIde)
    {
        iIde = &aIde;
        iPane.emplace(std::make_shared<code_debug_pane>(), "Code Debug"_t, dock_area::Right);
        aIde.add_dockable(*iPane);
        iPane->hide();
        iSink += pane().FrameSelected([this](std::size_t aFrame)
        {
            if (iStop && aFrame < iStop->frames.size() && aFrame != iStop->frame)
                examine(iStop->thread, static_cast<std::uint32_t>(aFrame));
        });
        iSink += pane().ThreadSelected([this](std::uint32_t aThread)
        {
            if (iStop && aThread != iStop->thread)
                examine(aThread, 0u);
        });
        iSink += pane().WatchAdded([this](std::string const& aExpression)
        {
            iWatches.push_back(aExpression);
            show_watches();
        });
        iSink += pane().WatchRemoved([this](std::size_t aIndex)
        {
            if (aIndex < iWatches.size())
                iWatches.erase(std::next(iWatches.begin(), aIndex));
            show_watches();
        });
        iSink += pane().BreakpointAdded([this](std::string const& aText) { add_breakpoint(aText); });
        iSink += pane().BreakpointRemoved([this](std::uint32_t aId)
        {
            std::erase_if(iBreakpoints, [&](debug_breakpoint const& b) { return b.id == aId; });
            update_breakpoints();
        });
        iSink += pane().BreakpointToggled([this](std::uint32_t aId)
        {
            for (auto& b : iBreakpoints)
                if (b.id == aId)
                    b.enabled = !b.enabled;
            update_breakpoints();
        });
    }

    void code_debugger::set_active_script(neolib::i_string const& aPath)
    {
        iActiveScript = aPath;
    }

    neolib::i_string const& code_debugger::active_script() const
    {
        return iActiveScript;
    }

    bool code_debugger::debugging() const
    {
        return iShared != nullptr;
    }

    bool code_debugger::stopped() const
    {
        return iStop.has_value();
    }

    code_debugger::breakpoint_state code_debugger::breakpoint_at(neolib::i_string const& aPath, std::uint32_t aLine, std::uint32_t) const
    {
        // (asked as an editor is painted, of each of its lines)
        if (iBreakpoints.empty())
            return breakpoint_state::None;
        auto path = aPath.to_std_string();
        if (iCanonical.first != path)
            iCanonical = { path, canonical(path) };
        auto result = breakpoint_state::None;
        for (auto const& b : iBreakpoints)
            if (b.at.value_or(b.line) == aLine && b.file == iCanonical.second)
            {
                if (b.enabled)
                    return breakpoint_state::Enabled;
                result = breakpoint_state::Disabled;
            }
        return result;
    }

    void code_debugger::toggle_breakpoint(neolib::i_string const& aPath, std::uint32_t aLine, std::uint32_t)
    {
        auto const file = canonical(aPath.to_std_string());
        if (std::erase_if(iBreakpoints, [&](debug_breakpoint const& b) { return b.file == file && b.at.value_or(b.line) == aLine; }) == 0u)
            iBreakpoints.push_back(debug_breakpoint{ ++iNextId, file, aLine, {}, true, 0u, {} });
        update_breakpoints();
    }

    bool code_debugger::location(neolib::i_string& aPath, std::uint32_t& aLine, std::uint32_t& aColumn, std::uint32_t& aEndLine, std::uint32_t& aEndColumn, bool& aTop) const
    {
        if (!iStop || iStop->frame >= iStop->frames.size() || iStop->frames[iStop->frame].file.empty() || iStop->frames[iStop->frame].line == 0u)
            return false;
        auto const& frame = iStop->frames[iStop->frame];
        aPath = neolib::string{ frame.file };
        aLine = frame.line;
        aColumn = aEndLine = aEndColumn = 0u;
        aTop = (iStop->frame == 0u);
        return true;
    }

    void code_debugger::execute(command aCommand)
    {
        resume(aCommand == command::StepInto ? debug_action::StepInto : aCommand == command::StepOver ? debug_action::StepOver : 
            aCommand == command::StepOut ? debug_action::StepOut : debug_action::Continue);
    }

    void code_debugger::start(std::filesystem::path const& aProgram, bool aStopOnEntry)
    {
        if (debugging())
            return;
        if (iThread.joinable())
            iThread.join();
        for (auto& b : iBreakpoints)
        {
            b.hits = 0u;
            b.at.reset();
        }
        iShared = std::make_shared<shared_state>();
        iShared->watches = iWatches;
        iThread = std::thread{ &code_debugger::debug, iShared, aProgram, aStopOnEntry, iBreakpoints };
        pane().clear_stop();
        pane().set_status("Running"_t.to_std_string());
        pane().set_breakpoints(iBreakpoints);
        iPane->show();
        LocationChanged();
    }

    void code_debugger::stop_debugging()
    {
        tell([](shared_state& aShared) { aShared.end = true; });
    }

    void code_debugger::break_all()
    {
        if (!iStop)
            tell([](shared_state& aShared) { aShared.pause = true; });
    }

    void code_debugger::toggle_breakpoint()
    {
        // (of the active source file's editor: where its cursor is)
        Requested(request::ToggleBreakpoint);
    }

    void code_debugger::new_breakpoint()
    {
        iPane->show();
        pane().show_breakpoints();
    }

    void code_debugger::delete_all_breakpoints()
    {
        iBreakpoints.clear();
        update_breakpoints();
    }

    void code_debugger::disable_all_breakpoints()
    {
        for (auto& b : iBreakpoints)
            b.enabled = false;
        update_breakpoints();
    }

    void code_debugger::tell(std::function<void(shared_state&)> const& aWhat)
    {
        if (!iShared)
            return;
        {
            std::lock_guard<std::mutex> lock{ iShared->mutex };
            aWhat(*iShared);
        }
        iShared->changed.notify_all();
    }

    void code_debugger::resume(debug_action aAction)
    {
        if (!iStop)
            return;
        iStop.reset();
        pane().clear_stop();
        pane().set_status("Running"_t.to_std_string());
        tell([aAction](shared_state& aShared)
        {
            aShared.action = aAction;
            aShared.examine.reset();
            aShared.stopped.reset(); // (examined since, but not yet shown)
        });
        LocationChanged();
    }

    void code_debugger::examine(std::uint32_t aThread, std::uint32_t aFrame)
    {
        tell([=](shared_state& aShared) { aShared.examine.emplace(aThread, aFrame); });
    }

    // (the breakpoints as they now are, shown, and given to the program being debugged)
    void code_debugger::update_breakpoints()
    {
        tell([this](shared_state& aShared) 
        { 
            aShared.breakpoints = iBreakpoints;
            aShared.found.reset(); // (of those that there were)
        });
        if (iPane)
            pane().set_breakpoints(iBreakpoints);
        BreakpointsChanged();
    }

    void code_debugger::show_watches()
    {
        tell([this](shared_state& aShared) { aShared.watches = iWatches; });
        if (iStop)
            examine(iStop->thread, iStop->frame);
        else
        {
            std::vector<debug_value> values;
            for (auto const& w : iWatches)
                values.push_back(debug_value{ w, {}, {}, {} });
            pane().set_watches(values);
        }
    }

    // ("[file:]line [if condition]" (see the Breakpoints pane): no file: the active source file)
    void code_debugger::add_breakpoint(std::string const& aText)
    {
        auto text = aText;
        std::string condition;
        if (auto const pos = text.find(" if "); pos != std::string::npos)
        {
            condition = text.substr(pos + 4u);
            text.erase(pos);
        }
        while (!text.empty() && text.back() == ' ')
            text.pop_back();
        auto const colon = text.rfind(':');
        auto const lineText = colon == std::string::npos ? text : text.substr(colon + 1u);
        auto file = colon == std::string::npos ? iActiveScript.to_std_string() : text.substr(0u, colon);
        // (a file's name: the project's source file of that name)
        if (iIde != nullptr && iIde->projects().project_active() && !path_of(file).is_absolute())
            iIde->projects().active_project().root().visit([&](i_element& aElement)
            {
                if (aElement.group() == element_group::SourceFile && path_of(aElement.id().to_std_string()).filename() == path_of(file))
                    file = aElement.id().to_std_string();
            });
        std::error_code ec;
        if (lineText.empty() || lineText.size() > 9u || lineText.find_first_not_of("0123456789") != std::string::npos || !std::filesystem::is_regular_file(path_of(file), ec))
        {
            service<i_basic_services>().system_beep();
            return;
        }
        iBreakpoints.push_back(debug_breakpoint{ ++iNextId, canonical(file), static_cast<std::uint32_t>(std::stoul(lineText)), condition, true, 0u, {} });
        update_breakpoints();
    }

    std::string code_debugger::canonical(std::string const& aPath)
    {
        // (not its canonical path (a drive that is a folder of another's is kept as it is): as it is given to the compiler)
        auto const path = path_of(aPath).lexically_normal().generic_u8string();
        return std::string{ path.begin(), path.end() };
    }

    // GUI thread: what the program has done since the last poll
    void code_debugger::poll(std::string& aOutput)
    {
        if (!iShared)
            return;
        std::optional<snapshot> stop;
        std::optional<std::vector<debug_breakpoint>> found;
        std::optional<std::string> ended;
        {
            std::lock_guard<std::mutex> lock{ iShared->mutex };
            aOutput += std::exchange(iShared->output, {});
            stop = std::exchange(iShared->stopped, std::nullopt);
            found = std::exchange(iShared->found, std::nullopt);
            ended = iShared->ended;
        }
        if (found)
        {
            for (auto& b : iBreakpoints)
                for (auto const& f : *found)
                    if (f.id == b.id)
                    {
                        b.at = f.at;
                        b.hits = f.hits;
                    }
            pane().set_breakpoints(iBreakpoints);
            BreakpointsChanged();
        }
        if (stop)
        {
            bool const rest = (stop->complete && iStop && !iStop->complete);
            iStop = std::move(stop);
            std::vector<std::vector<std::string>> rows;
            auto const name = [](std::string const& aFile)
            {
                auto const text = path_of(aFile).filename().u8string();
                return std::string{ text.begin(), text.end() };
            };
            for (auto const& f : iStop->frames)
                rows.push_back({ f.function, f.file.empty() ? std::string{} : name(f.file) + ":" + std::to_string(f.line) });
            pane().set_call_stack(rows, iStop->frame);
            std::vector<std::uint32_t> ids;
            rows.clear();
            std::optional<std::size_t> selected;
            for (auto const& t : iStop->threads)
            {
                if (t.id == iStop->thread)
                    selected = ids.size();
                ids.push_back(t.id);
                rows.push_back({ t.name, "Stopped"_t.to_std_string(), t.location });
            }
            pane().set_threads(ids, rows, selected);
            if (iStop->complete)
            {
                pane().set_locals(iStop->locals);
                pane().set_watches(iStop->watches);
            }
            auto const& why = iStop->stop;
            pane().set_status(
                why.why == debug_stop::reason::Entry ? "Stopped at the program's entry"_t.to_std_string() :
                why.why == debug_stop::reason::Breakpoint ? "Stopped at breakpoint"_t.to_std_string() :
                why.why == debug_stop::reason::Step ? "Stopped (step)"_t.to_std_string() :
                why.why == debug_stop::reason::Pause ? "Paused"_t.to_std_string() : 
                "Exception"_t.to_std_string() + ": " + why.message);
            if (!rest)
                LocationChanged();
        }
        if (ended)
        {
            if (iThread.joinable())
                iThread.join(); // (it has ended, or is about to)
            iShared.reset();
            iStop.reset();
            pane().clear_stop();
            pane().set_status({});
            iPane->hide();
            aOutput += *ended + "\n";
            LocationChanged();
        }
    }

    // the program's thread: the program debugged until it ends (or is to be ended)
    void code_debugger::debug(std::shared_ptr<shared_state> aShared, std::filesystem::path aProgram, bool aStopOnEntry, std::vector<debug_breakpoint> aBreakpoints)
    {
        auto& shared = *aShared;
        auto breakpoints = std::move(aBreakpoints);
        std::string ended;
        try
        {
            native_debugger debugger{ [&shared](std::string const& aText)
            {
                std::lock_guard<std::mutex> lock{ shared.mutex };
                shared.output += aText;
            }, shared.end, [&shared]()
            {
                std::lock_guard<std::mutex> lock{ shared.mutex };
                return shared.pause || shared.breakpoints;
            } };
            debugger.start(aProgram, breakpoints, aStopOnEntry);
            auto const found = [&]()
            {
                std::lock_guard<std::mutex> lock{ shared.mutex };
                if (!shared.breakpoints) // (else they have been changed since)
                    shared.found = breakpoints;
            };
            found();
            debug_stop stop;
            auto const examined = [&](std::uint32_t aThread, std::uint32_t aFrame)
            {
                snapshot result;
                result.stop = stop;
                result.threads = debugger.threads();
                result.thread = aThread;
                result.frames = debugger.frames(aThread);
                // (stopped in the midst of e.g. the system's code: the innermost frame whose source is known is shown)
                if (aFrame == ~0u)
                {
                    auto const known = std::find_if(result.frames.begin(), result.frames.end(), [](debug_frame const& f) { return !f.file.empty(); });
                    aFrame = (known != result.frames.end() ? static_cast<std::uint32_t>(known - result.frames.begin()) : 0u);
                }
                result.frame = aFrame;
                // (where it is first: the debugger may be a while finding out what the variables are)
                auto const report = [&]()
                {
                    std::lock_guard<std::mutex> lock{ shared.mutex };
                    if (!shared.action)
                        shared.stopped = result;
                };
                report();
                result.locals = debugger.locals(aThread, aFrame);
                std::vector<std::string> watches;
                {
                    std::lock_guard<std::mutex> lock{ shared.mutex };
                    watches = shared.watches;
                }
                for (auto const& w : watches)
                    result.watches.push_back(debugger.evaluate(aThread, aFrame, w));
                result.complete = true;
                report();
            };
            bool running = true;
            for (bool end = false; !end;)
            {
                if (running)
                {
                    // (running: it is stopped for a moment for its breakpoints to be changed)
                    bool change = false;
                    bool pause = false;
                    {
                        std::lock_guard<std::mutex> lock{ shared.mutex };
                        end = shared.end;
                        change = shared.breakpoints.has_value();
                        pause = shared.pause;
                    }
                    if (end)
                        break;
                    if (change || pause)
                        debugger.pause();
                    auto const happened = debugger.wait(std::chrono::milliseconds{ 20 });
                    if (!happened)
                        continue;
                    if (happened->why == debug_stop::reason::Ended)
                    {
                        if (shared.end)
                            break; // (by us)
                        ended = "The program has " + (happened->message.rfind("exited", 0u) == 0u ? happened->message : "been " + happened->message);
                        break;
                    }
                    stop = *happened;
                    std::optional<std::vector<debug_breakpoint>> changed;
                    {
                        std::lock_guard<std::mutex> lock{ shared.mutex };
                        changed = std::exchange(shared.breakpoints, std::nullopt);
                        pause = std::exchange(shared.pause, false);
                    }
                    if (changed)
                    {
                        breakpoints = *changed;
                        debugger.set_breakpoints(breakpoints);
                    }
                    debugger.update_breakpoints(breakpoints);
                    found();
                    if (shared.end)
                        break;
                    if (stop.why == debug_stop::reason::Pause && !pause)
                    {
                        debugger.resume(debug_action::Continue);
                        continue;
                    }
                    running = false;
                    examined(stop.thread, ~0u);
                }
                else
                {
                    std::optional<debug_action> action;
                    std::optional<std::pair<std::uint32_t, std::uint32_t>> examine;
                    std::optional<std::vector<debug_breakpoint>> changed;
                    {
                        std::unique_lock<std::mutex> lock{ shared.mutex };
                        shared.changed.wait(lock, [&]() { return shared.end || shared.action || shared.examine || shared.breakpoints; });
                        end = shared.end;
                        action = std::exchange(shared.action, std::nullopt);
                        examine = std::exchange(shared.examine, std::nullopt);
                        changed = std::exchange(shared.breakpoints, std::nullopt);
                        shared.pause = false;
                    }
                    if (end)
                        break;
                    if (changed)
                    {
                        breakpoints = *changed;
                        debugger.set_breakpoints(breakpoints);
                        found();
                    }
                    if (action)
                    {
                        debugger.resume(*action);
                        running = true;
                    }
                    else if (examine)
                        examined(examine->first, examine->second);
                }
            }
            if (ended.empty())
                ended = "Debugging stopped";
        }
        catch (std::exception const& e)
        {
            ended = shared.end ? "Debugging stopped" : std::string{ "Debugging failed: " } + e.what();
        }
        std::lock_guard<std::mutex> lock{ shared.mutex };
        shared.ended = ended;
    }
}
