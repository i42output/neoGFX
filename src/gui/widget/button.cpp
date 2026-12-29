// button.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neogfx/gui/widget/button.ipp>
// (their "extern template" declarations have to come before the instantiations below: another file in a unity build may include them)
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/radio_button.hpp>
#include <neogfx/gui/widget/toolbar_button.hpp>

namespace neogfx
{
    template class button<>;
    template class button<i_push_button>;
    template class button<i_toolbar_button>;
    template class button<i_radio_button>;
}

