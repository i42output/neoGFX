// describe.cpp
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

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>
#include <utility>

// The description of the API, made from api.def: each function's name and signature, and how to call it with a language's values

namespace neogfx::neos_runtime
{
    namespace
    {
        template <typename T> constexpr char code_of();
        template <> constexpr char code_of<void>() { return 'v'; }
        template <> constexpr char code_of<bool>() { return 'b'; }
        template <> constexpr char code_of<int>() { return 'i'; }
        template <> constexpr char code_of<double>() { return 'd'; }
        template <> constexpr char code_of<text>() { return 's'; }

        [[noreturn]] void wrong_type(char const* aExpected, value const& aValue)
        {
            static char const* const sKinds[] = { "no value", "a boolean", "an integer", "a float", "a string", "a function" };
            throw error{ std::string{ "expected " } + aExpected + ", not " + sKinds[aValue.index()] };
        }

        template <typename T>
        T convert(value const& aValue)
        {
            if constexpr (std::is_same_v<T, bool>)
            {
                if (auto const b = std::get_if<bool>(&aValue))
                    return *b;
                if (auto const i = std::get_if<std::int64_t>(&aValue))
                    return *i != 0;
                wrong_type("a boolean", aValue);
            }
            else if constexpr (std::is_same_v<T, int>)
            {
                std::int64_t result = 0;
                if (auto const b = std::get_if<bool>(&aValue))
                    result = *b ? 1 : 0;
                else if (auto const i = std::get_if<std::int64_t>(&aValue))
                    result = *i;
                else if (auto const d = std::get_if<double>(&aValue); d != nullptr && std::trunc(*d) == *d && std::abs(*d) < 2147483648.0)
                    result = static_cast<std::int64_t>(*d);
                else
                    wrong_type("an integer", aValue);
                if (result < std::numeric_limits<int>::min() || result > std::numeric_limits<int>::max())
                    throw error{ "the integer " + std::to_string(result) + " is too large" };
                return static_cast<int>(result);
            }
            else if constexpr (std::is_same_v<T, double>)
            {
                if (auto const d = std::get_if<double>(&aValue))
                    return *d;
                if (auto const i = std::get_if<std::int64_t>(&aValue))
                    return static_cast<double>(*i);
                if (auto const b = std::get_if<bool>(&aValue))
                    return *b ? 1.0 : 0.0;
                wrong_type("a number", aValue);
            }
            else
            {
                if (auto const s = std::get_if<std::string>(&aValue))
                    return s->c_str();
                wrong_type("a string", aValue);
            }
        }

        template <typename F> struct signature;
        template <typename R, typename... Args>
        struct signature<R(*)(Args...)>
        {
            static constexpr char result = code_of<R>();
            static std::string parameters()
            {
                return std::string{ code_of<Args>()... };
            }
            // called with a language's values
            static value invoke(void (*aAddress)(), std::vector<value> const& aArguments)
            {
                return [&]<std::size_t... I>(std::index_sequence<I...>) -> value
                {
                    auto const f = reinterpret_cast<R(*)(Args...)>(aAddress);
                    if constexpr (std::is_void_v<R>)
                    {
                        f(convert<Args>(aArguments[I])...);
                        return {};
                    }
                    else if constexpr (std::is_same_v<R, int>)
                        return static_cast<std::int64_t>(f(convert<Args>(aArguments[I])...));
                    else if constexpr (std::is_same_v<R, text>)
                    {
                        auto const t = f(convert<Args>(aArguments[I])...);
                        return std::string{ t != nullptr ? t : "" };
                    }
                    else
                        return f(convert<Args>(aArguments[I])...);
                }(std::index_sequence_for<Args...>{});
            }
        };

        // (a function's parameters' names, from its parameters as api.def has them: e.g. "(int self, char const* text)")
        std::vector<std::string> parameter_names(std::string_view aParameters)
        {
            std::vector<std::string> result;
            aParameters.remove_prefix(1u);
            aParameters.remove_suffix(1u);
            while (!aParameters.empty())
            {
                auto const comma = aParameters.find(',');
                auto const p = aParameters.substr(0u, comma);
                result.emplace_back(p.substr(p.find_last_of(" *") + 1u));
                aParameters = comma == std::string_view::npos ? std::string_view{} : aParameters.substr(comma + 1u);
            }
            return result;
        }

        template <typename F>
        function_info describe(char const* aName, F aFunction, char const* aParameters, std::size_t aOptional)
        {
            function_info result;
            result.name = aName;
            result.method = aName;
            for (auto const& c : classes())
                if (result.name.starts_with(c.name + "_") && c.name.size() > result.className.size())
                {
                    result.className = c.name;
                    result.method = result.name.substr(c.name.size() + 1u);
                }
            result.result = signature<F>::result;
            auto const types = signature<F>::parameters();
            auto const names = parameter_names(aParameters);
            for (std::size_t i = 0u; i < types.size(); ++i)
                result.parameters.push_back(parameter{ types[i], names.at(i) });
            result.optional = aOptional;
            result.address = reinterpret_cast<void(*)()>(aFunction);
            result.invoke = &signature<F>::invoke;
            return result;
        }
    }

    std::vector<class_info> const& classes()
    {
        static std::vector<class_info> const sClasses = []()
        {
            std::vector<class_info> result
            {
#define NEOGFX_NEOS_CLASS(name, base) { #name, #base, {} },
#include "api.def"
            };
            std::pair<char const*, char const*> const events[] =
            {
#define NEOGFX_NEOS_EVENT(class, name, parameters) { #class, #name },
#include "api.def"
            };
            for (auto const& e : events)
                for (auto& c : result)
                    if (c.name == e.first)
                        c.events.push_back(e.second);
            return result;
        }();
        return sClasses;
    }

    class_info const* find_class(std::string_view const& aName)
    {
        for (auto const& c : classes())
            if (c.name == aName)
                return &c;
        return nullptr;
    }

    std::vector<function_info> const& functions()
    {
        static std::vector<function_info> const sFunctions
        {
#define NEOGFX_NEOS_API(result, name, parameters, optional) describe(#name, &api::name, #parameters, optional),
#include "api.def"
        };
        return sFunctions;
    }

    function_info const* find_function(std::string_view const& aName)
    {
        static std::map<std::string, function_info const*, std::less<>> const sFunctions = []()
        {
            std::map<std::string, function_info const*, std::less<>> result;
            for (auto const& f : functions())
                result[f.name] = &f;
            return result;
        }();
        auto const f = sFunctions.find(aName);
        return f != sFunctions.end() ? f->second : nullptr;
    }

    function_info const* find_method(std::string_view const& aClass, std::string_view const& aMethod)
    {
        for (auto c = find_class(aClass); c != nullptr; c = find_class(c->base))
            if (auto const f = find_function(c->name + "_" + std::string{ aMethod }); f != nullptr && f->className == c->name)
                return f;
        return nullptr;
    }

    bool has_event(std::string_view const& aClass, std::string_view const& aEvent)
    {
        for (auto c = find_class(aClass); c != nullptr; c = find_class(c->base))
            if (std::find(c->events.begin(), c->events.end(), aEvent) != c->events.end())
                return true;
        return false;
    }

    value invoke(function_info const& aFunction, std::vector<value> aArguments)
    {
        auto const most = aFunction.parameters.size();
        auto const least = most - aFunction.optional;
        if (aArguments.size() < least || aArguments.size() > most)
            throw error{ aFunction.name + " takes " + (least == most ? "" : least < aArguments.size() ? "at most " : "at least ") + 
                std::to_string(aArguments.size() < least ? least : most) + " argument" + 
                ((aArguments.size() < least ? least : most) == 1u ? "" : "s") + " (" + std::to_string(aArguments.size()) + " given)" };
        while (aArguments.size() < most)
            switch (aFunction.parameters[aArguments.size()].type)
            {
            case 'b': aArguments.emplace_back(false); break;
            case 'i': aArguments.emplace_back(std::int64_t{ 0 }); break;
            case 'd': aArguments.emplace_back(0.0); break;
            default: aArguments.emplace_back(std::string{}); break;
            }
        return aFunction.invoke(aFunction.address, aArguments);
    }
}
