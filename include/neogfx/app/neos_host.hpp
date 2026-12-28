// neos_host.hpp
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

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <mutex>
#include <utility>

#include <neolib/core/i_service.hpp>
#include <neolib/task/timer.hpp>

#include <neogfx/app/i_app.hpp>

// A neoGFX app that runs neos programs (scripts) which use neoGFX (the neoGFX neos runtime plugin, neos.runtime.neogfx: see 
// src/plugin/neos): it makes a neos_host, on its GUI thread once the app exists, and the programs' windows are then the app's (without 
// one the plugin has an app of its own). neos runs each program on a thread of its own, never the GUI thread: the plugin gives what is 
// to be done with neoGFX to the host, which does it on the GUI thread, so neither waits for the other's event loop.
//
// The plugin is a shared library that neos loads, so it finds the host with a function that the program (executable) exports, 
// neogfx_neos_host_interface. This header defines it: include it in one or more of the program's source files, and (not needed on 
// Windows) have CMake export it: neogfx_neos_host(<target>) (see cmake/neogfxTools.cmake).

extern "C"
{
#define NEOGFX_NEOS_HOST_VERSION 1u
#define NEOGFX_NEOS_HOST_INTERFACE_NAME "neogfx_neos_host_interface"

    typedef struct neogfx_neos_host
    {
        unsigned version;                                       // NEOGFX_NEOS_HOST_VERSION
        void* serviceProvider;                                  // the app's (a neolib::i_service_provider*)
        int (*post)(void (*aFunction)(void*), void* aData);     // have the GUI thread call aFunction(aData): 0 if there is no longer a host
        int (*closing)(void);                                   // nonzero if the programs are to end (their exec returns)
    } neogfx_neos_host;

    typedef neogfx_neos_host const* (*neogfx_neos_host_interface_function)(void);
}

namespace neogfx
{
    class neos_host
    {
    public:
        struct host_exists : std::logic_error { host_exists() : std::logic_error{ "neogfx::neos_host::host_exists" } {} };
    public:
        neos_host() :
            iInterface{ NEOGFX_NEOS_HOST_VERSION, &neolib::services::get_service_provider(), &neos_host::post, &neos_host::closing },
            iPump{ service<neolib::i_async_task>(), [this](neolib::callback_timer& aTimer)
                {
                    // (again first: a function that runs an event loop of its own (e.g. a dialog's) has the others called by it)
                    aTimer.again();
                    pump();
                }, std::chrono::milliseconds{ 1 } }
        {
            std::lock_guard<std::mutex> lock{ mutex() };
            if (instance() != nullptr)
                throw host_exists();
            instance() = this;
        }
        ~neos_host()
        {
            // (what has been posted is done while there is still an app, then no more is taken)
            for (;;)
            {
                pump();
                std::lock_guard<std::mutex> lock{ mutex() };
                if (!iQueue.empty())
                    continue;
                instance() = nullptr;
                break;
            }
        }
        neos_host(neos_host const&) = delete;
        neos_host& operator=(neos_host const&) = delete;
    public:
        // have the programs that are running end: their exec returns
        void close()
        {
            iClosing = true;
        }
        void reopen()
        {
            iClosing = false;
        }
        // (GUI thread) do what has been posted
        void pump()
        {
            // (at most as many as there are now, so that programs that post without end do not stop the event loop)
            std::size_t count = 0u;
            {
                std::lock_guard<std::mutex> lock{ mutex() };
                count = iQueue.size();
            }
            while (count-- != 0u)
            {
                std::pair<void (*)(void*), void*> next;
                {
                    std::lock_guard<std::mutex> lock{ mutex() };
                    if (iQueue.empty())
                        return;
                    next = iQueue.front();
                    iQueue.pop_front();
                }
                next.first(next.second);
            }
        }
        static neogfx_neos_host const* host_interface()
        {
            std::lock_guard<std::mutex> lock{ mutex() };
            return instance() != nullptr ? &instance()->iInterface : nullptr;
        }
    private:
        static int post(void (*aFunction)(void*), void* aData)
        {
            std::lock_guard<std::mutex> lock{ mutex() };
            if (instance() == nullptr)
                return 0;
            instance()->iQueue.emplace_back(aFunction, aData);
            return 1;
        }
        static int closing()
        {
            std::lock_guard<std::mutex> lock{ mutex() };
            return instance() == nullptr || instance()->iClosing ? 1 : 0;
        }
        static std::mutex& mutex()
        {
            static std::mutex sMutex;
            return sMutex;
        }
        static neos_host*& instance()
        {
            static neos_host* sInstance = nullptr;
            return sInstance;
        }
    private:
        neogfx_neos_host const iInterface;
        std::deque<std::pair<void (*)(void*), void*>> iQueue;
        std::atomic<bool> iClosing = false;
        neolib::callback_timer iPump;
    };
}

#if !defined(NEOGFX_NEOS_PLUGIN)
extern "C"
#if defined(_WIN32)
__declspec(dllexport)
#else
__attribute__((visibility("default"), used))
#endif
inline neogfx_neos_host const* neogfx_neos_host_interface(void)
{
    return neogfx::neos_host::host_interface();
}
#endif
