// runtime.cpp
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

#include "runtime.hpp"

#include <map>
#include <sstream>

#include <boost/thread/thread.hpp>
#if !defined(_WIN32)
#include <dlfcn.h>
#endif

#include <neolib/app/application_info.hpp>
#include <neolib/task/event.hpp>

#include <neogfx/app/app.hpp>
#include <neogfx/app/resource_manager.hpp>

namespace neogfx::neos_runtime
{
    namespace
    {
        // the host that the program (executable) exports, if it does and there is one (see neos_host.hpp)
        neogfx_neos_host const* find_host()
        {
#if defined(_WIN32)
            auto const f = reinterpret_cast<neogfx_neos_host_interface_function>(
                ::GetProcAddress(::GetModuleHandleW(nullptr), NEOGFX_NEOS_HOST_INTERFACE_NAME));
#else
            auto const f = reinterpret_cast<neogfx_neos_host_interface_function>(::dlsym(RTLD_DEFAULT, NEOGFX_NEOS_HOST_INTERFACE_NAME));
#endif
            auto const host = f != nullptr ? f() : nullptr;
            return host != nullptr && host->version == NEOGFX_NEOS_HOST_VERSION ? host : nullptr;
        }

        std::vector<std::string> split(std::string const& aText)
        {
            std::istringstream stream{ aText };
            std::vector<std::string> result;
            for (std::string word; stream >> word;)
                result.push_back(word);
            return result;
        }

        // (the stack of a neoGFX app's main thread: see CMakeLists.txt)
        constexpr std::size_t GUI_THREAD_STACK_SIZE = 104857600u;
    }

    // the plugin's own app, and the thread that it runs on
    struct gui::own_app
    {
        std::vector<std::string> arguments;
        std::string name;
        std::mutex mutex;
        std::condition_variable changed;
        bool ready = false;
        bool ended = false;
        std::string failure;
        boost::thread thread;

        own_app(std::string const& aName, std::string const& aOptions) :
            arguments{ split(aOptions) }, name{ !aName.empty() ? aName : "neoGFX" }
        {
            arguments.insert(arguments.begin(), name);
            boost::thread::attributes attributes;
            attributes.set_stack_size(GUI_THREAD_STACK_SIZE);
            thread = boost::thread{ attributes, [this]() { run(); } };
            std::unique_lock<std::mutex> lock{ mutex };
            changed.wait(lock, [this]() { return ready || ended; });
            if (!ready)
            {
                lock.unlock();
                thread.join();
                throw error{ "neoGFX could not be started: " + failure };
            }
        }
        void run()
        {
            try
            {
                std::vector<char*> argv;
                for (auto& a : arguments)
                    argv.push_back(a.data());
                argv.push_back(nullptr);
                neogfx::app app{ static_cast<int>(arguments.size()), argv.data(), name };
                neos_host host;
                // (once its event loop runs)
                neolib::callback_timer started{ service<neolib::i_async_task>(), [this](neolib::callback_timer&)
                    {
                        std::lock_guard<std::mutex> lock{ mutex };
                        ready = true;
                        changed.notify_all();
                    }, std::chrono::milliseconds{ 1 } };
                app.exec(false);
            }
            catch (std::exception const& e)
            {
                std::lock_guard<std::mutex> lock{ mutex };
                failure = e.what();
            }
            std::lock_guard<std::mutex> lock{ mutex };
            ended = true;
            changed.notify_all();
        }
    };

    gui& gui::instance()
    {
        static gui sInstance;
        return sInstance;
    }

    void gui::start(std::string const& aName, std::string const& aOptions)
    {
        std::lock_guard<std::recursive_mutex> lock{ iMutex };
        if (iHost != nullptr)
            return;
        iPostedError = nullptr;
        if (auto const host = find_host())
        {
            iHost = host;
            try
            {
                attach();
            }
            catch (...)
            {
                iHost = nullptr;
                throw;
            }
        }
        else
        {
            iOwnApp = std::make_shared<own_app>(aName, aOptions);
            iHost = neos_host::host_interface();
        }
    }

    void gui::attach()
    {
        // (the app's services are the plugin's from now on: as a neoGFX plugin's entry point does)
        static bool sAttached = false;
        if (sAttached)
            return;
        run([this]()
        {
            neolib::set_service_provider(*static_cast<neolib::i_service_provider*>(iHost->serviceProvider));
            neolib::async_event_queue::instance().register_with_task(service<neolib::i_async_task>());
            service<i_resource_manager>().merge(resource_manager::instance());
            resource_manager::instance().clean();
        });
        sAttached = true;
    }

    bool gui::started() const
    {
        std::lock_guard<std::recursive_mutex> lock{ iMutex };
        return iHost != nullptr;
    }

    bool gui::hosted() const
    {
        std::lock_guard<std::recursive_mutex> lock{ iMutex };
        return iHost != nullptr ? iOwnApp == nullptr : find_host() != nullptr;
    }

    bool gui::closing() const
    {
        std::lock_guard<std::recursive_mutex> lock{ iMutex };
        return iHost != nullptr && iHost->closing() != 0;
    }

    void gui::stop()
    {
        std::shared_ptr<own_app> ownApp;
        {
            std::lock_guard<std::recursive_mutex> lock{ iMutex };
            if (iOwnApp == nullptr)
                return;
            iHost->post([](void*) { service<i_app>().quit(0); }, nullptr);
            ownApp = std::move(iOwnApp);
            iOwnApp = nullptr;
            iHost = nullptr;
        }
        ownApp->thread.join();
    }

    void gui::do_post(std::function<void()> aFunction)
    {
        neogfx_neos_host const* host = nullptr;
        {
            std::lock_guard<std::recursive_mutex> lock{ iMutex };
            host = iHost;
        }
        auto* const f = new std::function<void()>{ std::move(aFunction) };
        if (host != nullptr && host->post([](void* aData)
            {
                std::unique_ptr<std::function<void()>> const f{ static_cast<std::function<void()>*>(aData) };
                (*f)();
            }, f) != 0)
            return;
        delete f;
        throw error{ "the neoGFX app has ended" };
    }

    void gui::post(std::function<void()> aFunction)
    {
        start();
        do_post([this, f = std::move(aFunction)]()
        {
            try
            {
                f();
            }
            catch (...)
            {
                std::lock_guard<std::recursive_mutex> lock{ iMutex };
                if (iPostedError == nullptr)
                    iPostedError = std::current_exception();
            }
        });
    }

    void gui::run(std::function<void()> const& aFunction)
    {
        start();
        struct state
        {
            std::mutex mutex;
            std::condition_variable changed;
            bool done = false;
            std::exception_ptr failure;
        } s;
        do_post([&s, &aFunction]()
        {
            std::exception_ptr failure;
            try
            {
                aFunction();
            }
            catch (...)
            {
                failure = std::current_exception();
            }
            std::lock_guard<std::mutex> lock{ s.mutex };
            s.failure = failure;
            s.done = true;
            s.changed.notify_all();
        });
        {
            std::unique_lock<std::mutex> lock{ s.mutex };
            s.changed.wait(lock, [&s]() { return s.done; });
        }
        std::exception_ptr failure;
        {
            std::lock_guard<std::recursive_mutex> lock{ iMutex };
            std::swap(failure, iPostedError);
        }
        if (failure == nullptr)
            failure = s.failure;
        if (failure != nullptr)
            std::rethrow_exception(failure);
    }

    // --- sessions

    namespace
    {
        std::mutex sSessionsMutex;
        std::map<std::thread::id, std::shared_ptr<session>> sSessions;
    }

    std::shared_ptr<session> const& session::current()
    {
        std::lock_guard<std::mutex> lock{ sSessionsMutex };
        auto& s = sSessions[std::this_thread::get_id()];
        if (s == nullptr)
            s = std::make_shared<session>();
        return s;
    }

    std::shared_ptr<session> session::end_current()
    {
        std::lock_guard<std::mutex> lock{ sSessionsMutex };
        auto const existing = sSessions.find(std::this_thread::get_id());
        if (existing == sSessions.end())
            return {};
        auto const result = existing->second;
        sSessions.erase(existing);
        return result;
    }

    bool session::any()
    {
        std::lock_guard<std::mutex> lock{ sSessionsMutex };
        return !sSessions.empty();
    }

    void session::push(event aEvent, bool aLatestOnly)
    {
        std::lock_guard<std::mutex> lock{ iMutex };
        if (aLatestOnly)
            for (auto& e : iEvents)
                if (e.object == aEvent.object && e.name == aEvent.name)
                {
                    e.arguments = std::move(aEvent.arguments);
                    return;
                }
        iEvents.push_back(std::move(aEvent));
        iWake.notify_all();
    }

    bool session::wait(int aTimeout)
    {
        // (in short waits: the host's closing is asked)
        auto const start = std::chrono::steady_clock::now();
        std::unique_lock<std::mutex> lock{ iMutex };
        for (;;)
        {
            if (!iEvents.empty())
                return true;
            auto const elapsed = std::chrono::steady_clock::now() - start;
            if (iQuitCode || (aTimeout >= 0 && elapsed >= std::chrono::milliseconds{ aTimeout }))
                return false;
            auto period = std::chrono::steady_clock::duration{ std::chrono::milliseconds{ 20 } };
            if (aTimeout >= 0)
                period = std::min(period, std::chrono::steady_clock::duration{ std::chrono::milliseconds{ aTimeout } } - elapsed);
            auto const woken = iWake.wait_for(lock, period);
            if (woken == std::cv_status::no_timeout && iEvents.empty())
                return false;
            lock.unlock();
            bool const closing = gui::instance().closing();
            lock.lock();
            if (closing)
                return !iEvents.empty();
        }
    }

    std::optional<event> session::pop()
    {
        std::lock_guard<std::mutex> lock{ iMutex };
        if (iEvents.empty())
            return {};
        auto result = std::move(iEvents.front());
        iEvents.pop_front();
        return result;
    }

    bool session::quit() const
    {
        std::lock_guard<std::mutex> lock{ iMutex };
        return iQuitCode.has_value();
    }

    void session::quit(int aCode)
    {
        std::lock_guard<std::mutex> lock{ iMutex };
        if (!iQuitCode)
            iQuitCode = aCode;
        iWake.notify_all();
    }

    int session::quit_code() const
    {
        std::lock_guard<std::mutex> lock{ iMutex };
        return iQuitCode.value_or(0);
    }

    void session::reset_quit()
    {
        std::lock_guard<std::mutex> lock{ iMutex };
        iQuitCode = std::nullopt;
    }

    void session::wake()
    {
        std::lock_guard<std::mutex> lock{ iMutex };
        iWake.notify_all();
    }

    text keep(std::string aText)
    {
        thread_local std::string tTexts[8];
        thread_local std::size_t tNext = 0u;
        auto& t = tTexts[tNext++ % std::size(tTexts)];
        t = std::move(aText);
        return t.c_str();
    }
}
