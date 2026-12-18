// %NAME%

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>

#include <neogfx/app/app.hpp>
#include <neogfx/hid/i_surface_manager.hpp>

// (as designed in Design Studio: src/%TARGET%.nrc)
#include "%TARGET%.ui.hpp"
#include "%class:game view%.hpp"

namespace
{
    // the scene: the one in the source tree (so changes made to it in Design Studio don't need a build), else the one installed 
    // beside the program
    std::string %function:find scene%(char const* %param:program%)
    {
        std::filesystem::path const %local:source%{ ASSETS_DIR "/%TARGET%.gltf" };
        if (std::filesystem::exists(%local:source%))
            return %local:source%.string();
        return (std::filesystem::absolute(%param:program%).parent_path() / "assets" / "%TARGET%.gltf").string();
    }
}

int main(int argc, char* argv[])
{
    %NAMESPACE%::%class:main app% %local:app%{ argc, argv, "%NAME%" };

    try
    {
        %NAMESPACE%::%class:main window% %local:window%;
        %NAMESPACE%::%class:game view% %local:view%{ %local:window%.client_layout(), %function:find scene%(argv[0]) };
        %local:view%.set_focus();

        return %local:app%.exec();
    }
    catch (std::exception const& e)
    {
        %local:app%.thread().halt();
        neogfx::service<neogfx::i_surface_manager>().display_error_message(%local:app%.name(), neogfx::string{ e.what() });
        return EXIT_FAILURE;
    }
}
