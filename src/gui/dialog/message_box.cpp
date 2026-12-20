// message_box.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2015, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neogfx/gui/dialog/message_box.hpp>

namespace neogfx
{
    message_box::message_box(string const& aTitle, const image& aIcon, string const& aText, string const& aDetailedText, standard_button aButtons) :
        dialog{ aTitle, window_style::Dialog | window_style::Modal | window_style::TitleBar | (dialog_button_box::has_reject_role(aButtons) ? window_style::Close : window_style::Invalid)},
        iLayout1{ client_layout(), alignment::Left | alignment::Top },
        iLayout2{ iLayout1 },
        iIcon{ iLayout2, aIcon },
        iLayout3{ iLayout1 },
        iText{ iLayout3, aText, text_widget_type::MultiLine },
        iDetailedText{ iLayout3, aDetailedText, text_widget_type::MultiLine, text_widget_flags::HideOnEmpty }
    {
        init();
        button_box().add_buttons(aButtons);
    }

    message_box::message_box(i_widget& aParent, string const& aTitle, const image& aIcon, string const& aText, string const& aDetailedText, standard_button aButtons) :
        dialog{ aParent, aTitle, window_style::Dialog | window_style::Modal | window_style::TitleBar | (dialog_button_box::has_reject_role(aButtons) ? window_style::Close : window_style::Invalid) },
        iLayout1{ client_layout(), alignment::Left | alignment::Top },
        iLayout2{ iLayout1 },
        iIcon{ iLayout2, aIcon },
        iLayout3{ iLayout1 },
        iText{ iLayout3, aText, text_widget_type::MultiLine },
        iDetailedText{ iLayout3, aDetailedText, text_widget_type::MultiLine, text_widget_flags::HideOnEmpty }
    {
        init();
        button_box().add_buttons(aButtons);
    }

    message_box::message_box(string const& aTitle, const image& aIcon, string const& aText, standard_button aButtons) :
        message_box{ aTitle, aIcon, aText, string{}, aButtons }
    {
    }

    message_box::message_box(i_widget& aParent, string const& aTitle, const image& aIcon, string const& aText, standard_button aButtons) :
        message_box{ aParent, aTitle, aIcon, aText, string{}, aButtons }
    {
    }

    standard_button message_box::information(string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aTitle, image{ ":/neogfx/resources/icons/information.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::information(i_widget& aParent, string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aParent, aTitle, image{ ":/neogfx/resources/icons/information.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::question(string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aTitle, image{ ":/neogfx/resources/icons/question.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::question(i_widget& aParent, string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aParent, aTitle, image{ ":/neogfx/resources/icons/question.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::stop(string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aTitle, image{ ":/neogfx/resources/icons/stop.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::stop(i_widget& aParent, string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aParent, aTitle, image{ ":/neogfx/resources/icons/stop.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }
    standard_button message_box::warning(string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aTitle, image{ ":/neogfx/resources/icons/warning.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::warning(i_widget& aParent, string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aParent, aTitle, image{ ":/neogfx/resources/icons/warning.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::error(string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aTitle, image{ ":/neogfx/resources/icons/error.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::error(i_widget& aParent, string const& aTitle, string const& aText, string const& aDetailedText, standard_button aButtons)
    {
        message_box mb{ aParent, aTitle, image{ ":/neogfx/resources/icons/error.svg" }, aText, aDetailedText, aButtons };
        mb.exec();
        return mb.response();
    }

    standard_button message_box::information(string const& aTitle, string const& aText, standard_button aButtons)
    {
        return information(aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::information(i_widget& aParent, string const& aTitle, string const& aText, standard_button aButtons)
    {
        return information(aParent, aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::question(string const& aTitle, string const& aText, standard_button aButtons)
    {
        return question(aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::question(i_widget& aParent, string const& aTitle, string const& aText, standard_button aButtons)
    {
        return question(aParent, aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::stop(string const& aTitle, string const& aText, standard_button aButtons)
    {
        return stop(aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::stop(i_widget& aParent, string const& aTitle, string const& aText, standard_button aButtons)
    {
        return stop(aParent, aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::warning(string const& aTitle, string const& aText, standard_button aButtons)
    {
        return warning(aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::warning(i_widget& aParent, string const& aTitle, string const& aText, standard_button aButtons)
    {
        return warning(aParent, aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::error(string const& aTitle, string const& aText, standard_button aButtons)
    {
        return error(aTitle, aText, string{}, aButtons);
    }

    standard_button message_box::error(i_widget& aParent, string const& aTitle, string const& aText, standard_button aButtons)
    {
        return error(aParent, aTitle, aText, string{}, aButtons);
    }

    const image_widget& message_box::icon() const
    {
        return iIcon;
    }

    image_widget& message_box::icon()
    {
        return iIcon;
    }

    const text_widget& message_box::text() const
    {
        return iText;
    }

    text_widget& message_box::text()
    {
        return iText;
    }

    const text_widget& message_box::detailed_text() const
    {
        return iDetailedText;
    }

    text_widget& message_box::detailed_text()
    {
        return iDetailedText;
    }

    bool message_box::has_response() const
    {
        return iResponse != std::nullopt;
    }

    standard_button message_box::response() const
    {
        if (has_response())
            return *iResponse;
        throw no_response();
    }

    void message_box::set_response(standard_button aResponse)
    {
        iResponse = aResponse;
    }

    dialog_result message_box::exec()
    {
        // (it starts with the focus on its default button (an accepting one, e.g. Save, OK or Yes, unless it was given another), which 
        // Return presses, rather than on whatever would take the focus first)
        try
        {
            auto const defaultButton = button_box().default_button() ? *button_box().default_button() : button_box().button_with_role(button_role::Accept);
            // (none if it has no accepting button: e.g. not a destructive one (Discard) for want of one)
            auto const role = button_box().role_of_button(defaultButton);
            if (button_box().default_button() || role == button_role::Accept || role == button_role::Yes)
            {
                auto& button = button_box().button(defaultButton);
                button_box().set_default_button(defaultButton);
                set_focused_widget(button, focus_reason::Other);
            }
        }
        catch (dialog_button_box::button_not_found const&)
        {
            // (it has no buttons)
        }
        auto result = dialog::exec();
        if (!has_response())
            set_response(button_box().button_with_role(result != dialog_result::Rejected ? button_role::Accept : button_role::Reject));
        return result;
    }

    size message_box::maximum_size(optional_size const& aAvailableSpace) const
    {
        if (dialog::has_maximum_size())
            return dialog::maximum_size(aAvailableSpace);
        return (service<i_window_manager>().desktop_rect(root()) / 2.0).ceil();
    }

    void message_box::init()
    {
        iLayout1.set_padding(neogfx::padding{ 16.0_dip, 16.0_dip } - client_layout().internal_spacing());
        iLayout1.set_spacing(size{ 16.0_dip, 16.0_dip });
        iLayout2.set_padding(neogfx::padding{});
        iLayout3.set_alignment(neogfx::alignment::Left);
        iLayout3.set_padding(neogfx::padding{});

        title_bar().title_widget().set_flags(title_bar().title_widget().flags() & ~(text_widget_flags::UseEllipsis | text_widget_flags::UseFade));

        size maxTextSize{ service<i_window_manager>().desktop_rect(root()).width() / 3.0, size::max_dimension() };
        text().set_maximum_size(maxTextSize);
        detailed_text().set_maximum_size(maxTextSize);

        text().set_alignment(neogfx::alignment::Left);
        detailed_text().set_alignment(neogfx::alignment::Left);
        text().set_font(text().font().with_style(font_style::Bold));

        icon().set_aspect_ratio(aspect_ratio::KeepExpanding);
        icon().set_fixed_size(size{ 32.0_dip, 32.0_dip });
    
        center_on_parent();
        set_ready_to_render(true);

        button_box().clicked([this](standard_button aButton)
        {
            set_response(aButton);
            set_result(dialog_result::Other);
        });
    }
}