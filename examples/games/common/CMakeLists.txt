# neogames::game_net: the example games' networking library (see include/game_net/transport.hpp)
# neogames::game_scene: levels made as glTF scenes, with their game components (see include/game_scene/level.hpp), ways
#   across them (include/game_scene/navigation.hpp) and their skies (include/game_scene/sky.hpp); and what walks them
#   (walker.hpp: moving, jumping, crouching; locomotion.hpp: a biped's legs and steps), cameras following it
#   (chase_camera.hpp), decals and particles (decals.hpp, particles.hpp) and a game's menus (game_menu.hpp)
#
#   NEOGAMES_NET_STEAM       also build the Steam backend (ISteamNetworkingSockets). By default it uses Valve's
#                            open source GameNetworkingSockets (find_package(GameNetworkingSockets): build and
#                            install it, or point GameNetworkingSockets_DIR at its build).
#   NEOGAMES_NET_STEAMWORKS  with NEOGAMES_NET_STEAM: use the Steamworks SDK (STEAMWORKS_SDK_DIR) instead; the
#                            application then initialises Steam itself (SteamAPI_Init / SteamGameServer_Init)
option(NEOGAMES_NET_STEAM "Build the Steam (ISteamNetworkingSockets) networking backend" OFF)
option(NEOGAMES_NET_STEAMWORKS "Steam backend: use the Steamworks SDK rather than open source GameNetworkingSockets" OFF)

add_library(game_net STATIC
    src/game_net/transport.cpp
    src/game_net/custom_transport.cpp
    src/game_net/steam_transport.cpp)
add_library(neogames::game_net ALIAS game_net)
target_include_directories(game_net PUBLIC include PRIVATE src/game_net)
target_link_libraries(game_net PUBLIC neolib::neolib)
# (as neogfx does: neolib.hpp's platform settings, e.g. NOMINMAX and _WIN32_WINNT on Windows, are only made for a hosted environment)
target_compile_definitions(game_net PUBLIC NEOLIB_HOSTED_ENVIRONMENT)

if(NEOGAMES_NET_STEAM)
    target_compile_definitions(game_net PUBLIC NEOGAMES_NET_STEAM)
    if(NEOGAMES_NET_STEAMWORKS)
        set(STEAMWORKS_SDK_DIR "" CACHE PATH "The Steamworks SDK's sdk folder (containing public/ and redistributable_bin/)")
        if(NOT EXISTS "${STEAMWORKS_SDK_DIR}/public/steam/steam_api.h")
            message(FATAL_ERROR "NEOGAMES_NET_STEAMWORKS: set STEAMWORKS_SDK_DIR to the Steamworks SDK's sdk folder")
        endif()
        target_compile_definitions(game_net PUBLIC NEOGAMES_NET_STEAMWORKS)
        target_include_directories(game_net PUBLIC "${STEAMWORKS_SDK_DIR}/public")
        find_library(STEAM_API_LIBRARY NAMES steam_api64 steam_api
            HINTS "${STEAMWORKS_SDK_DIR}/redistributable_bin/win64" "${STEAMWORKS_SDK_DIR}/redistributable_bin/linux64"
                  "${STEAMWORKS_SDK_DIR}/redistributable_bin/osx" "${STEAMWORKS_SDK_DIR}/redistributable_bin")
        if(NOT STEAM_API_LIBRARY)
            message(FATAL_ERROR "NEOGAMES_NET_STEAMWORKS: steam_api library not found under ${STEAMWORKS_SDK_DIR}/redistributable_bin")
        endif()
        target_link_libraries(game_net PUBLIC "${STEAM_API_LIBRARY}")
    else()
        # (the shared library: its interface is C++ virtuals and C, so it doesn't matter that it uses its own C runtime)
        find_package(GameNetworkingSockets CONFIG REQUIRED)
        target_link_libraries(game_net PUBLIC GameNetworkingSockets::GameNetworkingSockets)
    endif()
endif()

# loopback tests of every backend built
add_executable(game_net_tests tests/game_net_tests.cpp)
target_link_libraries(game_net_tests PRIVATE neogames::game_net)

add_library(game_scene STATIC
    src/game_scene/chase_camera.cpp
    src/game_scene/decals.cpp
    src/game_scene/game_menu.cpp
    src/game_scene/level.cpp
    src/game_scene/locomotion.cpp
    src/game_scene/navigation.cpp
    src/game_scene/sky.cpp
    src/game_scene/walker.cpp)
add_library(neogames::game_scene ALIAS game_scene)
target_include_directories(game_scene PUBLIC include)
target_link_libraries(game_scene PUBLIC neogfx::neogfx)

add_executable(game_scene_tests tests/game_scene_tests.cpp)
target_link_libraries(game_scene_tests PRIVATE neogames::game_scene)
