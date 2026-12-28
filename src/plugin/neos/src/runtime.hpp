// runtime.hpp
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
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#define NEOGFX_NEOS_PLUGIN
#include <neogfx/app/neos_host.hpp>

namespace neogfx::neos_runtime
{
    // an error of the program's (e.g. a handle that is not an object's): raised in its language
    struct error : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    // --- the GUI thread

    // neoGFX's thread: that of the neoGFX app that runs the program (see neos_host), else one of the plugin's own with an app of its own
    class gui
    {
    public:
        static gui& instance();
    public:
        // start it (if it has not been started: does nothing if it has)
        void start(std::string const& aName = {}, std::string const& aOptions = {});
        bool started() const;
        bool hosted() const;
        bool closing() const;
        // end the plugin's own app (nothing if there is none)
        void stop();
        // have the GUI thread call aFunction, not waiting for it (an exception it throws is the next call's)
        void post(std::function<void()> aFunction);
        // have the GUI thread call aFunction, and wait for its result (or its exception)
        template <typename F>
        auto call(F&& aFunction) -> std::invoke_result_t<F>
        {
            using result_type = std::invoke_result_t<F>;
            if constexpr (std::is_void_v<result_type>)
                run([&]() { aFunction(); });
            else
            {
                std::optional<result_type> result;
                run([&]() { result.emplace(aFunction()); });
                return std::move(*result);
            }
        }
    private:
        struct own_app;
        void run(std::function<void()> const& aFunction);
        void attach();
        void do_post(std::function<void()> aFunction);
    private:
        mutable std::recursive_mutex iMutex;
        neogfx_neos_host const* iHost = nullptr;
        std::shared_ptr<own_app> iOwnApp;
        std::exception_ptr iPostedError;
    };

    // --- values

    // a value as the languages' values cross: nothing, a bool, an integer, a float, a string or a function
    class i_function;
    using function_ptr = std::shared_ptr<i_function>;
    using value = std::variant<std::monostate, bool, std::int64_t, double, std::string, function_ptr>;

    // a function of the program's, called on the thread that it was given on
    class i_function
    {
    public:
        virtual ~i_function() = default;
    public:
        // (throws error if it raised one that its language does not itself carry: false if its language has raised one)
        virtual bool call(std::vector<value> const& aArguments) = 0;
    };

    // --- events

    struct event
    {
        int object = 0;
        std::string name;
        std::vector<value> arguments;
    };

    // a program (or another of its threads): the events of the objects it is told of
    class session
    {
    public:
        static std::shared_ptr<session> const& current();           ///< (the calling thread's)
        static std::shared_ptr<session> end_current();              ///< (the calling thread's program has ended: its session, if any)
        static bool any();
    public:
        // (any thread) an event has happened (aLatestOnly: it replaces one like it that has not been handled)
        void push(event aEvent, bool aLatestOnly = false);
        // wait for an event (aTimeout: milliseconds; -1: until there is one, or exec is to end)
        bool wait(int aTimeout);
        std::optional<event> pop();
        // exec is to end
        bool quit() const;
        void quit(int aCode);
        int quit_code() const;
        void reset_quit();
        void wake();
    public:
        event current_event;
    private:
        mutable std::mutex iMutex;
        std::condition_variable iWake;
        std::deque<event> iEvents;
        std::optional<int> iQuitCode;
    };

    // --- the API's functions (see api.def)

    using text = char const*;

    namespace api
    {
#define NEOGFX_NEOS_API(result, name, parameters, optional) result name parameters;
#include "api.def"
    }

    // object_on (not in api.def: only the languages with functions as values have it)
    void on(int aObject, std::string const& aEvent, function_ptr aHandler);
    // keep something of the program's language's (e.g. its own object for the object) until the object is destroyed
    void keep_with(int aObject, std::shared_ptr<void> aKept);

    // --- the description of the API (for the languages that call by name: see api.cpp)

    struct parameter
    {
        char type;                      ///< 'b' (bool), 'i' (int), 'd' (double) or 's' (string)
        std::string name;
    };

    struct function_info
    {
        std::string name;               ///< (e.g. "label_set_text")
        std::string className;          ///< (e.g. "label"; empty: the module's)
        std::string method;             ///< (e.g. "set_text")
        char result;                    ///< ('v': none)
        std::vector<parameter> parameters;
        std::size_t optional;
        void (*address)();
        value (*invoke)(void (*aAddress)(), std::vector<value> const& aArguments);
    };

    struct class_info
    {
        std::string name;
        std::string base;
        std::vector<std::string> events;
    };

    std::vector<function_info> const& functions();
    function_info const* find_function(std::string_view const& aName);
    std::vector<class_info> const& classes();
    class_info const* find_class(std::string_view const& aName);
    // the class's function (or, if it has none, its nearest ancestor's)
    function_info const* find_method(std::string_view const& aClass, std::string_view const& aMethod);
    bool has_event(std::string_view const& aClass, std::string_view const& aEvent);
    std::string object_class(int aObject);
    // call a function with a language's values (converted to its parameters': throws error if they cannot be)
    value invoke(function_info const& aFunction, std::vector<value> aArguments);

    // --- errors of functions that are called directly (see NEOS_RUNTIME_PLUGIN_ERROR)

    void set_error(std::string const& aMessage);
    // a string that is valid until the calling thread's next few calls
    text keep(std::string aText);
}
