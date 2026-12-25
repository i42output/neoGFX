# shooter example: a first-person team deathmatch (a Design Studio "3D FPS game": shooter.dsproj)
# (see ../common for its networking and level libraries)
add_executable(shooter
    src/arena_view.cpp
    src/main.cpp
    src/match.cpp
    src/ragdoll.cpp
    src/soldier.cpp)
neogfx_gui_executable(shooter)
# (its app and window: as designed in Design Studio)
neogfx_add_resources(shooter src/shooter.nrc)
target_include_directories(shooter PRIVATE include)
target_link_libraries(shooter PRIVATE neogames::game_scene neogfx::neogfx)
# (the arena in the source tree: changes made to it in Design Studio are played without building again)
target_compile_definitions(shooter PRIVATE SHOOTER_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
install(TARGETS shooter RUNTIME DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}/examples")
install(FILES assets/arena.gltf assets/sky.hdr assets/ct.glb assets/cyborg.glb assets/rifle.glb assets/rifle.wav assets/plasma_rifle.glb assets/plasma_rifle.wav DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}/examples/assets")

# shooter_make_arena: writes assets/arena.gltf (the arena, as it was first made: it is edited in Design Studio):
#   shooter_make_arena <path>/assets/arena.gltf
add_executable(shooter_make_arena tools/make_arena.cpp)
target_link_libraries(shooter_make_arena PRIVATE neogames::game_scene)
