# fantasy_mmo example: a fantasy fighting MMORPG seen from above (a Design Studio "3D top-down game": fantasy_mmo.dsproj)
# (see ../common for its networking and level libraries)
add_executable(fantasy_mmo
    src/main.cpp
    src/rules.cpp
    src/world.cpp
    src/zone_view.cpp)
neogfx_gui_executable(fantasy_mmo)
# (its app and window: as designed in Design Studio)
neogfx_add_resources(fantasy_mmo src/fantasy_mmo.nrc)
target_include_directories(fantasy_mmo PRIVATE include)
target_link_libraries(fantasy_mmo PRIVATE neogames::game_scene neogfx::neogfx)
# (the zone in the source tree: changes made to it in Design Studio are played without building again)
target_compile_definitions(fantasy_mmo PRIVATE FANTASY_MMO_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
install(TARGETS fantasy_mmo RUNTIME DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}/examples")
install(FILES assets/zone.gltf assets/sky.hdr DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}/examples/assets")

# fantasy_mmo_make_zone: writes assets/zone.gltf (the zone, as it was first made: it is edited in Design Studio):
#   fantasy_mmo_make_zone <path>/assets/zone.gltf
add_executable(fantasy_mmo_make_zone tools/make_zone.cpp)
target_link_libraries(fantasy_mmo_make_zone PRIVATE neogames::game_scene)
