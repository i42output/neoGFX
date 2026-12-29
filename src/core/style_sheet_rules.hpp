// style_sheet_rules.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
  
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

#include <string>
#include <string_view>
#include <vector>

namespace neogfx::nss
{
    // a style sheet's rules, in order, as text (style_sheet has the values of single selectors' properties)
    struct declaration
    {
        std::string property;
        std::string value;
        bool important = false;
    };

    struct rule
    {
        std::vector<std::string> media; // the queries of the @media rules that it's in, outermost first
        std::vector<std::string> selectors;
        std::vector<declaration> declarations;
    };

    std::vector<rule> parse_rules(std::string_view aSheet);
}
