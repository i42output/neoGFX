// elements_window.cpp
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

#include <neogfx/app/app.hpp>
#include <neogfx/app/action.hpp>
#include <neogfx/gui/window/window.hpp>
#include <neogfx/gui/dialog/dialog.hpp>
#include <neogfx/gui/widget/menu_bar.hpp>
#include <neogfx/gui/widget/toolbar.hpp>
#include <neogfx/gui/widget/status_bar.hpp>
#include <neogfx/gui/widget/tab_page_container.hpp>
#include <neogfx/gui/widget/tab_page.hpp>
#include "elements.hpp"

namespace neogfx::DesignStudio
{
    void add_window_elements(element_factories& aFactories)
    {
        aFactories.insert(
        {
            MAKE_ELEMENT_FACTORY_FUNCTION(app)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(MVC_app, app)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(dialog_app, app)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(2D_game, app)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(2.5D_game, app)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(3D_game, app) // (projects made before the 3D project types)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(3D_FPS_game, app)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(3D_top_down_game, app)
            MAKE_ELEMENT_FACTORY_FUNCTION(action)
            MAKE_ELEMENT_FACTORY_FUNCTION(window)
            MAKE_ELEMENT_FACTORY_FUNCTION(dialog)
            MAKE_ELEMENT_FACTORY_FUNCTION(status_bar)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(separator, status_bar::separator) // (nrc's "status_bar::separator": a status bar's "separator")
            MAKE_ELEMENT_FACTORY_FUNCTION(menu_bar)
            MAKE_ELEMENT_FACTORY_FUNCTION(menu)
            MAKE_ELEMENT_FACTORY_FUNCTION(toolbar)
            MAKE_NAMED_ELEMENT_FACTORY_FUNCTION(tab_page_container, tab_page_container<>)
            MAKE_ELEMENT_FACTORY_FUNCTION(tab_page)
        });
    }
}
