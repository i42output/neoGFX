// neos_script.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.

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

#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

#include <neos/context.hpp>

#include <neogfx/app/neos_host.hpp>

namespace neogfx
{
    // A neos program (e.g. a script embedded in the app as a resource) that a neoGFX app runs: compiled and run on a thread of its 
    // own, so that the app's event loop is never waiting for it. If it uses neoGFX (the neoGFX neos runtime plugin) its windows are the 
    // app's (see neos_host: the app has one, which outlives its scripts). Needs neos (see neogfx_neos_host in cmake/neogfxNeos.cmake), 
    // installed where neoGFX was built with it.
    class neos_script
    {
    public:
        // aLanguage: the script's language, as neos names it (e.g. "python" or "neoscript"); aOutput: what the script writes to its 
        // standard output and error streams, and the errors that end it, go to (from the script's thread)
        neos_script(neos_host& aHost, std::string const& aLanguage, std::string const& aSource, std::ostream& aOutput = std::cout) :
            iHost{ aHost },
            iState{ std::make_shared<state>(aLanguage, aSource, aOutput) },
            iThread{ [s = iState]() { run(*s); } }
        {
        }
        // (GUI thread: a script that is still running ends: its exec returns (as do those of any others running); one that does not
        // use exec, or that has more to do after it, is waited for)
        ~neos_script()
        {
            if (running())
            {
                iHost.close();
                // (it needs the GUI thread, this one, until it has ended)
                while (running())
                {
                    iHost.pump();
                    std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
                }
                iHost.reopen();
            }
            iThread.join();
        }
        neos_script(neos_script const&) = delete;
        neos_script& operator=(neos_script const&) = delete;
    public:
        bool running() const
        {
            return iState->running;
        }
    private:
        struct state
        {
            std::string const language;
            std::string const source;
            std::ostream& output;
            std::atomic<bool> running = true;

            state(std::string const& aLanguage, std::string const& aSource, std::ostream& aOutput) :
                language{ aLanguage }, source{ aSource }, output{ aOutput }
            {
            }
        };
    private:
        static void run(state& aState)
        {
            try
            {
                // (where neos's libraries, its plugins (the neoGFX one too) and its languages' schemas are)
                static std::once_flag sHome;
                std::call_once(sHome, []() { neos::set_home(neos::installed_home()); });
                std::istringstream input;
                neos::context context{ input, aState.output, aState.output };
                context.load_schema(aState.language);
                std::istringstream source{ aState.source };
                context.load_program(source);
                context.compile_program();
                context.run();
            }
            catch (std::exception const& e)
            {
                aState.output << e.what() << std::endl;
            }
            aState.running = false;
        }
    private:
        neos_host& iHost;
        std::shared_ptr<state> iState;
        std::thread iThread;
    };
}
