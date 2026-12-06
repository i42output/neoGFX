# example apps (NEOGFX_BUILD_EXAMPLES)
# the games' shared libraries (neogames::game_net, neogames::game_scene)
add_subdirectory(games/common)
add_subdirectory(games/video_poker)
add_subdirectory(games/chess)
add_subdirectory(games/hover_racer)
add_subdirectory(games/shooter)
add_subdirectory(games/fantasy_mmo)
add_subdirectory(mod_tracker)

# the card game headers the example games share, for apps built with an installed neoGFX that use them too
install(DIRECTORY games/common/include/card_games DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
