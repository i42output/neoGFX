// %NAME%

#include "%class:item list%.hpp"

namespace %NAMESPACE%
{
    %class:item list%::%class:item list%()
    {
        set_column_name(0u, "Name");
        set_column_name(1u, "Value");
    }

    void %class:item list%::%function:add item%(std::string const& %param:name%, std::string const& %param:value%)
    {
        auto const %local:item% = append_item(nullptr, %param:name%);
        insert_cell_data(%local:item%, 1u, %param:value%);
    }
}
