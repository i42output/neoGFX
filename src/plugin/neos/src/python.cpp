// python.cpp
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
#include <deque>
#include <map>
#include <optional>

#include <neos/runtime/python/object.h>

#include "python.hpp"

// The Python module neogfx, made from the API's description (api.def):
// - its classes are the module's (neogfx.window("Title", 640, 480)), and its functions of no class (neogfx.exec()); they are Python 
//   classes (made by type), so a program's classes can derive from them: an __init__ of theirs calls super().__init__ with the base's
//   arguments, and a method on_<event> (e.g. on_clicked) is the event's handler;
// - an object has its class's functions as methods (window.close()), those with no parameters and a result as properties
//   (slider.value), which can be set if there is a set_<name> (label.text = "..."), and its class's events as methods that take a 
//   handler (button.clicked(f); f is returned, so they can be used as decorators);
// - parameters can be given by name, and an object is given itself, not its handle.

namespace neogfx::neos_runtime
{
    namespace
    {
        // (the functions of a program are called on its thread, with the context that the module was imported with)
        neos_py_context* ctx = nullptr;

        struct python_class;

        struct python_class
        {
            class_info const* info = nullptr;
            neos_py_object* typeObject = nullptr;   ///< (the Python class)
        };

        // (its class: made, with those that it derives from, when it is first used; null: an exception was raised)
        neos_py_object* class_object(std::string_view const& aName);

        // the program's Python objects for neoGFX's (by their handles), each kept until its neoGFX object is destroyed (see instance)
        std::recursive_mutex instances_mutex;
        std::map<int, neos_py_object*> instances;
        std::map<neos_py_object*, int> handles;

        // (an object's attribute that has its handle (what remains once it is destroyed))
        char const* const HandleAttribute = "_neogfx_handle";

        struct instance
        {
            neos_py_object* object;
            int handle;
            instance(neos_py_object* aObject, int aHandle) :
                object{ aObject }, handle{ aHandle }
            {
                ctx->retain(object);
                std::lock_guard<std::recursive_mutex> lock{ instances_mutex };
                instances[handle] = object;
                handles[object] = handle;
            }
            ~instance()
            {
                {
                    std::lock_guard<std::recursive_mutex> lock{ instances_mutex };
                    instances.erase(handle);
                    handles.erase(object);
                }
                ctx->release(object);
            }
        };

        // (no attribute: false, with no exception raised; aFailed: another exception was)
        bool attribute(neos_py_object* aObject, char const* aName, neos_py_object*& aResult, bool& aFailed)
        {
            aFailed = false;
            aResult = ctx->getattr(ctx, aObject, aName);
            if (aResult != nullptr)
                return true;
            auto const e = ctx->exception(ctx);
            if (e != nullptr && std::string_view{ e }.starts_with("AttributeError"))
                ctx->clear(ctx);
            else
                aFailed = true;
            return false;
        }

        // the handle of an object of the module's classes; none: it is not one (or its __init__ has not yet called theirs)
        std::optional<int> handle_of(neos_py_object* aObject)
        {
            {
                std::lock_guard<std::recursive_mutex> lock{ instances_mutex };
                if (auto const h = handles.find(aObject); h != handles.end())
                    return h->second;
            }
            if (ctx->kind(ctx, aObject) != NEOS_PY_OTHER)
                return {};
            neos_py_object* handle = nullptr;
            bool failed = false;
            if (!attribute(aObject, HandleAttribute, handle, failed))
            {
                if (failed)
                    ctx->clear(ctx);
                return {};
            }
            long long result = 0;
            bool const is = ctx->kind(ctx, handle) == NEOS_PY_INT && ctx->as_int(ctx, handle, &result) == 0;
            ctx->release(handle);
            return is ? std::optional<int>{ static_cast<int>(result) } : std::nullopt;
        }

        neos_py_object* fail(char const* aType, std::string const& aMessage)
        {
            ctx->raise(ctx, aType, aMessage.c_str());
            return nullptr;
        }

        neos_py_object* to_python(value const& aValue)
        {
            switch (aValue.index())
            {
            case 1u: return ctx->from_bool(ctx, std::get<bool>(aValue) ? 1 : 0);
            case 2u: return ctx->from_int(ctx, std::get<std::int64_t>(aValue));
            case 3u: return ctx->from_float(ctx, std::get<double>(aValue));
            case 4u: return ctx->from_str(ctx, std::get<std::string>(aValue).data(), std::get<std::string>(aValue).size());
            default: return ctx->none(ctx);
            }
        }

        // a Python function (or other callable)
        class python_function : public i_function
        {
        public:
            python_function(neos_py_object* aFunction) :
                iFunction{ aFunction }
            {
                ctx->retain(iFunction);
            }
            ~python_function()
            {
                ctx->release(iFunction);
            }
        public:
            bool call(std::vector<value> const& aArguments) final
            {
                auto const arguments = ctx->tuple_new(ctx, aArguments.size());
                for (std::size_t i = 0u; i < aArguments.size(); ++i)
                    ctx->tuple_set(ctx, arguments, i, to_python(aArguments[i]));
                auto const result = ctx->call(ctx, iFunction, arguments, nullptr);
                ctx->release(arguments);
                if (result == nullptr)
                    return false;
                ctx->release(result);
                return true;
            }
        private:
            neos_py_object* iFunction;
        };

        // (false: an exception was raised)
        bool from_python(neos_py_object* aObject, value& aResult)
        {
            switch (ctx->kind(ctx, aObject))
            {
            case NEOS_PY_NONE:
                aResult = value{};
                return true;
            case NEOS_PY_BOOL:
            case NEOS_PY_INT:
                {
                    long long i = 0;
                    if (ctx->as_int(ctx, aObject, &i) != 0)
                        return false;
                    aResult = ctx->kind(ctx, aObject) == NEOS_PY_BOOL ? value{ i != 0 } : value{ static_cast<std::int64_t>(i) };
                    return true;
                }
            case NEOS_PY_FLOAT:
                {
                    double d = 0.0;
                    if (ctx->as_float(ctx, aObject, &d) != 0)
                        return false;
                    aResult = d;
                    return true;
                }
            case NEOS_PY_STR:
                {
                    std::size_t size = 0u;
                    auto const s = ctx->as_str(ctx, aObject, &size);
                    if (s == nullptr)
                        return false;
                    aResult = std::string{ s, size };
                    return true;
                }
            default:
                break;
            }
            if (auto const handle = handle_of(aObject))
            {
                aResult = static_cast<std::int64_t>(*handle);
                return true;
            }
            // (an object that is a number: e.g. one of NumPy's)
            auto const type = reinterpret_cast<neos_py_type const*>(aObject->type);
            if (type->magic == NEOS_PY_TYPE_MAGIC && type->to_float != nullptr)
            {
                double d = 0.0;
                if (ctx->as_float(ctx, aObject, &d) != 0)
                    return false;
                aResult = d;
                return true;
            }
            fail("TypeError", std::string{ "neogfx: a '" } + ctx->type_name(ctx, aObject) + "' object cannot be given to neoGFX");
            return false;
        }

        bool callable(neos_py_object* aObject)
        {
            // (the runtime's own functions and methods have no call of their type's: it calls them itself)
            auto const type = reinterpret_cast<neos_py_type const*>(aObject->type);
            return type->magic == NEOS_PY_TYPE_MAGIC && (type->call != nullptr || ctx->kind(ctx, aObject) == NEOS_PY_FUNCTION);
        }

        // aObject is the Python object of aHandle's (a new object of neoGFX's): false if an exception was raised
        bool adopt(neos_py_object* aObject, int aHandle)
        {
            auto const handle = ctx->from_int(ctx, aHandle);
            auto const set = ctx->setattr(ctx, aObject, HandleAttribute, handle);
            ctx->release(handle);
            if (set != 0)
                return false;
            keep_with(aHandle, std::make_shared<instance>(aObject, aHandle));
            // (a class of the program's: its methods that are named after events)
            auto const className = object_class(aHandle);
            auto const type = ctx->getattr(ctx, aObject, "__class__");
            if (type == nullptr)
                return false;
            ctx->release(type);
            if (type == class_object(className))
                return true;
            for (auto c = find_class(className); c != nullptr; c = find_class(c->base))
                for (auto const& e : c->events)
                {
                    neos_py_object* handler = nullptr;
                    bool failed = false;
                    if (attribute(aObject, ("on_" + e).c_str(), handler, failed))
                    {
                        if (callable(handler))
                            on(aHandle, e, std::make_shared<python_function>(handler));
                        ctx->release(handler);
                    }
                    else if (failed)
                        return false;
                }
            return true;
        }

        // the Python object of aHandle's
        neos_py_object* object_of(int aHandle)
        {
            {
                std::lock_guard<std::recursive_mutex> lock{ instances_mutex };
                if (auto const i = instances.find(aHandle); i != instances.end())
                {
                    ctx->retain(i->second);
                    return i->second;
                }
            }
            auto const className = object_class(aHandle);
            if (className.empty())
                return ctx->none(ctx);
            // (another language's of the program's: made without __init__)
            auto const type = class_object(className);
            auto const make = type != nullptr ? ctx->getattr(ctx, type, "__new__") : nullptr;
            if (make == nullptr)
                return nullptr;
            auto const arguments = ctx->tuple_new(ctx, 1u);
            ctx->retain(type);
            ctx->tuple_set(ctx, arguments, 0u, type);
            auto const result = ctx->call(ctx, make, arguments, nullptr);
            ctx->release(arguments);
            ctx->release(make);
            if (result != nullptr && !adopt(result, aHandle))
            {
                ctx->release(result);
                return nullptr;
            }
            return result;
        }

        // call aBody, its C++ exceptions raised as Python's
        template <typename F>
        neos_py_object* guarded(F&& aBody)
        {
            try
            {
                return aBody();
            }
            catch (error const& e)
            {
                return fail("RuntimeError", std::string{ "neogfx: " } + e.what());
            }
            catch (std::exception const& e)
            {
                return fail("RuntimeError", std::string{ "neogfx: " } + e.what());
            }
            catch (...)
            {
                // (an event's handler raised an exception: it is still raised)
                return ctx->failed(ctx) != 0 ? nullptr : fail("RuntimeError", "neogfx: an event's handler failed");
            }
        }

        // call a function of the API's: aSelf (its first argument: a method's object) or none, then Python's arguments (aFirst: from which);
        // aInstance: the Python object of the neoGFX object that the function makes
        neos_py_object* call(function_info const& aFunction, std::optional<int> const& aSelf, neos_py_object* aArguments, neos_py_object* aKeywords,
            std::size_t aFirst = 0u, neos_py_object* aInstance = nullptr)
        {
            return guarded([&]() -> neos_py_object*
            {
                std::vector<value> arguments;
                if (aSelf)
                    arguments.emplace_back(static_cast<std::int64_t>(*aSelf));
                auto const count = aArguments != nullptr ? ctx->sequence_size(ctx, aArguments) - aFirst : 0u;
                for (std::size_t i = 0u; i < count; ++i)
                {
                    value v;
                    if (!from_python(ctx->sequence_item(ctx, aArguments, aFirst + i), v))
                        return nullptr;
                    arguments.push_back(std::move(v));
                }
                auto const& parameters = aFunction.parameters;
                auto const least = parameters.size() - aFunction.optional;
                auto const self = aSelf ? 1u : 0u;
                auto const wrong_count = [&](std::string const& aWhat)
                {
                    return fail("TypeError", aFunction.method + "() " + aWhat);
                };
                if (arguments.size() > parameters.size())
                    return wrong_count("takes " + std::to_string(parameters.size() - self) + " arguments but " + std::to_string(count) + " were given");
                std::vector<bool> given(arguments.size(), true);
                auto const keywords = aKeywords != nullptr ? ctx->dict_size(ctx, aKeywords) : 0u;
                for (std::size_t i = 0u; i < keywords; ++i)
                {
                    neos_py_object* key = nullptr;
                    neos_py_object* item = nullptr;
                    ctx->dict_item(ctx, aKeywords, i, &key, &item);
                    std::size_t size = 0u;
                    auto const s = ctx->as_str(ctx, key, &size);
                    std::string const name{ s != nullptr ? s : "", size };
                    std::size_t p = self;
                    while (p < parameters.size() && parameters[p].name != name)
                        ++p;
                    if (p == parameters.size())
                        return wrong_count("got an unexpected keyword argument '" + name + "'");
                    if (p < given.size() && given[p])
                        return wrong_count("got multiple values for argument '" + name + "'");
                    if (p >= given.size())
                    {
                        given.resize(p + 1u, false);
                        arguments.resize(p + 1u);
                    }
                    if (!from_python(item, arguments[p]))
                        return nullptr;
                    given[p] = true;
                }
                // (those not given: missing, or (before one given by name) as if left out)
                for (std::size_t p = self; p < std::max(least, given.size()); ++p)
                    if (p >= given.size() || !given[p])
                    {
                        if (p < least)
                            return wrong_count("missing required argument: '" + parameters[p].name + "'");
                        switch (parameters[p].type)
                        {
                        case 'b': arguments[p] = false; break;
                        case 'i': arguments[p] = std::int64_t{ 0 }; break;
                        case 'd': arguments[p] = 0.0; break;
                        default: arguments[p] = std::string{}; break;
                        }
                    }
                auto const result = invoke(aFunction, std::move(arguments));
                if (aInstance != nullptr)
                    return adopt(aInstance, static_cast<int>(std::get<std::int64_t>(result))) ? ctx->none(ctx) : nullptr;
                if (aFunction.name == "event_object")
                    return object_of(static_cast<int>(std::get<std::int64_t>(result)));
                return to_python(result);
            });
        }

        neos_py_object* function_entry(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object* aKeywords)
        {
            return call(*static_cast<function_info const*>(aData), {}, aArguments, aKeywords);
        }

        // --- the classes' methods (their first argument is their object)

        // the object's handle: none, and an exception raised, if it has none
        std::optional<int> self_of(neos_py_object* aArguments, std::string const& aMethod)
        {
            if (aArguments == nullptr || ctx->sequence_size(ctx, aArguments) == 0u)
            {
                fail("TypeError", aMethod + "() needs an object");
                return {};
            }
            auto const self = ctx->sequence_item(ctx, aArguments, 0u);
            auto const handle = handle_of(self);
            if (!handle)
                fail("RuntimeError", std::string{ "neogfx: " } + ctx->type_name(ctx, self) + "'s __init__ has not called super().__init__()");
            return handle;
        }

        neos_py_object* method_entry(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object* aKeywords)
        {
            auto const& f = *static_cast<function_info const*>(aData);
            auto const self = self_of(aArguments, f.method);
            return self ? call(f, self, aArguments, aKeywords, 1u) : nullptr;
        }

        // object.<event>(handler)
        neos_py_object* event_entry(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object*)
        {
            return guarded([&]() -> neos_py_object*
            {
                auto const& name = *static_cast<std::string const*>(aData);
                auto const self = self_of(aArguments, name);
                if (!self)
                    return nullptr;
                if (ctx->sequence_size(ctx, aArguments) != 2u)
                    return fail("TypeError", name + "() takes 1 argument: the event's handler");
                auto const handler = ctx->sequence_item(ctx, aArguments, 1u);
                if (!callable(handler))
                    return fail("TypeError", name + "(): the event's handler is not callable");
                on(*self, name, std::make_shared<python_function>(handler));
                ctx->retain(handler);
                return handler;
            });
        }

        // __init__: makes the neoGFX object
        neos_py_object* init_entry(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object* aKeywords)
        {
            auto const& c = *static_cast<class_info const*>(aData);
            if (aArguments == nullptr || ctx->sequence_size(ctx, aArguments) == 0u)
                return fail("TypeError", "__init__() needs an object");
            auto const f = find_function(c.name + "_new");
            if (f == nullptr)
                return fail("TypeError", "cannot make a '" + c.name + "' (it is what others are kinds of" + 
                    (c.name == "widget" ? ": for a widget that draws itself, derive from canvas)" : ")"));
            auto const self = ctx->sequence_item(ctx, aArguments, 0u);
            if (handle_of(self))
                return fail("RuntimeError", std::string{ "neogfx: the " } + ctx->type_name(ctx, self) + " has been made already");
            return call(*f, {}, aArguments, aKeywords, 1u, self);
        }

        neos_py_object* repr_entry(neos_py_context*, void*, neos_py_object* aArguments, neos_py_object*)
        {
            auto const self = ctx->sequence_item(ctx, aArguments, 0u);
            auto const handle = handle_of(self);
            auto const text = std::string{ "<" } + ctx->type_name(ctx, self) + " object" + (handle ? " " + std::to_string(*handle) : "") + ">";
            return ctx->from_str(ctx, text.data(), text.size());
        }

        // --- the classes' properties (descriptors: each is the only object of a class of its own, whose functions' data is the property)

        struct property
        {
            std::string name;
            std::string className;
            function_info const* get;           ///< (null: the handle, or it can only be set)
            function_info const* set;           ///< (null: it cannot be)
        };

        neos_py_object* property_get(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object*)
        {
            // (descriptor, object or None (of the class: the descriptor), class)
            auto const& p = *static_cast<property const*>(aData);
            auto const object = ctx->sequence_item(ctx, aArguments, 1u);
            if (ctx->kind(ctx, object) == NEOS_PY_NONE)
            {
                auto const self = ctx->sequence_item(ctx, aArguments, 0u);
                ctx->retain(self);
                return self;
            }
            auto const handle = handle_of(object);
            if (!handle)
                return fail("RuntimeError", std::string{ "neogfx: " } + ctx->type_name(ctx, object) + "'s __init__ has not called super().__init__()");
            if (p.get == nullptr)
                return p.set == nullptr ? ctx->from_int(ctx, *handle) : fail("AttributeError", "'" + p.className + "' object attribute '" + p.name + "' can only be set");
            return call(*p.get, handle, nullptr, nullptr);
        }

        neos_py_object* property_set(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object*)
        {
            // (descriptor, object, value)
            auto const& p = *static_cast<property const*>(aData);
            auto const object = ctx->sequence_item(ctx, aArguments, 1u);
            if (p.set == nullptr)
                return fail("AttributeError", "'" + p.className + "' object attribute '" + p.name + "' cannot be set");
            auto const handle = handle_of(object);
            if (!handle)
                return fail("RuntimeError", std::string{ "neogfx: " } + ctx->type_name(ctx, object) + "'s __init__ has not called super().__init__()");
            return call(*p.set, handle, aArguments, nullptr, 2u);
        }

        // --- the classes

        // (steals aValue; false: an exception was raised)
        bool add(neos_py_object* aNamespace, char const* aName, neos_py_object* aValue)
        {
            if (aValue == nullptr)
                return false;
            auto const name = ctx->from_str(ctx, aName, std::strlen(aName));
            auto const result = ctx->dict_set(ctx, aNamespace, name, aValue);
            ctx->release(name);
            ctx->release(aValue);
            return result == 0;
        }

        // type(aName, (aBase,), aNamespace) (steals aNamespace; aBase null: object)
        neos_py_object* make_class(std::string const& aName, neos_py_object* aBase, neos_py_object* aNamespace)
        {
            // (type: the class of None's class; it has no other name here)
            auto const none = ctx->none(ctx);
            auto const noneType = ctx->getattr(ctx, none, "__class__");
            auto const type = noneType != nullptr ? ctx->getattr(ctx, noneType, "__class__") : nullptr;
            neos_py_object* result = nullptr;
            if (type != nullptr)
            {
                auto const bases = ctx->tuple_new(ctx, aBase != nullptr ? 1u : 0u);
                if (aBase != nullptr)
                {
                    ctx->retain(aBase);
                    ctx->tuple_set(ctx, bases, 0u, aBase);
                }
                auto const arguments = ctx->tuple_new(ctx, 3u);
                ctx->tuple_set(ctx, arguments, 0u, ctx->from_str(ctx, aName.data(), aName.size()));
                ctx->tuple_set(ctx, arguments, 1u, bases);
                ctx->retain(aNamespace);
                ctx->tuple_set(ctx, arguments, 2u, aNamespace);
                result = ctx->call(ctx, type, arguments, nullptr);
                ctx->release(arguments);
                ctx->release(type);
            }
            if (noneType != nullptr)
                ctx->release(noneType);
            ctx->release(none);
            ctx->release(aNamespace);
            return result;
        }

        neos_py_object* make_property(property const& aProperty)
        {
            static std::deque<property> sProperties;
            auto& p = sProperties.emplace_back(aProperty);
            auto const names = ctx->dict_new(ctx);
            if (!add(names, "__module__", ctx->from_str(ctx, "neogfx", 6u)) ||
                !add(names, "__get__", ctx->function_new(ctx, "__get__", property_get, &p)) ||
                !add(names, "__set__", ctx->function_new(ctx, "__set__", property_set, &p)))
            {
                ctx->release(names);
                return nullptr;
            }
            auto const type = make_class("property", nullptr, names);
            if (type == nullptr)
                return nullptr;
            auto const arguments = ctx->tuple_new(ctx, 0u);
            auto const result = ctx->call(ctx, type, arguments, nullptr);
            ctx->release(arguments);
            ctx->release(type);
            return result;
        }

        bool is_property(function_info const& aFunction)
        {
            return aFunction.parameters.size() == 1u && aFunction.result != 'v' && aFunction.method != "run";
        }

        neos_py_object* class_object(std::string_view const& aName)
        {
            static std::map<std::string, python_class, std::less<>> sClasses;
            std::lock_guard<std::recursive_mutex> lock{ instances_mutex };
            auto const info = find_class(aName);
            if (info == nullptr)
                return fail("AttributeError", "module 'neogfx' has no class '" + std::string{ aName } + "'");
            auto& c = sClasses[info->name];
            if (c.typeObject != nullptr)
                return c.typeObject;
            c.info = info;
            neos_py_object* base = nullptr;
            if (find_class(info->base) != nullptr)
            {
                base = class_object(info->base);
                if (base == nullptr)
                    return nullptr;
            }
            auto const names = ctx->dict_new(ctx);
            bool ok = add(names, "__module__", ctx->from_str(ctx, "neogfx", 6u)) && 
                add(names, "__init__", ctx->function_new(ctx, "__init__", init_entry, const_cast<class_info*>(info)));
            if (base == nullptr)
                ok = ok && add(names, "__repr__", ctx->function_new(ctx, "__repr__", repr_entry, nullptr)) && 
                    add(names, "handle", make_property({ "handle", info->name, nullptr, nullptr }));
            for (auto const& f : functions())
            {
                if (!ok)
                    break;
                if (f.className != info->name || f.method == "new")
                    continue;
                if (is_property(f))
                {
                    auto const set = find_function(info->name + "_set_" + f.method);
                    ok = add(names, f.method.c_str(), make_property({ f.method, info->name, &f, set != nullptr && set->parameters.size() == 2u ? set : nullptr }));
                    continue;
                }
                ok = add(names, f.method.c_str(), ctx->function_new(ctx, f.method.c_str(), method_entry, const_cast<function_info*>(&f)));
                // (set_<name> with no <name>: a property that can only be set)
                if (ok && f.method.starts_with("set_") && f.parameters.size() == 2u && find_function(info->name + "_" + f.method.substr(4u)) == nullptr)
                    ok = add(names, f.method.c_str() + 4, make_property({ f.method.substr(4u), info->name, nullptr, &f }));
            }
            for (auto const& e : info->events)
                ok = ok && add(names, e.c_str(), ctx->function_new(ctx, e.c_str(), event_entry, const_cast<std::string*>(&e)));
            if (!ok)
            {
                ctx->release(names);
                return nullptr;
            }
            c.typeObject = make_class(info->name, base, names);
            return c.typeObject;
        }

        // --- the module

        neos_py_object* module_repr(neos_py_context*, neos_py_object*)
        {
            std::string_view const text = "<module 'neogfx' (neos.runtime.neogfx)>";
            return ctx->from_str(ctx, text.data(), text.size());
        }

        neos_py_object* module_getattr(neos_py_context*, neos_py_object*, char const* aName)
        {
            std::string_view const name{ aName };
            if (name == "__name__")
                return ctx->from_str(ctx, "neogfx", 6u);
            if (name == "__version__")
                return to_python(std::string{ api::version() });
            if (find_class(name) != nullptr)
            {
                auto const type = class_object(name);
                if (type != nullptr)
                    ctx->retain(type);
                return type;
            }
            if (auto const f = find_function(name); f != nullptr && f->className.empty())
                return ctx->function_new(ctx, f->name.c_str(), function_entry, const_cast<function_info*>(f));
            return fail("AttributeError", "module 'neogfx' has no attribute '" + std::string{ name } + "'");
        }

        neos_py_type make_module_type()
        {
            neos_py_type type{};
            type.base = neos_rt_object_type{ "neogfx.module", [](neos_rt_object*) {}, [](neos_rt_object*) {} };
            type.magic = NEOS_PY_TYPE_MAGIC;
            type.name = "module";
            type.repr = module_repr;
            type.getattr = module_getattr;
            return type;
        }
    }

    neos_rt_object* python_module(neos_rt_object* aContext)
    {
        static neos_py_type const sType = make_module_type();
        static neos_rt_object sModule{ &sType.base };
        ctx = reinterpret_cast<neos_py_context_object*>(aContext)->context;
        return &sModule;
    }
}
