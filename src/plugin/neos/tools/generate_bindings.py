#!/usr/bin/env python3
"""Make the languages' bindings (../bindings) from the neoGFX neos runtime plugin's API (../src/api.def).

    python generate_bindings.py            write them
    python generate_bindings.py --check    fail if any is not as it would be written
"""

import re
import sys
from pathlib import Path

PLUGIN = Path(__file__).resolve().parent.parent
BINDINGS = PLUGIN / "bindings"
C_TYPES = {"void": "v", "bool": "b", "int": "i", "double": "d", "char const*": "s"}


class Parameter:
    def __init__(self, text):
        self.type, self.name = re.fullmatch(r"(.*?)\s*\b(\w+)", text.strip()).groups()
        self.code = C_TYPES[self.type.strip()]


class Function:
    def __init__(self, result, name, parameters, optional, comment, classes):
        self.result = C_TYPES[result]
        self.name = name
        self.parameters = [Parameter(p) for p in parameters.split(",")] if parameters.strip() else []
        self.optional = int(optional)
        self.comment = comment
        owners = [c for c in classes if name.startswith(c + "_")]
        self.owner = max(owners, key=len) if owners else None
        self.method = name[len(self.owner) + 1:] if self.owner else name

    @property
    def is_property(self):
        return self.owner and self.method not in ("new", "run") and len(self.parameters) == 1 and self.result != "v"


def read_api():
    text = (PLUGIN / "src" / "api.def").read_text(encoding="utf-8")
    text = text[text.index("NEOGFX_NEOS_CLASS(object"):]
    classes, events, functions, comment = {}, [], [], []
    for line in text.splitlines():
        if line.startswith("//"):
            comment.append(line[2:].strip())
            continue
        if m := re.match(r"NEOGFX_NEOS_CLASS\((\w+), (\w+)\)", line):
            classes[m[1]] = m[2]
        elif m := re.match(r"NEOGFX_NEOS_EVENT\((\w+), (\w+), \((.*)\)\)", line):
            events.append((m[1], m[2], [Parameter(p) for p in m[3].split(",")] if m[3] else []))
        elif m := re.match(r"NEOGFX_NEOS_API\((.*?), (\w+), \((.*)\), (\d+)\)", line):
            functions.append(Function(m[1], m[2], m[3], m[4], comment, classes))
        elif line.startswith("NEOGFX_NEOS_"):
            sys.exit(f"api.def: not understood: {line}")
        comment = []
    return classes, events, functions


CLASSES, EVENTS, FUNCTIONS = read_api()


def header(mark, name, *about):
    lines = [f"{name}", "", "neogfx C++ App/Game Engine", "Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.", "",
             "Made by tools/generate_bindings.py from src/api.def: do not edit.", "", *about]
    return "\n".join((mark + " " + line).rstrip() for line in lines) + "\n\n"


def comments(function, mark, indent=""):
    return "".join(f"{indent}{mark} {line}\n" for line in function.comment)


def own_functions(name):
    return [f for f in FUNCTIONS if f.owner == name]


def own_events(name):
    return [e for e in EVENTS if e[0] == name]


# --- neoscript

def neoscript():
    types = {"b": "bool", "i": "i32", "d": "f64", "s": "string"}
    out = header("//", "neogfx.neo", "neoscript package: neogfx (the neoGFX neos runtime plugin, neos.runtime.neogfx)")
    out += "namespace neogfx\n{\n"
    for f in FUNCTIONS:
        out += comments(f, "//", "    ")
        way = "in " if f.result == "v" else ""
        parameters = "; ".join(f"{p.name} : {way}{types[p.code]}" for p in f.parameters)
        if f.result == "v":
            out += f"    import proc {f.name}({parameters});\n"
        else:
            out += f"    import fn {f.name}({parameters}) -> {types[f.result]};\n"
    return out + "}\n"


# --- C

def c():
    types = {"v": "void", "b": "bool", "i": "int", "d": "double", "s": "char const*"}
    out = header("//", "neogfx.h", "neoGFX for C programs run by neos (the neoGFX neos runtime plugin, neos.runtime.neogfx).",
                 "The program must be linked with the plugin: neos --plugin neogfx program.c (see README.md)")
    out += "#ifndef NEOS_NEOGFX_H\n#define NEOS_NEOGFX_H\n\n#include <stdbool.h>\n\n"
    out += "/* the events of each class of object (see neogfx_object_on_call and neogfx_object_listen):\n"
    for owner, name, parameters in EVENTS:
        out += f"   {owner}: \"{name}\"" + (" (" + ", ".join(f"{p.type} {p.name}" for p in parameters) + ")" if parameters else "") + "\n"
    out += "*/\n\n"
    for f in FUNCTIONS:
        out += comments(f, "//")
        if f.result == "s":
            out += f"#define neogfx_{f.name} neogfx_c_{f.name}\n"
        parameters = ", ".join(f"{types[p.code]} {p.name}" for p in f.parameters) or "void"
        out += f"{types[f.result]} neogfx_{f.name}({parameters});\n"
    return out + "\n#endif /* NEOS_NEOGFX_H */\n"


# --- Ada

def ada_name(name):
    name = "_".join(w.capitalize() for w in name.split("_"))
    return {"Function": "Function_Name"}.get(name, name)


def ada_profile(f, types, defaults):
    parts = []
    for i, p in enumerate(f.parameters):
        default = ""
        if defaults and i >= len(f.parameters) - f.optional:
            default = " := " + {"b": "False", "i": "0", "d": "0.0", "s": '""'}[p.code]
        parts.append(f"{ada_name(p.name)} : {types[p.code]}{default}")
    return " (" + "; ".join(parts) + ")" if parts else ""


ADA_TYPES = {"b": "Boolean", "i": "Integer", "d": "Long_Float", "s": "String"}


def ada_declaration(f, types, name, defaults):
    if f.result == "v":
        return f"procedure {name}{ada_profile(f, types, defaults)}"
    return f"function {name}{ada_profile(f, types, defaults)} return {types[f.result]}"


def ada_spec():
    out = header("--", "neogfx.ads", "neoGFX for Ada programs run by neos (the neoGFX neos runtime plugin, neos.runtime.neogfx).",
                 "The program must be linked with the plugin: neos --plugin neogfx program.adb (see README.md)")
    out += "package Neogfx is\n"
    for f in FUNCTIONS:
        out += "\n" + comments(f, "--", "   ")
        out += f"   {ada_declaration(f, ADA_TYPES, ada_name(f.name), True)};\n"
    return out + "\nend Neogfx;\n"


def ada_body():
    c_types = {"b": "int", "i": "int", "d": "double", "s": "char_array"}
    out = header("--", "neogfx.adb")
    out += "with Interfaces.C;         use Interfaces.C;\nwith Interfaces.C.Strings; use Interfaces.C.Strings;\n\npackage body Neogfx is\n"
    for f in FUNCTIONS:
        name = ada_name(f.name)
        imported = f"C_{name}"
        result_types = dict(c_types, s="chars_ptr")
        declaration = f"procedure {imported}{ada_profile(f, c_types, False)}" if f.result == "v" else \
            f"function {imported}{ada_profile(f, c_types, False)} return {result_types[f.result]}"
        arguments = []
        for p in f.parameters:
            n = ada_name(p.name)
            arguments.append({"b": f"Boolean'Pos ({n})", "i": f"int ({n})", "d": f"double ({n})", "s": f"To_C ({n})"}[p.code])
        call = imported + (" (" + ", ".join(arguments) + ")" if arguments else "")
        link = f"neogfx_c_{f.name}" if f.result == "s" else f"neogfx_{f.name}"
        out += f"\n   {ada_declaration(f, ADA_TYPES, name, True)} is\n      {declaration}\n"
        out += f"        with Import, Convention => C, External_Name => \"{link}\";\n   begin\n"
        out += {"v": f"      {call};\n", "b": f"      return {call} /= 0;\n", "i": f"      return Integer ({call});\n",
                "d": f"      return Long_Float ({call});\n", "s": f"      return Value ({call});\n"}[f.result]
        out += f"   end {name};\n"
    return out + "\nend Neogfx;\n"


# --- JavaScript

def javascript():
    out = header("//", "neogfx.js", "neoGFX for JavaScript programs run by neos (the neoGFX neos runtime plugin, neos.runtime.neogfx): the global neogfx.",
                 "Linked before the program by neos --plugin neogfx program.js (see README.md)")
    out += "var neogfx = (() => {\n"
    out += "    const objects = new Map();\n"
    out += "    const raw = args => args.map(a => a instanceof object ? a.handle : a);\n"
    out += "    // (a new object's handle, from its class's constructor to those of the classes that it extends)\n"
    out += "    class made { constructor(handle) { this.handle = handle; } }\n"
    out += "    const make = (args, f) => args[0] instanceof made ? args[0] : new made(f(...raw(args)));\n"
    out += "    // (a program's class that extends one of these: its methods named on_<event>, e.g. on_clicked, are the events' handlers)\n"
    out += "    const connect = self => {\n"
    out += "        if (classes.has(self.constructor))\n"
    out += "            return;\n"
    out += "        for (let c = self.constructor; c !== null; c = Object.getPrototypeOf(c))\n"
    out += "            for (const event of classes.get(c) ?? [])\n"
    out += "                if (typeof self[\"on_\" + event] === \"function\")\n"
    out += "                    neogfx_on(self.handle, event, (...args) => self[\"on_\" + event](...args));\n"
    out += "    };\n\n"
    for name, base in CLASSES.items():
        extends = "" if base == "none" else f" extends {base}"
        out += f"    class {name}{extends} {{\n"
        if name == "object":
            out += "        constructor(made) { this.handle = made.handle; objects.set(this.handle, this); connect(this); }\n"
        methods = own_functions(name)
        setters = {f.method[4:]: f for f in methods if f.method.startswith("set_") and len(f.parameters) == 2}
        properties = {f.method for f in methods if f.is_property}
        for f in methods:
            out += comments(f, "//", "        ")
            names = ", ".join(p.name for p in f.parameters[1:])
            given = "".join(f", {p.name}" for p in f.parameters[1:])
            if f.method == "new":
                names = ", ".join(p.name for p in f.parameters)
                out += f"        constructor(...args /* {names} */) {{ super(make(args, neogfx_{f.name})); }}\n"
            elif f.is_property:
                out += f"        get {f.method}() {{ return neogfx_{f.name}(this.handle); }}\n"
                if f.method in setters:
                    out += f"        set {f.method}(value) {{ neogfx_{setters[f.method].name}(this.handle, value); }}\n"
            else:
                if f.method.startswith("set_") and len(f.parameters) == 2 and f.method[4:] not in properties:
                    out += f"        set {f.method[4:]}(value) {{ neogfx_{f.name}(this.handle, value); }}\n"
                forget = " objects.delete(this.handle);" if f.name == "object_destroy" else ""
                result = "" if f.result == "v" else "return "
                out += f"        {f.method}(...args /* {names} */) {{ {result}neogfx_{f.name}(this.handle, ...raw(args));{forget} }}\n"
        for _, event, parameters in own_events(name):
            given = ", ".join(p.name for p in parameters)
            out += f"        // event: handler({given})\n"
            out += f"        {event}(handler) {{ neogfx_on(this.handle, \"{event}\", handler); return handler; }}\n"
        out += "    }\n\n"
    out += "    // (each class's events)\n    const classes = new Map([\n"
    out += ",\n".join(f"        [{name}, [{', '.join(chr(34) + e[1] + chr(34) for e in own_events(name))}]]" for name in CLASSES)
    out += "\n    ]);\n\n"
    out += "    return {\n        " + ", ".join(CLASSES) + ",\n"
    for f in FUNCTIONS:
        if f.owner:
            continue
        out += comments(f, "//", "        ")
        if f.name == "event_object":
            out += "        event_object: () => objects.get(neogfx_event_object()),\n"
        else:
            out += f"        {f.name}: (...args) => neogfx_{f.name}(...raw(args)),\n"
    return out + "    };\n})();\n"


# --- Lua

def lua():
    out = header("--", "neogfx.lua", "neoGFX for Lua programs run by neos (the neoGFX neos runtime plugin, neos.runtime.neogfx): the global neogfx.",
                 "Linked before the program by neos --plugin neogfx program.lua (see README.md)")
    out += """neogfx = {}

local objects = setmetatable({}, { __mode = "v" })
local kept = {} -- (the objects of the program's classes: kept until they are destroyed)
local classes = {}
local class_key = {} -- (where an object has its class: no field of a program's)

local function raw(...)
    local args = table.pack(...)
    for i = 1, args.n do
        if type(args[i]) == "table" and rawget(args[i], "handle") then
            args[i] = args[i].handle
        end
    end
    return table.unpack(args, 1, args.n)
end

local function handle_of(self)
    return rawget(self, "handle") or error("a " .. rawget(self, class_key).name .. "'s init has not called its base class's init", 3)
end

local metatable = {
    __index = function(self, name)
        local class = rawget(self, class_key)
        while class do
            local method = rawget(class.methods, name)
            if method ~= nil then
                return method
            end
            local get = class.get[name]
            if get then
                return get(handle_of(self))
            end
            class = class.base
        end
    end,
    __newindex = function(self, name, value)
        local class = rawget(self, class_key)
        local derived = class.derived
        while class do
            local set = class.set[name]
            if set then
                return set(handle_of(self), value)
            end
            class = class.base
        end
        if not derived then
            error("a " .. rawget(self, class_key).name .. " has no '" .. tostring(name) .. "' that can be set", 2)
        end
        rawset(self, name, value) -- (a field of a program's class's object)
    end,
    __eq = function(a, b) return rawequal(a, b) or a.handle == b.handle end,
    __tostring = function(self) return "neogfx." .. rawget(self, class_key).name .. " " .. tostring(rawget(self, "handle")) end
}

-- a class: what it is called to make an object of it (neogfx.push_button(parent, "OK")), and has its methods
local function make_class(name, base)
    local c = { name = name, base = base, get = {}, set = {}, events = {} }
    c.methods = setmetatable({}, {
        __index = base and base.methods,
        __call = function(_, ...)
            local self = setmetatable({ [class_key] = c }, metatable)
            self:init(...)
            handle_of(self)
            return self
        end,
        __tostring = function() return "class neogfx." .. name end
    })
    -- a class of the program's that extends this one: its methods are defined in it (function counter:shout() ... end); its init, if it 
    -- has one, calls this one's with the object and this one's arguments (neogfx.push_button.init(self, parent, "OK")); its methods named 
    -- on_<event>, e.g. on_clicked, are the events' handlers
    c.methods.subclass = function(_, name)
        local d = make_class(name or c.name, c)
        d.derived = true
        return d.methods
    end
    return c
end

local function class(name, base, new)
    local c = make_class(name, classes[base])
    classes[name] = c
    neogfx[name] = c.methods
    c.methods.init = function(self, ...)
        if not new then
            error("cannot make a '" .. name .. "' (it is what others are kinds of)", 3)
        elseif rawget(self, "handle") then
            error("the " .. rawget(self, class_key).name .. " has been made already", 2)
        end
        local handle = new(raw(...))
        rawset(self, "handle", handle)
        objects[handle] = self
        local k = rawget(self, class_key)
        if k.derived then
            kept[handle] = self
            while k do
                for _, event in ipairs(k.events) do
                    if self["on_" .. event] then
                        neogfx_on(handle, event, function(...) return self["on_" .. event](self, ...) end)
                    end
                end
                k = k.base
            end
        end
    end
    return c
end

local function method(f)
    return function(self, ...) return f(handle_of(self), raw(...)) end
end

local function event(c, name)
    c.events[#c.events + 1] = name
    return function(self, handler)
        neogfx_on(handle_of(self), name, handler)
        return handler
    end
end

local c

"""
    for name, base in CLASSES.items():
        methods = own_functions(name)
        new = next((f for f in methods if f.method == "new"), None)
        if new:
            out += comments(new, "--")
            out += f"-- neogfx.{name}({', '.join(p.name for p in new.parameters)})\n"
        out += f"c = class(\"{name}\", \"{base}\", {'neogfx_' + new.name if new else 'nil'})\n"
        for f in methods:
            if f.method == "new":
                continue
            out += comments(f, "--")
            if f.is_property:
                out += f"c.get.{f.method} = neogfx_{f.name}\n"
            elif f.name == "object_destroy":
                out += "c.methods.destroy = function(self)\n    neogfx_object_destroy(handle_of(self))\n    kept[self.handle] = nil\nend\n"
            else:
                if f.method.startswith("set_") and len(f.parameters) == 2:
                    out += f"c.set.{f.method[4:]} = neogfx_{f.name}\n"
                out += f"c.methods.{f.method} = method(neogfx_{f.name}) -- ({', '.join(p.name for p in f.parameters[1:])})\n"
        for _, e, parameters in own_events(name):
            out += f"c.methods.{e} = event(c, \"{e}\") -- handler({', '.join(p.name for p in parameters)})\n"
        out += "\n"
    for f in FUNCTIONS:
        if f.owner:
            continue
        out += comments(f, "--")
        if f.name == "event_object":
            out += "neogfx.event_object = function() return objects[neogfx_event_object()] end\n"
        else:
            out += f"neogfx.{f.name} = neogfx_{f.name} -- ({', '.join(p.name for p in f.parameters)})\n"
    return out


# --- Python (its module is the plugin's: this describes it to editors and type checkers)

def python():
    types = {"v": "None", "b": "bool", "i": "int", "d": "float", "s": "str"}
    objects = {"parent": "widget | layout", "container": "tab_container", "window": "window", "widget": "widget",
               "dock": "dock", "border_layout": "border_layout"}

    def signature(f, skip):
        parts = ["self"] if skip else []
        for i, p in enumerate(f.parameters):
            if i < skip and f.method != "new":
                continue
            kind = types[p.code]
            if f.method == "new" and p.code == "i" and p.name in objects:
                kind = {"menu_new": "window | menu", "action_new": "menu | toolbar", "dialog_new": "window | int"}.get(f.name, objects[p.name])
            default = ""
            if i >= len(f.parameters) - f.optional:
                default = " = " + {"b": "False", "i": "0", "d": "0.0", "s": '""'}[p.code]
            parts.append(f"{p.name}: {kind}{default}")
        return ", ".join(parts)

    out = header("#", "neogfx.pyi", "neoGFX for Python programs run by neos (import neogfx: the neoGFX neos runtime plugin, neos.runtime.neogfx)")
    out += "from __future__ import annotations\nfrom typing import Callable, TypeVar\n\n"
    for owner, event, parameters in EVENTS:
        given = ", ".join(types[p.code] for p in parameters)
        out += f"_{owner}_{event} = TypeVar(\"_{owner}_{event}\", bound=Callable[[{given}], object])\n"
    out += "\n"
    for name, base in CLASSES.items():
        out += f"class {name}{'' if base == 'none' else f'({base})'}:\n"
        if name == "object":
            out += "    handle: int\n"
        methods = own_functions(name)
        setters = {f.method[4:] for f in methods if f.method.startswith("set_") and len(f.parameters) == 2}
        empty = name != "object"
        for f in methods:
            empty = False
            out += comments(f, "#", "    ")
            if f.method == "new":
                out += f"    def __init__({signature(f, 1)}) -> None: ...\n"
            elif f.is_property:
                if f.method not in setters:
                    out += "    @property\n"
                    out += f"    def {f.method}(self) -> {types[f.result]}: ...\n"
                else:
                    out += f"    {f.method}: {types[f.result]}\n"
            else:
                if f.method.startswith("set_") and len(f.parameters) == 2 and not any(g.is_property and g.method == f.method[4:] for g in methods):
                    out += f"    {f.method[4:]}: {types[f.parameters[1].code]}\n"
                out += f"    def {f.method}({signature(f, 1)}) -> {types[f.result]}: ...\n"
        for owner, event, parameters in own_events(name):
            empty = False
            given = ", ".join(p.name for p in parameters)
            out += f"    # event: handler({given}) (or a subclass's method: on_{event}({', '.join(['self'] + [p.name for p in parameters])}))\n"
            out += f"    def {event}(self, handler: _{owner}_{event}) -> _{owner}_{event}: ...\n"
        if empty:
            out += "    ...\n"
        out += "\n"
    for f in FUNCTIONS:
        if f.owner:
            continue
        out += comments(f, "#")
        out += f"def {f.name}({signature(f, 0)}) -> {'object | None' if f.name == 'event_object' else types[f.result]}: ...\n"
    return out


FILES = {
    "neoscript/neogfx.neo": neoscript,
    "c/neogfx.h": c,
    "ada/neogfx.ads": ada_spec,
    "ada/neogfx.adb": ada_body,
    "javascript/neogfx.js": javascript,
    "lua/neogfx.lua": lua,
    "python/neogfx.pyi": python,
}


def main():
    check = "--check" in sys.argv[1:]
    stale = []
    for name, make in FILES.items():
        path = BINDINGS / name
        text = make().encode("utf-8")
        if check:
            if not path.exists() or path.read_bytes().replace(b"\r\n", b"\n") != text:
                stale.append(name)
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(text)
    if stale:
        sys.exit("not up to date (run tools/generate_bindings.py): " + ", ".join(stale))


if __name__ == "__main__":
    main()
