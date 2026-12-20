// native_debugger_dbgeng.cpp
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

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <dbgeng.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

#include "child_process.hpp"
#include "native_debugger.hpp"

// Windows' debugger engine (dbgeng.dll, in its system folder: so there is nothing to install): the program is run until something 
// happens (WaitForEvent: our event callbacks, called as it waits, say whether it is to stop), on the one thread that uses the engine
namespace neogfx::DesignStudio
{
    namespace
    {
        constexpr ULONG MaxFrames = 200u;
        constexpr ULONG MaxParts = 100u;        ///< (of a value, at most)
        constexpr std::uint32_t MaxDepth = 3u;  ///< (the depth to which a value's parts are fetched)
        constexpr std::uint32_t MaxValues = 400u; ///< (fetched for a frame's variables, at most)

        template <typename T>
        class com
        {
        public:
            com() = default;
            com(com const&) = delete;
            com& operator=(com const&) = delete;
            ~com() { if (iObject != nullptr) iObject->Release(); }
        public:
            T* operator->() const { return iObject; }
            T* get() const { return iObject; }
            T** out() { return &iObject; }
        private:
            T* iObject = nullptr;
        };

        std::wstring wide(std::string const& aText)
        {
            std::wstring result(static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, aText.data(), static_cast<int>(aText.size()), nullptr, 0)), L'\0');
            ::MultiByteToWideChar(CP_UTF8, 0, aText.data(), static_cast<int>(aText.size()), result.data(), static_cast<int>(result.size()));
            return result;
        }

        std::string narrow(std::wstring const& aText)
        {
            std::string result(static_cast<std::size_t>(::WideCharToMultiByte(CP_UTF8, 0, aText.data(), static_cast<int>(aText.size()), nullptr, 0, nullptr, nullptr)), '\0');
            ::WideCharToMultiByte(CP_UTF8, 0, aText.data(), static_cast<int>(aText.size()), result.data(), static_cast<int>(result.size()), nullptr, nullptr);
            return result;
        }

        std::string hexadecimal(ULONG64 aValue)
        {
            char text[32];
            std::snprintf(text, sizeof(text), "0x%llX", static_cast<unsigned long long>(aValue));
            return text;
        }

        void check(HRESULT aResult, char const* aWhat)
        {
            if (FAILED(aResult))
                throw std::runtime_error{ std::string{ aWhat } + " failed (" + hexadecimal(static_cast<ULONG>(aResult)) + ")" };
        }

        // (a text that the engine gives: aGet(buffer, size): shortened if it is long)
        template <typename Get>
        std::string text_of(Get&& aGet)
        {
            std::array<wchar_t, 2048> buffer{};
            if (FAILED(aGet(buffer.data(), static_cast<ULONG>(buffer.size()))))
                return {};
            buffer.back() = L'\0';
            return narrow(buffer.data());
        }

        // (an exception's, as it stops the program)
        std::string exception_text(EXCEPTION_RECORD64 const& aException)
        {
            switch (aException.ExceptionCode)
            {
            case 0xC0000005u:
                return "Access violation" + (aException.NumberParameters >= 2u ? 
                    std::string{ aException.ExceptionInformation[0] == 0u ? " reading " : aException.ExceptionInformation[0] == 1u ? " writing " : " executing " } + 
                    hexadecimal(aException.ExceptionInformation[1]) : std::string{});
            case 0x80000003u: return "Breakpoint instruction (e.g. a failed assertion)";
            case 0xC000001Du: return "Illegal instruction";
            case 0xC0000094u: return "Integer division by zero";
            case 0xC00000FDu: return "Stack overflow";
            case 0xC0000374u: return "Heap corruption";
            case 0xC0000409u: return "Fail fast (e.g. abort, or a stack buffer overrun)";
            case 0xE06D7363u: return "Unhandled C++ exception";
            default: return "Exception " + hexadecimal(aException.ExceptionCode);
            }
        }

        // what has happened since the program was last resumed
        struct happened
        {
            std::optional<ULONG> breakpoint;
            std::optional<EXCEPTION_RECORD64> exception;
            std::optional<ULONG> exitCode;
        };

        class event_callbacks : public IDebugEventCallbacks
        {
        public:
            happened& iHappened;
        public:
            explicit event_callbacks(happened& aHappened) : iHappened{ aHappened } {}
            virtual ~event_callbacks() = default;
        public:
            STDMETHOD(QueryInterface)(REFIID aId, PVOID* aResult) override
            {
                *aResult = nullptr;
                if (!::IsEqualIID(aId, __uuidof(IUnknown)) && !::IsEqualIID(aId, __uuidof(IDebugEventCallbacks)))
                    return E_NOINTERFACE;
                *aResult = static_cast<IDebugEventCallbacks*>(this);
                return S_OK;
            }
            // (it lives as long as the debugger, which it is part of, does)
            STDMETHOD_(ULONG, AddRef)() override { return 1u; }
            STDMETHOD_(ULONG, Release)() override { return 1u; }
        public:
            STDMETHOD(GetInterestMask)(PULONG aMask) override
            {
                *aMask = DEBUG_EVENT_BREAKPOINT | DEBUG_EVENT_EXCEPTION | DEBUG_EVENT_EXIT_PROCESS;
                return S_OK;
            }
            STDMETHOD(Breakpoint)(PDEBUG_BREAKPOINT aBreakpoint) override
            {
                ULONG id = 0u;
                aBreakpoint->GetId(&id);
                iHappened.breakpoint = id;
                return DEBUG_STATUS_BREAK;
            }
            STDMETHOD(Exception)(PEXCEPTION_RECORD64 aException, ULONG aFirstChance) override
            {
                // (the first time, only if it is an error (or a breakpoint instruction): others (e.g. C++'s) may be handled by the program)
                auto const code = aException->ExceptionCode;
                if (aFirstChance != 0u && code != 0x80000003u && code != 0xC0000005u && code != 0xC000001Du && code != 0xC0000094u && 
                    code != 0xC00000FDu && code != 0xC0000374u && code != 0xC0000409u)
                    return DEBUG_STATUS_GO_NOT_HANDLED;
                iHappened.exception = *aException;
                return DEBUG_STATUS_BREAK;
            }
            STDMETHOD(ExitProcess)(ULONG aExitCode) override
            {
                iHappened.exitCode = aExitCode;
                return DEBUG_STATUS_BREAK;
            }
            STDMETHOD(CreateThread)(ULONG64, ULONG64, ULONG64) override { return DEBUG_STATUS_NO_CHANGE; }
            STDMETHOD(ExitThread)(ULONG) override { return DEBUG_STATUS_NO_CHANGE; }
            STDMETHOD(CreateProcess)(ULONG64, ULONG64, ULONG64, ULONG, PCSTR, PCSTR, ULONG, ULONG, ULONG64, ULONG64, ULONG64) override { return DEBUG_STATUS_NO_CHANGE; }
            STDMETHOD(LoadModule)(ULONG64, ULONG64, ULONG, PCSTR, PCSTR, ULONG, ULONG) override { return DEBUG_STATUS_NO_CHANGE; }
            STDMETHOD(UnloadModule)(PCSTR, ULONG64) override { return DEBUG_STATUS_NO_CHANGE; }
            STDMETHOD(SystemError)(ULONG, ULONG) override { return DEBUG_STATUS_NO_CHANGE; }
            STDMETHOD(SessionStatus)(ULONG) override { return S_OK; }
            STDMETHOD(ChangeDebuggeeState)(ULONG, ULONG64) override { return S_OK; }
            STDMETHOD(ChangeEngineState)(ULONG, ULONG64) override { return S_OK; }
            STDMETHOD(ChangeSymbolState)(ULONG, ULONG64) override { return S_OK; }
        };

        // (what the program writes with OutputDebugString)
        class output_callbacks : public IDebugOutputCallbacksWide
        {
        public:
            std::function<void(std::string const&)> iOutput;
            std::string* iCapture = nullptr;    ///< (what the engine itself writes, when wanted: see implementation::value_text)
        public:
            explicit output_callbacks(std::function<void(std::string const&)> const& aOutput) : iOutput{ aOutput } {}
            virtual ~output_callbacks() = default;
        public:
            STDMETHOD(QueryInterface)(REFIID aId, PVOID* aResult) override
            {
                *aResult = nullptr;
                if (!::IsEqualIID(aId, __uuidof(IUnknown)) && !::IsEqualIID(aId, __uuidof(IDebugOutputCallbacksWide)))
                    return E_NOINTERFACE;
                *aResult = static_cast<IDebugOutputCallbacksWide*>(this);
                return S_OK;
            }
            STDMETHOD_(ULONG, AddRef)() override { return 1u; }
            STDMETHOD_(ULONG, Release)() override { return 1u; }
        public:
            STDMETHOD(Output)(ULONG aMask, PCWSTR aText) override
            {
                if ((aMask & DEBUG_OUTPUT_NORMAL) != 0u && aText != nullptr && iCapture != nullptr)
                    *iCapture += narrow(aText);
                else if ((aMask & DEBUG_OUTPUT_DEBUGGEE) != 0u && aText != nullptr)
                {
                    std::string text;
                    for (char ch : narrow(aText))
                        if (ch != '\r')
                            text += ch;
                    iOutput(text);
                }
                return S_OK;
            }
        };
    }

    // (thread ids are the engine's, plus one)
    struct native_debugger::implementation
    {
        struct set_breakpoint
        {
            ULONG id;
            std::string file;
            std::uint32_t line;
            std::string condition;
            bool enabled;
            std::uint32_t hits;
        };
        happened events;
        event_callbacks eventCallbacks;
        output_callbacks outputCallbacks;
        com<IDebugClient5> client;              ///< (released before the callbacks: declared after them)
        com<IDebugControl4> control;
        com<IDebugSymbols3> symbols;
        com<IDebugSystemObjects> system;
        std::vector<debug_breakpoint> initialBreakpoints;
        std::map<std::uint32_t, set_breakpoint> breakpoints; ///< (the engine's, by our ids)
        std::optional<ULONG> entry;             ///< (the breakpoint at its main function)
        std::atomic<HANDLE> process = nullptr;  ///< (the engine's)
        bool stopOnEntry = false;
        bool started = false;
        bool starting = false;                  ///< (until it first stops: as the engine makes it, before any of its code is run)
        bool running = false;
        std::atomic<bool> pausing = false;
        debug_action action = debug_action::Continue;
        std::uint32_t stepsOut = 0u;
        HANDLE output = nullptr;                ///< (a pipe: what the program writes to its standard output and error)
        std::string pending;                    ///< (read from it, not yet given out: its last line, until it is all written)
        std::atomic<bool> const& stop;
        std::function<bool()> pause;
        std::mutex waitingMutex;
        bool waiting = false;
        std::atomic<bool> watched = true;
        std::thread watcher;                    ///< (see watch)
        ULONG thread = 0u;                      ///< (the engine's, that it last stopped in)

        implementation(std::function<void(std::string const&)> const& aOutput, std::atomic<bool> const& aStop, std::function<bool()> const& aPause) :
            eventCallbacks{ events }, outputCallbacks{ aOutput }, stop{ aStop }, pause{ aPause }
        {
            auto const engine = ::LoadLibraryExW(L"dbgeng.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            auto const create = engine != nullptr ? 
                reinterpret_cast<HRESULT(STDAPICALLTYPE*)(REFIID, PVOID*)>(reinterpret_cast<void*>(::GetProcAddress(engine, "DebugCreate"))) : nullptr;
            if (create == nullptr)
                throw std::runtime_error{ "Windows' debugger engine (dbgeng.dll) isn't available" };
            check(create(__uuidof(IDebugClient5), reinterpret_cast<void**>(client.out())), "DebugCreate");
            check(client->QueryInterface(__uuidof(IDebugControl4), reinterpret_cast<void**>(control.out())), "QueryInterface");
            check(client->QueryInterface(__uuidof(IDebugSymbols3), reinterpret_cast<void**>(symbols.out())), "QueryInterface");
            check(client->QueryInterface(__uuidof(IDebugSystemObjects), reinterpret_cast<void**>(system.out())), "QueryInterface");
            check(client->SetEventCallbacks(&eventCallbacks), "SetEventCallbacks");
            check(client->SetOutputCallbacksWide(&outputCallbacks), "SetOutputCallbacks");
            // (normal output too, though it isn't shown: the engine makes the text of a symbol's value as output, so there is none without it)
            client->SetOutputMask(DEBUG_OUTPUT_NORMAL | DEBUG_OUTPUT_DEBUGGEE);
            control->AddEngineOptions(DEBUG_ENGOPT_INITIAL_BREAK);
            control->SetCodeLevel(DEBUG_LEVEL_SOURCE);
            symbols->SetSymbolOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_AUTO_PUBLICS | SYMOPT_CASE_INSENSITIVE);
        }
        ~implementation()
        {
            watched = false;
            if (watcher.joinable())
                watcher.join();
            if (started && !events.exitCode)
            {
                if (running && process != nullptr)
                {
                    ::TerminateProcess(process, 1u);
                    while (!events.exitCode && control->WaitForEvent(DEBUG_WAIT_DEFAULT, INFINITE) == S_OK)
                        control->SetExecutionStatus(DEBUG_STATUS_GO);
                }
                else
                    client->TerminateProcesses();
            }
            remove_breakpoints();
            client->EndSession(DEBUG_END_ACTIVE_TERMINATE);
            if (output != nullptr)
                ::CloseHandle(output);
            client->SetEventCallbacks(nullptr);
            client->SetOutputCallbacksWide(nullptr);
        }
        // (a thread of its own: the engine's waits for as long as the program runs (see native_debugger::wait), so it is this that gives out 
        // what the program writes and, when asked to, pauses or ends it (an interrupt is the one thing that the engine can be asked for by 
        // another thread))
        void watch()
        {
            while (watched)
            {
                read_output(false);
                if (std::lock_guard<std::mutex> lock{ waitingMutex }; waiting && process != nullptr)
                {
                    if (stop)
                        ::TerminateProcess(process, 1u);
                    else if (!pausing && pause())
                    {
                        pausing = true;
                        control->SetInterrupt(DEBUG_INTERRUPT_ACTIVE);
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{ 10 });
            }
            read_output(true);
        }
        // (the engine's breakpoints are its own, not a session's: one left when its process has ended, which is then of no process, 
        // crashes the engine as the next program debugged is first run)
        void remove_breakpoints()
        {
            ULONG count = 0u;
            control->GetNumberBreakpoints(&count);
            while (count-- != 0u)
                if (IDebugBreakpoint2* b = nullptr; SUCCEEDED(control->GetBreakpointByIndex2(count, &b)))
                    control->RemoveBreakpoint2(b);
            breakpoints.clear();
            entry.reset();
        }
        // (aAll: its last line too, though it may not have all been written)
        void read_output(bool aAll)
        {
            if (output == nullptr)
                return;
            std::array<char, 16384> buffer;
            DWORD available = 0u;
            DWORD read = 0u;
            // (so much at a time: a program that never stops writing is still debugged)
            for (int reads = 0; reads < 256 && ::PeekNamedPipe(output, nullptr, 0u, nullptr, &available, nullptr) && available != 0u &&
                ::ReadFile(output, buffer.data(), static_cast<DWORD>(std::min<std::size_t>(available, buffer.size())), &read, nullptr) && read != 0u; ++reads)
                pending.append(buffer.data(), read);
            auto const lines = (aAll ? pending.size() : pending.rfind('\n') == std::string::npos ? 0u : pending.rfind('\n') + 1u);
            if (lines == 0u)
                return;
            auto text = to_utf8(pending.substr(0u, lines));
            pending.erase(0u, lines);
            std::erase(text, '\r');
            outputCallbacks.iOutput(text);
        }
        void go(ULONG aStatus)
        {
            events = {};
            check(control->SetExecutionStatus(aStatus), "Resuming the program");
            running = true;
        }
        bool step_out()
        {
            events = {};
            if (FAILED(control->ExecuteWide(DEBUG_OUTCTL_IGNORE, L"gu", DEBUG_EXECUTE_NOT_LOGGED | DEBUG_EXECUTE_NO_REPEAT)))
                return false;
            running = true;
            return true;
        }
        // (the line that an address is of, if its source is known: aReturn: an address returned to (the line is that of the call before it))
        std::uint32_t line_of(ULONG64 aAddress, bool aReturn, std::string& aFile) const
        {
            ULONG line = 0u;
            aFile = text_of([&](wchar_t* aBuffer, ULONG aSize) 
                { return symbols->GetLineByOffsetWide(aReturn && aAddress != 0u ? aAddress - 1u : aAddress, &line, aBuffer, aSize, nullptr, nullptr); });
            std::error_code ec;
            if (aFile.empty() || !std::filesystem::is_regular_file(std::filesystem::path{ wide(aFile) }, ec))
            {
                aFile.clear();
                return 0u;
            }
            return line;
        }
        std::vector<debug_frame> frames(ULONG aThread, ULONG aMaximum) const
        {
            std::vector<debug_frame> result;
            std::vector<DEBUG_STACK_FRAME> stack(aMaximum);
            ULONG count = 0u;
            if (FAILED(system->SetCurrentThreadId(aThread)) || FAILED(control->GetStackTrace(0u, 0u, 0u, stack.data(), aMaximum, &count)))
                return result;
            for (ULONG f = 0u; f < count; ++f)
            {
                debug_frame frame;
                frame.function = text_of([&](wchar_t* aBuffer, ULONG aSize) 
                    { return symbols->GetNameByOffsetWide(stack[f].InstructionOffset, aBuffer, aSize, nullptr, nullptr); });
                if (frame.function.empty())
                    frame.function = hexadecimal(stack[f].InstructionOffset);
                frame.line = line_of(stack[f].InstructionOffset, f != 0u, frame.file);
                result.push_back(frame);
            }
            return result;
        }
        // (without the engine's mark of a decimal number: 0n5 is 5 (not in a string or character that the value has: these come last))
        static std::string without_decimal_marks(std::string aText)
        {
            for (auto at = aText.find("0n"); at != std::string::npos && at < aText.find_first_of("\"'"); at = aText.find("0n", at))
                if ((at == 0u || !std::isalnum(static_cast<unsigned char>(aText[at - 1u]))) && at + 2u < aText.size() && 
                    (aText[at + 2u] == '-' || std::isdigit(static_cast<unsigned char>(aText[at + 2u]))))
                    aText.erase(at, 2u);
                else
                    at += 2u;
            return aText;
        }
        // (a group's symbol's value's text: as given or, if there is none, as the engine writes it: `value**VALUE**`)
        std::string value_text(IDebugSymbolGroup2& aGroup, ULONG aIndex)
        {
            auto result = text_of([&](wchar_t* aBuffer, ULONG aSize) { return aGroup.GetSymbolValueTextWide(aIndex, aBuffer, aSize, nullptr); });
            if (!result.empty())
                return result;
            outputCallbacks.iCapture = &result;
            aGroup.OutputSymbols(DEBUG_OUTCTL_THIS_CLIENT | DEBUG_OUTCTL_NOT_LOGGED, 
                DEBUG_OUTPUT_SYMBOLS_NO_NAMES | DEBUG_OUTPUT_SYMBOLS_NO_OFFSETS | DEBUG_OUTPUT_SYMBOLS_NO_TYPES, aIndex, 1u);
            outputCallbacks.iCapture = nullptr;
            return result.substr(0u, result.find("**VALUE**"));
        }
        // (a group's symbol's value, and its parts: expanded for them to be fetched (and then not, so that the next symbol is the next of 
        // the group's))
        void fetch(IDebugSymbolGroup2& aGroup, ULONG aIndex, debug_value& aValue, std::uint32_t aDepth, std::uint32_t& aBudget)
        {
            aValue.name = text_of([&](wchar_t* aBuffer, ULONG aSize) { return aGroup.GetSymbolNameWide(aIndex, aBuffer, aSize, nullptr); });
            aValue.type = text_of([&](wchar_t* aBuffer, ULONG aSize) { return aGroup.GetSymbolTypeNameWide(aIndex, aBuffer, aSize, nullptr); });
            aValue.text = without_decimal_marks(value_text(aGroup, aIndex));
            if (aBudget > 0u)
                --aBudget;
            DEBUG_SYMBOL_PARAMETERS parameters{};
            if (aDepth == 0u || aBudget == 0u || FAILED(aGroup.GetSymbolParameters(aIndex, 1u, &parameters)) || parameters.SubElements == 0u || 
                aGroup.ExpandSymbol(aIndex, TRUE) != S_OK)
                return;
            for (ULONG part = 0u; part < MaxParts && aBudget > 0u; ++part)
            {
                ULONG count = 0u;
                auto const index = aIndex + 1u + part;
                if (FAILED(aGroup.GetNumberSymbols(&count)) || index >= count || FAILED(aGroup.GetSymbolParameters(index, 1u, &parameters)) || 
                    parameters.ParentSymbol != aIndex)
                    break;
                fetch(aGroup, index, aValue.parts.emplace_back(), aDepth - 1u, aBudget);
            }
            aGroup.ExpandSymbol(aIndex, FALSE);
        }
        bool in_frame(std::uint32_t aThread, std::uint32_t aFrame) const
        {
            return aThread != 0u && SUCCEEDED(system->SetCurrentThreadId(aThread - 1u)) && SUCCEEDED(symbols->SetScopeFrameByIndex(aFrame));
        }
        void insert(debug_breakpoint const& aBreakpoint)
        {
            // (its place given as an expression, `file:line`: found now or, if the module that it is in isn't loaded yet, when it is)
            IDebugBreakpoint2* b = nullptr;
            check(control->AddBreakpoint2(DEBUG_BREAKPOINT_CODE, DEBUG_ANY_ID, &b), "Adding a breakpoint");
            auto file = wide(aBreakpoint.file);
            std::replace(file.begin(), file.end(), L'/', L'\\');
            auto const result = b->SetOffsetExpressionWide((L"`" + file + L":" + std::to_wstring(aBreakpoint.line) + L"`").c_str());
            if (FAILED(result))
            {
                control->RemoveBreakpoint2(b);
                check(result, "Setting a breakpoint's place");
            }
            if (aBreakpoint.enabled)
                b->AddFlags(DEBUG_BREAKPOINT_ENABLED);
            ULONG id = 0u;
            b->GetId(&id);
            breakpoints[aBreakpoint.id] = set_breakpoint{ id, aBreakpoint.file, aBreakpoint.line, aBreakpoint.condition, aBreakpoint.enabled, 0u };
        }
        // (it has been made: stopped before any of its code is run: its breakpoints set)
        void made(native_debugger& aDebugger)
        {
            ULONG64 handle = 0u;
            if (SUCCEEDED(system->GetCurrentProcessHandle(&handle)))
                process = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(handle));
            aDebugger.set_breakpoints(initialBreakpoints);
            ULONG64 base = 0u;
            if (!stopOnEntry || FAILED(symbols->GetModuleByIndex(0u, &base)))
                return;
            auto const module = text_of([&](wchar_t* aBuffer, ULONG aSize) 
                { return symbols->GetModuleNameStringWide(DEBUG_MODNAME_MODULE, DEBUG_ANY_ID, base, aBuffer, aSize, nullptr); });
            for (auto const name : { L"!main", L"!wmain", L"!WinMain", L"!wWinMain" })
            {
                ULONG64 address = 0u;
                IDebugBreakpoint2* b = nullptr;
                if (FAILED(symbols->GetOffsetByNameWide((wide(module) + name).c_str(), &address)) || address == 0u ||
                    FAILED(control->AddBreakpoint2(DEBUG_BREAKPOINT_CODE, DEBUG_ANY_ID, &b)))
                    continue;
                b->SetOffset(address);
                b->AddFlags(DEBUG_BREAKPOINT_ENABLED | DEBUG_BREAKPOINT_ONE_SHOT);
                ULONG id = 0u;
                b->GetId(&id);
                entry = id;
                break;
            }
        }
        // (a breakpoint reached: whether the program is to stop at it (its condition, evaluated there, if it has one; if it cannot be, it is))
        bool reached(ULONG aBreakpoint)
        {
            for (auto& b : breakpoints)
                if (b.second.id == aBreakpoint)
                {
                    if (!b.second.condition.empty())
                    {
                        DEBUG_VALUE value{};
                        control->SetExpressionSyntax(DEBUG_EXPR_CPLUSPLUS);
                        auto const evaluated = control->EvaluateWide(wide(b.second.condition).c_str(), DEBUG_VALUE_INT64, &value, nullptr);
                        control->SetExpressionSyntax(DEBUG_EXPR_MASM);
                        if (SUCCEEDED(evaluated) && value.I64 == 0u)
                            return false;
                    }
                    ++b.second.hits;
                }
            return true;
        }
    };

    native_debugger::native_debugger(std::function<void(std::string const&)> const& aOutput, std::atomic<bool> const& aStop, std::function<bool()> const& aPause) :
        iImplementation{ std::make_unique<implementation>(aOutput, aStop, aPause) }
    {
    }

    native_debugger::~native_debugger()
    {
    }

    void native_debugger::start(std::filesystem::path const& aProgram, std::vector<debug_breakpoint>& aBreakpoints, bool aStopOnEntry)
    {
        auto& i = *iImplementation;
        auto program = aProgram;
        program.make_preferred();
        i.initialBreakpoints = aBreakpoints;
        i.stopOnEntry = aStopOnEntry;
        i.remove_breakpoints();
        i.symbols->SetSymbolPathWide(program.parent_path().c_str());
        std::wstring command = L"\"" + program.native() + L"\"";
        DEBUG_CREATE_PROCESS_OPTIONS options{};
        // (without the debug heap, which is slow: as Visual Studio)
        options.CreateFlags = DEBUG_ONLY_THIS_PROCESS | DEBUG_CREATE_PROCESS_NO_DEBUG_HEAP | CREATE_NO_WINDOW;
        // (its standard streams: ours, which it inherits, as it is made: a pipe (read as it is waited for: see wait), and no input)
        options.EngCreateFlags = DEBUG_ECREATE_PROCESS_INHERIT_HANDLES;
        SECURITY_ATTRIBUTES inherited{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
        HANDLE written = nullptr;
        if (!::CreatePipe(&i.output, &written, &inherited, 1024u * 1024u))
            check(HRESULT_FROM_WIN32(::GetLastError()), "CreatePipe");
        ::SetHandleInformation(i.output, HANDLE_FLAG_INHERIT, 0u);
        auto const input = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited, OPEN_EXISTING, 0u, nullptr);
        std::array<std::pair<DWORD, HANDLE>, 3> streams{ { { STD_INPUT_HANDLE, input }, { STD_OUTPUT_HANDLE, written }, { STD_ERROR_HANDLE, written } } };
        for (auto& s : streams)
        {
            auto const ours = ::GetStdHandle(s.first);
            ::SetStdHandle(s.first, std::exchange(s.second, ours));
        }
        auto const made = i.client->CreateProcess2Wide(0u, command.data(), &options, sizeof(options), program.parent_path().c_str(), nullptr);
        for (auto const& s : streams)
            ::SetStdHandle(s.first, s.second);
        ::CloseHandle(written);
        if (input != INVALID_HANDLE_VALUE)
            ::CloseHandle(input);
        check(made, "Starting the program");
        i.started = true;
        i.starting = true;
        i.running = true;
        i.watcher = std::thread{ [&i]() { i.watch(); } };
    }

    // (waited for once, for as long as it takes, each time that the program is resumed: waiting for it again while it is running, as it 
    // would be were the engine to stop waiting after a time, has the engine insert the breakpoints again, with no process to insert them 
    // in: it crashes; see watch for what is to be done meanwhile)
    std::optional<debug_stop> native_debugger::wait(std::chrono::milliseconds)
    {
        auto& i = *iImplementation;
        for (;;)
        {
            auto const waiting = [&i](bool aWaiting)
            {
                std::lock_guard<std::mutex> lock{ i.waitingMutex };
                i.waiting = aWaiting;
            };
            waiting(true);
            auto const waited = i.control->WaitForEvent(DEBUG_WAIT_DEFAULT, INFINITE);
            waiting(false);
            debug_stop result;
            ULONG status = DEBUG_STATUS_NO_DEBUGGEE;
            i.control->GetExecutionStatus(&status);
            if (i.events.exitCode || status == DEBUG_STATUS_NO_DEBUGGEE)
            {
                i.running = false;
                result.why = debug_stop::reason::Ended;
                result.message = "exited with code " + (i.events.exitCode ? 
                    (*i.events.exitCode < 0x10000u ? std::to_string(*i.events.exitCode) : hexadecimal(*i.events.exitCode)) : std::string{ "?" });
                return result;
            }
            check(waited, "Waiting for the program");
            i.running = false;
            if (std::exchange(i.starting, false))
            {
                ULONG first = 0u;
                if (SUCCEEDED(i.system->GetEventThread(&first)))
                    i.system->SetCurrentThreadId(first);
                i.made(*this);
                i.go(DEBUG_STATUS_GO);
                continue;
            }
            ULONG thread = 0u;
            i.system->GetCurrentThreadId(&thread);
            i.thread = thread;
            if (i.events.breakpoint)
            {
                if (i.entry == i.events.breakpoint)
                {
                    i.entry.reset();
                    result.why = debug_stop::reason::Entry;
                }
                else if (!i.reached(*i.events.breakpoint))
                {
                    i.go(DEBUG_STATUS_GO);
                    continue;
                }
                else
                    result.why = debug_stop::reason::Breakpoint;
            }
            else if (i.events.exception && i.events.exception->ExceptionCode == 0x80000003u && (i.pausing || text_of([&](wchar_t* aBuffer, ULONG aSize) 
                { return i.symbols->GetNameByOffsetWide(i.events.exception->ExceptionAddress, aBuffer, aSize, nullptr, nullptr); }) == "ntdll!DbgBreakPoint"))
            {
                // (stopped by a thread made to do so (perhaps only now, the program having first stopped for something else): its first 
                // thread is of more interest)
                ULONG first = 0u;
                if (SUCCEEDED(i.system->GetThreadIdsByIndex(0u, 1u, &first, nullptr)))
                    i.thread = first;
                result.why = debug_stop::reason::Pause;
            }
            else if (i.events.exception)
            {
                result.why = debug_stop::reason::Exception;
                result.message = exception_text(*i.events.exception);
            }
            else
            {
                // (stepped into a function whose source isn't known, or the standard library: out of it again)
                if (i.action == debug_action::StepInto && i.stepsOut < 8u)
                {
                    auto const top = i.frames(i.thread, 1u);
                    if (!top.empty() && (top.front().file.empty() || top.front().function.find("!std::") != std::string::npos))
                    {
                        ++i.stepsOut;
                        if (i.step_out())
                            continue;
                    }
                }
                result.why = debug_stop::reason::Step;
            }
            i.pausing = false;
            result.thread = i.thread + 1u;
            return result;
        }
    }

    void native_debugger::pause()
    {
        // (while it is waited for: see watch)
    }

    void native_debugger::resume(debug_action aAction)
    {
        auto& i = *iImplementation;
        i.system->SetCurrentThreadId(i.thread);
        i.action = aAction;
        i.stepsOut = 0u;
        switch (aAction)
        {
        case debug_action::Continue:
            i.go(DEBUG_STATUS_GO);
            break;
        case debug_action::StepInto:
            i.go(DEBUG_STATUS_STEP_INTO);
            break;
        case debug_action::StepOver:
            i.go(DEBUG_STATUS_STEP_OVER);
            break;
        case debug_action::StepOut:
            if (!i.step_out())
                i.go(DEBUG_STATUS_GO);
            break;
        }
    }

    void native_debugger::set_breakpoints(std::vector<debug_breakpoint>& aBreakpoints)
    {
        auto& i = *iImplementation;
        std::set<std::uint32_t> kept;
        for (auto const& b : aBreakpoints)
            if (auto const existing = i.breakpoints.find(b.id); existing != i.breakpoints.end() && existing->second.file == b.file && 
                existing->second.line == b.line)
            {
                existing->second.condition = b.condition;
                kept.insert(b.id);
            }
        auto const engines = [&](ULONG aId)
        {
            IDebugBreakpoint2* b = nullptr;
            return SUCCEEDED(i.control->GetBreakpointById2(aId, &b)) ? b : nullptr;
        };
        for (auto b = i.breakpoints.begin(); b != i.breakpoints.end();)
            if (!kept.contains(b->first))
            {
                if (auto const engine = engines(b->second.id))
                    i.control->RemoveBreakpoint2(engine);
                b = i.breakpoints.erase(b);
            }
            else
                ++b;
        for (auto const& b : aBreakpoints)
            if (!kept.contains(b.id))
            {
                try
                {
                    i.insert(b);
                }
                catch (std::runtime_error const& e)
                {
                    i.outputCallbacks.iOutput("Breakpoint at " + b.file + ":" + std::to_string(b.line) + ": " + e.what() + "\n");
                }
            }
            else if (auto& existing = i.breakpoints[b.id]; existing.enabled != b.enabled)
            {
                if (auto const engine = engines(existing.id))
                    b.enabled ? engine->AddFlags(DEBUG_BREAKPOINT_ENABLED) : engine->RemoveFlags(DEBUG_BREAKPOINT_ENABLED);
                existing.enabled = b.enabled;
            }
        update_breakpoints(aBreakpoints);
    }

    void native_debugger::update_breakpoints(std::vector<debug_breakpoint>& aBreakpoints)
    {
        auto& i = *iImplementation;
        for (auto& b : aBreakpoints)
        {
            auto const ours = i.breakpoints.find(b.id);
            if (ours == i.breakpoints.end())
                continue;
            b.hits = ours->second.hits;
            IDebugBreakpoint2* engine = nullptr;
            ULONG flags = DEBUG_BREAKPOINT_DEFERRED;
            ULONG64 address = 0u;
            if (FAILED(i.control->GetBreakpointById2(ours->second.id, &engine)) || FAILED(engine->GetFlags(&flags)) || 
                (flags & DEBUG_BREAKPOINT_DEFERRED) != 0u || FAILED(engine->GetOffset(&address)))
                continue;
            std::string file;
            if (auto const line = i.line_of(address, false, file); line != 0u)
                b.at = line;
        }
    }

    std::vector<debug_thread> native_debugger::threads()
    {
        auto& i = *iImplementation;
        std::vector<debug_thread> result;
        ULONG count = 0u;
        check(i.system->GetNumberThreads(&count), "Listing the threads");
        std::vector<ULONG> ids(count), systemIds(count);
        if (count != 0u)
            check(i.system->GetThreadIdsByIndex(0u, count, ids.data(), systemIds.data()), "Listing the threads");
        for (ULONG t = 0u; t < count; ++t)
        {
            debug_thread thread;
            thread.id = ids[t] + 1u;
            thread.name = std::to_string(systemIds[t]);
            if (auto const top = i.frames(ids[t], 1u); !top.empty())
                thread.location = top.front().function + (top.front().file.empty() ? std::string{} : 
                    " (" + narrow(std::filesystem::path{ wide(top.front().file) }.filename().native()) + ":" + std::to_string(top.front().line) + ")");
            result.push_back(thread);
        }
        return result;
    }

    std::vector<debug_frame> native_debugger::frames(std::uint32_t aThread)
    {
        return aThread != 0u ? iImplementation->frames(aThread - 1u, MaxFrames) : std::vector<debug_frame>{};
    }

    std::vector<debug_value> native_debugger::locals(std::uint32_t aThread, std::uint32_t aFrame)
    {
        auto& i = *iImplementation;
        std::vector<debug_value> result;
        com<IDebugSymbolGroup2> group;
        ULONG count = 0u;
        if (!i.in_frame(aThread, aFrame) || FAILED(i.symbols->GetScopeSymbolGroup2(DEBUG_SCOPE_GROUP_ALL, nullptr, group.out())) || 
            FAILED(group->GetNumberSymbols(&count)))
            return result;
        std::uint32_t budget = MaxValues;
        for (ULONG s = 0u; s < count; ++s)
            i.fetch(*group.get(), s, result.emplace_back(), MaxDepth, budget);
        return result;
    }

    debug_value native_debugger::evaluate(std::uint32_t aThread, std::uint32_t aFrame, std::string const& aExpression)
    {
        auto& i = *iImplementation;
        debug_value result{ aExpression, {}, "Unable to evaluate it", {} };
        com<IDebugSymbolGroup2> group;
        ULONG index = DEBUG_ANY_ID;
        if (!i.in_frame(aThread, aFrame) || FAILED(i.symbols->CreateSymbolGroup2(group.out())) || 
            FAILED(group->AddSymbolWide(wide(aExpression).c_str(), &index)))
            return result;
        std::uint32_t budget = MaxValues;
        i.fetch(*group.get(), index, result, MaxDepth, budget);
        result.name = aExpression;
        return result;
    }
}

#endif
