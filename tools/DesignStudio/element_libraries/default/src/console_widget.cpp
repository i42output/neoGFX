// console_widget.cpp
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

#include <neogfx/neogfx.hpp>

#include "console_widget.hpp"

namespace neogfx::DesignStudio
{
    console_widget::console_widget(i_element& aElement, i_widget& aParent, window_style aStyle) :
        window{ aParent, window_placement{ rect{ point{}, size{ 480.0_dip, 480.0_dip } } }, aStyle | window_style::SizeToContents },
        iClientManager{ aElement.library().application() },
        iTerminal{ client_layout() }
    {
        ref_ptr<i_settings> settings{ aElement.library().application() };

        title_bar().set_icon(aElement.library().element_icon(aElement.type()));
        title_bar().set_title(""_s);

        auto& consoleExtendedFontSetting = settings->setting("environment.fonts_and_colors.console_font"_s);
        auto font_changed = [&]
        {
            auto const& consoleExtendedFont = consoleExtendedFontSetting.value<neogfx::extended_font>(true);
            iTerminal.set_font(consoleExtendedFont.first());
            iTerminal.set_text_format(consoleExtendedFont.second());
        };
        consoleExtendedFontSetting.changed(font_changed);
        font_changed();

        create_status_bar<neogfx::status_bar>(neogfx::status_bar::style::DisplayMessage | neogfx::status_bar::style::DisplaySizeGrip);
        status_bar().set_font(iTerminal.font());

        create_console<>();

        iClientManager->start_console_client_session(
            [&](i_terminal& aTerminal, i_string const& aCommand, i_ref_ptr<i_console_client>& aConsole)
            {
                if (&aTerminal == &iTerminal)
                {
                    auto bits = neolib::tokens(aCommand.to_std_string(), " "s);
                    if (bits.size() >= 2)
                    {
                        if (bits[0] == "telnet")
                        {
                            auto& telnetSession = create_console<telnet>();
                            aConsole = iConsole;
                            telnetSession.disconnected([&]()
                                {
                                    create_console<>();
                                });
                            telnetSession.connection_failure([&](const boost::system::error_code& aError)
                                {
                                    iTerminal.output(string{ aError.message() + "\r\n" });
                                    create_console<>();
                                });
                            telnetSession.connect(bits[1]);
                        }
                        else if (bits[0] == "ssh")
                        {
                            auto& sshSession = create_console<ssh>();
                            aConsole = iConsole;
                            sshSession.disconnected([&]()
                                {
                                    create_console<>();
                                });
                            sshSession.connection_failure([&](std::string const& aError)
                                {
                                    iTerminal.output(string{ aError + "\r\n" });
                                    create_console<>();
                                });
                            sshSession.connect(std::vector<std::string>{ std::next(bits.begin()), bits.end() });
                        }
                    }
                }
            });
    }

    console_widget::~console_widget()
    {
    }

    // (whether a session (e.g. neos's) has been started in it (else its own commands are typed at its prompt))
    bool console_widget::has_session() const
    {
        return iConsole && iSession;
    }

    // a session started (as if its command (e.g. "neos <program>") had been typed at its prompt, but not echoed): false if no 
    // client starts one for the command
    bool console_widget::start_session(std::string const& aCommand)
    {
        ref_ptr<i_console_client> newConsole;
        iClientManager->start_console_client_session()(iTerminal, string{ aCommand }, newConsole);
        if (!newConsole)
            return false;
        newConsole->closed([&]()
            {
                create_console<>();
            });
        attach_console(newConsole);
        iSession = true;
        return true;
    }

    // (its window activated and its terminal given the focus (e.g. when a script is run in it: its input is typed there))
    void console_widget::activate_console()
    {
        root().activate();
        iTerminal.set_focus();
    }

    // a command executed as if typed at its prompt (see i_console_client::execute): false if it cannot be
    bool console_widget::execute(std::string const& aCommand)
    {
        auto client = iConsole; // (the command may start a session: the client replaced (and destroyed))
        return client && client->execute(aCommand);
    }

    void console_widget::resized()
    {
        window::resized();
        // (a maximized or iconized console is sized by its nest)
        if (!is_maximized() && !is_iconic())
            resize(transformed_ideal_size());
    }

    void console_widget::attach_console(ref_ptr<i_console_client> aConsole)
    {
        if (iConsole && iConsole == aConsole)
            return;

        iSink.clear();

        iConsole = aConsole;

        iSink += iTerminal.TerminalResized([&](terminal::size_type aTerminalSize)
            {
                basic_size<std::uint16_t> newSize(aTerminalSize);
                iConsole->resize_window(newSize.cx, newSize.cy);
            });
        iSink += iTerminal.Input([&](i_string const& aText)
            {
                iConsole->input(aText.to_std_string());
            });
        iSink += iConsole->output([&](std::string const& aText)
            {
                iTerminal.output(string{ aText });
            });

        iConsole->start();
    }
}
