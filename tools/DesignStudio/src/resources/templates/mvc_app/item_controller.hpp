// %NAME%
#pragma once

#include <neogfx/gui/widget/item_presentation_model.hpp>

// (as designed in Design Studio: src/%TARGET%.nrc)
#include "%TARGET%.ui.hpp"
#include "%class:item list%.hpp"

namespace %NAMESPACE%
{
    // The controller: shows the model in the main window's table view (through a presentation model: how the items look is up to 
    // it) and changes the model as the user asks.
    class %class:item controller%
    {
    public:
        %class:item controller%(%class:main app%& %param:app%, %class:main window%& %param:window%, %class:item list%& %param:model%);
    private:
        %class:item list%& %member:items%;
        neogfx::basic_item_presentation_model<%class:item list%> %member:presentation%;
        neogfx::table_view& %member:table%;
        neogfx::sink %member:sink%;
    };
}
