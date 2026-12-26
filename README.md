![](https://raw.githubusercontent.com/FlibbleMr/neogfx/master/neoGFX.png)
![](https://raw.githubusercontent.com/FlibbleMr/neogfx/master/underconstruction.png)

# Introduction
neoGFX is a C++ app/game engine and development platform targeted at app and game developers that wish to leverage modern GPUs for performant application user interfaces and game graphics.
neoGFX is still a work in progress (incomplete) so is not yet officially suitable for production (making apps or games). Currently neoGFX has only been built for and tested on Windows and Linux.

# Features (when version 1.0 released)
- clean modern C++ design leveraging C++20 and including full exception safety supporting various widget allocation patterns (stack, member variable or free store);
- use of standard non-proprietary C++ data types including using standard string classes (UTF-8 encoding) and containers from the C++ standard library;
- simple, easy to use multi-threaded event system (an improvement over traditional signals and slots);
- no baggage: neoGFX primarily contains only the GUI and graphics related functionality needed for creating apps and games;
- full library of widgets and layout managers specifiable in an RJSON (Relaxed JSON) derived declarative UI description language drag/drop editable using the included design tool, neoGFX Design Studio;
- CSS3 style sheet support with support for custom skins;
- scripting engine, neos, that will be able to support a wide range of scripting languages (on release: neoscript, JavaScript and Lua);
- sub-pixel text rendering;
- simple window style for specifying that a window is "nested" rather than being a separate native desktop window;
- "text_edit" widget supports multiple fonts, text colours (with optional gradient effects), colour emojis and rendering text in columns;
- "Green" and "Arcade" modes to optimize CPU power consumption, fight #ClimateChange!
- GPU shader rendered CSS3 compliant gradients with optional gaussian smoothing;
- MVC (model-view-controller) related classes supporting robust and fast app design;
- optional MDI support utilizing "nested" windows;
- PBR-based 3D rendering pipeline;
- audio: mixer, frequency shifting and algorithmic oscillators;
- tween (easing) based animation system;
- animation/audio sequencer;
- 2D, 2.5D and 3D game support: sprites, objects and physics;
- pure ECS (Entity-component-system) usable by both games and apps;
- flexible asset management: texture images (e.g PNGs) can be stored in .zip archives which can be optionally embedded inside the program binary accessible using simple URLs;
- support for OpenGL, DirectX and Vulkan.


# Roadmap

Version | ETA             | Features
--------|-----------------|---------------------------------------------------
v0.99   | WID\*           | Windows + Linux OpenGL + Vulkan; widget library feature complete; UI design tool
v1.00   | WID + 3 months  | Scripting engine
v1.10   | WID + 6 months  | Android support
v1.20   | WID + 12 months | macOS support

\* When It's Done


# Implementation Progress
![](screenshots/3d.png)
![](screenshots/hover_racer_1.png)
![](screenshots/mod_tracker.png)
![](screenshots/design_studio.png)
![](screenshots/scene_editor.png)
![](screenshots/select_font.png)
![](screenshots/gradient2.png)
![](https://github.com/i42output/neos/blob/master/ada_nodes.png)
![](screenshots/lol.png)


Feature                         | % done  |     TODO
--------------------------------|---------|-------------------------------------------------------------------------------
Window                          | 95      |     Drop shadow
Dialog                          | 100     |
Message Box                     | 100     |
Menu                            | 100     | 
Nested windows                  | 95      |     
MDI                             | 80      |
Tabs                            | 100     |
Toolbars                        | 90      |     Drop-down button support
Layout Managers                 | 100     |
Label                           | 100     |     
Button                          | 100     |     
Table View                      | 98      |     Selection
Tree View                       | 95      |
List View                       | 95      |
Text Edit                       | 98      |     Undo/redo
Line Edit                       | 100     |     
Spin Box                        | 100     |
Slider                          | 90      |     Keyboard
Check Box                       | 100     |     
Radio Button                    | 100     |
Combo Box                       | 95      |     Glob and regex filters; review UX.
Group Box                       | 100     |
Tool Tips                       | 100     |
Status Bar                      | 100     |
Progress Bar                    | 95      |
Docks							| 75      |
Font Picker                     | 100     |
Colour Gradient Selector        | 100     |
Colour Picker                   | 100     |     
Date/Time                       | 0       |
File Browsers (Native)          | 99      |
Drag and drop                   | 75      |
UI/Resource Description (RJSON) | 85      |
tool: neoGFX Design Studio      | 75      |
i18n                            | 90      |
l10n                            | 0       |     
HID: Game Controllers           | 80      |     Calibration/settings UI; DirectInput button mapping
Multi-monitor					| 50      |     DPI changes when changing or dragging between monitors
Scene Graph						| 90      |		
Skins                           | 90      |




