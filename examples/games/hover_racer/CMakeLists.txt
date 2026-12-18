# hover_racer example (a Design Studio project: hover_racer.dsproj; its circuits are scenes, assets/*.gltf: see circuit.hpp)
add_executable(hover_racer
    src/animal_print.cpp
    src/circuit.cpp
    src/main.cpp
    src/neogfx_physics.cpp
    src/race.cpp
    src/race_view.cpp
    src/track.cpp)
neogfx_gui_executable(hover_racer)
# (its app and window, as designed in Design Studio, and its resources)
neogfx_add_resources(hover_racer src/hover_racer.nrc)
target_include_directories(hover_racer PRIVATE include)
target_link_libraries(hover_racer PRIVATE neogfx::neogfx)
# (the circuits in the source tree: changes made to them in Design Studio are raced without building again)
target_compile_definitions(hover_racer PRIVATE HOVER_RACER_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
install(TARGETS hover_racer RUNTIME DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}/examples")
install(DIRECTORY assets/ DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}/examples/assets/hover_racer" FILES_MATCHING PATTERN "*.gltf" PATTERN "*.glb")
