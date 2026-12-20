// script_widget.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2021 Leigh Johnston
  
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

#include <neogfx/app/settings.hpp>
#include <neogfx/gui/window/window.hpp>
#include <neogfx/gui/widget/terminal.hpp>
#include <neogfx/tools/DesignStudio/i_element.hpp>
#include <neogfx/tools/DesignStudio/i_element_library.hpp>
#include <neogfx/tools/DesignStudio/console_client.hpp>
#include "telnet.hpp"
#include "ssh.hpp"

namespace neogfx::DesignStudio
{
    class console_widget : public window
    {
        typedef window base_type;
    public:
        console_widget(i_element& aElement, i_widget& aParent, window_style aStyle);
        ~console_widget();
    public:
        bool has_session() const;
        bool start_session(std::string const& aCommand);
        void activate_console();
        bool execute(std::string const& aCommand);
    public:
        void resized() override;
    private:
        template <typename ConsoleT = console>
        ConsoleT& create_console()
        {
            attach_console(make_ref<ConsoleT>());
            iSession = !std::is_same_v<ConsoleT, console>;
            auto& newConsole = static_cast<ConsoleT&>(*iConsole);

            if constexpr (std::is_same_v<ConsoleT, console>)
                iSink += newConsole.command([&](std::string const& aCommand)
                    {
                        ref_ptr<i_console_client> newConsole;
                        iClientManager->start_console_client_session()(iTerminal, string{ aCommand }, newConsole);
                        if (newConsole)
                        {
                            newConsole->closed([&]()
                                {
                                    create_console<>();
                                });
                            attach_console(newConsole);
                            iSession = true;
                        }
                    });

            return newConsole;
        }
        void attach_console(ref_ptr<i_console_client> aConsole);
    private:
        ref_ptr<i_console_client_manager> iClientManager;
        terminal iTerminal;
        ref_ptr<i_console_client> iConsole;
        bool iSession = false;  ///< (iConsole is a session's (e.g. neos's), not its own console's (see has_session))
        sink iSink;
    };

    template <>
    struct element_traits<console_widget> : element_traits<i_element>
    {
        static constexpr bool needsCaddy = false;
    };
}
