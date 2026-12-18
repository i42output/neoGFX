// %NAME%

#include <neogfx/app/app.hpp>

// (what is designed in Design Studio: src/%TARGET%.nrc)
#include "%TARGET%.ui.hpp"

int main(int argc, char* argv[])
{
    neogfx::app %local:app%{ argc, argv, "%NAME%" };

    // (nothing to show yet: once there is a window, make it here and return %local:app%.exec())
    return 0;
}
