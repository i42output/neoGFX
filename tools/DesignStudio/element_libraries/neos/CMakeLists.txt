# Design Studio's neos element library: neos.nel (requires neos)
neogfx_find_neos()

neogfx_add_plugin(DesignStudio_neos_elements neos .nel
    src/library.cpp
    src/plugin.cpp
    src/library.hpp)
if(WIN32)
    target_sources(DesignStudio_neos_elements PRIVATE src/dllmain.cpp)
endif()
neogfx_add_resources(DesignStudio_neos_elements src/neos_nel.nrc)
target_compile_definitions(DesignStudio_neos_elements PRIVATE NEOGFX_PLUGIN _SCL_SECURE_NO_WARNINGS DEFAULT_EXPORTS)
target_link_libraries(DesignStudio_neos_elements PRIVATE neogfx::neogfx neos::neos)
