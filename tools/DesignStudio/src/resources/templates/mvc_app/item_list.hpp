// %NAME%
#pragma once

#include <string>

#include <neogfx/gui/widget/item_model.hpp>

namespace %NAMESPACE%
{
    // The model: a list of items, each with a name and a value. It knows nothing of how it is shown.
    class %class:item list% : public neogfx::basic_item_model<void*, 2u>
    {
    public:
        %class:item list%();
    public:
        void %function:add item%(std::string const& %param:name%, std::string const& %param:value%);
    };
}
