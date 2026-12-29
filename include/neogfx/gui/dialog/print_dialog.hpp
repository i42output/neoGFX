// print_dialog.hpp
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

#include <map>
#include <memory>
#include <vector>

#include <neogfx/app/print.hpp>
#include <neogfx/gui/dialog/dialog.hpp>
#include <neogfx/gui/layout/grid_layout.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/widget/check_box.hpp>
#include <neogfx/gui/widget/drop_list.hpp>
#include <neogfx/gui/widget/framed_widget.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/spin_box.hpp>
#include <neogfx/gui/widget/timer.hpp>

namespace neogfx
{
    // the pages of something printable as they'll be on paper
    class print_preview : public framed_widget<>
    {
        meta_object(framed_widget<>)
    public:
        define_event(PageChanged, page_changed)
    public:
        print_preview(i_layout& aLayout, i_printable const& aPrintable, print_settings const& aSettings);
    public:
        std::uint32_t page() const;
        void set_page(std::uint32_t aPage);
        scalar zoom() const; // 1: the whole page fits
        void set_zoom(scalar aZoom);
        void pages_changed(); // the printable has been laid out again, or the settings changed
    protected:
        void paint(i_graphics_context& aGc) const override;
        void mouse_button_clicked(mouse_button aButton, point const& aPosition, key_modifier aKeyModifier) override;
        void mouse_moved(point const& aPosition, key_modifier aKeyModifier) override;
        bool mouse_wheel_scrolled(mouse_wheel aWheel, point const& aPosition, delta aDelta, key_modifier aKeyModifier) override;
    private:
        i_printable const& iPrintable;
        print_settings const& iSettings;
        std::uint32_t iPage = 0;
        scalar iZoom = 1.0;
        mutable point iOffset; // of the page's centre from the preview's
        point iDragFrom;
        mutable std::map<std::uint32_t, texture> iPictures; // of recent pages, by page
        mutable std::pair<std::uint32_t, size> iShrunkFor;
        mutable std::optional<texture> iShrunk; // the page's picture, nearer the size that it's shown at
    };

    // chooses how to print something, with a preview; Print prints it
    class print_dialog : public dialog
    {
        meta_object(dialog)
    public:
        print_dialog(i_widget& aParent, i_printable& aPrintable, print_settings const& aSettings);
        ~print_dialog();
    public:
        print_settings const& settings() const; // as chosen
    private:
        void add_row(string const& aLabel);
        void fill(drop_list& aList, std::vector<std::string> const& aItems, std::size_t aSelected, std::function<void(std::size_t)> aChosen);
        void fill_papers();
        void settings_changed(bool aLayout);
        void lay_out();
        void update_page();
        bool print();
    private:
        i_printable& iPrintable;
        print_settings iSettings;
        std::vector<printer_info> iPrinters;
        std::vector<paper_type> iPapers;
        std::vector<std::unique_ptr<label>> iLabels;
        horizontal_layout iLayout;
        vertical_layout iOptions;
        grid_layout iGrid;
        std::unique_ptr<drop_list> iPrinter;
        std::unique_ptr<drop_list> iPaper;
        std::unique_ptr<drop_list> iOrientation;
        std::unique_ptr<basic_spin_box<double>> iMargin;
        std::unique_ptr<line_edit> iPages;
        std::unique_ptr<basic_spin_box<std::int32_t>> iCopies;
        std::unique_ptr<drop_list> iSides;
        std::unique_ptr<drop_list> iMethod;
        std::unique_ptr<drop_list> iResolution;
        check_box iColor;
        vertical_layout iPreviewLayout;
        print_preview iPreview;
        horizontal_layout iNavigation;
        push_button iPrevious;
        label iPageLabel;
        push_button iNext;
        push_button iSmaller;
        push_button iBigger;
        sink iSink;
        std::map<drop_list*, ref_ptr<i_item_model>> iModels;
        bool iFilling = false;
        bool iLayoutPending = false;
        widget_timer iTimer;
    };
}
