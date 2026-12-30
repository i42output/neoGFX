// linux_drag_drop.cpp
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

#include <neogfx/neogfx.hpp>

#include <unistd.h>

#include <neogfx/gui/window/i_native_window.hpp>
#include "linux_drag_drop.hpp"

namespace neogfx
{
    namespace native::linux
    {
        namespace
        {
            // (what is dragged is dragged by another app so there is nothing of ours to drag it from)
            class file_source : public drag_drop_source<>
            {
            protected:
                bool is_drag_drop_object(point const&) const override
                {
                    return false;
                }
                i_drag_drop_object const* drag_drop_object(point const&) override
                {
                    return nullptr;
                }
            };

            std::string percent_decoded(std::string_view aText)
            {
                auto const digit = [](char aDigit)
                {
                    return aDigit >= '0' && aDigit <= '9' ? aDigit - '0' :
                        aDigit >= 'a' && aDigit <= 'f' ? aDigit - 'a' + 10 :
                        aDigit >= 'A' && aDigit <= 'F' ? aDigit - 'A' + 10 : -1;
                };
                std::string result;
                for (std::size_t i = 0u; i < aText.size(); ++i)
                    if (aText[i] == '%' && i + 2u < aText.size() && digit(aText[i + 1u]) >= 0 && digit(aText[i + 2u]) >= 0)
                    {
                        result += static_cast<char>(digit(aText[i + 1u]) * 16 + digit(aText[i + 2u]));
                        i += 2u;
                    }
                    else
                        result += aText[i];
                return result;
            }

            // the paths of the files of a text/uri-list (RFC 2483): those that are on this machine
            std::vector<string> file_paths(std::string const& aUriList)
            {
                std::vector<string> result;
                for (std::size_t start = 0u; start < aUriList.size();)
                {
                    auto const end = std::min(aUriList.find_first_of("\r\n", start), aUriList.size());
                    std::string_view uri{ aUriList.data() + start, end - start };
                    start = end + 1u;
                    if (!uri.starts_with("file:")) // (nor is a comment, "#...")
                        continue;
                    uri.remove_prefix(5u);
                    if (uri.starts_with("//"))
                    {
                        uri.remove_prefix(2u);
                        auto const host = uri.substr(0u, uri.find('/'));
                        char thisHost[256] = {};
                        ::gethostname(thisHost, sizeof(thisHost) - 1u);
                        if (!host.empty() && host != "localhost" && host != thisHost)
                            continue;
                        uri.remove_prefix(host.size());
                    }
                    auto const path = percent_decoded(uri);
                    if (path.starts_with('/') && path.find('\0') == std::string::npos)
                        result.push_back(string{ path });
                }
                return result;
            }
        }

        drag_drop& the_drag_drop()
        {
            return static_cast<drag_drop&>(service<i_drag_drop>());
        }

        void drag_drop::files_entered(std::string const& aUriList)
        {
            files_left();
            auto const files = file_paths(aUriList);
            if (files.empty())
                return;
            iFilesSource = std::make_unique<file_source>();
            iFiles = std::make_unique<drag_drop_file_list>(*iFilesSource, files);
            iFilesSource->start_drag_drop(*iFiles);
        }

        drop_operation drag_drop::files_moved(point const& aPosition) const
        {
            auto const target = iFiles ? file_target(*iFiles, aPosition) : nullptr;
            return target != nullptr ? target->accepted_as(*iFiles) : drop_operation::None;
        }

        void drag_drop::files_left()
        {
            if (iFiles)
                iFilesSource->cancel_drag_drop();
            iFiles = nullptr;
            iFilesSource = nullptr;
        }

        drop_operation drag_drop::files_dropped(point const& aPosition)
        {
            // (n.b. accepting them could open a dialog, during which other files could be dragged)
            auto const source = std::move(iFilesSource);
            auto const files = std::move(iFiles);
            if (!files)
                return drop_operation::None;
            auto const target = file_target(*files, aPosition);
            auto const operation = target != nullptr ? target->accepted_as(*files) : drop_operation::None;
            if (operation == drop_operation::None)
            {
                source->cancel_drag_drop();
                return operation;
            }
            // (as for objects dragged from within the app: see drag_drop_source)
            auto const windowPosition = aPosition - target->as_widget().root().window_position();
            target->accept(*files, target->as_widget().to_client_coordinates(windowPosition));
            source->end_drag_drop(*target);
            return operation;
        }

        i_drag_drop_target* drag_drop::file_target(i_drag_drop_object const& aFiles, point const& aPosition) const
        {
            auto const target = find_target(aFiles, aPosition);
            // (a window behind a modal dialog takes no input)
            if (target != nullptr && target->as_widget().root().has_native_window() && !target->as_widget().root().native_window().enabled())
                return nullptr;
            return target;
        }
    }
}
