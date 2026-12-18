// %NAME%

#include <cstdlib>
#include <exception>

#include <neogfx/app/app.hpp>
#include <neogfx/hid/i_surface_manager.hpp>

// (as designed in Design Studio: src/%TARGET%.nrc)
#include "%TARGET%.ui.hpp"

int main(int argc, char* argv[])
{
    %NAMESPACE%::%class:main app% %local:app%{ argc, argv, "%NAME%" };

    try
    {
        %NAMESPACE%::%class:main dialog% %local:dialog%;

        if (%local:dialog%.exec() == neogfx::dialog_result::Accepted)
        {
            // OK: use what was entered, e.g. %local:dialog%.%local:name edit%.text()
        }

        return EXIT_SUCCESS;
    }
    catch (std::exception const& e)
    {
        %local:app%.thread().halt();
        neogfx::service<neogfx::i_surface_manager>().display_error_message(%local:app%.name(), neogfx::string{ e.what() });
        return EXIT_FAILURE;
    }
}
