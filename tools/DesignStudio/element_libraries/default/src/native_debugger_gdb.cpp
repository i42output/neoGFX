// native_debugger_gdb.cpp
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

#ifndef _WIN32

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <deque>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "native_debugger.hpp"

// gdb's machine interface (GDB/MI): commands (each with a token (a number)) written to its standard input; each's result ("<token>^done,
// <name>=<value>,..."), and what happens ("*stopped,reason=...") read from its standard output. The program has a terminal (pseudo) of 
// its own, so that its output isn't mixed with gdb's
namespace neogfx::DesignStudio
{
    namespace
    {
        constexpr std::uint32_t MaxFrames = 200u;
        constexpr std::uint32_t MaxParts = 100u;    ///< (of a value, at most)
        constexpr std::uint32_t MaxDepth = 3u;      ///< (the depth to which a value's parts are fetched)
        constexpr std::uint32_t MaxValues = 400u;   ///< (fetched for a frame's variables, at most)

        // a value of the machine interface: a string, or a tuple or list (its values' names empty if they have none)
        struct mi_value
        {
            std::string text;
            std::vector<std::pair<std::string, mi_value>> values;

            mi_value const* find(std::string_view aName) const
            {
                for (auto const& v : values)
                    if (v.first == aName)
                        return &v.second;
                return nullptr;
            }
            std::string get(std::string_view aName) const
            {
                auto const v = find(aName);
                return v != nullptr ? v->text : std::string{};
            }
            std::uint32_t number(std::string_view aName) const
            {
                return static_cast<std::uint32_t>(std::strtoul(get(aName).c_str(), nullptr, 10));
            }
        };

        class mi_parser
        {
        public:
            mi_parser(std::string_view aText) : iText{ aText } {}
        public:
            // (",name=value,...")
            mi_value results()
            {
                mi_value result;
                while (iAt < iText.size() && iText[iAt] == ',')
                {
                    ++iAt;
                    result.values.push_back(named());
                }
                return result;
            }
        private:
            std::pair<std::string, mi_value> named()
            {
                std::string name;
                if (iAt < iText.size() && iText[iAt] != '"' && iText[iAt] != '{' && iText[iAt] != '[')
                {
                    auto const equals = std::min(iText.find('=', iAt), iText.size());
                    name = iText.substr(iAt, equals - iAt);
                    iAt = std::min(equals + 1u, iText.size());
                }
                return { name, value() };
            }
            mi_value value()
            {
                mi_value result;
                if (iAt >= iText.size())
                    return result;
                if (iText[iAt] == '"')
                    result.text = string();
                else if (iText[iAt] == '{' || iText[iAt] == '[')
                {
                    char const close = (iText[iAt] == '{' ? '}' : ']');
                    ++iAt;
                    while (iAt < iText.size() && iText[iAt] != close)
                    {
                        auto const start = iAt;
                        result.values.push_back(named());
                        if (iAt < iText.size() && iText[iAt] == ',')
                            ++iAt;
                        if (iAt == start)
                            break; // (not as expected)
                    }
                    if (iAt < iText.size())
                        ++iAt;
                }
                return result;
            }
            std::string string()
            {
                std::string result;
                for (++iAt; iAt < iText.size() && iText[iAt] != '"'; ++iAt)
                {
                    if (iText[iAt] != '\\' || iAt + 1u >= iText.size())
                    {
                        result += iText[iAt];
                        continue;
                    }
                    char const ch = iText[++iAt];
                    if (ch >= '0' && ch <= '7')
                    {
                        unsigned int code = 0u;
                        for (std::size_t digit = 0u; digit < 3u && iAt < iText.size() && iText[iAt] >= '0' && iText[iAt] <= '7'; ++digit, ++iAt)
                            code = code * 8u + static_cast<unsigned int>(iText[iAt] - '0');
                        --iAt;
                        result += static_cast<char>(code);
                    }
                    else
                        result += (ch == 'n' ? '\n' : ch == 't' ? '\t' : ch == 'r' ? '\r' : ch);
                }
                if (iAt < iText.size())
                    ++iAt;
                return result;
            }
        private:
            std::string_view iText;
            std::size_t iAt = 0u;
        };

        std::string mi_string(std::string const& aText)
        {
            std::string result = "\"";
            for (char ch : aText)
                result += (ch == '"' || ch == '\\' ? std::string{ '\\', ch } : ch == '\n' ? std::string{ " " } : std::string{ ch });
            return result + "\"";
        }
    }

    struct native_debugger::implementation
    {
        struct set_breakpoint
        {
            std::uint32_t number;
            std::string file;
            std::uint32_t line;
            std::string condition;
            bool enabled;
        };
        std::function<void(std::string const&)> output;
        int toGdb = -1;
        int fromGdb = -1;
        int terminal = -1;
        int terminalEnd = -1;                   ///< (the program's end, kept open: else reading ours fails until it is opened)
        pid_t gdb = -1;
        std::atomic<bool> const& stop;
        std::string pending;
        std::deque<mi_value> stops;
        std::uint32_t token = 0u;
        std::uint32_t variable = 0u;
        bool running = false;
        bool entering = false;
        bool pausing = false;
        std::map<std::uint32_t, set_breakpoint> breakpoints; ///< (gdb's, by our ids)

        implementation(std::function<void(std::string const&)> const& aOutput, std::atomic<bool> const& aStop) :
            output{ aOutput }, stop{ aStop }
        {
            terminal = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
            std::array<char, 256> name{};
            if (terminal == -1 || ::grantpt(terminal) != 0 || ::unlockpt(terminal) != 0 || ::ptsname_r(terminal, name.data(), name.size()) != 0)
                throw std::runtime_error{ "Unable to make a terminal for the program" };
            terminalEnd = ::open(name.data(), O_RDWR | O_NOCTTY | O_CLOEXEC);
            termios modes;
            if (::tcgetattr(terminalEnd, &modes) == 0)
            {
                modes.c_oflag &= ~static_cast<tcflag_t>(ONLCR);
                modes.c_lflag &= ~static_cast<tcflag_t>(ECHO);
                ::tcsetattr(terminalEnd, TCSANOW, &modes);
            }
            int in[2], out[2], error[2];
            if (::pipe2(in, O_CLOEXEC) != 0 || ::pipe2(out, O_CLOEXEC) != 0 || ::pipe2(error, O_CLOEXEC) != 0)
                throw std::runtime_error{ "Unable to run gdb" };
            char const* const arguments[] = { "gdb", "--interpreter=mi3", "--quiet", "--nx", nullptr };
            gdb = ::fork();
            if (gdb == 0)
            {
                ::setpgid(0, 0);
                ::dup2(in[0], 0);
                ::dup2(out[1], 1);
                ::execvp("gdb", const_cast<char* const*>(arguments));
                char const failed = 1;
                [[maybe_unused]] auto const written = ::write(error[1], &failed, 1u);
                ::_exit(127);
            }
            ::close(in[0]);
            ::close(out[1]);
            ::close(error[1]);
            toGdb = in[1];
            fromGdb = out[0];
            char failed = 0;
            bool const ran = (gdb != -1 && ::read(error[0], &failed, 1u) == 0);
            ::close(error[0]);
            if (!ran)
            {
                close();
                throw std::runtime_error{ "Unable to run gdb: is it installed?" };
            }
            try
            {
                command("-gdb-set confirm off");
                command("-gdb-set mi-async on");
                command("-gdb-set breakpoint pending on");
                command("-gdb-set print elements 200");
                attempt("-gdb-set debuginfod enabled off");
                attempt("-enable-pretty-printing");
                attempt("-interpreter-exec console " + mi_string("skip -rfu ^(std|__gnu_cxx)::")); // (the standard library isn't stepped into)
                command("-inferior-tty-set " + std::string{ name.data() });
            }
            catch (...)
            {
                close();
                throw;
            }
        }
        ~implementation()
        {
            close();
        }
        void close()
        {
            if (gdb != -1)
            {
                // (ended, the program ends with it: gdb kills it)
                if (toGdb != -1)
                {
                    std::string const quit = (running ? "-exec-interrupt --all\n-gdb-exit\n" : "-gdb-exit\n");
                    [[maybe_unused]] auto const written = ::write(toGdb, quit.data(), quit.size());
                }
                for (int tries = 0; gdb != -1; ++tries)
                {
                    if (::waitpid(gdb, nullptr, WNOHANG) == gdb)
                        gdb = -1;
                    else if (tries == 100)
                        ::kill(gdb, SIGTERM);
                    else if (tries == 150)
                        ::kill(gdb, SIGKILL);
                    if (gdb != -1)
                    {
                        // (what it writes read, so that it isn't kept waiting to write it)
                        std::array<char, 4096> buffer;
                        pollfd poll{ fromGdb, POLLIN, 0 };
                        if (::poll(&poll, 1, 10) > 0 && ::read(fromGdb, buffer.data(), buffer.size()) <= 0)
                            ::usleep(10000);
                    }
                }
            }
            for (auto* d : { &toGdb, &fromGdb, &terminal, &terminalEnd })
                if (*d != -1)
                {
                    ::close(*d);
                    *d = -1;
                }
        }
        // what gdb and the program have written read (waiting for aTimeout (milliseconds) at most): false if gdb has ended
        bool read(int aTimeout)
        {
            pollfd polls[] = { { fromGdb, POLLIN, 0 }, { terminal, POLLIN, 0 } };
            if (::poll(polls, 2, aTimeout) <= 0)
                return true;
            std::array<char, 16384> buffer;
            if ((polls[1].revents & POLLIN) != 0)
                if (auto const length = ::read(terminal, buffer.data(), buffer.size()); length > 0)
                    output(std::string{ buffer.data(), static_cast<std::size_t>(length) });
            if (polls[0].revents != 0)
            {
                auto const length = ::read(fromGdb, buffer.data(), buffer.size());
                if (length <= 0)
                    return false;
                pending.append(buffer.data(), static_cast<std::size_t>(length));
            }
            return true;
        }
        // (the next line that gdb has written, if there is one whole)
        std::optional<std::string> line()
        {
            auto const end = pending.find('\n');
            if (end == std::string::npos)
                return {};
            auto result = pending.substr(0u, end);
            pending.erase(0u, end + 1u);
            if (!result.empty() && result.back() == '\r')
                result.pop_back();
            return result;
        }
        void happened(std::string const& aLine)
        {
            if (aLine.rfind("*stopped", 0u) == 0u)
                stops.push_back(mi_parser{ std::string_view{ aLine }.substr(8u) }.results());
        }
        mi_value command(std::string const& aCommand)
        {
            auto const number = std::to_string(++token);
            auto const text = number + aCommand + "\n";
            for (std::size_t written = 0u; written < text.size();)
            {
                auto const result = ::write(toGdb, text.data() + written, text.size() - written);
                if (result <= 0)
                    throw std::runtime_error{ "gdb has ended" };
                written += static_cast<std::size_t>(result);
            }
            for (;;)
            {
                while (auto const l = line())
                {
                    if (l->rfind(number + "^", 0u) != 0u)
                    {
                        happened(*l);
                        continue;
                    }
                    auto const result = std::string_view{ *l }.substr(number.size() + 1u);
                    auto const comma = result.find(',');
                    auto const values = comma == std::string_view::npos ? mi_value{} : mi_parser{ result.substr(comma) }.results();
                    if (result.substr(0u, comma) == "error")
                        throw std::runtime_error{ values.get("msg") };
                    return values;
                }
                if (stop)
                    throw std::runtime_error{ "stopped" };
                if (!read(100))
                    throw std::runtime_error{ "gdb has ended" };
            }
        }
        std::optional<mi_value> attempt(std::string const& aCommand)
        {
            try
            {
                return command(aCommand);
            }
            catch (std::runtime_error const&)
            {
                if (stop || gdb_ended())
                    throw;
                return {};
            }
        }
        bool gdb_ended()
        {
            if (gdb != -1 && ::waitpid(gdb, nullptr, WNOHANG) == gdb)
                gdb = -1;
            return gdb == -1;
        }
        static std::string in_frame(std::uint32_t aThread, std::uint32_t aFrame)
        {
            return " --thread " + std::to_string(aThread) + " --frame " + std::to_string(aFrame);
        }
        // (an expression's value, and its parts, by a variable object)
        void fetch(mi_value const& aVariable, debug_value& aValue, std::uint32_t aDepth, std::uint32_t& aBudget)
        {
            aValue.type = aVariable.get("type");
            aValue.text = aVariable.get("value");
            if (aBudget > 0u)
                --aBudget;
            bool const dynamic = (aVariable.get("dynamic") == "1");
            if (aDepth == 0u || aBudget == 0u || (aVariable.number("numchild") == 0u && !dynamic))
                return;
            parts(aVariable.get("name"), aValue, aDepth, aBudget);
        }
        void parts(std::string const& aName, debug_value& aValue, std::uint32_t aDepth, std::uint32_t& aBudget)
        {
            auto const children = attempt("-var-list-children --all-values " + aName + " 0 " + std::to_string(MaxParts));
            if (!children || children->find("children") == nullptr)
                return;
            for (auto const& child : children->find("children")->values)
            {
                if (aBudget == 0u)
                    break;
                auto const name = child.second.get("exp");
                // (a class's members are those of its "public", "protected" and "private" children: given as its own)
                if (child.second.get("type").empty() && (name == "public" || name == "protected" || name == "private"))
                {
                    parts(child.second.get("name"), aValue, aDepth, aBudget);
                    continue;
                }
                auto& part = aValue.parts.emplace_back();
                part.name = name;
                fetch(child.second, part, aDepth - 1u, aBudget);
            }
        }
        debug_value evaluate(std::uint32_t aThread, std::uint32_t aFrame, std::string const& aExpression, std::uint32_t& aBudget)
        {
            debug_value result{ aExpression, {}, {}, {} };
            try
            {
                auto const name = "ds" + std::to_string(++variable);
                auto const v = command("-var-create" + in_frame(aThread, aFrame) + " " + name + " * " + mi_string(aExpression));
                fetch(v, result, MaxDepth, aBudget);
                attempt("-var-delete " + name);
            }
            catch (std::runtime_error const& e)
            {
                if (stop || gdb_ended())
                    throw;
                result.text = e.what();
                // (why, which is said when it is evaluated, but not when a variable object is made for it)
                try
                {
                    command("-data-evaluate-expression" + in_frame(aThread, aFrame) + " " + mi_string(aExpression));
                }
                catch (std::runtime_error const& why)
                {
                    result.text = why.what();
                }
            }
            return result;
        }
        void insert(debug_breakpoint& aBreakpoint)
        {
            auto text = "-break-insert -f" + std::string{ aBreakpoint.enabled ? "" : " -d" };
            if (!aBreakpoint.condition.empty())
                text += " -c " + mi_string(aBreakpoint.condition);
            text += " --source " + mi_string(aBreakpoint.file) + " --line " + std::to_string(aBreakpoint.line);
            auto const result = command(text);
            if (auto const b = result.find("bkpt"))
            {
                breakpoints[aBreakpoint.id] = set_breakpoint{ b->number("number"), aBreakpoint.file, aBreakpoint.line, aBreakpoint.condition, aBreakpoint.enabled };
                found(*b, aBreakpoint);
            }
        }
        static void found(mi_value const& aFrom, debug_breakpoint& aBreakpoint)
        {
            aBreakpoint.hits = aFrom.number("times");
            auto line = aFrom.number("line");
            if (auto const locations = aFrom.find("locations"); line == 0u && locations != nullptr && !locations->values.empty())
                line = locations->values.front().second.number("line");
            if (line != 0u)
                aBreakpoint.at = line;
        }
    };

    native_debugger::native_debugger(std::function<void(std::string const&)> const& aOutput, std::atomic<bool> const& aStop, std::function<bool()> const&) :
        iImplementation{ std::make_unique<implementation>(aOutput, aStop) }
    {
    }

    native_debugger::~native_debugger()
    {
    }

    void native_debugger::start(std::filesystem::path const& aProgram, std::vector<debug_breakpoint>& aBreakpoints, bool aStopOnEntry)
    {
        auto& i = *iImplementation;
        i.command("-file-exec-and-symbols " + mi_string(aProgram.string()));
        i.command("-environment-cd " + mi_string(aProgram.parent_path().string()));
        set_breakpoints(aBreakpoints);
        if (aStopOnEntry)
            i.command("-break-insert -t -f main");
        i.entering = aStopOnEntry;
        i.running = true;
        i.command("-exec-run");
    }

    std::optional<debug_stop> native_debugger::wait(std::chrono::milliseconds aTimeout)
    {
        auto& i = *iImplementation;
        auto const until = std::chrono::steady_clock::now() + aTimeout;
        for (;;)
        {
            while (auto const l = i.line())
                i.happened(*l);
            if (!i.stops.empty())
            {
                auto const stop = i.stops.front();
                i.stops.pop_front();
                i.running = false;
                // (what the program wrote before it stopped)
                for (pollfd poll{ i.terminal, POLLIN, 0 }; ::poll(&poll, 1, 0) > 0 && (poll.revents & POLLIN) != 0;)
                    i.read(0);
                auto const reason = stop.get("reason");
                debug_stop result;
                result.thread = stop.number("thread-id");
                if (reason.rfind("exited", 0u) == 0u)
                {
                    result.why = debug_stop::reason::Ended;
                    if (reason == "exited-signalled")
                        result.message = "ended by signal " + stop.get("signal-name") + " (" + stop.get("signal-meaning") + ")";
                    else
                        result.message = "exited with code " + std::to_string(std::strtol(stop.get("exit-code").c_str(), nullptr, 8));
                    return result;
                }
                if (std::exchange(i.entering, false) && reason == "breakpoint-hit" && stop.get("disp") == "del")
                    result.why = debug_stop::reason::Entry;
                else if (reason == "breakpoint-hit")
                    result.why = debug_stop::reason::Breakpoint;
                else if (reason == "end-stepping-range" || reason == "function-finished" || reason == "location-reached")
                    result.why = debug_stop::reason::Step;
                else if (reason.empty() || (i.pausing && (stop.get("signal-name") == "SIGINT" || stop.get("signal-name") == "0")))
                    result.why = debug_stop::reason::Pause;
                else if (reason == "signal-received")
                {
                    result.why = debug_stop::reason::Exception;
                    result.message = stop.get("signal-name") + " (" + stop.get("signal-meaning") + ")";
                }
                else
                    result.why = debug_stop::reason::Step;
                i.pausing = false;
                return result;
            }
            auto const left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
            if (left < 0)
                return {};
            if (!i.read(static_cast<int>(left)))
                throw std::runtime_error{ "gdb has ended" };
        }
    }

    void native_debugger::pause()
    {
        auto& i = *iImplementation;
        if (i.pausing)
            return;
        i.pausing = true;
        i.attempt("-exec-interrupt --all");
    }

    void native_debugger::resume(debug_action aAction)
    {
        auto& i = *iImplementation;
        i.running = true;
        try
        {
            switch (aAction)
            {
            case debug_action::Continue:
                i.command("-exec-continue");
                break;
            case debug_action::StepInto:
                i.command("-exec-step");
                break;
            case debug_action::StepOver:
                i.command("-exec-next");
                break;
            case debug_action::StepOut:
                // (there may be nothing to step out to: the program then continues)
                if (!i.attempt("-exec-finish"))
                    i.command("-exec-continue");
                break;
            }
        }
        catch (...)
        {
            i.running = false;
            throw;
        }
    }

    void native_debugger::set_breakpoints(std::vector<debug_breakpoint>& aBreakpoints)
    {
        auto& i = *iImplementation;
        std::set<std::uint32_t> kept;
        for (auto const& b : aBreakpoints)
            if (auto const existing = i.breakpoints.find(b.id); existing != i.breakpoints.end() && existing->second.file == b.file && 
                existing->second.line == b.line && existing->second.condition == b.condition)
                kept.insert(b.id);
        for (auto b = i.breakpoints.begin(); b != i.breakpoints.end();)
            if (!kept.contains(b->first))
            {
                i.attempt("-break-delete " + std::to_string(b->second.number));
                b = i.breakpoints.erase(b);
            }
            else
                ++b;
        for (auto& b : aBreakpoints)
            if (!kept.contains(b.id))
            {
                try
                {
                    i.insert(b);
                }
                catch (std::runtime_error const& e)
                {
                    if (i.gdb_ended())
                        throw;
                    i.output("Breakpoint at " + b.file + ":" + std::to_string(b.line) + ": " + e.what() + "\n");
                }
            }
            else if (auto& existing = i.breakpoints[b.id]; existing.enabled != b.enabled)
            {
                i.attempt((b.enabled ? "-break-enable " : "-break-disable ") + std::to_string(existing.number));
                existing.enabled = b.enabled;
            }
    }

    void native_debugger::update_breakpoints(std::vector<debug_breakpoint>& aBreakpoints)
    {
        auto& i = *iImplementation;
        auto const list = i.attempt("-break-list");
        auto const table = list ? list->find("BreakpointTable") : nullptr;
        auto const body = table != nullptr ? table->find("body") : nullptr;
        if (body == nullptr)
            return;
        for (auto const& entry : body->values)
            for (auto& b : aBreakpoints)
                if (auto const ours = i.breakpoints.find(b.id); ours != i.breakpoints.end() && entry.second.get("number") == std::to_string(ours->second.number))
                    i.found(entry.second, b);
    }

    std::vector<debug_thread> native_debugger::threads()
    {
        std::vector<debug_thread> result;
        auto const info = iImplementation->command("-thread-info");
        if (auto const threads = info.find("threads"))
            for (auto const& t : threads->values)
            {
                debug_thread thread;
                thread.id = t.second.number("id");
                thread.name = t.second.get("name").empty() ? t.second.get("target-id") : t.second.get("name");
                if (auto const frame = t.second.find("frame"))
                    thread.location = frame->get("func") + (frame->get("file").empty() ? std::string{} : 
                        " (" + std::filesystem::path{ frame->get("file") }.filename().string() + ":" + frame->get("line") + ")");
                result.push_back(thread);
            }
        std::sort(result.begin(), result.end(), [](auto const& a, auto const& b) { return a.id < b.id; });
        return result;
    }

    std::vector<debug_frame> native_debugger::frames(std::uint32_t aThread)
    {
        std::vector<debug_frame> result;
        auto const list = iImplementation->attempt("-stack-list-frames --thread " + std::to_string(aThread) + " 0 " + std::to_string(MaxFrames - 1u));
        if (list)
            if (auto const stack = list->find("stack"))
                for (auto const& f : stack->values)
                {
                    debug_frame frame;
                    frame.function = f.second.get("func");
                    if (frame.function.empty())
                        frame.function = f.second.get("addr");
                    frame.file = f.second.get("fullname");
                    frame.line = f.second.number("line");
                    std::error_code ec;
                    if (!std::filesystem::is_regular_file(frame.file, ec))
                        frame.file.clear();
                    result.push_back(frame);
                }
        return result;
    }

    std::vector<debug_value> native_debugger::locals(std::uint32_t aThread, std::uint32_t aFrame)
    {
        std::vector<debug_value> result;
        auto const list = iImplementation->attempt("-stack-list-variables" + iImplementation->in_frame(aThread, aFrame) + " --no-values");
        auto const variables = list ? list->find("variables") : nullptr;
        if (variables == nullptr)
            return result;
        std::uint32_t budget = MaxValues;
        std::set<std::string> names;
        for (auto const& v : variables->values)
            if (auto const name = v.second.get("name"); !name.empty() && names.insert(name).second) // (a name hidden by another: the innermost)
                result.push_back(iImplementation->evaluate(aThread, aFrame, name, budget));
        return result;
    }

    debug_value native_debugger::evaluate(std::uint32_t aThread, std::uint32_t aFrame, std::string const& aExpression)
    {
        std::uint32_t budget = MaxValues;
        return iImplementation->evaluate(aThread, aFrame, aExpression, budget);
    }
}

#endif
