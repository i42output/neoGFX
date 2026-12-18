// %NAME%

#include "%class:item controller%.hpp"

namespace %NAMESPACE%
{
    %class:item controller%::%class:item controller%(%class:main app%& %param:app%, %class:main window%& %param:window%, %class:item list%& %param:model%) :
        %member:items%{ %param:model% },
        %member:presentation%{ %param:model% },
        %member:table%{ %param:window%.%local:item table% }
    {
        %member:table%.set_model(%member:items%);
        %member:table%.set_presentation_model(%member:presentation%);
        %member:table%.column_header().set_expand_last_column(neogfx::last_column_expansion::ExpandToFitView);

        %member:sink% += %param:app%.%local:action add item%.triggered([this]()
        {
            %member:items%.%function:add item%("New item", "0");
        });
        %member:sink% += %param:app%.%local:action remove item%.triggered([this]()
        {
            auto const& %local:selection% = %member:table%.selection_model();
            if (%local:selection%.has_current_index())
                %member:items%.erase(%member:presentation%.to_item_model_index(%local:selection%.current_index()));
        });
    }
}
