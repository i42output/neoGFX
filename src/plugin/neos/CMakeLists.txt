# the neoGFX neos runtime plugin (neos.runtime.neogfx), which neos loads for the programs that use neoGFX, and the
# languages' bindings (bindings/README.md)
neogfx_find_neos()

if(APPLE)
    set(_neogfx_neos_plugin_suffix .dylib)
else()
    set(_neogfx_neos_plugin_suffix ${CMAKE_SHARED_LIBRARY_SUFFIX})
endif()

# (api.def, which they include, is not listed: MSVC's linker would be given it as a module-definition file)
add_library(neos_runtime_neogfx MODULE
    src/api.cpp
    src/describe.cpp
    src/plugin.cpp
    src/python.cpp
    src/runtime.cpp
    src/widgets.cpp
    src/objects.hpp
    src/python.hpp
    src/runtime.hpp)
# (built into, and installed to, neos's folder for runtime plugins: "plugins", beside neos)
set_target_properties(neos_runtime_neogfx PROPERTIES
    OUTPUT_NAME neos.runtime.neogfx
    PREFIX ""
    SUFFIX "${_neogfx_neos_plugin_suffix}"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/$<$<BOOL:${CMAKE_CONFIGURATION_TYPES}>:$<CONFIG>/>plugins")
# (neos's headers only: the plugin does not link to neos)
target_include_directories(neos_runtime_neogfx PRIVATE $<TARGET_PROPERTY:neos::neos,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_definitions(neos_runtime_neogfx PRIVATE NEOGFX_PLUGIN)
target_link_libraries(neos_runtime_neogfx PRIVATE neogfx::neogfx)
if(MSVC)
    # (neoGFX's delay loaded DLLs, as an app's: see neogfx's link options)
    target_link_options(neos_runtime_neogfx PRIVATE /DELAYLOAD:vulkan-1.dll /DELAYLOAD:shaderc_shared.dll)
    target_link_libraries(neos_runtime_neogfx PRIVATE delayimp)
else()
    # (neoGFX's embedded resources, as an app's; and its functions are its own, not those of the program that loads it)
    target_link_options(neos_runtime_neogfx PRIVATE
        LINKER:--undefined=nrc_neogfx_icons,--undefined=nrc_neogfx_resources
        LINKER:-Bsymbolic
        LINKER:--exclude-libs,ALL)
endif()

install(TARGETS neos_runtime_neogfx LIBRARY DESTINATION "${CMAKE_INSTALL_BINDIR}/plugins")
# (what neos finds for itself: neoscript's, C's and Ada's packages, and the units that --plugin links JavaScript and Lua programs with)
set(_neos_languages "${CMAKE_INSTALL_DATAROOTDIR}/neos/languages")
install(FILES bindings/neoscript/neogfx.neo DESTINATION "${_neos_languages}/packages/neoscript")
install(FILES bindings/c/neogfx.h DESTINATION "${_neos_languages}/packages/c/include")
install(FILES bindings/ada/neogfx.ads bindings/ada/neogfx.adb DESTINATION "${_neos_languages}/packages/ada")
install(FILES bindings/javascript/neogfx.js DESTINATION "${_neos_languages}/packages/javascript/link")
install(FILES bindings/lua/neogfx.lua DESTINATION "${_neos_languages}/packages/lua/link")
install(FILES
    bindings/link.neo
    bindings/python/neogfx.pyi
    bindings/README.md
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/neos/neogfx")
