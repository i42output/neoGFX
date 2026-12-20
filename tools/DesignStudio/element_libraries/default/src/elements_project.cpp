// elements_project.cpp
/*
neoGFX Resource Compiler
Copyright(C) 2019 Leigh Johnston

This program is free software: you can redistribute it and / or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <neogfx/neogfx.hpp>

#include "sticky_note.hpp"
#include "node_widget.hpp"
#include "script_widget.hpp"
#include "console_widget.hpp"
#include "scene_editor.hpp"
#include "elements.hpp"

namespace neogfx::DesignStudio
{
    // a project's source files (source_file elements: edited as scripts are) are in its code element, or in groups (that can be nested) in it
    struct code {};
    struct code_group {};

    template <>
    struct element_traits<code>
    {
        typedef i_element base;
        static constexpr bool needsCaddy = false;
    };

    template <>
    struct element_traits<code_group>
    {
        typedef i_element base;
        static constexpr bool needsCaddy = false;
    };

    struct build {}; // todo
    struct scripting_languages {}; // todo

    i_element* make_project_element(i_element_library const& aLibrary, i_project& aProject, neolib::i_string const& aElementId)
    {
        return new element<i_project>{ aLibrary, aProject, string{ "project" }, aElementId };
    }

    void add_project_elements(element_factories& aFactories)
    {
        aFactories.insert(
        {
            MAKE_ELEMENT_FACTORY_FUNCTION(user_interface)
            MAKE_ELEMENT_FACTORY_FUNCTION(build)
            MAKE_ELEMENT_FACTORY_FUNCTION(scripting_languages)
            MAKE_ELEMENT_FACTORY_FUNCTION(sticky_note)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(console, console_widget)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(scene, scene_editor)
            MAKE_ELEMENT_FACTORY_FUNCTION(code)
            MAKE_ELEMENT_FACTORY_FUNCTION(code_group)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(source_file, script_widget)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(script, script_widget)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(node, node_widget)
        });
    }
}
