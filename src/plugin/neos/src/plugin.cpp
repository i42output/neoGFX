// plugin.cpp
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

#include <cstring>
#include <map>

#if !defined(_WIN32)
#include <sys/mman.h>
#endif

#include <neos/runtime/plugin.h>

#include "python.hpp"

// The plugin, as neos sees it (see neos/runtime/plugin.h). Each language reaches the API (api.def) in the way that it can:
// - neoscript imports the plugin's functions (namespace neogfx), which it calls directly, by their C signatures;
// - Python imports the plugin as a module (see python.cpp);
// - JavaScript, Lua, C and Ada, in a program linked with the plugin (neos's option --plugin, or a translation unit that loads it: 
//   bindings/link.neo), find the functions as neogfx_<name>, as they would another translation unit's (see link, below).

namespace neogfx::neos_runtime
{
    void end_program();

    namespace
    {
        neos_rt_host const* sHost = nullptr;

        // --- errors (see NEOS_RUNTIME_PLUGIN_ERROR)

        long sErrorsPending = 0;
        thread_local std::optional<std::string> tError;
        thread_local std::string tReported;

        neos_rt_type type_of(char aCode)
        {
            switch (aCode)
            {
            case 'b': return NEOS_RT_BOOL;
            case 'i': return NEOS_RT_I32;
            case 'd': return NEOS_RT_F64;
            case 's': return NEOS_RT_STRING;
            default: return NEOS_RT_VOID;
            }
        }

        // the function that neos calls directly for a function of the API: an exception is the call's error
        template <auto Function, typename F = decltype(Function)>
        struct direct;
        template <auto Function, typename R, typename... Args>
        struct direct<Function, R(*)(Args...)>
        {
            static R call(Args... aArguments) noexcept
            {
                try
                {
                    return Function(aArguments...);
                }
                catch (std::exception const& e)
                {
                    set_error(e.what());
                }
                catch (...)
                {
                    set_error("an event's handler failed");
                }
                if constexpr (!std::is_void_v<R>)
                    return R{};
            }
        };

        std::vector<neos_rt_function> const& plugin_functions()
        {
            static std::vector<neos_rt_function> const sFunctions = []()
            {
                std::map<std::string, neos_rt_function_pointer> const addresses
                {
#define NEOGFX_NEOS_API(result, name, parameters, optional) { #name, NEOS_RT_FUNCTION(&direct<&api::name>::call) },
#include "api.def"
                };
                std::vector<neos_rt_function> result;
                for (auto const& f : functions())
                {
                    neos_rt_function d{};
                    d.name = f.name.c_str();
                    d.function = addresses.at(f.name);
                    d.result = type_of(f.result);
                    d.parameterCount = static_cast<unsigned>(f.parameters.size());
                    for (std::size_t i = 0u; i < f.parameters.size(); ++i)
                        d.parameters[i] = type_of(f.parameters[i].type);
                    result.push_back(d);
                }
                // (Python's import: see NEOS_PY_CONTEXT_TYPE_NAME)
                result.push_back(neos_rt_function{ "module", NEOS_RT_FUNCTION(&python_module), NEOS_RT_OBJECT, 1u, { NEOS_RT_OBJECT }, 0u });
                return result;
            }();
            return sFunctions;
        }

        // --- the memory that C's and Ada's programs share (see neos_rt_host::shared_memory): their strings are addresses in it. The
        // plugin has a range of it, above theirs, for the strings that it gives them

        constexpr unsigned long long SHARED_ORIGIN = 1ull << 39u;
        constexpr unsigned long long SHARED_SIZE = 1ull << 20u;

        unsigned char* shared_memory()
        {
            static unsigned char* const sBase = []() -> unsigned char*
            {
                if (sHost == nullptr || sHost->version < 18u)
                    return nullptr;
                auto const base = static_cast<unsigned char*>(sHost->shared_memory(SHARED_ORIGIN, SHARED_SIZE));
                if (base == nullptr)
                    return nullptr;
#if defined(_WIN32)
                bool const usable = ::VirtualAlloc(base + SHARED_ORIGIN, SHARED_SIZE, MEM_COMMIT, PAGE_READWRITE) != nullptr;
#else
                bool const usable = ::mprotect(base + SHARED_ORIGIN, SHARED_SIZE, PROT_READ | PROT_WRITE) == 0;
#endif
                return usable ? base : nullptr;
            }();
            if (sBase == nullptr)
                throw error{ "the memory that C and Ada share is not available" };
            return sBase;
        }

        std::string shared_text(std::int64_t aAddress)
        {
            return aAddress != 0 ? std::string{ reinterpret_cast<char const*>(shared_memory() + aAddress) } : std::string{};
        }

        // (valid until many more have been given: the range is used in turn)
        std::int64_t give_shared_text(std::string const& aText)
        {
            static std::mutex sMutex;
            static unsigned long long sNext = 0u;
            auto const text = aText.substr(0u, SHARED_SIZE / 4u);
            auto const base = shared_memory();
            std::lock_guard<std::mutex> lock{ sMutex };
            if (sNext + text.size() + 1u > SHARED_SIZE)
                sNext = 0u;
            auto const address = SHARED_ORIGIN + sNext;
            std::memcpy(base + address, text.c_str(), text.size() + 1u);
            sNext += text.size() + 1u;
            return static_cast<std::int64_t>(address);
        }

        // --- the other languages' functions (linked objects: see neos_rt_link_type)

        neos_rt_type linked_value(value const& aValue, neos_rt_value& aResult)
        {
            switch (aValue.index())
            {
            case 1u: aResult.b = std::get<bool>(aValue) ? 1 : 0; return NEOS_RT_BOOL;
            case 2u: aResult.i64 = std::get<std::int64_t>(aValue); return NEOS_RT_I64;
            case 3u: aResult.f64 = std::get<double>(aValue); return NEOS_RT_F64;
            case 4u: aResult.string = std::get<std::string>(aValue).c_str(); return NEOS_RT_STRING;
            default: return NEOS_RT_VOID;
            }
        }

        void call_linked(neos_rt_object* aFunction, std::vector<value> const& aArguments)
        {
            auto const type = reinterpret_cast<neos_rt_link_type const*>(aFunction->type);
            std::vector<neos_rt_type> types;
            std::vector<neos_rt_value> arguments;
            for (auto const& a : aArguments)
            {
                neos_rt_value v{};
                types.push_back(linked_value(a, v));
                arguments.push_back(v);
            }
            neos_rt_type resultType = NEOS_RT_VOID;
            neos_rt_value result{};
            auto const failure = type->call(aFunction, static_cast<unsigned>(arguments.size()), types.data(), arguments.data(), &resultType, &result);
            if (failure != nullptr)
                throw error{ failure };
            if (resultType == NEOS_RT_OBJECT && result.object != nullptr)
                result.object->type->release(result.object);
        }

        class linked_function : public i_function
        {
        public:
            linked_function(neos_rt_object* aFunction) :
                iFunction{ aFunction }
            {
                iFunction->type->retain(iFunction);
            }
            ~linked_function()
            {
                iFunction->type->release(iFunction);
            }
        public:
            bool call(std::vector<value> const& aArguments) final
            {
                call_linked(iFunction, aArguments);
                return true;
            }
        private:
            neos_rt_object* iFunction;
        };

        // a function of the program's, by its name (see object_on_call)
        class named_function : public i_function
        {
        public:
            named_function(std::string const& aName) :
                iName{ aName }
            {
            }
        public:
            bool call(std::vector<value> const&) final
            {
                neos_rt_type type = NEOS_RT_VOID;
                neos_rt_value v{};
                if (sHost == nullptr || sHost->version < 16u || sHost->link(iName.c_str(), "neogfx", &type, &v) == 0)
                    throw error{ "no translation unit of the program has a function named '" + iName + "' (an event's handler)" };
                if (type != NEOS_RT_OBJECT || v.object == nullptr)
                    throw error{ "'" + iName + "' (an event's handler) is not a function" };
                struct releasing { neos_rt_object* o; ~releasing() { o->type->release(o); } } const release{ v.object };
                // (it is given nothing: what it is told of is the event being handled (see event_value, ...))
                call_linked(v.object, {});
                return true;
            }
        private:
            std::string iName;
        };

        // --- the API's functions, to the other languages: linked objects that are not made or destroyed

        struct linked_api
        {
            neos_rt_object base;
            function_info const* function;  ///< (null: neogfx_on)
            bool sharedText;                ///< (neogfx_c_<name>: a string result is its address in the shared memory)
        };

        char const* call_api(neos_rt_object* aObject, unsigned aCount, neos_rt_type const* aTypes, neos_rt_value const* aArguments,
            neos_rt_type* aResultType, neos_rt_value* aResult)
        {
            auto const& a = *reinterpret_cast<linked_api const*>(aObject);
            thread_local std::string tMessage;
            thread_local std::string tResult;
            try
            {
                std::vector<value> arguments;
                for (unsigned i = 0u; i < aCount; ++i)
                {
                    auto const& v = aArguments[i];
                    switch (aTypes[i])
                    {
                    case NEOS_RT_VOID: arguments.emplace_back(); break;
                    case NEOS_RT_BOOL: arguments.emplace_back(v.b != 0); break;
                    case NEOS_RT_I64:
                        // (C's and Ada's strings are addresses)
                        if (a.function != nullptr && i < a.function->parameters.size() && a.function->parameters[i].type == 's')
                            arguments.emplace_back(shared_text(v.i64));
                        else
                            arguments.emplace_back(static_cast<std::int64_t>(v.i64));
                        break;
                    case NEOS_RT_F64: arguments.emplace_back(v.f64); break;
                    case NEOS_RT_STRING: arguments.emplace_back(std::string{ v.string != nullptr ? v.string : "" }); break;
                    case NEOS_RT_OBJECT:
                        if (v.object == nullptr || reinterpret_cast<neos_rt_link_type const*>(v.object->type)->callable(v.object) == 0)
                            throw error{ "an argument is neither a boolean, a number, a string nor a function" };
                        arguments.emplace_back(function_ptr{ std::make_shared<linked_function>(v.object) });
                        break;
                    default:
                        throw error{ "an argument is too large" };
                    }
                }
                value result;
                if (a.function != nullptr)
                    result = invoke(*a.function, std::move(arguments));
                else
                {
                    if (arguments.size() != 3u || !std::holds_alternative<std::string>(arguments[1]) || !std::holds_alternative<function_ptr>(arguments[2]))
                        throw error{ "neogfx_on takes an object, an event's name and a function" };
                    auto const o = std::get_if<std::int64_t>(&arguments[0]);
                    auto const d = std::get_if<double>(&arguments[0]);
                    on(static_cast<int>(o != nullptr ? *o : d != nullptr ? static_cast<std::int64_t>(*d) : 0), 
                        std::get<std::string>(arguments[1]), std::get<function_ptr>(arguments[2]));
                }
                if (auto const s = std::get_if<std::string>(&result))
                {
                    if (a.sharedText)
                    {
                        *aResultType = NEOS_RT_I64;
                        aResult->i64 = give_shared_text(*s);
                        return nullptr;
                    }
                    tResult = std::move(*s);
                    *aResultType = NEOS_RT_STRING;
                    aResult->string = tResult.c_str();
                    return nullptr;
                }
                *aResultType = linked_value(result, *aResult);
                return nullptr;
            }
            catch (std::exception const& e)
            {
                tMessage = std::string{ "Error: " } + e.what();
            }
            catch (...)
            {
                tMessage = "Error: an event's handler failed";
            }
            return tMessage.c_str();
        }

        neos_rt_link_type const sLinkedApiType
        {
            { "neogfx.function", [](neos_rt_object*) {}, [](neos_rt_object*) {} },
            "neogfx",
            [](neos_rt_object*) { return 1; },
            call_api
        };

        std::map<std::string, linked_api, std::less<>> make_linked_functions()
        {
            std::map<std::string, linked_api, std::less<>> result;
            for (auto const& f : functions())
            {
                result.emplace("neogfx_" + f.name, linked_api{ { &sLinkedApiType.base }, &f, false });
                if (f.result == 's')
                    result.emplace("neogfx_c_" + f.name, linked_api{ { &sLinkedApiType.base }, &f, true });
            }
            result.emplace("neogfx_on", linked_api{ { &sLinkedApiType.base }, nullptr, false });
            return result;
        }

        int link(char const* aName, neos_rt_type* aType, neos_rt_value* aValue)
        {
            if (std::string_view{ aName }.substr(0u, 7u) != "neogfx_")
                return 0;
            static auto sFunctions = make_linked_functions();
            auto const f = sFunctions.find(std::string_view{ aName });
            if (f == sFunctions.end())
                return 0;
            *aType = NEOS_RT_OBJECT;
            aValue->object = &f->second.base;
            return 1;
        }
    }

    void set_error(std::string const& aMessage)
    {
        if (!tError)
            std::atomic_ref<long>{ sErrorsPending }.fetch_add(1);
        tError = aMessage;
    }

    namespace api
    {
        void object_on_call(int self, char const* event, char const* function)
        {
            on(self, event != nullptr ? event : "", std::make_shared<named_function>(function != nullptr ? function : ""));
        }
    }
}

using namespace neogfx::neos_runtime;

NEOS_RUNTIME_PLUGIN_ENTRY
{
    static neos_rt_plugin const sPlugin
    {
        NEOS_RUNTIME_PLUGIN_VERSION,
        "neogfx",
        "neoGFX (windows, widgets, canvases and 3D scenes)",
        static_cast<unsigned>(plugin_functions().size()),
        plugin_functions().data()
    };
    return &sPlugin;
}

NEOS_RUNTIME_PLUGIN_SET_HOST
{
    sHost = aHost;
}

NEOS_RUNTIME_PLUGIN_ERROR
{
    if (!tError)
        return nullptr;
    std::atomic_ref<long>{ sErrorsPending }.fetch_sub(1);
    tReported = "neogfx: " + *tError;
    tError = std::nullopt;
    return tReported.c_str();
}

NEOS_RUNTIME_PLUGIN_ERROR_PENDING
{
    return &sErrorsPending;
}

NEOS_RUNTIME_PLUGIN_END
{
    end_program();
}

NEOS_RUNTIME_PLUGIN_LINK
{
    return link(aName, aType, aValue);
}
