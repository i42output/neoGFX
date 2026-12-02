# hover_racer example
add_executable(hover_racer
    src/animal_print.cpp
    src/main.cpp
    src/neogfx_physics.cpp
    src/race.cpp
    src/race_view.cpp
    src/track.cpp)
neogfx_gui_executable(hover_racer)
neogfx_add_resources(hover_racer src/hover_racer.nrc)
target_include_directories(hover_racer PRIVATE include)
target_link_libraries(hover_racer PRIVATE neogfx::neogfx)
install(TARGETS hover_racer RUNTIME DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/${PROJECT_NAME}/examples")
