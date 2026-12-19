# %NAME%
#
#   cmake -S . -B "../%NAME%-build"
#   cmake --build "../%NAME%-build" --config Release
cmake_minimum_required(VERSION 3.24)

project(%TARGET% LANGUAGES C CXX)

# compiler support (as neoGFX: C++23 and, with MSVC, the static C runtime)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/std:c++latest> /bigobj /utf-8)
    add_compile_definitions(UNICODE _UNICODE)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-changes-meaning>)
endif()

# neoGFX (/usr/local is where it is installed by default; if it is elsewhere set CMAKE_PREFIX_PATH)
list(APPEND CMAKE_PREFIX_PATH /usr/local)
find_package(neogfx REQUIRED)

# our Debug build uses neoGFX's. If only neoGFX's Release build is installed it uses that (our code is still unoptimised and has debug 
# information), so it has to be compiled as that was: with NDEBUG (some of its classes differ without it) and the release C runtime, 
# and linked to the release libraries that it uses
get_target_property(NEOGFX_BUILDS neogfx::neogfx IMPORTED_CONFIGURATIONS)
if(NOT "DEBUG" IN_LIST NEOGFX_BUILDS)
    message(STATUS "neoGFX's Debug build isn't installed: Debug uses its Release build (and the release C runtime)")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
    add_compile_definitions($<$<CONFIG:Debug>:NDEBUG>)
    get_property(LIBRARIES DIRECTORY PROPERTY IMPORTED_TARGETS)
    foreach(LIBRARY IN LISTS LIBRARIES)
        set_property(TARGET ${LIBRARY} PROPERTY MAP_IMPORTED_CONFIG_DEBUG "Release;RelWithDebInfo;")
        get_target_property(LINKED ${LIBRARY} INTERFACE_LINK_LIBRARIES)
        if(LINKED)
            string(REGEX REPLACE "\\$<CONFIG:[Dd][Ee][Bb][Uu][Gg]>" "0" LINKED "${LINKED}")
            set_property(TARGET ${LIBRARY} PROPERTY INTERFACE_LINK_LIBRARIES "${LINKED}")
        endif()
    endforeach()
endif()

# the source files: those in the project (in Object Explorer: Code) in Design Studio
set(PROJECT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/%NAME%.dsproj")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_FILE}")
file(READ "${PROJECT_FILE}" SOURCES)
string(REGEX REPLACE "group:[^\n]*" "" SOURCES "${SOURCES}")
string(REGEX MATCHALL "\"[^\"\n]+\\.(c|cc|cpp|cxx|h|hh|hpp|hxx|inl|ipp)\"" SOURCES "${SOURCES}")
string(REPLACE "\"" "" SOURCES "${SOURCES}")

add_executable(%TARGET% WIN32 ${SOURCES})
if(MSVC)
    # (a GUI program that has a main())
    target_link_options(%TARGET% PRIVATE /ENTRY:mainCRTStartup)
endif()

# the user interface and resources, as edited in Design Studio
neogfx_add_resources(%TARGET% src/%TARGET%.nrc)

target_link_libraries(%TARGET% PRIVATE neogfx::neogfx)

install(TARGETS %TARGET% RUNTIME DESTINATION bin)

# assets (e.g. scenes) are used from here, so changes made to them in Design Studio don't need a build; installed, they are 
# beside the program
if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets")
    target_compile_definitions(%TARGET% PRIVATE ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
    install(DIRECTORY assets DESTINATION bin)
endif()
