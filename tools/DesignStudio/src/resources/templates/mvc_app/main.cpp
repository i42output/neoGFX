// %NAME%

#include <cstdlib>
#include <exception>

#include <neogfx/app/app.hpp>
#include <neogfx/hid/i_surface_manager.hpp>

// (as designed in Design Studio: src/%TARGET%.nrc)
#include "%TARGET%.ui.hpp"
#include "%class:item controller%.hpp"

int main(int argc, char* argv[])
{
    %NAMESPACE%::%class:main app% %local:app%{ argc, argv, "%NAME%" };

    try
    {
        %NAMESPACE%::%class:item list% %local:items%;
        %local:items%.%function:add item%("First item", "1");
        %local:items%.%function:add item%("Second item", "2");

        %NAMESPACE%::%class:main window% %local:window%{ %local:app% };
        %NAMESPACE%::%class:item controller% %local:controller%{ %local:app%, %local:window%, %local:items% };

        return %local:app%.exec();
    }
    catch (std::exception const& e)
    {
        %local:app%.thread().halt();
        neogfx::service<neogfx::i_surface_manager>().display_error_message(%local:app%.name(), neogfx::string{ e.what() });
        return EXIT_FAILURE;
    }
}
