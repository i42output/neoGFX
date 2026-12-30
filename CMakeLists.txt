cmake_minimum_required(VERSION 3.24)
cmake_policy(VERSION 3.24)

# meta
project(neogfx VERSION 0.0.1 LANGUAGES C CXX)

# deployment
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "/usr/local" CACHE PATH "Default install prefix" FORCE)
endif()
# (search the install prefix for dependencies: CMake only searches the prefix that was set when project() ran)
list(APPEND CMAKE_PREFIX_PATH "${CMAKE_INSTALL_PREFIX}")

include(GNUInstallDirs)
set(CMAKE_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}")

# options
option(NEOGFX_BUILD_DESIGN_STUDIO "Build neoGFX Design Studio and its default element library (requires libssh)" ON)
option(NEOGFX_BUILD_NEOS_ELEMENT_LIBRARY "Build Design Studio's neos element library (requires neos)" OFF)
option(NEOGFX_BUILD_NEOS_PLUGIN "Build the neoGFX neos runtime plugin, neos.runtime.neogfx: neoGFX for the programs that neos runs (requires neos)" OFF)
option(NEOGFX_BUILD_WEB_VIEW_PLUGIN "Build the web_view plugin and neogfx_cef (requires CEF)" OFF)
option(NEOGFX_BUILD_TESTS "Build the neoGFX GUI test app" ON)
option(NEOGFX_BUILD_EXAMPLES "Build the example apps (video_poker, chess, mod_tracker)" OFF)
option(NEOGFX_AUTOMATION "Build the automation server (include/neogfx/app/automation.hpp), on this machine only, for driving and inspecting apps from outside, e.g. by an AI agent through tools/DesignStudio/mcp (Design Studio: --automation)" OFF)
option(NEOGFX_DEBUG "Define NEOGFX_DEBUG (the Visual Studio projects define it in every configuration)" ON)
option(NEOGFX_UNITY_BUILD "Compile neoGFX's source files in batches (faster clean builds; editing a source file recompiles its batch)" OFF)
option(NEOGFX_PHYSICS_JOLT "Build jolt_physics_3d (requires Jolt Physics: CMake package Jolt)" OFF)
option(NEOGFX_PHYSICS_BULLET "Build bullet_physics_3d (requires Bullet: CMake package Bullet)" OFF)
option(NEOGFX_PHYSICS_PHYSX "Build physx_physics_3d (requires PhysX: NEOGFX_PHYSX_ROOT)" OFF)
option(NEOGFX_PHYSICS_PHYSX_GPU "physx_physics_3d simulates on an NVIDIA GPU when there is one (requires PhysX built with GPU support)" OFF)
option(NEOGFX_PHYSICS_BOX2D "Build box2d_physics_2d (requires Box2D 3: CMake package box2d)" OFF)
option(NEOGFX_PHYSICS_BOX3D "Build box3d_physics_3d (requires Box3D: CMake package box3d)" OFF)

# compiler support
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)

if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/std:c++latest> /bigobj)
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        add_compile_options(/MP)
    endif()
    add_compile_definitions(UNICODE _UNICODE)
    # (RelWithDebInfo inlines as Release does: CMake's default for it, /Ob1, inlines only what's marked inline, and most of
    # neoGFX's math (small template functions in headers) isn't, which can make code such as its physics several times slower
    # than in Release)
    foreach(_lang C CXX)
        string(REPLACE "/Ob1" "/Ob2" CMAKE_${_lang}_FLAGS_RELWITHDEBINFO "${CMAKE_${_lang}_FLAGS_RELWITHDEBINFO}")
    endforeach()
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # (neoGFX names members after their types, e.g. "neogfx::rect rect;", which GCC rejects by default)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-changes-meaning>)
endif()

# static C runtime (as neolib)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# build tree layout: programs and the plugins they load (.nrl, .nel, .plg) side by side
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")

# helpers
include(cmake/neogfxTools.cmake)
set(NEOGFX_RUNTIME_DIR "${PROJECT_SOURCE_DIR}/3rdparty/emoji/Twemoji") # (for neogfx_install_runtime)
include(cmake/neogfxNeos.cmake)

# plugin (module) libraries: <name><suffix>, no "lib" prefix or debug postfix, installed with the programs
function(neogfx_add_plugin TARGET OUTPUT_NAME SUFFIX)
    add_library(${TARGET} MODULE ${ARGN})
    set_target_properties(${TARGET} PROPERTIES OUTPUT_NAME "${OUTPUT_NAME}" PREFIX "" SUFFIX "${SUFFIX}")
    install(TARGETS ${TARGET} LIBRARY DESTINATION "${CMAKE_INSTALL_BINDIR}" RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endfunction()

# programs that use main() but are GUI (no console) apps on Windows
function(neogfx_gui_executable TARGET)
    if(WIN32)
        set_property(TARGET ${TARGET} PROPERTY WIN32_EXECUTABLE ON)
        if(MSVC)
            target_link_options(${TARGET} PRIVATE /ENTRY:mainCRTStartup)
        endif()
    endif()
endfunction()

# dependencies
include(cmake/neogfxDependencies.cmake)

set(NEOGFX_3RDPARTY_LIBDIR "${PROJECT_SOURCE_DIR}/3rdparty/lib")

# libraries found by name (prebuilt in 3rdparty/lib on Windows), linked by path
function(neogfx_find_library VAR)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "NAMES;DEBUG_NAMES;HINTS")
    find_library(${VAR}_RELEASE NAMES ${arg_NAMES} HINTS ${arg_HINTS})
    if(arg_DEBUG_NAMES)
        find_library(${VAR}_DEBUG NAMES ${arg_DEBUG_NAMES} HINTS ${arg_HINTS})
    endif()
    if(NOT ${VAR}_RELEASE)
        message(FATAL_ERROR "neoGFX: library not found (${arg_NAMES}); set ${VAR}_RELEASE")
    endif()
    if(${VAR}_DEBUG)
        set(${VAR} "$<$<CONFIG:Debug>:${${VAR}_DEBUG}>" "$<$<NOT:$<CONFIG:Debug>>:${${VAR}_RELEASE}>" PARENT_SCOPE)
    else()
        set(${VAR} "${${VAR}_RELEASE}" PARENT_SCOPE)
    endif()
endfunction()

# libpng (included as <libpng/png.h>)
find_path(NEOGFX_PNG_INCLUDE_DIR libpng/png.h
    HINTS "${PROJECT_SOURCE_DIR}/3rdparty/libpng/libpng-1.6.21/include")
neogfx_find_library(NEOGFX_PNG_LIBRARY
    NAMES libpng16_static png16_static libpng16 png16 png
    DEBUG_NAMES libpng16_staticd png16_staticd libpng16d png16d
    HINTS "${NEOGFX_3RDPARTY_LIBDIR}")

# GLEW (static)
find_path(NEOGFX_GLEW_INCLUDE_DIR GL/glew.h HINTS "${PROJECT_SOURCE_DIR}/3rdparty/glew/glew-2.1.0/include")
neogfx_find_library(NEOGFX_GLEW_LIBRARY
    NAMES libglew32 glew32s GLEW glew32 glew
    DEBUG_NAMES libglew32d glew32sd
    HINTS "${NEOGFX_3RDPARTY_LIBDIR}")

# shaderc (shared, since neoGFX uses the static C runtime)
get_filename_component(_neogfx_vulkan_libdir "${Vulkan_LIBRARY}" DIRECTORY)
neogfx_find_library(NEOGFX_SHADERC_LIBRARY
    NAMES shaderc_shared shaderc
    HINTS "${_neogfx_vulkan_libdir}" "$ENV{VULKAN_SDK}/Lib" "$ENV{VULKAN_SDK}/lib")

# FFTS (included as <ffts/ffts.h>): an installed FFTS, else its header in 3rdparty
find_path(NEOGFX_FFTS_INCLUDE_DIR ffts/ffts.h)
if(NOT NEOGFX_FFTS_INCLUDE_DIR)
    configure_file("${PROJECT_SOURCE_DIR}/3rdparty/ffts/include/ffts.h" "${PROJECT_BINARY_DIR}/neogfx_ffts/ffts/ffts.h" COPYONLY)
    set(NEOGFX_FFTS_INCLUDE_DIR "${PROJECT_BINARY_DIR}/neogfx_ffts" CACHE PATH "Directory containing ffts/ffts.h" FORCE)
endif()
neogfx_find_library(NEOGFX_FFTS_LIBRARY
    NAMES ffts_static ffts
    DEBUG_NAMES ffts_staticd
    HINTS "${NEOGFX_3RDPARTY_LIBDIR}")

foreach(_dir IN ITEMS NEOGFX_PNG_INCLUDE_DIR NEOGFX_GLEW_INCLUDE_DIR)
    if(NOT ${_dir})
        message(FATAL_ERROR "neoGFX: ${_dir} not found")
    endif()
endforeach()

# tools needed to build neoGFX (they do not link neoGFX)
add_subdirectory(tools/src2string)
add_subdirectory(tools/nrc)

# neogfx
set(NEOGFX_SOURCE_FILES
    src/app/action.cpp
    src/app/app.cpp
    src/app/clipboard.cpp
    src/app/drag_drop.cpp
    src/app/event_processing_context.cpp
    src/app/file_dialog.cpp
    src/app/i18n.cpp
    src/app/module_resource.cpp
    src/app/native/3rdparty/tinyfiledialogs.c
    src/app/native/pdf_print_job.cpp
    src/app/palette.cpp
    src/app/print.cpp
    src/app/resource.cpp
    src/app/settings.cpp
    src/app/style.cpp
    src/audio/3rdparty/smb/smbPitchShift.cpp
    src/audio/audio.cpp
    src/audio/audio_bitstream.cpp
    src/audio/audio_clip.cpp
    src/audio/audio_device.cpp
    src/audio/audio_instrument.cpp
    src/audio/audio_instrument_atlas.cpp
    src/audio/audio_oscillator.cpp
    src/audio/audio_sample.cpp
    src/audio/audio_waveform.cpp
    src/core/async_task.cpp
    src/core/async_thread.cpp
    src/core/units.cpp
    src/game/animator.cpp
    src/game/canvas.cpp
    src/game/collision_detector.cpp
    src/game/ecs.cpp
    src/game/engine_physics.cpp
    src/game/game_world.cpp
    src/game/physics_world.cpp
    src/game/ragdoll.cpp
    src/game/rectangle.cpp
    src/game/renderable_entity_archetype.cpp
    src/game/scene_graph_canvas.cpp
    src/game/sequencer.cpp
    src/game/simple_physics.cpp
    src/game/text_mesh.cpp
    src/gfx/color.cpp
    src/gfx/fragment_shader.cpp
    src/gfx/gltf.cpp
    src/gfx/gradient.cpp
    src/gfx/graphics_context.cpp
    src/gfx/graphics_operations.cpp
    src/gfx/hsl_color.cpp
    src/gfx/hsv_color.cpp
    src/gfx/image.cpp
    src/gfx/native/native_buffer.cpp
    src/gfx/native/native_renderer.cpp
    src/gfx/native/native_rendering_context.cpp
    src/gfx/native/native_texture.cpp
    src/gfx/native/native_triangle_renderer.cpp
    src/gfx/native/native_vertex.cpp
    src/gfx/native/opengl/opengl_error.cpp
    src/gfx/native/opengl/opengl_graphics_backend.cpp
    src/gfx/native/opengl/opengl_shader_program.cpp
    src/gfx/native/opengl/opengl_surface.cpp
    src/gfx/native/opengl/opengl_texture.cpp
    src/gfx/native/opengl/opengl_texture_manager.cpp
    src/gfx/native/vulkan/vulkan_error.cpp
    src/gfx/native/vulkan/vulkan_glsl.cpp
    src/gfx/native/vulkan/vulkan_graphics_backend.cpp
    src/gfx/native/vulkan/vulkan_shader_program.cpp
    src/gfx/native/vulkan/vulkan_surface.cpp
    src/gfx/native/vulkan/vulkan_texture.cpp
    src/gfx/native/vulkan/vulkan_texture_manager.cpp
    src/gfx/rect_pack.cpp
    src/gfx/render_target.cpp
    src/gfx/scene_graph.cpp
    src/gfx/standard_shader_program.cpp
    src/gfx/sub_texture.cpp
    src/gfx/text/emoji_atlas.cpp
    src/gfx/text/font.cpp
    src/gfx/text/font_manager.cpp
    src/gfx/text/glyph.cpp
    src/gfx/text/glyph_text.cpp
    src/gfx/text/math_layout.cpp
    src/gfx/text/native/native_font.cpp
    src/gfx/text/native/native_font_face.cpp
    src/gfx/texture.cpp
    src/gfx/texture_atlas.cpp
    src/gfx/texture_manager.cpp
    src/gfx/utility.cpp
    src/gfx/vertex_shader.cpp
    src/gui/widget/native_widget.cpp
    src/gui/widget/timer.cpp
    src/gui/window/native/native_surface.cpp
    src/gui/window/native/native_window.cpp
    src/gui/window/native/virtual_surface.cpp
    src/gui/window/native/virtual_window.cpp
    src/hid/display.cpp
    src/hid/game_controller.cpp
    src/hid/game_controllers.cpp
    src/hid/hid_devices.cpp
    src/hid/keyboard.cpp
    src/hid/mouse.cpp
    src/hid/nest.cpp
    src/hid/surface_manager.cpp
    src/hid/surface_window.cpp
    src/neogfx.cpp)
if(WIN32)
    list(APPEND NEOGFX_SOURCE_FILES
        src/app/native/windows_accessibility.cpp
        src/app/native/windows_basic_services.cpp
        src/app/native/windows_drag_drop.cpp
        src/app/native/windows_print_service.cpp
        src/app/native/windows_services.cpp
        src/gfx/native/d3d12/d3d12_error.cpp
        src/gfx/native/d3d12/d3d12_graphics_backend.cpp
        src/gfx/native/d3d12/d3d12_hlsl.cpp
        src/gfx/native/d3d12/d3d12_shader_program.cpp
        src/gfx/native/d3d12/d3d12_surface.cpp
        src/gfx/native/d3d12/d3d12_texture.cpp
        src/gfx/native/d3d12/d3d12_texture_manager.cpp
        src/gfx/native/windows_renderer.cpp
        src/gui/widget/native/windows_skin.cpp
        src/gui/window/native/windows_window.cpp
        src/hid/native/windows_directinput_controller.cpp
        src/hid/native/windows_display.cpp
        src/hid/native/windows_game_controllers.cpp
        src/hid/native/windows_hid_devices.cpp
        src/hid/native/windows_keyboard.cpp
        src/hid/native/windows_mouse.cpp
        src/hid/native/windows_window_manager.cpp
        src/hid/native/windows_xinput_controller.cpp)
elseif(UNIX AND NOT APPLE)
    # Linux: Wayland (the default) and X11 (the fallback)
    set(NEOGFX_LINUX_SOURCE_FILES
        src/app/native/linux_accessibility.cpp
        src/app/native/linux_basic_services.cpp
        src/app/native/linux_display_server.cpp
        src/app/native/linux_drag_drop.cpp
        src/app/native/linux_print_service.cpp
        src/app/native/linux_services.cpp
        src/app/native/wayland_display_server.cpp
        src/app/native/x11_display_server.cpp
        src/gfx/native/linux_renderer.cpp
        src/gui/widget/native/linux_skin.cpp
        src/gui/window/native/linux_window.cpp
        src/gui/window/native/wayland_window.cpp
        src/gui/window/native/x11_window.cpp
        src/hid/native/linux_display.cpp
        src/hid/native/linux_game_controllers.cpp
        src/hid/native/linux_hid_devices.cpp
        src/hid/native/linux_keyboard.cpp
        src/hid/native/linux_mouse.cpp
        src/hid/native/linux_window_manager.cpp)
    list(APPEND NEOGFX_SOURCE_FILES ${NEOGFX_LINUX_SOURCE_FILES})
    # (the backend's namespace is neogfx::native::linux, and "linux" is a predefined macro in GNU C++)
    set_source_files_properties(${NEOGFX_LINUX_SOURCE_FILES} PROPERTIES COMPILE_OPTIONS -Ulinux)
endif()
if(NEOGFX_AUTOMATION)
    list(APPEND NEOGFX_SOURCE_FILES src/app/automation.cpp)
endif()

set(NEOGFX_WIDGET_SOURCE_FILES
    src/app/resource_manager.cpp
    src/core/html.cpp
    src/core/style_sheet.cpp
    src/core/transition_animator.cpp
    src/gfx/gradient_manager.cpp
    src/gfx/shapes.cpp
    src/gfx/text/emoticon_translator.cpp
    src/gfx/view.cpp
    src/gui/dialog/color_dialog.cpp
    src/gui/dialog/dialog.cpp
    src/gui/dialog/dialog_button_box.cpp
    src/gui/dialog/font_dialog.cpp
    src/gui/dialog/game_controller_dialog.cpp
    src/gui/dialog/gradient_dialog.cpp
    src/gui/dialog/language_dialog.cpp
    src/gui/dialog/message_box.cpp
    src/gui/dialog/paragraph_dialog.cpp
    src/gui/dialog/print_dialog.cpp
    src/gui/dialog/settings_dialog.cpp
    src/gui/layout/async_layout.cpp
    src/gui/layout/border_layout.cpp
    src/gui/layout/flow_layout.cpp
    src/gui/layout/grid_layout.cpp
    src/gui/layout/horizontal_layout.cpp
    src/gui/layout/layout.cpp
    src/gui/layout/spacer.cpp
    src/gui/layout/stack_layout.cpp
    src/gui/layout/vertical_layout.cpp
    src/gui/mvc/controller.cpp
    src/gui/mvc/view.cpp
    src/gui/mvc/view_container.cpp
    src/gui/widget/button.cpp
    src/gui/widget/check_box.cpp
    src/gui/widget/color_widget.cpp
    src/gui/widget/cursor.cpp
    src/gui/widget/default_skin.cpp
    src/gui/widget/dock.cpp
    src/gui/widget/dockable.cpp
    src/gui/widget/drop_list.cpp
    src/gui/widget/font_widget.cpp
    src/gui/widget/framed_widget.cpp
    src/gui/widget/gradient_widget.cpp
    src/gui/widget/group_box.cpp
    src/gui/widget/header_view.cpp
    src/gui/widget/image_widget.cpp
    src/gui/widget/item_view.cpp
    src/gui/widget/label.cpp
    src/gui/widget/line_edit.cpp
    src/gui/widget/list_view.cpp
    src/gui/widget/menu.cpp
    src/gui/widget/menu_bar.cpp
    src/gui/widget/menu_item.cpp
    src/gui/widget/menu_item_widget.cpp
    src/gui/widget/neotif_skin.cpp
    src/gui/widget/normal_title_bar.cpp
    src/gui/widget/progress_bar.cpp
    src/gui/widget/push_button.cpp
    src/gui/widget/radio_button.cpp
    src/gui/widget/rich_text_parser.cpp
    src/gui/widget/scrollable_widget.cpp
    src/gui/widget/scrollbar.cpp
    src/gui/widget/skin_manager.cpp
    src/gui/widget/slider.cpp
    src/gui/widget/spin_box.cpp
    src/gui/widget/splitter.cpp
    src/gui/widget/status_bar.cpp
    src/gui/widget/tab_bar.cpp
    src/gui/widget/tab_button.cpp
    src/gui/widget/tab_page.cpp
    src/gui/widget/tab_page_container.cpp
    src/gui/widget/table_view.cpp
    src/gui/widget/terminal.cpp
    src/gui/widget/text_edit.cpp
    src/gui/widget/text_edit_printable.cpp
    src/gui/widget/text_field.cpp
    src/gui/widget/text_widget.cpp
    src/gui/widget/tool_title_bar.cpp
    src/gui/widget/toolbar.cpp
    src/gui/widget/toolbar_button.cpp
    src/gui/widget/tree_view.cpp
    src/gui/widget/web_view.cpp
    src/gui/widget/widget.cpp
    src/gui/window/context_menu.cpp
    src/gui/window/popup_menu.cpp
    src/gui/window/tooltip.cpp
    src/gui/window/window.cpp
    src/hid/window_manager.cpp)

# headers (for IDEs)
file(GLOB_RECURSE NEOGFX_HEADER_FILES CONFIGURE_DEPENDS include/neogfx/*.hpp include/neogfx/*.ipp include/neogfx/*.inl)
file(GLOB_RECURSE NEOGFX_PRIVATE_HEADER_FILES CONFIGURE_DEPENDS src/*.hpp src/*.ipp src/*.h)
list(FILTER NEOGFX_PRIVATE_HEADER_FILES EXCLUDE REGEX "/src/plugin/")

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES
    ${NEOGFX_SOURCE_FILES} ${NEOGFX_WIDGET_SOURCE_FILES} ${NEOGFX_HEADER_FILES} ${NEOGFX_PRIVATE_HEADER_FILES})

add_library(neogfx STATIC ${NEOGFX_SOURCE_FILES} ${NEOGFX_HEADER_FILES} ${NEOGFX_PRIVATE_HEADER_FILES})
add_library(neogfx::neogfx ALIAS neogfx)
add_library(neogfx_widget STATIC ${NEOGFX_WIDGET_SOURCE_FILES})
add_library(neogfx::neogfx_widget ALIAS neogfx_widget)

# HarfBuzz is included as <harfbuzz/hb.h>
set(_neogfx_harfbuzz_parents)
get_target_property(_neogfx_harfbuzz_includes harfbuzz::harfbuzz INTERFACE_INCLUDE_DIRECTORIES)
foreach(_dir IN LISTS _neogfx_harfbuzz_includes)
    get_filename_component(_parent "${_dir}" DIRECTORY)
    list(APPEND _neogfx_harfbuzz_parents "${_parent}")
endforeach()

# (both libraries are compiled as the Visual Studio projects compile them)
foreach(_target IN ITEMS neogfx neogfx_widget)
    set_target_properties(${_target} PROPERTIES
        DEBUG_POSTFIX "d"
        POSITION_INDEPENDENT_CODE ON
        EXPORT_NAME ${_target})
    # (neoGFX's own headers first: an installed neoGFX may be in the dependencies' include directories)
    target_include_directories(${_target} BEFORE PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_include_directories(${_target} PRIVATE
        "${NEOGFX_PNG_INCLUDE_DIR}" "${NEOGFX_GLEW_INCLUDE_DIR}" "${NEOGFX_FFTS_INCLUDE_DIR}" ${_neogfx_harfbuzz_parents})
    target_compile_definitions(${_target} PRIVATE GLEW_STATIC $<$<CONFIG:Debug>:DEBUG_HID>)
    target_compile_options(${_target} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4>)
endforeach()

# unity build (see BUILDING)
if(NEOGFX_UNITY_BUILD)
    # (fewer of the widget library's files at a time: they need the most memory to compile)
    set_target_properties(neogfx PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 8)
    set_target_properties(neogfx_widget PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 4)
    # compiled on their own: native code and third-party implementations (their own macros and system headers),
    # files whose file-local names clash with another's (audio_device.cpp with audio_clip.cpp, vulkan_texture.cpp with
    # opengl_texture.cpp, font_manager.cpp with native_font.cpp) and the slowest files
    set(_neogfx_not_unity ${NEOGFX_SOURCE_FILES})
    list(FILTER _neogfx_not_unity INCLUDE REGEX "/(windows|linux|wayland|x11)_[^/]*$|/d3d12/|/vulkan_(surface|graphics_backend)\\.cpp$|/3rdparty/|/automation\\.cpp$")
    set_source_files_properties(
        ${_neogfx_not_unity}
        src/app/native/pdf_print_job.cpp
        src/app/print.cpp
        src/audio/audio.cpp
        src/audio/audio_device.cpp
        src/gfx/image.cpp
        src/gfx/native/native_rendering_context.cpp
        src/gfx/native/vulkan/vulkan_texture.cpp
        src/gfx/text/font_manager.cpp
        src/gui/dialog/color_dialog.cpp
        src/gui/dialog/font_dialog.cpp
        src/gui/dialog/gradient_dialog.cpp
        src/gui/widget/text_edit.cpp
        src/gui/widget/widget.cpp
        PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
endif()

target_include_directories(neogfx PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_definitions(neogfx PUBLIC NEOLIB_HOSTED_ENVIRONMENT $<$<BOOL:${NEOGFX_DEBUG}>:NEOGFX_DEBUG> $<$<BOOL:${NEOGFX_AUTOMATION}>:NEOGFX_AUTOMATION>)

target_link_libraries(neogfx PUBLIC neolib::neolib Boost::program_options)
# every neoGFX app (executable) reserves a 100MB stack and delay loads the Vulkan backend's DLLs, so that it runs
# without them (with OpenGL); see vulkan_graphics_backend::initialize (the DirectX backend checks for shaderc_shared.dll in
# the same way and loads its other DLLs, spirv-cross-c-shared.dll among them, itself; see d3d12_graphics_backend::load_libraries)
target_link_options(neogfx INTERFACE
    $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>>:/STACK:104857600>
    $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>>:/DELAYLOAD:vulkan-1.dll>
    $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>>:/DELAYLOAD:shaderc_shared.dll>
    # (as app.hpp's #pragma comment(linker, "/include:...") does with MSVC: neoGFX's own embedded resources)
    $<$<AND:$<NOT:$<CXX_COMPILER_ID:MSVC>>,$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>>:LINKER:--undefined=nrc_neogfx_icons,--undefined=nrc_neogfx_resources>)
target_link_libraries(neogfx PRIVATE
    Freetype::Freetype
    harfbuzz::harfbuzz
    JPEG::JPEG
    ${NEOGFX_PNG_LIBRARY}
    ZLIB::ZLIB
    OpenSSL::Crypto
    ${NEOGFX_GLEW_LIBRARY}
    OpenGL::GL
    Vulkan::Vulkan
    ${NEOGFX_SHADERC_LIBRARY}
    ${NEOGFX_FFTS_LIBRARY})
if(WIN32)
    target_link_libraries(neogfx PRIVATE crypt32 imm32 version winmm d2d1 d3d11 dwrite prntvpt winspool windowscodecs shcore uxtheme $<$<CXX_COMPILER_ID:MSVC>:delayimp>)
elseif(UNIX AND NOT APPLE)
    # the Wayland protocols' client code, generated from the protocols' XML (wayland-protocols)
    find_program(NEOGFX_WAYLAND_SCANNER wayland-scanner REQUIRED)
    pkg_get_variable(NEOGFX_WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
    if(NOT NEOGFX_WAYLAND_PROTOCOLS_DIR)
        message(FATAL_ERROR "neoGFX: wayland-protocols not found")
    endif()
    set(_neogfx_wayland_dir "${CMAKE_CURRENT_BINARY_DIR}/neogfx_wayland")
    foreach(_protocol IN ITEMS
        stable/xdg-shell/xdg-shell.xml
        unstable/xdg-decoration/xdg-decoration-unstable-v1.xml
        unstable/pointer-constraints/pointer-constraints-unstable-v1.xml
        unstable/relative-pointer/relative-pointer-unstable-v1.xml)
        get_filename_component(_name "${_protocol}" NAME_WE)
        set(_xml "${NEOGFX_WAYLAND_PROTOCOLS_DIR}/${_protocol}")
        add_custom_command(
            OUTPUT "${_neogfx_wayland_dir}/${_name}-client-protocol.h" "${_neogfx_wayland_dir}/${_name}-protocol.c"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_neogfx_wayland_dir}"
            COMMAND "${NEOGFX_WAYLAND_SCANNER}" client-header "${_xml}" "${_neogfx_wayland_dir}/${_name}-client-protocol.h"
            COMMAND "${NEOGFX_WAYLAND_SCANNER}" private-code "${_xml}" "${_neogfx_wayland_dir}/${_name}-protocol.c"
            DEPENDS "${_xml}"
            COMMENT "wayland-scanner ${_name}"
            VERBATIM)
        target_sources(neogfx PRIVATE "${_neogfx_wayland_dir}/${_name}-client-protocol.h" "${_neogfx_wayland_dir}/${_name}-protocol.c")
    endforeach()
    target_include_directories(neogfx PRIVATE "${_neogfx_wayland_dir}")
    target_link_libraries(neogfx PRIVATE
        PkgConfig::NEOGFX_WAYLAND
        OpenGL::EGL
        X11::X11 X11::Xrandr X11::Xcursor X11::Xi
        ${CMAKE_DL_LIBS})
endif()
# physics engines (see BUILDING): each engine's system in an object library of its own, so that the engine's compile
# settings (e.g. Jolt's instruction sets) are its alone; neoGFX's users link to the engine
function(_neogfx_physics_engine _name _source _target _definition)
    add_library(neogfx_${_name} OBJECT "${_source}")
    set_target_properties(neogfx_${_name} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_include_directories(neogfx_${_name} BEFORE PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_compile_definitions(neogfx_${_name} PRIVATE NEOLIB_HOSTED_ENVIRONMENT $<$<BOOL:${NEOGFX_DEBUG}>:NEOGFX_DEBUG> ${ARGN})
    target_compile_options(neogfx_${_name} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4>)
    target_link_libraries(neogfx_${_name} PRIVATE neolib::neolib Boost::program_options ${_target})
    target_sources(neogfx PRIVATE $<TARGET_OBJECTS:neogfx_${_name}>)
    target_link_libraries(neogfx PRIVATE $<LINK_ONLY:${_target}>)
    target_compile_definitions(neogfx PUBLIC ${_definition})
endfunction()
if(NEOGFX_PHYSICS_JOLT)
    _neogfx_physics_engine(jolt src/game/jolt_physics.cpp Jolt::Jolt NEOGFX_PHYSICS_JOLT)
endif()
if(NEOGFX_PHYSICS_BULLET)
    _neogfx_physics_engine(bullet src/game/bullet_physics.cpp neogfx_bullet::bullet NEOGFX_PHYSICS_BULLET)
endif()
if(NEOGFX_PHYSICS_PHYSX)
    _neogfx_physics_engine(physx src/game/physx_physics.cpp neogfx_physx::physx NEOGFX_PHYSICS_PHYSX
        $<$<BOOL:${NEOGFX_PHYSICS_PHYSX_GPU}>:NEOGFX_PHYSICS_PHYSX_GPU>)
    # (its users too: PhysX on the GPU is one of the engines to choose from: see available_physics_engines)
    target_compile_definitions(neogfx PUBLIC $<$<BOOL:${NEOGFX_PHYSICS_PHYSX_GPU}>:NEOGFX_PHYSICS_PHYSX_GPU>)
endif()
if(NEOGFX_PHYSICS_BOX2D)
    _neogfx_physics_engine(box2d src/game/box2d_physics.cpp box2d::box2d NEOGFX_PHYSICS_BOX2D)
endif()
if(NEOGFX_PHYSICS_BOX3D)
    _neogfx_physics_engine(box3d src/game/box3d_physics.cpp box3d::box3d NEOGFX_PHYSICS_BOX3D)
endif()

# neogfx and neogfx_widget use each other
target_link_libraries(neogfx INTERFACE neogfx_widget)
target_link_libraries(neogfx_widget PUBLIC neogfx)

# generated sources: GLSL as C++ strings and the embedded resources
neogfx_add_source_strings(neogfx NAMESPACE neogfx::glsl SOURCES
    src/gfx/native/shader.glsl Shader
    src/gfx/native/standard-texture.vert StandardTextureVertexShader
    src/gfx/native/standard.vert StandardVertexShader
    src/gfx/native/standard-filter.frag StandardFilterFragmentShader
    src/gfx/native/standard-glyph.frag StandardGlyphFragmentShader
    src/gfx/native/standard-gradient.frag StandardGradientFragmentShader
    src/gfx/native/standard-shape.frag StandardShapeFragmentShader
    src/gfx/native/standard-stipple.frag StandardStippleFragmentShader
    src/gfx/native/standard-pbr.frag StandardPbrFragmentShader
    src/gfx/native/standard-texture.frag StandardTextureFragmentShader
    src/gfx/native/standard.frag StandardFragmentShader)
neogfx_add_source_strings(neogfx NAMESPACE neogfx::glsl::gles SOURCES
    src/gfx/native/shader.glsl-gles Shader)
neogfx_add_resources(neogfx src/resources.nrc src/icons.nrc)

# tools, plugins and apps built with neoGFX
if(NEOGFX_BUILD_DESIGN_STUDIO)
    add_subdirectory(tools/DesignStudio)
endif()
if(NEOGFX_BUILD_WEB_VIEW_PLUGIN)
    add_subdirectory(src/plugin/web_view)
endif()
if(NEOGFX_BUILD_NEOS_PLUGIN)
    add_subdirectory(src/plugin/neos)
endif()
if(NEOGFX_BUILD_TESTS)
    add_subdirectory(testing/gui_test_app)
    if(NEOGFX_BUILD_NEOS_PLUGIN)
        add_subdirectory(testing/neos_test_app)
    endif()
endif()
if(NEOGFX_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# install
include(CMakePackageConfigHelpers)
set(NEOGFX_INSTALL_RUNTIMEDIR "${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}/runtime") # (see neogfx_install_runtime)
configure_package_config_file(neogfxConfig.cmake.in neogfxConfig.cmake INSTALL_DESTINATION "${CMAKE_INSTALL_CMAKEDIR}"
    PATH_VARS NEOGFX_INSTALL_RUNTIMEDIR)
write_basic_package_version_file(neogfxConfigVersion.cmake COMPATIBILITY AnyNewerVersion)

install(TARGETS neogfx neogfx_widget EXPORT neogfx
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(TARGETS nrc src2string EXPORT neogfx
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY include/neogfx DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT neogfx DESTINATION "${CMAKE_INSTALL_CMAKEDIR}" FILE neogfxTargets.cmake NAMESPACE neogfx::)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/neogfxConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/neogfxConfigVersion.cmake"
    cmake/neogfxDependencies.cmake
    cmake/neogfxTools.cmake
    cmake/neogfxNeos.cmake
    DESTINATION "${CMAKE_INSTALL_CMAKEDIR}")
install(FILES 3rdparty/emoji/Twemoji/emoji.zip 3rdparty/emoji/Twemoji/LICENSE 3rdparty/emoji/Twemoji/LICENSE-GRAPHICS
    DESTINATION "${NEOGFX_INSTALL_RUNTIMEDIR}")
install(FILES LICENSE LICENSES DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/${PROJECT_NAME}")
