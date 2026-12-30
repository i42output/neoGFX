// linux_drag_drop.hpp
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

#include <memory>
#include <string>

#include <neogfx/app/drag_drop.hpp>

namespace neogfx
{
    namespace native::linux
    {
        // Drag and drop within the app, and of files from other apps: the display server (XDND on X11, a data offer on
        // Wayland) reports what is dragged over, and dropped on, our windows. Positions are the pointer's (see
        // display_server::pointer_position).
        class drag_drop : public neogfx::drag_drop
        {
        public:
            // the MIME type of a list of files
            static constexpr char const* FILES = "text/uri-list";
        public:
            // files (a text/uri-list) have been dragged over one of our windows
            void files_entered(std::string const& aUriList);
            // what dropping them there would do
            drop_operation files_moved(point const& aPosition) const;
            void files_left();
            // what dropping them there did
            drop_operation files_dropped(point const& aPosition);
        private:
            i_drag_drop_target* file_target(i_drag_drop_object const& aFiles, point const& aPosition) const;
        private:
            std::unique_ptr<i_drag_drop_source> iFilesSource;
            std::unique_ptr<i_drag_drop_object> iFiles;
        };

        drag_drop& the_drag_drop();
    }
}
