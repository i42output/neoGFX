// elements.hpp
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

#pragma once

#include <neogfx/neogfx.hpp>

#include <functional>
#include <map>

#include <neogfx/tools/DesignStudio/i_project.hpp>
#include <neogfx/tools/DesignStudio/i_element_library.hpp>
#include <neogfx/tools/DesignStudio/element.hpp>

// (the elements that the library makes (see default_element_library::create_element): element<Type> takes a long time to compile for 
// each Type, so they are shared out between several source files (elements_*.cpp), for them to be compiled at the same time)
#define MAKE_ELEMENT_FACTORY_FUNCTION(Type) MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(Type, Type)
#define MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(Name, Type) { #Name, [](i_element_library const& aLibrary, i_element& aParent, neolib::i_string const& aElementId) -> i_element* { return new element<Type>{ aLibrary, aParent, string{ #Name }, aElementId, aLibrary.element_group(string{ #Name }) }; } },

namespace neogfx::DesignStudio
{
    typedef std::map<string, std::function<i_element*(i_element_library const&, i_element&, neolib::i_string const&)>> element_factories;

    i_element* make_project_element(i_element_library const& aLibrary, i_project& aProject, neolib::i_string const& aElementId);

    void add_project_elements(element_factories& aFactories);
    void add_window_elements(element_factories& aFactories);
    void add_widget_elements(element_factories& aFactories);
    void add_control_elements(element_factories& aFactories);
    void add_value_elements(element_factories& aFactories);
    void add_layout_elements(element_factories& aFactories);
}
