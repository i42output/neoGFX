// child_process.cpp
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

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "child_process.hpp"

namespace neogfx::DesignStudio
{
    namespace
    {
        // the text's bytes up to (not including) an incomplete last character: what can be given out of what has been read (the rest is 
        // kept until more has been)
        [[maybe_unused]] std::size_t complete(std::string const& aText)
        {
            std::size_t end = aText.size();
            while (end > 0u && (static_cast<unsigned char>(aText[end - 1u]) & 0xC0u) == 0x80u && aText.size() - end < 3u)
                --end;
            if (end == 0u)
                return aText.size();
            auto const lead = static_cast<unsigned char>(aText[end - 1u]);
            std::size_t const length = lead >= 0xF0u ? 4u : lead >= 0xE0u ? 3u : lead >= 0xC0u ? 2u : 1u;
            return aText.size() - (end - 1u) < length ? end - 1u : aText.size();
        }

        struct output_text
        {
            std::function<void(std::string const&)> const& output;
            std::string pending;
            void add(char const* aText, std::size_t aLength)
            {
                pending.append(aText, aLength);
#ifdef _WIN32
                // (whole lines: which may each be in UTF-8 or the console's code page)
                auto const length = (pending.rfind('\n') == std::string::npos ? 0u : pending.rfind('\n') + 1u);
#else
                auto const length = complete(pending);
#endif
                flush(length);
            }
            void flush(std::size_t aLength)
            {
                if (aLength == 0u)
                    return;
                std::string text;
                for (std::size_t start = 0u; start < aLength;)
                {
                    auto const newLine = pending.find('\n', start);
                    auto const end = (newLine == std::string::npos || newLine >= aLength ? aLength : newLine + 1u);
                    for (char ch : to_utf8(pending.substr(start, end - start)))
                        if (ch != '\r')
                            text += ch;
                    start = end;
                }
                pending.erase(0u, aLength);
                output(text);
            }
        };
    }

#ifdef _WIN32
    namespace
    {
        struct handle
        {
            HANDLE value = nullptr;
            ~handle() { close(); }
            void close()
            {
                if (value != nullptr && value != INVALID_HANDLE_VALUE)
                    ::CloseHandle(value);
                value = nullptr;
            }
        };

        std::wstring to_wide(std::string const& aText, UINT aCodePage = CP_UTF8)
        {
            std::wstring result(static_cast<std::size_t>(::MultiByteToWideChar(aCodePage, 0, aText.data(), static_cast<int>(aText.size()), nullptr, 0)), L'\0');
            ::MultiByteToWideChar(aCodePage, 0, aText.data(), static_cast<int>(aText.size()), result.data(), static_cast<int>(result.size()));
            return result;
        }

        // (quoted as the C runtime (and CommandLineToArgvW) reads it)
        std::wstring quoted(std::wstring const& aArgument)
        {
            if (!aArgument.empty() && aArgument.find_first_of(L" \t\n\v\"") == std::wstring::npos)
                return aArgument;
            std::wstring result = L"\"";
            std::size_t backslashes = 0u;
            for (wchar_t ch : aArgument)
            {
                if (ch == L'\\')
                {
                    ++backslashes;
                    continue;
                }
                result.append(ch == L'\"' ? backslashes * 2u + 1u : backslashes, L'\\');
                backslashes = 0u;
                result += ch;
            }
            result.append(backslashes * 2u, L'\\');
            return result + L'\"';
        }
    }

    std::string to_utf8(std::string const& aText)
    {
        if (aText.empty() || ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, aText.data(), static_cast<int>(aText.size()), nullptr, 0) != 0)
            return aText;
        auto const wide = to_wide(aText, ::GetOEMCP());
        std::string result(static_cast<std::size_t>(::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr)), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), result.data(), static_cast<int>(result.size()), nullptr, nullptr);
        return result;
    }

    int run_program(command_line const& aCommand, std::filesystem::path const& aFolder, std::function<void(std::string const&)> const& aOutput, 
        std::atomic<bool> const& aStop, bool aEndWhenStopped)
    {
        auto const check = [&](BOOL aResult)
        {
            if (!aResult)
                throw std::runtime_error("Unable to run " + aCommand.at(0) + ": " + to_utf8(std::system_category().message(static_cast<int>(::GetLastError()))));
        };
        std::wstring command;
        for (auto const& argument : aCommand)
            command += (command.empty() ? L"" : L" ") + quoted(to_wide(argument));
        SECURITY_ATTRIBUTES inherited{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
        handle readEnd, writeEnd, input, job;
        check(::CreatePipe(&readEnd.value, &writeEnd.value, &inherited, 0u));
        check(::SetHandleInformation(readEnd.value, HANDLE_FLAG_INHERIT, 0u));
        input.value = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited, OPEN_EXISTING, 0u, nullptr);
        job.value = ::CreateJobObjectW(nullptr, nullptr); // (so that the programs that it starts can be ended with it)
        // (only its own standard streams inherited: not e.g. another program's, started at the same time by another thread)
        SIZE_T attributesSize = 0u;
        ::InitializeProcThreadAttributeList(nullptr, 1u, 0u, &attributesSize);
        std::vector<std::byte> attributes(attributesSize);
        auto* const attributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        check(::InitializeProcThreadAttributeList(attributeList, 1u, 0u, &attributesSize));
        std::array<HANDLE, 2> handles{ writeEnd.value, input.value };
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = input.value;
        startup.StartupInfo.hStdOutput = writeEnd.value;
        startup.StartupInfo.hStdError = writeEnd.value;
        startup.lpAttributeList = attributeList;
        ::UpdateProcThreadAttribute(attributeList, 0u, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles.data(), handles.size() * sizeof(HANDLE), nullptr, nullptr);
        PROCESS_INFORMATION information{};
        auto const created = ::CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 
            CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, nullptr, 
            aFolder.empty() ? nullptr : aFolder.c_str(), &startup.StartupInfo, &information);
        auto const error = ::GetLastError();
        ::DeleteProcThreadAttributeList(attributeList);
        ::SetLastError(error);
        check(created);
        handle process{ information.hProcess }, thread{ information.hThread };
        if (aEndWhenStopped)
            ::AssignProcessToJobObject(job.value, process.value);
        ::ResumeThread(thread.value);
        writeEnd.close();
        // (until it has ended and its output has been read: not until its output's end, which comes no sooner than that of the 
        // programs that it has left running, e.g. a build's)
        output_text output{ aOutput, {} };
        std::array<char, 16384> buffer;
        for (bool ended = false;;)
        {
            if (aStop)
            {
                if (aEndWhenStopped && !::TerminateJobObject(job.value, 1u))
                    ::TerminateProcess(process.value, 1u);
                return -1;
            }
            DWORD available = 0u;
            DWORD read = 0u;
            if (::PeekNamedPipe(readEnd.value, nullptr, 0u, nullptr, &available, nullptr) && available != 0u &&
                ::ReadFile(readEnd.value, buffer.data(), static_cast<DWORD>(std::min<std::size_t>(available, buffer.size())), &read, nullptr) && read != 0u)
                output.add(buffer.data(), read);
            else if (ended)
                break;
            else
                ended = (::WaitForSingleObject(process.value, 20u) == WAIT_OBJECT_0);
        }
        output.flush(output.pending.size());
        DWORD exitCode = 0u;
        ::GetExitCodeProcess(process.value, &exitCode);
        return static_cast<int>(exitCode);
    }
#else
    namespace
    {
        struct descriptor
        {
            int value = -1;
            ~descriptor() { close(); }
            void close()
            {
                if (value != -1)
                    ::close(value);
                value = -1;
            }
        };
    }

    std::string to_utf8(std::string const& aText)
    {
        return aText;
    }

    int run_program(command_line const& aCommand, std::filesystem::path const& aFolder, std::function<void(std::string const&)> const& aOutput, 
        std::atomic<bool> const& aStop, bool aEndWhenStopped)
    {
        auto const failed = [&](int aError)
        {
            return std::runtime_error{ "Unable to run " + aCommand.at(0) + ": " + std::system_category().message(aError) };
        };
        std::vector<char*> arguments;
        for (auto const& argument : aCommand)
            arguments.push_back(const_cast<char*>(argument.c_str()));
        arguments.push_back(nullptr);
        descriptor readEnd, writeEnd, errorRead, errorWrite, input;
        int ends[2];
        if (::pipe2(ends, O_CLOEXEC) != 0)
            throw failed(errno);
        readEnd.value = ends[0];
        writeEnd.value = ends[1];
        if (::pipe2(ends, O_CLOEXEC) != 0)
            throw failed(errno);
        errorRead.value = ends[0];
        errorWrite.value = ends[1];
        input.value = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        auto const process = ::fork();
        if (process == -1)
            throw failed(errno);
        if (process == 0)
        {
            // (a process group of its own: so that the programs that it starts can be ended with it)
            ::setpgid(0, 0);
            ::dup2(input.value, 0);
            ::dup2(writeEnd.value, 1);
            ::dup2(writeEnd.value, 2);
            // (left running, its output may no longer be being read)
            if (!aEndWhenStopped)
                ::signal(SIGPIPE, SIG_IGN);
            if (aFolder.empty() || ::chdir(aFolder.c_str()) == 0)
                ::execvp(arguments[0], arguments.data());
            int const error = errno;
            [[maybe_unused]] auto const written = ::write(errorWrite.value, &error, sizeof(error));
            ::_exit(127);
        }
        ::setpgid(process, process);
        writeEnd.close();
        errorWrite.close();
        int error = 0;
        if (::read(errorRead.value, &error, sizeof(error)) == sizeof(error))
        {
            ::waitpid(process, nullptr, 0);
            throw failed(error);
        }
        // (until it has ended and its output has been read: not until its output's end, which comes no sooner than that of the 
        // programs that it has left running)
        output_text output{ aOutput, {} };
        std::array<char, 16384> buffer;
        int status = 0;
        for (bool ended = false;;)
        {
            if (aStop)
            {
                if (aEndWhenStopped)
                {
                    ::kill(-process, SIGTERM);
                    ::kill(-process, SIGKILL);
                    ::waitpid(process, nullptr, 0);
                }
                return -1;
            }
            pollfd poll{ readEnd.value, POLLIN, 0 };
            ssize_t read = 0;
            if (readEnd.value != -1 && ::poll(&poll, 1, ended ? 0 : 20) > 0)
            {
                read = ::read(readEnd.value, buffer.data(), buffer.size());
                if (read <= 0)
                    readEnd.close();
            }
            else if (readEnd.value == -1 && !ended)
                ::usleep(20000);
            if (read > 0)
                output.add(buffer.data(), static_cast<std::size_t>(read));
            else if (ended)
                break;
            else
                ended = (::waitpid(process, &status, WNOHANG) == process);
        }
        output.flush(output.pending.size());
        return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    }
#endif
}
