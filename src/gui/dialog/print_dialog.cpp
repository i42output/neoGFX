// print_dialog.cpp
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

#include <algorithm>
#include <cmath>

#include <neogfx/app/file_dialog.hpp>
#include <neogfx/app/i18n.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
#include <neogfx/gui/dialog/print_dialog.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>
#include <neogfx/hid/i_surface_manager.hpp>

namespace neogfx
{
    print_preview::print_preview(i_layout& aLayout, i_printable const& aPrintable, print_settings const& aSettings) :
        framed_widget{ aLayout }, iPrintable{ aPrintable }, iSettings{ aSettings }
    {
        set_size_policy(size_constraint::Expanding);
    }

    std::uint32_t print_preview::page() const
    {
        return iPage;
    }

    void print_preview::set_page(std::uint32_t aPage)
    {
        aPage = std::min(aPage, std::max(iPrintable.page_count(), 1u) - 1u);
        if (iPage != aPage)
        {
            iPage = aPage;
            update();
            PageChanged();
        }
    }

    scalar print_preview::zoom() const
    {
        return iZoom;
    }

    void print_preview::set_zoom(scalar aZoom)
    {
        aZoom = std::clamp(aZoom, 1.0, 8.0);
        iOffset = iOffset * (aZoom / iZoom);
        iZoom = aZoom;
        update();
    }

    void print_preview::pages_changed()
    {
        iPictures.clear();
        iShrunk = std::nullopt;
        iPage = std::min(iPage, std::max(iPrintable.page_count(), 1u) - 1u);
        update();
        PageChanged();
    }

    void print_preview::paint(i_graphics_context& aGc) const
    {
        framed_widget::paint(aGc);
        if (iPrintable.page_count() == 0u)
            return;
        auto const area = client_rect(false).deflated(delta{ 12.0_dip, 12.0_dip });
        auto const sheet = to_print_layout(iSettings).extents;
        auto const scale = std::min(area.cx / sheet.cx, area.cy / sheet.cy) * iZoom;
        if (scale <= 0.0)
            return;
        auto const extents = (sheet * scale).floor();
        // (the page can be moved as far as its edges)
        point const most{ std::max(0.0, (extents.cx - area.cx) / 2.0), std::max(0.0, (extents.cy - area.cy) / 2.0) };
        iOffset = point{ std::clamp(iOffset.x, -most.x, most.x), std::clamp(iOffset.y, -most.y, most.y) };
        rect const paper{ point{ area.center().x - extents.cx / 2.0 + iOffset.x, area.center().y - extents.cy / 2.0 + iOffset.y }.floor(), extents };
        auto picture = iPictures.find(iPage);
        if (picture == iPictures.end())
        {
            if (iPictures.size() >= 4u)
                iPictures.clear(); // (they are big)
            picture = iPictures.emplace(iPage, draw_print_page(iPrintable, iSettings, iPage)).first;
            iShrunk = std::nullopt;
        }
        // drawn much smaller in one go, most of the page's dots would be missed: so it's halved until it's near the size
        if (!iShrunk || iShrunkFor != std::pair{ iPage, extents })
        {
            iShrunk = picture->second;
            iShrunkFor = { iPage, extents };
            while (iShrunk->extents().cx >= extents.cx * 2.0)
            {
                texture half = make_print_texture((iShrunk->extents() / 2.0).ceil());
                {
                    graphics_context gc{ half };
                    gc.set_logical_coordinate_system(logical_coordinate_system::AutomaticGui);
                    gc.clear(color::White);
                    gc.draw_texture(rect{ point{}, half.extents() }, *iShrunk);
                    gc.flush();
                }
                iShrunk = half;
            }
        }
        scoped_scissor scissor{ aGc, client_rect() };
        aGc.fill_rect(paper + point{ 3.0_dip, 3.0_dip }, color::Black.with_alpha(0.25));
        aGc.draw_texture(paper, *iShrunk);
    }

    void print_preview::mouse_button_clicked(mouse_button aButton, point const& aPosition, key_modifier aKeyModifier)
    {
        framed_widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        iDragFrom = aPosition;
    }

    void print_preview::mouse_moved(point const& aPosition, key_modifier aKeyModifier)
    {
        framed_widget::mouse_moved(aPosition, aKeyModifier);
        if (capturing())
        {
            iOffset = iOffset + (aPosition - iDragFrom);
            iDragFrom = aPosition;
            update();
        }
    }

    bool print_preview::mouse_wheel_scrolled(mouse_wheel aWheel, point const&, delta aDelta, key_modifier aKeyModifier)
    {
        if (aWheel != mouse_wheel::Vertical || aDelta.dy == 0.0)
            return false;
        if ((aKeyModifier & key_modifier::CTRL) != key_modifier::None)
            set_zoom(iZoom * (aDelta.dy > 0.0 ? 1.25 : 0.8));
        else if (iZoom > 1.0)
        {
            iOffset.y += aDelta.dy * 60.0_dip;
            update();
        }
        else if (aDelta.dy < 0.0)
            set_page(iPage + 1u);
        else if (iPage > 0u)
            set_page(iPage - 1u);
        return true;
    }

    print_dialog::print_dialog(i_widget& aParent, i_printable& aPrintable, print_settings const& aSettings) :
        dialog{ aParent, "Print"_t, window_style::Dialog | window_style::Modal | window_style::TitleBar | window_style::Close },
        iPrintable{ aPrintable },
        iSettings{ aSettings },
        iPrinters{ service<i_print_service>().printers() },
        iLayout{ client_layout() },
        iOptions{ iLayout },
        iGrid{ iOptions },
        iColor{ iOptions, "Colour"_t },
        iPreviewLayout{ iLayout },
        iPreview{ iPreviewLayout, aPrintable, iSettings },
        iNavigation{ iPreviewLayout },
        iPrevious{ iNavigation, "Previous"_t },
        iPageLabel{ iNavigation },
        iNext{ iNavigation, "Next"_t },
        iSmaller{ iNavigation, string{ "-" } },
        iBigger{ iNavigation, string{ "+" } },
        // (typing in a field changes the settings several times, and laying out can take a while)
        iTimer{ *this, [this](widget_timer& aTimer)
        {
            aTimer.again();
            if (iLayoutPending)
                lay_out();
        }, std::chrono::milliseconds{ 250 } }
    {
        set_standard_layout(size{ 8.0_dip, 8.0_dip }, neogfx::padding{ 12.0_dip });
        iOptions.set_size_policy(size_constraint::Minimum);
        iOptions.set_alignment(alignment::Left | alignment::Top);
        iGrid.set_alignment(alignment::Left | alignment::VCenter);
        iGrid.set_dimensions(9u, 2u);

        add_row("Printer"_t);
        iPrinter = std::make_unique<drop_list>(iGrid);
        std::vector<std::string> names;
        std::size_t selected = 0;
        for (auto const& printer : iPrinters)
        {
            if (iSettings.file.empty() && (iSettings.printer == printer.id || (iSettings.printer.empty() && printer.isDefault)))
                selected = names.size();
            names.push_back(printer.name);
        }
        if (!iSettings.file.empty())
            selected = names.size();
        names.push_back(translate("Save as PDF").to_std_string());
        iSettings.printer = (selected < iPrinters.size() ? iPrinters[selected].id : std::string{});
        fill(*iPrinter, names, selected, [this](std::size_t aIndex)
        {
            iSettings.printer = (aIndex < iPrinters.size() ? iPrinters[aIndex].id : std::string{});
            fill_papers();
            settings_changed(true);
        });
        add_row("Paper"_t);
        iPaper = std::make_unique<drop_list>(iGrid);
        fill_papers();
        add_row("Orientation"_t);
        iOrientation = std::make_unique<drop_list>(iGrid);
        fill(*iOrientation, { translate("Portrait").to_std_string(), translate("Landscape").to_std_string() }, static_cast<std::size_t>(iSettings.orientation), [this](std::size_t aIndex)
        {
            iSettings.orientation = static_cast<page_orientation>(aIndex);
            settings_changed(true);
        });
        add_row("Margins (mm)"_t);
        iMargin = std::make_unique<basic_spin_box<double>>(iGrid);
        iMargin->set_minimum(0.0);
        iMargin->set_maximum(100.0);
        iMargin->set_step(1.0);
        iMargin->set_value(iSettings.margins.left);
        iSink += iMargin->ValueChanged([this]()
        {
            iSettings.margins = neogfx::margin{ iMargin->value() };
            settings_changed(true);
        });
        add_row("Pages (e.g. 1-3, 5)"_t);
        iPages = std::make_unique<line_edit>(iGrid);
        add_row("Copies"_t);
        iCopies = std::make_unique<basic_spin_box<std::int32_t>>(iGrid);
        iCopies->set_minimum(1);
        iCopies->set_maximum(999);
        iCopies->set_step(1);
        iCopies->set_value(static_cast<std::int32_t>(iSettings.copies));
        add_row("Sides"_t);
        iSides = std::make_unique<drop_list>(iGrid);
        fill(*iSides, { translate("One side").to_std_string(), translate("Both, turned on the long edge").to_std_string(), translate("Both, turned on the short edge").to_std_string() },
            static_cast<std::size_t>(iSettings.sides), [this](std::size_t aIndex) { iSettings.sides = static_cast<print_sides>(aIndex); });
        add_row("Print as"_t);
        iMethod = std::make_unique<drop_list>(iGrid);
        fill(*iMethod, { translate("Images").to_std_string(), translate("Text and shapes").to_std_string() }, static_cast<std::size_t>(iSettings.method), [this](std::size_t aIndex)
        {
            iSettings.method = static_cast<print_method>(aIndex);
        });
        add_row("Resolution"_t);
        iResolution = std::make_unique<drop_list>(iGrid);
        fill(*iResolution, { "150 dpi", "300 dpi", "600 dpi" }, iSettings.resolution <= 150u ? 0u : iSettings.resolution <= 300u ? 1u : 2u, [this](std::size_t aIndex)
        {
            iSettings.resolution = std::array{ 150u, 300u, 600u }[std::min<std::size_t>(aIndex, 2u)];
            settings_changed(true);
        });
        iColor.set_checked(iSettings.color);

        auto const screen = service<i_surface_manager>().display(surface()).desktop_rect().extents();
        iPreview.set_minimum_size(size{ screen.cy * 0.5, screen.cy * 0.6 }.floor());
        iNavigation.set_alignment(alignment::Centre | alignment::VCenter);
        for (auto button : { &iPrevious, &iNext, &iSmaller, &iBigger })
            button->set_size_policy(size_constraint::Minimum);
        iSink += iPreview.PageChanged([this]() { update_page(); });
        iPrevious.Clicked([this]()
        {
            if (iPreview.page() > 0u)
                iPreview.set_page(iPreview.page() - 1u);
        });
        iNext.Clicked([this]() { iPreview.set_page(iPreview.page() + 1u); });
        iSmaller.Clicked([this]() { iPreview.set_zoom(iPreview.zoom() * 0.8); });
        iBigger.Clicked([this]() { iPreview.set_zoom(iPreview.zoom() * 1.25); });

        button_box().add_button(standard_button::Ok, button_role::Accept, translate("Print").to_std_string());
        button_box().add_button(standard_button::Cancel);
        iSink += TryAccept([this](bool& aCanAccept, bool aQueryOnly)
        {
            if (!aQueryOnly)
                aCanAccept = print();
        });
        lay_out();
        center_on_parent();
        set_ready_to_render(true);
    }

    print_dialog::~print_dialog()
    {
    }

    print_settings const& print_dialog::settings() const
    {
        return iSettings;
    }

    void print_dialog::add_row(string const& aLabel)
    {
        iLabels.push_back(std::make_unique<label>(iGrid, aLabel));
    }

    void print_dialog::fill(drop_list& aList, std::vector<std::string> const& aItems, std::size_t aSelected, std::function<void(std::size_t)> aChosen)
    {
        using model_type = basic_item_model<std::size_t>;
        neolib::scoped_flag sf{ iFilling };
        auto model = make_ref<model_type>();
        for (std::size_t i = 0; i < aItems.size(); ++i)
            model->insert_item(model->end(), i, string{ aItems[i] });
        bool const first = !iModels.contains(&aList);
        iModels[&aList] = model;
        aList.set_model(model);
        aList.set_presentation_model(make_ref<default_drop_list_presentation_model<model_type>>(aList, *model));
        if (!aItems.empty())
        {
            aList.selection_model().set_current_index(aList.presentation_model().from_item_model_index(item_model_index{ static_cast<item_model_index::row_type>(std::min(aSelected, aItems.size() - 1u)) }));
            aList.accept_selection();
        }
        if (first)
            iSink += aList.SelectionChanged([this, aChosen](optional_item_model_index const& aIndex)
            {
                if (!iFilling && aIndex)
                    aChosen(aIndex->row());
            });
    }

    void print_dialog::fill_papers()
    {
        auto const printer = std::find_if(iPrinters.begin(), iPrinters.end(), [&](printer_info const& p) { return p.id == iSettings.printer; });
        iPapers = (printer != iPrinters.end() && !printer->papers.empty() ? printer->papers : standard_papers());
        // (the same size, whatever a printer calls it)
        auto paper = std::find_if(iPapers.begin(), iPapers.end(), [&](paper_type const& p)
            { return std::abs(p.extents.cx - iSettings.paper.extents.cx) < 1.0 && std::abs(p.extents.cy - iSettings.paper.extents.cy) < 1.0; });
        if (paper == iPapers.end())
        {
            iPapers.insert(iPapers.begin(), iSettings.paper);
            paper = iPapers.begin();
        }
        iSettings.paper = *paper;
        std::vector<std::string> names;
        for (auto const& p : iPapers)
            names.push_back(p.name);
        fill(*iPaper, names, static_cast<std::size_t>(paper - iPapers.begin()), [this](std::size_t aIndex)
        {
            iSettings.paper = iPapers.at(aIndex);
            settings_changed(true);
        });
    }

    void print_dialog::settings_changed(bool aLayout)
    {
        if (aLayout)
            iLayoutPending = true;
    }

    void print_dialog::lay_out()
    {
        iLayoutPending = false;
        iPrintable.lay_out(to_print_layout(iSettings));
        iPreview.pages_changed();
    }

    void print_dialog::update_page()
    {
        auto const count = iPrintable.page_count();
        iPageLabel.set_text(string{ std::to_string(count == 0u ? 0u : iPreview.page() + 1u) + " / " + std::to_string(count) });
        iPrevious.enable(iPreview.page() > 0u);
        iNext.enable(iPreview.page() + 1u < count);
    }

    bool print_dialog::print()
    {
        auto settings = iSettings;
        settings.copies = static_cast<std::uint32_t>(std::max(1, iCopies->value()));
        settings.color = iColor.is_checked();
        settings.pages.clear();
        // (numbers and ranges, separated by anything)
        auto const text = iPages->text().to_std_string();
        for (std::size_t i = 0; i < text.size();)
        {
            auto const number = [&]()
            {
                std::uint32_t result = 0;
                for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i)
                    result = std::min(result * 10u + static_cast<std::uint32_t>(text[i] - '0'), 1000000u);
                return result;
            };
            if (text[i] < '0' || text[i] > '9')
            {
                ++i;
                continue;
            }
            auto const first = number();
            auto last = first;
            while (i < text.size() && text[i] == ' ')
                ++i;
            if (i < text.size() && text[i] == '-')
            {
                ++i;
                while (i < text.size() && text[i] == ' ')
                    ++i;
                last = (i < text.size() && text[i] >= '0' && text[i] <= '9' ? number() : iPrintable.page_count()); // ("3-": from there on)
            }
            settings.pages.emplace_back(std::min(first, last), std::max(first, last));
        }
        settings.file.clear();
        if (settings.printer.empty())
        {
            file_dialog_spec spec;
            spec.title = translate("Save as PDF").to_std_string();
            spec.defaultPathAndFile = (iSettings.title.empty() ? std::string{ "document" } : iSettings.title) + ".pdf";
            spec.filterPatterns = { "*.pdf" };
            spec.filterPatternDescription = "PDF";
            auto const file = save_file_dialog(*this, spec);
            if (!file)
                return false;
            settings.file = *file;
        }
        try
        {
            neogfx::print(iPrintable, settings);
        }
        catch (std::exception const& e)
        {
            message_box::error(*this, "Print"_t, string{ e.what() });
            lay_out();
            return false;
        }
        iSettings = settings;
        return true;
    }
}
