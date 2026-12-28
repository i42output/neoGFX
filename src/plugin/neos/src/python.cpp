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

#include <map>

#include <neos/runtime/python/object.h>

#include "python.hpp"

// The Python module neogfx, made from the API's description (api.def):
// - its classes are the module's (neogfx.window("Title", 640, 480)), and its functions of no class (neogfx.exec());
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

        struct python_object
        {
            neos_rt_object base;
            std::atomic<std::uint32_t> references;
            python_class const* type;
            int handle;
        };

        struct python_class
        {
            neos_py_type type;                  ///< (first: an object's type is its class's)
            class_info const* info;
            std::string qualifiedName;
            neos_py_object* typeObject;         ///< (what the module has: callable)
        };

        std::map<std::string, python_class, std::less<>>& python_classes();

        python_object* as_object(neos_py_object* aObject)
        {
            for (auto const& c : python_classes())
                if (aObject->type == &c.second.type.base)
                    return reinterpret_cast<python_object*>(aObject);
            return nullptr;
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
            if (auto const o = as_object(aObject))
            {
                aResult = static_cast<std::int64_t>(o->handle);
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

        neos_py_object* new_object(std::string_view const& aClass, int aHandle)
        {
            auto const c = python_classes().find(aClass);
            if (c == python_classes().end())
                return ctx->none(ctx);
            return &(new python_object{ { &c->second.type.base }, 1u, &c->second, aHandle })->base;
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

        // call a function of the API's: aSelf (its first argument: a method's object) or none, then Python's arguments
        neos_py_object* call(function_info const& aFunction, std::optional<int> const& aSelf, neos_py_object* aArguments, neos_py_object* aKeywords)
        {
            return guarded([&]() -> neos_py_object*
            {
                std::vector<value> arguments;
                if (aSelf)
                    arguments.emplace_back(static_cast<std::int64_t>(*aSelf));
                auto const count = aArguments != nullptr ? ctx->sequence_size(ctx, aArguments) : 0u;
                for (std::size_t i = 0u; i < count; ++i)
                {
                    value v;
                    if (!from_python(ctx->sequence_item(ctx, aArguments, i), v))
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
                if (aFunction.method == "new" || aFunction.name == "event_object")
                {
                    auto const handle = static_cast<int>(std::get<std::int64_t>(result));
                    return new_object(aFunction.method == "new" ? aFunction.className : object_class(handle), handle);
                }
                return to_python(result);
            });
        }

        neos_py_object* function_entry(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object* aKeywords)
        {
            return call(*static_cast<function_info const*>(aData), {}, aArguments, aKeywords);
        }

        // (a bound method's first argument is its object)
        neos_py_object* method_entry(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object* aKeywords)
        {
            return call(*static_cast<function_info const*>(aData), {}, aArguments, aKeywords);
        }

        // object.<event>(handler)
        neos_py_object* event_entry(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object*)
        {
            return guarded([&]() -> neos_py_object*
            {
                auto const& name = *static_cast<std::string const*>(aData);
                if (ctx->sequence_size(ctx, aArguments) != 2u)
                    return fail("TypeError", name + "() takes 1 argument: the event's handler");
                auto const self = as_object(ctx->sequence_item(ctx, aArguments, 0u));
                auto const handler = ctx->sequence_item(ctx, aArguments, 1u);
                auto const type = reinterpret_cast<neos_py_type const*>(handler->type);
                // (the runtime's own functions and methods have no call of their type's: it calls them itself)
                bool const callable = type->magic == NEOS_PY_TYPE_MAGIC && 
                    (type->call != nullptr || ctx->kind(ctx, handler) == NEOS_PY_FUNCTION);
                if (self == nullptr || !callable)
                    return fail("TypeError", name + "(): the event's handler is not callable");
                on(self->handle, name, std::make_shared<python_function>(handler));
                ctx->retain(handler);
                return handler;
            });
        }

        // --- the objects

        void retain(neos_rt_object* aObject)
        {
            reinterpret_cast<python_object*>(aObject)->references.fetch_add(1u, std::memory_order_relaxed);
        }

        void release(neos_rt_object* aObject)
        {
            // (neoGFX's object stays: it is destroyed with what it is in, or by destroy())
            auto const o = reinterpret_cast<python_object*>(aObject);
            if (o->references.fetch_sub(1u, std::memory_order_acq_rel) == 1u)
                delete o;
        }

        neos_py_object* object_repr(neos_py_context*, neos_py_object* aSelf)
        {
            auto const& o = *reinterpret_cast<python_object*>(aSelf);
            auto const text = "<" + o.type->qualifiedName + " object " + std::to_string(o.handle) + ">";
            return ctx->from_str(ctx, text.data(), text.size());
        }

        bool is_property(function_info const& aFunction)
        {
            return aFunction.parameters.size() == 1u && aFunction.result != 'v' && aFunction.method != "run";
        }

        neos_py_object* object_getattr(neos_py_context*, neos_py_object* aSelf, char const* aName)
        {
            auto const& o = *reinterpret_cast<python_object*>(aSelf);
            std::string_view const name{ aName };
            if (name == "handle")
                return ctx->from_int(ctx, o.handle);
            if (name == "__class__")
            {
                ctx->retain(o.type->typeObject);
                return o.type->typeObject;
            }
            if (auto const f = name != "new" ? find_method(o.type->info->name, name) : nullptr)
            {
                if (is_property(*f))
                    return call(*f, o.handle, nullptr, nullptr);
                return ctx->method_new(ctx, f->method.c_str(), method_entry, const_cast<function_info*>(f), aSelf);
            }
            for (auto c = o.type->info; c != nullptr; c = find_class(c->base))
                for (auto const& e : c->events)
                    if (e == name)
                        return ctx->method_new(ctx, e.c_str(), event_entry, const_cast<std::string*>(&e), aSelf);
            return fail("AttributeError", "'" + o.type->info->name + "' object has no attribute '" + std::string{ name } + "'");
        }

        int object_setattr(neos_py_context*, neos_py_object* aSelf, char const* aName, neos_py_object* aValue)
        {
            auto const& o = *reinterpret_cast<python_object*>(aSelf);
            std::string const name{ aName };
            auto const setter = find_method(o.type->info->name, "set_" + name);
            if (setter == nullptr || setter->parameters.size() != 2u || aValue == nullptr)
            {
                bool const exists = find_method(o.type->info->name, name) != nullptr;
                fail("AttributeError", "'" + o.type->info->name + "' object " + (exists ? "attribute '" + name + "' cannot be set" : "has no attribute '" + name + "'"));
                return -1;
            }
            auto const arguments = ctx->tuple_new(ctx, 1u);
            ctx->retain(aValue);
            ctx->tuple_set(ctx, arguments, 0u, aValue);
            auto const result = call(*setter, o.handle, arguments, nullptr);
            ctx->release(arguments);
            if (result == nullptr)
                return -1;
            ctx->release(result);
            return 0;
        }

        neos_py_object* object_compare(neos_py_context*, int aOperation, neos_py_object* aLeft, neos_py_object* aRight)
        {
            auto const l = as_object(aLeft);
            auto const r = as_object(aRight);
            if (l == nullptr || r == nullptr || (aOperation != NEOS_PY_EQ && aOperation != NEOS_PY_NE))
                return ctx->not_implemented(ctx);
            return ctx->from_bool(ctx, (l->handle == r->handle) == (aOperation == NEOS_PY_EQ) ? 1 : 0);
        }

        int object_hash(neos_py_context*, neos_py_object* aSelf, long long* aResult)
        {
            *aResult = reinterpret_cast<python_object*>(aSelf)->handle;
            return 0;
        }

        int object_truth(neos_py_context*, neos_py_object*)
        {
            return 1;
        }

        // --- the classes

        neos_py_object* class_call(neos_py_context*, void* aData, neos_py_object* aArguments, neos_py_object* aKeywords)
        {
            auto const& c = *static_cast<python_class const*>(aData);
            auto const f = find_function(c.info->name + "_new");
            if (f == nullptr)
                return fail("TypeError", "cannot make a '" + c.info->name + "' (it is what others are kinds of)");
            return call(*f, {}, aArguments, aKeywords);
        }

        int class_instance(neos_py_context*, void* aData, neos_py_object* aObject)
        {
            auto const& c = *static_cast<python_class const*>(aData);
            auto const o = as_object(aObject);
            if (o == nullptr)
                return 0;
            for (auto i = o->type->info; i != nullptr; i = find_class(i->base))
                if (i == c.info)
                    return 1;
            return 0;
        }

        std::map<std::string, python_class, std::less<>>& python_classes()
        {
            static auto sClasses = []()
            {
                std::map<std::string, python_class, std::less<>> result;
                for (auto const& c : classes())
                {
                    auto& p = result[c.name];
                    p.info = &c;
                    p.qualifiedName = "neogfx." + c.name;
                    p.type.base = neos_rt_object_type{ p.qualifiedName.c_str(), retain, release };
                    p.type.magic = NEOS_PY_TYPE_MAGIC;
                    p.type.name = c.name.c_str();
                    p.type.repr = object_repr;
                    p.type.getattr = object_getattr;
                    p.type.setattr = object_setattr;
                    p.type.compare = object_compare;
                    p.type.hash = object_hash;
                    p.type.truth = object_truth;
                }
                return result;
            }();
            return sClasses;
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
            if (auto const c = python_classes().find(name); c != python_classes().end())
            {
                auto& p = c->second;
                if (p.typeObject == nullptr)
                    p.typeObject = ctx->type_new(ctx, p.info->name.c_str(), p.qualifiedName.c_str(), class_call, &p, class_instance);
                if (p.typeObject != nullptr)
                    ctx->retain(p.typeObject);
                return p.typeObject;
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
