# neoGFX for the languages that neos runs

`neos.runtime.neogfx` is a neos runtime plugin: with it the programs that [neos](https://github.com/i42output/neos) runs make windows, widgets, canvases and 3D scenes with neoGFX, in every language that neos supports: Ada, C, JavaScript, Lua, neoscript and Python.

## Building
Build and install neos, then neoGFX with `-DNEOGFX_BUILD_NEOS_PLUGIN=ON`, to the same prefix. The plugin goes in neos's `plugins` folder and the bindings where neos looks for each language's packages.

The API is described once, in `src/api.def`; `tools/generate_bindings.py` makes the bindings from it. The API is listed, with comments, in any of them (e.g. `python/neogfx.pyi`).

## Using it

| Language | In the program | Run it with |
|---|---|---|
| Python | `import neogfx` | `neos program.py` |
| neoscript | `using neogfx;` | `neos program.neo` |
| JavaScript | the global `neogfx` | `neos --plugin neogfx program.js` |
| Lua | the global `neogfx` | `neos --plugin neogfx program.lua` |
| C | `#include <neogfx.h>` | `neos --plugin neogfx program.c` |
| Ada | `with Neogfx;` | `neos --plugin neogfx program.adb` |

JavaScript, Lua, C and Ada have no way of their own to load a runtime plugin, so neos's option `--plugin neogfx` links their programs with it (see Linking in neos's README), and with `neogfx.js` or `neogfx.lua`, which makes its functions the language's classes. (With a neos that does not have the option, `link.neo`, from `<prefix>/share/neos/neogfx`, loads the plugin instead: `neos link.neo,program.c`; name `neogfx.js` or `neogfx.lua` after it.)

Python, JavaScript and Lua have objects: `b = neogfx.push_button(layout, "OK")`, `b.text = "Cancel"` (Lua's methods are called with a colon: `b:set_text("Cancel")`). In neoscript, C and Ada an object is an integer, its handle, and the class is part of the function's name: `neogfx_push_button_new(layout, "OK")`, `neogfx_button_set_text(b, "Cancel")`.

## Events
* **Functions**: `button.clicked(f)` has `f` called when the button is clicked (Python, JavaScript and Lua; `button:clicked(f)` in Lua). Python's return the function, so they can be decorators. Handlers are called while the program is in `exec` or `process_events`, on the program's own thread.
* **By name**: `neogfx_object_on_call(button, "clicked", "on_clicked")` has the program's function of that name called, with no arguments: `neogfx_event_value`, `neogfx_event_text`, ... say what happened. For linked programs (C, Ada).
* **In turn**: `object_listen(button, "clicked")`, then `next_event(-1)` waits for the next event of those listened to (any language, neoscript included).

## Threads
neos runs a program on a thread of its own, and neoGFX has another, the GUI thread: the plugin does what the program asks there and waits for it, so a program that is busy does not stop its windows from being drawn, moved or resized. Drawing on a canvas and placing a scene's nodes are not waited for; an error in one is raised by the next call that is.

## In a neoGFX app
A neoGFX app can run neos programs whose windows are then its own: see `neogfx/app/neos_host.hpp` and `neogfx/app/neos_script.hpp`, CMake's `neogfx_neos_host(<target>)`, and `testing/neos_test_app` (whose `widgets.py` shows every widget). The same program works either way.
