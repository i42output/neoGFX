// ssh.cpp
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

#include "ssh.hpp"

namespace neogfx::DesignStudio
{
    ssh::ssh()
    {
    }

    ssh::~ssh()
    {
        iPoller.reset();
        if (iShared)
        {
            iShared->cancelled = true;
            iShared->wake.notify_one();
        }
        // the worker is never joined (it may be inside a blocking host name lookup); it owns
        // everything it touches (via shared_state) and exits as soon as it can.
        iLine.clear();
    }

    void ssh::start()
    {
    }

    void ssh::resize_window(std::uint16_t aWidth, std::uint16_t aHeight)
    {
        if (aWidth == 0u || aHeight == 0u)
            return;
        iWindowWidth = aWidth;
        iWindowHeight = aHeight;
        if (iShared)
        {
            {
                std::lock_guard<std::mutex> lock{ iShared->mutex };
                iShared->windowSize.emplace(iWindowWidth, iWindowHeight);
            }
            iShared->wake.notify_one();
        }
    }

    void ssh::input(std::string const& aText)
    {
        if (!iShared || iFinished)
            return;
        if (iOpen)
        {
            // terminal sends "\n" after "\r" for Enter; a pty only wants the "\r"
            if (iLastInputWasCR && aText == "\n")
            {
                iLastInputWasCR = false;
                return;
            }
            iLastInputWasCR = !aText.empty() && aText.back() == '\r';
            {
                std::lock_guard<std::mutex> lock{ iShared->mutex };
                iShared->input.append(aText.data(), aText.size());
            }
            iShared->wake.notify_one();
            return;
        }
        if (aText == "\x03")
        {
            iShared->cancelled = true;
            iShared->wake.notify_one();
            iPendingFailure = "Connection aborted.";
            return;
        }
        if (!iLineInput || aText.empty() || aText[0] == '\x1B')
            return;
        for (char ch : aText)
        {
            if (ch == '\r')
            {
                Output("\r\n");
                iLineInput = false;
                {
                    std::lock_guard<std::mutex> lock{ iShared->mutex };
                    iShared->answer = std::move(iLine);
                }
                iLine.clear();
                iShared->wake.notify_one();
                return;
            }
            else if (ch == '\x7F' || ch == '\b')
            {
                if (!iLine.empty())
                {
                    iLine.pop_back();
                    if (iLineEcho)
                        Output("\b \b");
                }
            }
            else if (static_cast<unsigned char>(ch) >= 0x20u)
            {
                iLine.push_back(ch);
                if (iLineEcho)
                    Output(std::string(1, ch));
            }
        }
    }

    // usage: ssh [-p port] [-l login] [-i identity_file] [user@]host[:port]
    void ssh::connect(std::vector<std::string> const& aArgs)
    {
        start_polling();

        static std::string const usage = "usage: ssh [-p port] [-l login] [-i identity_file] [user@]host[:port]";

        connection_parameters parameters{ {}, {}, {}, {}, iWindowWidth, iWindowHeight };
        std::optional<std::string> port;
        std::string target;
        for (std::size_t i = 0; i < aArgs.size(); ++i)
        {
            auto const& arg = aArgs[i];
            if (arg.empty())
                continue;
            if ((arg == "-p" || arg == "-l" || arg == "-i") && i + 1 < aArgs.size())
            {
                auto const& value = aArgs[++i];
                (arg == "-p" ? port : arg == "-l" ? parameters.user : parameters.identity) = value;
            }
            else if (arg[0] == '-' || !target.empty())
            {
                iPendingFailure = usage;
                return;
            }
            else
                target = arg;
        }
        if (target.empty())
        {
            iPendingFailure = usage;
            return;
        }

        auto const at = target.rfind('@');
        if (at != std::string::npos)
        {
            if (!parameters.user)
                parameters.user = target.substr(0, at);
            target = target.substr(at + 1);
        }
        std::optional<std::string> targetPort;
        if (!target.empty() && target[0] == '[')
        {
            auto const close = target.find(']');
            if (close == std::string::npos)
            {
                iPendingFailure = usage;
                return;
            }
            parameters.host = target.substr(1, close - 1);
            if (close + 1 < target.size() && target[close + 1] == ':')
                targetPort = target.substr(close + 2);
        }
        else if (std::count(target.begin(), target.end(), ':') == 1)
        {
            auto const colon = target.find(':');
            parameters.host = target.substr(0, colon);
            targetPort = target.substr(colon + 1);
        }
        else
            parameters.host = target;
        if (!port)
            port = targetPort;

        if (port)
        {
            try
            {
                auto const value = std::stoul(*port);
                if (value == 0ul || value > 65535ul)
                    throw std::out_of_range{ "port" };
                parameters.port = static_cast<unsigned int>(value);
            }
            catch (...)
            {
                iPendingFailure = "Bad port '" + *port + "'.";
                return;
            }
        }

        iShared = std::make_shared<shared_state>();
        // The worker thread is detached and never joined (it may be inside a blocking host name
        // lookup); it owns everything it touches (via shared_state) and exits as soon as it can.
        // On Windows the CRT's _beginthreadex (used by std::thread) holds a reference on the module
        // containing the thread procedure (std::thread's invoker, instantiated in this module) until
        // the thread exits, so this module cannot be unloaded while the worker is still running.
        try
        {
            std::thread{ [shared = iShared, parameters]()
            {
                try
                {
                    session{ shared, parameters }.run();
                }
                catch (...)
                {
                    std::lock_guard<std::mutex> lock{ shared->mutex };
                    shared->open = false;
                    shared->failure = "SSH worker thread failed.";
                }
            } }.detach();
        }
        catch (std::exception const& e)
        {
            iPendingFailure = std::string{ "Failed to start SSH thread: " } + e.what();
        }
    }

    void ssh::start_polling()
    {
        iPoller.emplace(neolib::service<neolib::i_async_task>(), [this](neolib::callback_timer& aTimer)
        {
            destroyed_flag destroyed{ *this };
            poll();
            if (!destroyed && !iFinished)
                aTimer.again();
        }, std::chrono::milliseconds{ 10 });
    }

    // GUI thread: collect results from the worker; never waits on the worker.
    void ssh::poll()
    {
        std::string output;
        std::optional<bool> lineRequest;
        std::optional<std::string> failure = std::move(iPendingFailure);
        iPendingFailure = std::nullopt;
        bool disconnected = false;
        if (iShared)
        {
            std::lock_guard<std::mutex> lock{ iShared->mutex };
            output.swap(iShared->output);
            lineRequest = std::exchange(iShared->lineRequest, std::nullopt);
            iOpen = iShared->open;
            if (!failure)
                failure = std::exchange(iShared->failure, std::nullopt);
            disconnected = std::exchange(iShared->disconnected, false);
        }
        if (!output.empty())
            Output(output);
        if (lineRequest)
        {
            iLine.clear();
            iLineEcho = *lineRequest;
            iLineInput = true;
        }
        if (failure)
        {
            iFinished = true;
            ConnectionFailure(*failure);
            return; // *this may no longer exist
        }
        if (disconnected)
        {
            iFinished = true;
            Disconnected();
            return; // *this may no longer exist
        }
    }
}
