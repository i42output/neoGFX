# neogfxNeos.cmake
# neos (https://github.com/i42output/neos), for what needs it (Design Studio's neos element library, the neoGFX neos
# runtime plugin and apps that run neos programs):
#
#   neogfx_find_neos()
#     Finds neos: the imported target neos::neos (its CMake package if installed, else its headers and library).
#
#   neogfx_neos_host(<target>)
#     For an app (executable) that runs neos programs which use neoGFX: links it to neos, and exports the function that
#     the plugin finds the app with (see neogfx/app/neos_host.hpp).

include_guard(GLOBAL)

macro(neogfx_find_neos)
    if(NOT TARGET neos::neos)
        find_package(neos CONFIG QUIET)
    endif()
    if(NOT TARGET neos::neos)
        find_path(NEOGFX_NEOS_INCLUDE_DIR neos/context.hpp)
        find_library(NEOGFX_NEOS_LIBRARY_RELEASE NAMES neos)
        find_library(NEOGFX_NEOS_LIBRARY_DEBUG NAMES neosd)
        if(NOT NEOGFX_NEOS_INCLUDE_DIR OR NOT NEOGFX_NEOS_LIBRARY_RELEASE)
            message(FATAL_ERROR "neoGFX: neos not found (set neos_DIR, or NEOGFX_NEOS_INCLUDE_DIR and NEOGFX_NEOS_LIBRARY_RELEASE)")
        endif()
        add_library(neos::neos UNKNOWN IMPORTED GLOBAL)
        set_target_properties(neos::neos PROPERTIES
            IMPORTED_LOCATION "${NEOGFX_NEOS_LIBRARY_RELEASE}"
            INTERFACE_INCLUDE_DIRECTORIES "${NEOGFX_NEOS_INCLUDE_DIR}")
        if(NEOGFX_NEOS_LIBRARY_DEBUG)
            set_target_properties(neos::neos PROPERTIES IMPORTED_LOCATION_DEBUG "${NEOGFX_NEOS_LIBRARY_DEBUG}")
        endif()
        # (libffi, which neos's library uses: installed with neos (libffi.lib and libffid.lib) or the system's)
        find_library(NEOGFX_NEOS_LIBFFI_LIBRARY_RELEASE NAMES libffi ffi)
        find_library(NEOGFX_NEOS_LIBFFI_LIBRARY_DEBUG NAMES libffid)
        if(NEOGFX_NEOS_LIBFFI_LIBRARY_RELEASE AND NEOGFX_NEOS_LIBFFI_LIBRARY_DEBUG)
            set_property(TARGET neos::neos APPEND PROPERTY INTERFACE_LINK_LIBRARIES
                "$<$<CONFIG:Debug>:${NEOGFX_NEOS_LIBFFI_LIBRARY_DEBUG}>" "$<$<NOT:$<CONFIG:Debug>>:${NEOGFX_NEOS_LIBFFI_LIBRARY_RELEASE}>")
        elseif(NEOGFX_NEOS_LIBFFI_LIBRARY_RELEASE)
            set_property(TARGET neos::neos APPEND PROPERTY INTERFACE_LINK_LIBRARIES "${NEOGFX_NEOS_LIBFFI_LIBRARY_RELEASE}")
        endif()
    endif()
endmacro()

function(neogfx_neos_host TARGET)
    neogfx_find_neos()
    # (neos's library uses neolib's)
    target_link_libraries(${TARGET} PRIVATE neos::neos neolib::neolib ${CMAKE_DL_LIBS})
    if(NOT WIN32)
        # (that function alone: the plugin has its own copy of neoGFX, whose functions the app's must not replace)
        target_link_options(${TARGET} PRIVATE "LINKER:--export-dynamic-symbol=neogfx_neos_host_interface")
    endif()
endfunction()
