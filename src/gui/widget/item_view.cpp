// item_view.cpp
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

#include <neolib/core/scoped.hpp>
#include <neolib/core/string_utf.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i_basic_services.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gui/widget/i_skin_manager.hpp>
#include <neogfx/gui/widget/item_view.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/spin_box.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>

namespace neogfx
{
    namespace
    {
        // The EditableWhenFocused/EditableOnInputEvent trigger flags say when a cell's in-place editor is presented;
        // Editable says whether that editor is writable (a read-only cell gets a read-only line edit for clipboard copy).
        bool cell_edit_when_focused(i_item_presentation_model const& aModel, item_presentation_model_index const& aIndex)
        {
            return (aModel.cell_flags(aIndex) & item_cell_flags::EditableWhenFocused) == item_cell_flags::EditableWhenFocused;
        }

        bool cell_edit_on_input_event(i_item_presentation_model const& aModel, item_presentation_model_index const& aIndex)
        {
            return (aModel.cell_flags(aIndex) & item_cell_flags::EditableOnInputEvent) == item_cell_flags::EditableOnInputEvent;
        }

        // the height of the row last asked for by cell_rect while an item view paints: every part of every cell of a row asks for it, 
        // and working it out (every cell of the row, through units conversions) each time was most of cell_rect's cost (kept here 
        // rather than in the view so that the view's header is unchanged)
        struct painting_row_height
        {
            item_view const* view = nullptr;
            std::uint32_t row = 0u;
            dimension height = 0.0;
        };
        thread_local painting_row_height tPaintingRowHeight;

        // where scrolling from aPosition by a page should scroll to: by no more whole items than fit in the view (e.g. three if three 
        // and a half are visible), so that the first item not entirely visible (in the direction of scrolling) becomes so
        i_scrollbar::value_type whole_item_page_position(item_view const& aView, i_scrollbar::value_type aPosition, bool aScrollDown)
        {
            scoped_units su{ aView, units::Pixels };
            auto const& model = aView.presentation_model();
            auto const page = aView.vertical_scrollbar().page();
            auto const row_at = [&](double aRowPosition) { return model.item_at(std::max(aRowPosition, 0.0), aView).first; };
            auto const row_top = [&](auto aRow) { return model.item_position(item_presentation_model_index{ aRow, 0u }, aView); };
            auto const row_bottom = [&](auto aRow) { return row_top(aRow) + model.item_height(item_presentation_model_index{ aRow, 0u }, aView); };
            double const pixel = 1.0; // (scrollbar positions are whole pixels, items' needn't be)
            double const epsilon = 0.001;
            if (aScrollDown)
            {
                // (an item taller than the view is scrolled through a page at a time)
                auto const next = row_top(row_at(aPosition + page + pixel + epsilon));
                auto const furthest = (next >= aPosition + pixel ? next : aPosition + page);
                if (furthest >= aView.vertical_scrollbar().maximum_position())
                    return furthest;
                auto const position = row_top(row_at(furthest + page + epsilon)) - page;
                return position >= aPosition + pixel ? position : furthest;
            }
            else
            {
                auto const next = row_bottom(row_at(aPosition - pixel - epsilon)) - page;
                auto const furthest = (next <= aPosition - pixel ? next : aPosition - page);
                if (furthest <= aView.vertical_scrollbar().minimum())
                    return furthest;
                auto const row = row_at(furthest);
                auto const position = (row_top(row) >= furthest - epsilon ? row_top(row) : row_bottom(row));
                return position <= aPosition - pixel ? position : furthest;
            }
        }

        // where a click on an item view's vertical scrollbar that scrolls it from aFrom to aTo should scroll it to instead, so that 
        // the item scrolled to (at the bottom of the view if scrolling down, at the top if scrolling up) is entirely visible: a 
        // click on a button scrolls to the next item that isn't; a click beside the thumb scrolls by as many whole items as fit
        i_scrollbar::value_type whole_item_scroll_position(item_view const& aView, i_scrollbar::value_type aFrom, i_scrollbar::value_type aTo)
        {
            if (!aView.has_presentation_model() || aView.presentation_model().rows() == 0)
                return aTo;
            scoped_units su{ aView, units::Pixels };
            auto const& model = aView.presentation_model();
            auto const& scrollbar = aView.vertical_scrollbar();
            auto const page = scrollbar.page();
            auto const row_at = [&](double aPosition) { return model.item_at(aPosition, aView).first; };
            auto const row_top = [&](auto aRow) { return model.item_position(item_presentation_model_index{ aRow, 0u }, aView); };
            auto const row_height = [&](auto aRow) { return model.item_height(item_presentation_model_index{ aRow, 0u }, aView); };
            double const tolerance = 1.0; // (scrollbar positions are whole pixels, items' needn't be)
            switch (scrollbar.clicked_element())
            {
            case scrollbar_element::DownButton:
                {
                    auto const row = row_at(aFrom + page + tolerance);
                    if (row_height(row) <= page)
                        return row_top(row) + row_height(row) - page;
                }
                break;
            case scrollbar_element::UpButton:
                {
                    auto const row = row_at(std::max(aFrom - tolerance, 0.0));
                    if (row_height(row) <= page)
                        return row_top(row);
                }
                break;
            case scrollbar_element::PageDownArea:
                return whole_item_page_position(aView, aFrom, true);
            case scrollbar_element::PageUpArea:
                return whole_item_page_position(aView, aFrom, false);
            default:
                break;
            }
            return aTo; // (e.g. the item is taller than the view)
        }

        // the first position at or beyond aPosition at which the item at the bottom of the view if scrolling down, at the top if 
        // scrolling up, is entirely visible
        i_scrollbar::value_type whole_item_position(item_view const& aView, i_scrollbar::value_type aPosition, bool aScrolledDown)
        {
            if (!aView.has_presentation_model() || aView.presentation_model().rows() == 0)
                return aPosition;
            scoped_units su{ aView, units::Pixels };
            auto const& model = aView.presentation_model();
            auto const page = aView.vertical_scrollbar().page();
            double const tolerance = 1.001; // (scrollbar positions are whole pixels, items' needn't be)
            auto const row = model.item_at(aScrolledDown ? std::max(aPosition + page - tolerance, 0.0) : aPosition, aView).first;
            item_presentation_model_index const index{ row, 0u };
            auto const top = model.item_position(index, aView);
            auto const height = model.item_height(index, aView);
            if (height > page)
                return aPosition;
            return aScrolledDown ? std::max(top + height - page, aPosition) : top;
        }

        thread_local bool tScrollingToWholeItem = false;
    }

    item_view::item_view(frame_style aFrameStyle, neogfx::scrollbar_style aScrollbarStyle) :
        base_type{ aScrollbarStyle, aFrameStyle }, iReadOnly{ false }, iUpdatingModels { false }, iHotTracking{ false }, iIgnoreNextMouseMove{ false }, iBeginningEdit{ false }, iEndingEdit{ false }
    {
        init();
    }

    item_view::item_view(i_widget& aParent, frame_style aFrameStyle, neogfx::scrollbar_style aScrollbarStyle) :
        base_type{ aParent, aScrollbarStyle, aFrameStyle }, iReadOnly{ false }, iUpdatingModels{ false }, iHotTracking{ false }, iIgnoreNextMouseMove{ false }, iBeginningEdit{ false }, iEndingEdit{ false }
    {
        init();
    }

    item_view::item_view(i_layout& aLayout, frame_style aFrameStyle, neogfx::scrollbar_style aScrollbarStyle) :
        base_type{ aLayout, aScrollbarStyle, aFrameStyle }, iReadOnly{ false }, iUpdatingModels{ false }, iHotTracking{ false }, iIgnoreNextMouseMove{ false }, iBeginningEdit{ false }, iEndingEdit{ false }
    {
        init();
    }

    item_view::~item_view()
    {
    }

    bool item_view::has_model() const
    {
        if (iModel)
            return true;
        else
            return false;
    }

    bool item_view::is_default_model() const
    {
        return has_model() &&
            (dynamic_cast<item_model const*>(&model()) != nullptr ||
             dynamic_cast<item_tree_model const*>(&model()) != nullptr);
    }

    const i_item_model& item_view::model() const
    {
        if (has_model())
            return *iModel;
        throw no_model();
    }

    i_item_model& item_view::model()
    {
        if (has_model())
            return *iModel;
        throw no_model();
    }

    void item_view::set_model(i_item_model& aModel)
    {
        set_model(ref_ptr<i_item_model>{ ref_ptr<i_item_model>{}, &aModel });
    }

    void item_view::set_model(i_ref_ptr<i_item_model> const& aModel)
    {
        if (iModel == aModel)
            return;
        neolib::scoped_flag sf{ iUpdatingModels };
        iModelSink.clear();
        iModel = aModel;
        if (has_model())
        {
            iModelSink += model().column_info_changed([this](item_model_index::value_type aColumnIndex) { column_info_changed(aColumnIndex); });
            iModelSink += model().item_added([this](const item_model_index& aItemIndex) { item_added(aItemIndex); });
            iModelSink += model().item_changed([this](const item_model_index& aItemIndex) { item_changed(aItemIndex); });
            iModelSink += model().item_removed([this](const item_model_index& aItemIndex) { item_removed(aItemIndex); });
            iModelSink += neolib::destroying(model(), [this]() { iModel = nullptr; });
            if (has_presentation_model())
            {
                if (presentation_model().is_item_model_related(model()))
                    presentation_model().set_item_model(model());
                else
                    set_presentation_model(ref_ptr<i_item_presentation_model>{});
            }
        }
        model_changed();
        layout_items(true);
        update();
    }

    bool item_view::has_presentation_model() const
    {
        if (iPresentationModel)
            return true;
        else
            return false;
    }

    bool item_view::is_default_presentation_model() const
    {
        return has_presentation_model() &&
            (dynamic_cast<item_presentation_model const*>(&presentation_model()) != nullptr ||
             dynamic_cast<item_tree_presentation_model const*>(&presentation_model()) != nullptr);
    }

    const i_item_presentation_model& item_view::presentation_model() const
    {
        if (has_presentation_model())
            return *iPresentationModel;
        throw no_presentation_model();
    }

    i_item_presentation_model& item_view::presentation_model()
    {
        if (has_presentation_model())
            return *iPresentationModel;
        throw no_presentation_model();
    }

    void item_view::set_presentation_model(i_item_presentation_model& aPresentationModel)
    {
        set_presentation_model(ref_ptr<i_item_presentation_model>{ aPresentationModel });
    }

    void item_view::set_presentation_model(i_ref_ptr<i_item_presentation_model> const& aPresentationModel)
    {
        if (iPresentationModel == aPresentationModel)
            return;
        neolib::scoped_flag sf{ iUpdatingModels };
        if (has_presentation_model() && presentation_model().attached())
            presentation_model().detach();
        iPresentationModelSink.clear();
        iElidedCellText.clear();
        iPresentationModel = aPresentationModel;
        if (has_presentation_model())
        {
            if (presentation_model().attached())
                presentation_model().detach();
            presentation_model().attach(ref_ptr<i_widget>{ *this });
            if (presentation_model().has_item_model())
                set_model(presentation_model().item_model());
            else if (has_model())
                presentation_model().set_item_model(model());
        }
        if (has_presentation_model() && has_selection_model())
            selection_model().set_presentation_model(*aPresentationModel);
        if (has_presentation_model())
        {
            iPresentationModelSink += presentation_model().item_model_changed([this](const i_item_model& aItemModel) { iElidedCellText.clear(); item_model_changed(aItemModel); });
            iPresentationModelSink += presentation_model().item_added([this](item_presentation_model_index const& aItemIndex) { iElidedCellText.clear(); item_added(aItemIndex); });
            iPresentationModelSink += presentation_model().item_changed([this](item_presentation_model_index const& aItemIndex) { iElidedCellText.clear(); item_changed(aItemIndex); });
            iPresentationModelSink += presentation_model().item_removing([this](item_presentation_model_index const& aItemIndex)
            {
                // (an item above those visible: keep them where they are)
                if (vertical_scrollbar().position() <= vertical_scrollbar().minimum())
                    return;
                scoped_units su{ *this, units::Pixels };
                auto const height = presentation_model().item_height(aItemIndex, *this);
                if (presentation_model().item_position(aItemIndex, *this) + height <= vertical_scrollbar().position())
                    shift_scroll_position(-height);
            });
            iPresentationModelSink += presentation_model().item_removed([this](item_presentation_model_index const& aItemIndex) { iElidedCellText.clear(); item_removed(aItemIndex); });
            // (items expanded or collapsed during an update (e.g. as the items are made) are laid out when it ends: see items_updated)
            iPresentationModelSink += presentation_model().item_expanded([this](item_presentation_model_index const& aItemIndex) { iElidedCellText.clear(); if (presentation_model().updating()) return; tree_changed(); invalidate_item(aItemIndex); update_cell_widgets(); });
            iPresentationModelSink += presentation_model().item_collapsed([this](item_presentation_model_index const& aItemIndex) { iElidedCellText.clear(); if (presentation_model().updating()) return; tree_changed(); invalidate_item(aItemIndex); update_cell_widgets(); });
            iPresentationModelSink += presentation_model().item_toggled([this](item_presentation_model_index const& aItemIndex) { update(cell_rect(aItemIndex, cell_part::Background)); });
            iPresentationModelSink += presentation_model().items_updating([this]() { /* todo: hourglass */ });
            iPresentationModelSink += presentation_model().items_updated([this]() { iElidedCellText.clear(); items_updated(); });
            iPresentationModelSink += presentation_model().items_sorting([this]() { items_sorting(); });
            iPresentationModelSink += presentation_model().items_sorted([this]() { iElidedCellText.clear(); items_sorted(); });
            iPresentationModelSink += presentation_model().items_filtering([this]() { items_filtering(); });
            iPresentationModelSink += presentation_model().items_filtered([this]() { iElidedCellText.clear(); items_filtered(); });
        }
        presentation_model_changed();
        update();
    }

    bool item_view::has_selection_model() const
    {
        if (iSelectionModel)
            return true;
        else
            return false;
    }

    const i_item_selection_model& item_view::selection_model() const
    {
        if (has_selection_model())
            return *iSelectionModel;
        throw no_selection_model();
    }

    i_item_selection_model& item_view::selection_model()
    {
        if (has_selection_model())
            return *iSelectionModel;
        throw no_selection_model();
    }

    void item_view::set_selection_model(i_item_selection_model& aSelectionModel)
    {
        set_selection_model(ref_ptr<i_item_selection_model>{ref_ptr<i_item_selection_model>{}, & aSelectionModel});
    }

    void item_view::set_selection_model(i_ref_ptr<i_item_selection_model> const& aSelectionModel)
    {
        if (iSelectionModel == aSelectionModel)
            return;
        iSelectionModelSink.clear();
        iSelectionModel = aSelectionModel;
        if (has_selection_model())
        {
            if (has_presentation_model())
                selection_model().set_presentation_model(presentation_model());
            iSelectionModelSink += selection_model().presentation_model_added([this](i_item_presentation_model& aNewModel) { presentation_model_added(aNewModel); });
            iSelectionModelSink += selection_model().presentation_model_changed([this](i_item_presentation_model& aNewModel, i_item_presentation_model& aOldModel) { presentation_model_changed(aNewModel, aOldModel); });
            iSelectionModelSink += selection_model().presentation_model_removed([this](i_item_presentation_model& aOldModel) { presentation_model_removed(aOldModel); });
            iSelectionModelSink += selection_model().mode_changed([this](item_selection_mode aNewMode) { mode_changed(aNewMode); });
            iSelectionModelSink += selection_model().current_index_changed([this](const optional_item_presentation_model_index& aCurrentIndex, const optional_item_presentation_model_index& aPreviousIndex) { current_index_changed(aCurrentIndex, aPreviousIndex); });
            iSelectionModelSink += selection_model().selection_changed([this](const item_selection& aCurrentSelection, const item_selection& aPreviousSelection) { selection_changed(aCurrentSelection, aPreviousSelection); });
            iSelectionModelSink += neolib::destroyed(selection_model(), [this]() { iSelectionModel = nullptr; });
        }
        selection_model_changed();
        layout_items(true);
        update();
    }

    std::pair<item_presentation_model_index::value_type, coordinate> item_view::first_visible_item(i_graphics_context& aGc) const
    {
        return presentation_model().item_at(vertical_scrollbar().position(), aGc);
    }

    std::pair<item_presentation_model_index::value_type, coordinate> item_view::last_visible_item(i_graphics_context& aGc) const
    {
        return presentation_model().item_at(vertical_scrollbar().position() + item_display_rect().height(), aGc);
    }

    void item_view::layout_items_completed()
    {
        base_type::layout_items_completed();
    }

    void item_view::resized()
    {
        base_type::resized();
        // (the last column can be as wide as the view: its cells' widgets are placed again)
        if (!iCellWidgets.empty())
            update_cell_widgets();
    }

    void item_view::update_cell_widgets()
    {
        // cells' widgets (e.g. drop-down lists) are children of this view placed in their cells (as an editor is); widgets of cells 
        // not present (e.g. collapsed) are hidden rather than removed (creating widgets isn't cheap) unless the presentation model 
        // no longer has them (this view's references (iCellWidgets and as a child) are then the only ones)
        std::vector<i_widget*> placed;
        if (has_presentation_model() && !presentation_model().updating())
            for (item_presentation_model_index::value_type row = 0u; row < presentation_model().rows(); ++row)
                for (std::uint32_t col = 0u; col < presentation_model().columns(); ++col)
                {
                    item_presentation_model_index const index{ row, col };
                    auto cellWidget = presentation_model().cell_widget(index);
                    if (!cellWidget)
                        continue;
                    if (!cellWidget->has_parent() || &cellWidget->parent() != this)
                        add(cellWidget);
                    if (std::find_if(iCellWidgets.begin(), iCellWidgets.end(), [&](auto const& w) { return &*w == &*cellWidget; }) == iCellWidgets.end())
                        iCellWidgets.push_back(cellWidget); // (the model may have added it to this view already)
                    // (within its row (which is tall enough for it: see basic_item_presentation_model::cell_extents) rather than overlapping 
                    // the rows either side of it as an editor does)
                    auto cellRect = cell_rect(index, cell_part::Editor);
                    auto const rowRect = cell_rect(index, cell_part::Background);
                    cellRect.y = rowRect.y;
                    cellRect.cy = rowRect.cy;
                    cellWidget->move(cellRect.position());
                    cellWidget->resize(cellRect.extents());
                    cellWidget->show();
                    placed.push_back(&*cellWidget);
                }
        for (auto existing = iCellWidgets.begin(); existing != iCellWidgets.end();)
        {
            if (std::find(placed.begin(), placed.end(), &**existing) != placed.end())
                ++existing;
            else if (existing->use_count() > 2)
            {
                (*existing)->hide();
                ++existing;
            }
            else
            {
                auto keep = *existing;
                existing = iCellWidgets.erase(existing);
                if (keep->has_parent() && &keep->parent() == this)
                    keep->parent().remove(*keep);
            }
        }
    }

    widget_part item_view::hit_test(const point& aPosition) const
    {
        if (item_display_rect().contains(aPosition))
            return widget_part{ *this, widget_part::Client };
        else
        {
            auto result = base_type::hit_test(aPosition);
            if (result.part != widget_part::Client)
                return result;
            else
                return widget_part{ *this, widget_part::NonClient };
        }
    }

    size_policy item_view::size_policy() const
    {
        if (has_size_policy())
            return base_type::size_policy();
        else if (has_fixed_size())
            return size_constraint::Fixed;
        else
            return size_constraint::Expanding;
    }

    void item_view::paint(i_graphics_context& aGc) const
    {
        base_type::paint(aGc);
        if (presentation_model().updating())
            return;
        // cell_rect needs the items' display rect, the cell spacing and the column widths for every part of every cell, and working
        // them out each time (a header's total width sums every column's width and spacing, through units conversions) was most of
        // painting's cost; none of them can change while painting, so they are worked out once
        iPaintingItemDisplayRect = item_display_rect();
        iPaintingCellSpacing = presentation_model().cell_spacing(*this);
        iPaintingColumnWidths.clear();
        for (std::uint32_t col = 0u; col < presentation_model().columns(); ++col)
            iPaintingColumnWidths.push_back(column_width(col));
        auto const endPainting = [&]()
            {
                iPaintingItemDisplayRect = std::nullopt;
                iPaintingCellSpacing = std::nullopt;
                iPaintingColumnWidths.clear();
                if (tPaintingRowHeight.view == this)
                    tPaintingRowHeight = {};
            };
        neolib::scoped_cleanup<decltype(endPainting)> sc{ endPainting };
        auto first = first_visible_item(aGc);
        bool finished = false;
        rect clipRect = default_clip_rect().intersection(item_display_rect());
        // (rows' backgrounds can extend to the right of the view even if its columns don't: see cell_rect)
        rect backgroundArea = item_display_rect();
        if (extend_row_background())
            backgroundArea.cx = std::max(backgroundArea.cx, client_rect(false).right() - backgroundArea.x);
        rect const backgroundClipRect = default_clip_rect().intersection(backgroundArea);
        for (item_presentation_model_index::value_type row = first.first; row < presentation_model().rows() && !finished; ++row)
        {
            finished = true;
            for (std::uint32_t col = 0u; col < presentation_model().columns(); ++col)
            {
                auto const itemIndex = item_presentation_model_index{ row, col };
                bool const currentCell = selection_model().has_current_index() && selection_model().current_index() == itemIndex;
                rect cellRect = cell_rect(itemIndex, aGc);
                if (cellRect.y > clipRect.bottom())
                    continue;
                finished = false;
                if (cellRect.bottom() < clipRect.y)
                    continue;
                auto const cellBackground = presentation_model().cell_background(itemIndex);
                bool const cellBackgroundGradient = std::holds_alternative<gradient>(cellBackground) && !selection_model().is_selected(itemIndex); // (selected: the selection is shown)
                optional_color cellBackgroundColor = presentation_model().cell_color(itemIndex, color_role::Background);
                bool const cellBackgroundSpecified = !!cellBackgroundColor;
                if (!cellBackgroundSpecified)
                    cellBackgroundColor = selection_model().is_selected(itemIndex) ? 
                        service<i_app>().current_style().palette().color(color_role::Selection).to_hsv().with_saturation(0.2).to_rgb<color>().with_alpha(has_focus() ? 1.0 : 0.5) : 
                        service<i_app>().current_style().palette().color(presentation_model().alternating_row_color() ? row % 2 == 0 ? color_role::Base : color_role::AlternateBase : color_role::Base);
                optional_color textColor = presentation_model().cell_color(itemIndex, color_role::Text);
                if (!textColor)
                    textColor = service<i_app>().current_style().palette().color(!cellBackgroundSpecified && selection_model().is_selected(itemIndex) ? color_role::SelectedText : color_role::Text);
                rect cellBackgroundRect = cell_rect(itemIndex, aGc, cell_part::Background);
                {
                    scoped_scissor scissor(aGc, backgroundClipRect.intersection(cellBackgroundRect));
                    if (cellBackgroundSpecified || !selection_model().is_selected(itemIndex))
                        cellBackgroundColor.value().set_alpha(has_background_opacity() ? background_opacity() : 1.0);
                    if (selection_model().is_selected(itemIndex) && (!currentCell || !editing()))
                        aGc.fill_rect(cellBackgroundRect,
                            cellBackgroundColor.value().with_combined_alpha(selection_model().has_current_index() && selection_model().current_index().row() == itemIndex.row() ?
                                1.0 : 0.5));
                    else if (cellBackgroundGradient)
                    {
                        auto cellGradient = std::get<gradient>(cellBackground);
                        cellGradient.set_bounding_box_if_none(row_rect(itemIndex));
                        aGc.fill_rect(cellBackgroundRect, cellGradient);
                    }
                    else
                        aGc.fill_rect(cellBackgroundRect, cellBackgroundColor.value());
                }
                if (model().is_tree() && col == 0u && model().has_children(presentation_model().to_item_model_index(itemIndex)))
                {
                    auto const expanderRect = cell_rect(itemIndex, aGc, cell_part::TreeExpander);
                    scoped_scissor scissor(aGc, clipRect.intersection(expanderRect));
                    thread_local struct : i_skinnable_item
                    {
                        const item_view* widget;
                        rect treeExpanderRect;
                        optional_color treeExpanderColor;
                        bool is_widget() const override
                        {
                            return true;
                        }
                        const i_widget& as_widget() const override
                        {
                            return *widget;
                        }
                        rect element_rect(skin_element aElement) const override
                        {
                            switch (aElement)
                            {
                            case skin_element::ClickableArea:
                            case skin_element::TreeExpander:
                                return treeExpanderRect;
                            default:
                                return widget->element_rect(aElement);
                            }
                        }
                        optional_color element_color(skin_element aElement) const override
                        {
                            switch (aElement)
                            {
                            case skin_element::ClickableArea:
                            case skin_element::TreeExpander:
                                return treeExpanderColor;
                            default:
                                return {};
                            }
                        }
                    } skinnableItem = {};
                    skinnableItem.widget = this;
                    skinnableItem.treeExpanderRect = expanderRect;
                    skinnableItem.treeExpanderColor = presentation_model().cell_color(itemIndex, color_role::Text);
                    service<i_skin_manager>().active_skin().draw_tree_expander(aGc, skinnableItem, presentation_model().cell_meta(itemIndex).expanded);
                }
                {
                    scoped_scissor scissor(aGc, clipRect.intersection(cellRect));
                    if (presentation_model().cell_checkable(itemIndex))
                    {
                        thread_local struct : i_skinnable_item
                        {
                            const item_view* widget;
                            rect checkBoxRect;

                            bool is_widget() const override
                            {
                                return true;
                            }

                            const i_widget& as_widget() const override
                            {
                                return *widget;
                            }

                            rect element_rect(skin_element aElement) const override
                            {
                                switch (aElement)
                                {
                                case skin_element::ClickableArea:
                                case skin_element::CheckBox:
                                    return checkBoxRect;
                                default:
                                    return widget->element_rect(aElement);
                                }
                            }
                        } skinnableItem = {};
                        skinnableItem.widget = this;
                        skinnableItem.checkBoxRect = cell_rect(itemIndex, aGc, cell_part::CheckBox);
                        service<i_skin_manager>().active_skin().draw_check_box(aGc, skinnableItem, presentation_model().cell_meta(itemIndex).checked);
                    }
                    auto const& cellImage = presentation_model().cell_image(itemIndex);
                    auto const& cellImageColor = presentation_model().cell_image_color(itemIndex);
                    if (cellImage != std::nullopt)
                        aGc.draw_texture(cell_rect(itemIndex, aGc, cell_part::Image), *cellImage, cellImageColor );
                    auto cellTextRect = cell_rect(itemIndex, aGc, cell_part::Text);
                    auto const& glyphText = presentation_model().cell_glyph_text(itemIndex);
                    if ((!editing() || editing() != itemIndex) && !presentation_model().cell_widget(itemIndex)) // (a cell's widget shows its contents)
                    {
                        auto const availableWidth = cellTextRect.width();
                        if (use_ellipsis() && availableWidth > 0.0 && aGc.glyph_text_extent(glyphText).cx > availableWidth)
                            aGc.draw_glyph_text(cellTextRect.top_left(), elided_cell_glyph_text(itemIndex, aGc, availableWidth), *textColor);
                        else
                            aGc.draw_glyph_text(cellTextRect.top_left(), glyphText, *textColor);
                    }
                }
                if (currentCell)
                {
                    scoped_scissor scissor(aGc, clipRect.intersection(cellBackgroundRect));
                    if (selection_model().current_index() != editing() && has_focus())
                        aGc.draw_focus_rect(cellBackgroundRect);
                }
            }
        }
        // cells' borders (those that have them, see i_item_presentation_model::cell_border): drawn once all cells' backgrounds are 
        // (adjacent cells' backgrounds would otherwise cover them)
        {
            scoped_scissor scissor(aGc, backgroundClipRect);
            bool bordersFinished = false;
            for (item_presentation_model_index::value_type row = first.first; row < presentation_model().rows() && !bordersFinished; ++row)
                for (std::uint32_t col = 0u; col < presentation_model().columns(); ++col)
                {
                    auto const itemIndex = item_presentation_model_index{ row, col };
                    auto const cellBackgroundRect = cell_rect(itemIndex, aGc, cell_part::Background);
                    if (cellBackgroundRect.y > backgroundClipRect.bottom())
                    {
                        bordersFinished = true;
                        break;
                    }
                    if (cellBackgroundRect.bottom() < backgroundClipRect.y)
                        continue;
                    if (auto const cellBorder = presentation_model().cell_border(itemIndex))
                        aGc.draw_rect(cellBackgroundRect, pen{ *cellBorder, 1.0 });
                }
        }
    }

    color item_view::palette_color(color_role aColorRole) const
    {
        if (has_palette_color(aColorRole))
            return base_type::palette_color(aColorRole);
        if (aColorRole == color_role::Background)
            return palette_color(color_role::Base);
        return base_type::palette_color(aColorRole);
    }

    void item_view::capture_released()
    {
        iMouseTracker = std::nullopt;
    }

    neogfx::focus_policy item_view::focus_policy() const
    {
        if (base_type::has_focus_policy())
            return base_type::focus_policy();
        auto result = base_type::focus_policy() | focus_policy::ClickTabFocus;
        if (editing())
            result |= (focus_policy::ConsumeEscapeKey | focus_policy::ConsumeReturnKey | focus_policy::ConsumeTabKey);
        return result;
    }

    void item_view::focus_gained(focus_reason aFocusReason)
    {
        base_type::focus_gained(aFocusReason);
        if (aFocusReason != focus_reason::ClickClient && aFocusReason != focus_reason::Other)
        {
            if (model().rows() > 0 && !selection_model().has_current_index())
                select(item_presentation_model_index{ 0, 0 });
        }
    }

    bool item_view::mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier)
    {
        bool const swapSenses = service<i_keyboard>().is_key_pressed(ScanCode_LSHIFT) || service<i_keyboard>().is_key_pressed(ScanCode_RSHIFT);
        auto const verticalSense = swapSenses ? mouse_wheel::Horizontal : mouse_wheel::Vertical;
        auto& scrollbar = vertical_scrollbar();
        // (as scrollable_widget scrolls, except that the glide is to where an item is entirely visible)
        auto const notches = (swapSenses ? aDelta.dx : -aDelta.dy) / 120.0;
        if ((aWheel & verticalSense) == mouse_wheel::None || !scrollbar.visible() || notches == 0.0 ||
            !has_presentation_model() || presentation_model().rows() == 0)
            return base_type::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
        bool const down = (notches > 0.0);
        auto const minimum = scrollbar.minimum();
        auto const maximum = std::ceil(scrollbar.maximum_position()); // (scrollbar positions are whole pixels)
        auto const current = (iWheelScroll && scrollbar.gliding() ? std::clamp(iWheelScroll->target, minimum, maximum) : scrollbar.position());
        if (current == (down ? maximum : minimum))
            return base_type::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier); // (nowhere to go)
        // movements smaller than a notch (e.g. a touchpad's, a high resolution wheel's) add up while gliding, rather than each scrolling
        // by at least an item (which one does if not gliding: the wheel moving always scrolls)
        bool const addUp = (std::abs(notches) < 1.0 && iWheelScroll && scrollbar.gliding() && iWheelScroll->target == current && iWheelScroll->down == down);
        auto const maxSteps = 6.0; // todo: configurable
        auto const distance = std::min(maxSteps * scrollbar.step(), std::max(scrollbar.page() - scrollbar.step(), scrollbar.step()));
        auto unaligned = (addUp ? iWheelScroll->unaligned : current);
        auto target = current;
        for (auto remaining = std::abs(notches); remaining > 0.0; remaining -= 1.0) // (notches can be coalesced)
        {
            auto const least = (addUp ? 0.0 : 3.0); // (enough pixels to reach the next item, whatever the rounding)
            auto const movement = std::max(distance * std::min(remaining, 1.0), least);
            unaligned = std::clamp(unaligned + (down ? movement : -movement), minimum, maximum);
            auto const wholeItem = whole_item_position(*this, std::ceil(unaligned), down);
            auto const page = whole_item_page_position(*this, target, down); // (no notch scrolls further than a page does)
            target = std::clamp(std::ceil(down ? std::min(wholeItem, page) : std::max(wholeItem, page)), minimum, maximum);
            if (remaining > 1.0)
                unaligned = target;
        }
        iWheelScroll = wheel_scroll{ unaligned, target, down };
        if (target != current)
            scrollbar.glide(target - current);
        auto const passOn = static_cast<mouse_wheel>(aWheel & ~verticalSense);
        if (passOn != mouse_wheel::None)
            return base_type::mouse_wheel_scrolled(passOn, aPosition, aDelta, aKeyModifier);
        return true;
    }

    void item_view::mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        base_type::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        if (aButton == mouse_button::Left)
        {
            if (!drag_drop_active() && capturing() && item_display_rect(true).contains(aPosition))
            {
                auto item = item_at(aPosition);
                if (item != std::nullopt)
                {
                    if (item->column() == 0 && model().is_tree() && cell_rect(*item, cell_part::TreeExpander).contains(aPosition))
                    {
                        end_edit(true);
                        if (presentation_model().toggle_expanded(*item))
                            return;
                    }
                    if (!cell_rect(*item, cell_part::Text).contains(aPosition))
                        end_edit(true);
                    if (presentation_model().cell_checkable(*item) && cell_rect(*item, cell_part::CheckBox).contains(aPosition))
                        iClickedCheckBox = item;
                    bool const itemWasCurrent = (selection_model().has_current_index() && selection_model().current_index() == *item);
                    select(*item, aKeyModifier);
                    bool const itemIsCurrent = (selection_model().has_current_index() && selection_model().current_index() == *item);
                    if (itemWasCurrent && itemIsCurrent)
                        iClickedItem = item;
                    if (aKeyModifier == key_modifier::None && !iClickedCheckBox && itemIsCurrent &&
                        cell_edit_when_focused(presentation_model(), *item) &&
                        (presentation_model().cell_editable(*item) || click_edits_read_only_cells()))
                        edit(*item);
                }
                else
                    end_edit(true);
                if (capturing())
                {
                    if (!iClickedCheckBox)
                    {
                        if (!drag_drop_source_enabled())
                        {
                            iMouseTracker.emplace(*this, [this, aKeyModifier](widget_timer& aTimer)
                            {
                                aTimer.again();
                                auto const pos = mouse_position();
                                auto const item = item_at(pos);
                                if (item != std::nullopt)
                                {
                                    if ((to_selection_operation(aKeyModifier) & item_selection_operation::Toggle) == item_selection_operation::Toggle)
                                        select(*item, item_selection_operation::None);
                                    else
                                        select(*item);
                                }
                            }, std::chrono::milliseconds{ 20 });
                        }
                    }
                    else
                        update(cell_rect(*iClickedCheckBox, cell_part::Background));
                }
            }
            else if (capturing() && client_rect().contains(aPosition))
            {
                end_edit(true);
                release_capture();
            }
        }
        else if (aButton == mouse_button::Right)
        {
            auto item = item_at(aPosition);
            if (item != std::nullopt)
            {
                if (!selection_model().is_selected(*item))
                    select(*item, aKeyModifier);
            }
        }
    }

    void item_view::mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        base_type::mouse_button_double_clicked(aButton, aPosition, aKeyModifier);
        if (aButton == mouse_button::Left && item_display_rect(true).contains(aPosition))
        {
            auto item = item_at(aPosition);
            if (item != std::nullopt)
            {
                if (item->column() == 0 && model().is_tree() && cell_rect(*item, cell_part::TreeExpander).contains(aPosition))
                {
                    if (presentation_model().toggle_expanded(*item))
                        return;
                }
                bool actioned = false;
                if (presentation_model().cell_checkable(*item) && cell_rect(*item, cell_part::CheckBox).contains(aPosition))
                {
                    iClickedCheckBox = item;
                    actioned = true;
                }
                bool const itemWasCurrent = (selection_model().has_current_index() && selection_model().current_index() == *item);
                if ((to_selection_operation(aKeyModifier) & item_selection_operation::Toggle) == item_selection_operation::Toggle)
                    select(*item, item_selection_operation::None);
                else
                    select(*item);
                if (!actioned && CellAction(*item) == trigger_result::Accepted)
                {
                    if (!read_only())
                        selection_model().clear_current_index();
                    actioned = true;
                }
                bool const itemIsCurrent = (selection_model().has_current_index() && selection_model().current_index() == *item);
                if (!actioned && itemIsCurrent && aKeyModifier == key_modifier::None &&
                    (presentation_model().cell_editable(*item) || click_edits_read_only_cells()))
                {
                    if (cell_edit_when_focused(presentation_model(), *item) ||
                        (itemWasCurrent && cell_edit_on_input_event(presentation_model(), *item)))
                    {
                        if (edit(*item))
                            actioned = true;
                    }
                }
                if (!actioned && model().is_tree())
                    actioned = presentation_model().toggle_expanded(*item);
            }
        }
    }

    void item_view::mouse_button_released(mouse_button aButton, const point& aPosition)
    {
        base_type::mouse_button_released(aButton, aPosition);
        if (iClickedItem != std::nullopt)
        {
            auto item = item_at(aPosition);
            if (item == iClickedItem && aButton == mouse_button::Left)
                CellClick.trigger(*item);
            bool doCheck = (item == iClickedItem && cell_rect(*item, cell_part::Text).contains(aPosition));
            iClickedItem = std::nullopt;
            if (doCheck && cell_edit_on_input_event(presentation_model(), *item) &&
                (presentation_model().cell_editable(*item) || click_edits_read_only_cells()))
                edit(*item);
        }
        if (iClickedCheckBox != std::nullopt)
        {
            auto item = item_at(aPosition);
            bool doCheck = (item == iClickedCheckBox && cell_rect(*item, cell_part::CheckBox).contains(aPosition));
            if (!doCheck)
                update(cell_rect(*iClickedCheckBox, cell_part::Background));
            iClickedCheckBox = std::nullopt;
            if (doCheck)
                presentation_model().toggle_check(*item);
        }
        if (aButton == mouse_button::Right)
        {
            auto item = item_at(aPosition);
            if (item != std::nullopt)
                CellContextMenu(*item);
        }
    }

    void item_view::mouse_moved(const point& aPosition, key_modifier aKeyModifier)
    {
        base_type::mouse_moved(aPosition, aKeyModifier);
        if (!iIgnoreNextMouseMove)
        {
            if (!drag_drop_source_enabled() && (iMouseTracker || hot_tracking()) && client_rect().contains(aPosition))
            {
                auto item = item_at(aPosition);
                if (item != std::nullopt)
                {
                    if ((to_selection_operation(aKeyModifier) & item_selection_operation::Toggle) == item_selection_operation::Toggle)
                        select(*item, item_selection_operation::None);
                    else
                        select(*item);
                }
            }
            update_hover(aPosition);
        }
        else
            iIgnoreNextMouseMove = false;
    }

    void item_view::mouse_entered(const point& aPosition)
    {
        base_type::mouse_entered(aPosition);
        update_hover(aPosition);
    }

    void item_view::mouse_left()
    {
        base_type::mouse_left();
        update_hover({});
    }

    bool item_view::key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier)
    {
        bool handled = true;
        if (selection_model().has_current_index())
        {
            item_presentation_model_index currentIndex = selection_model().current_index();
            item_presentation_model_index newIndex = currentIndex;
            switch (aScanCode)
            {
            case ScanCode_ESCAPE:
                if (editing() && editor_has_text_edit())
                {
                    auto& textEdit = editor_text_edit();
                    if (textEdit.cursor().position() == textEdit.cursor().anchor())
                    {
                        end_edit(false);
                        return true;
                    }
                    return false;
                }
                break;
            case ScanCode_RETURN:
            case ScanCode_KEYPAD_ENTER:
                if (editing())
                {
                    end_edit(true);
                    return true;
                }
                break;
            case ScanCode_TAB:
                if (editing())
                {
                    end_edit(true);
                    item_presentation_model_index originalIndex = selection_model().current_index();
                    if ((aKeyModifier & key_modifier::SHIFT) == key_modifier::None)
                        select(selection_model().relative_to_current_index(index_location::NextCell, true, true));
                    else
                        select(selection_model().relative_to_current_index(index_location::PreviousCell, true, true));
                    edit(selection_model().current_index());
                    if (editing() && editor_has_text_edit())
                    {
                        editor_text_edit().cursor().set_anchor(0);
                        editor_text_edit().cursor().set_position(editor_text_edit().text().size(), false);
                    }
                    return true;
                }
                break;
            case ScanCode_F2:
                if (editing() == std::nullopt && selection_model().has_current_index())
                    edit(selection_model().current_index());
                break;
            case ScanCode_LEFT:
                newIndex = selection_model().relative_to_current_index(index_location::CellToLeft);
                break;
            case ScanCode_RIGHT:
                newIndex = selection_model().relative_to_current_index(index_location::CellToRight);
                break;
            case ScanCode_UP:
                newIndex = selection_model().relative_to_current_index(index_location::RowAbove);
                break;
            case ScanCode_DOWN:
                newIndex = selection_model().relative_to_current_index(index_location::RowBelow);
                break;
            case ScanCode_PAGEUP:
                {
                    graphics_context gc{ *this, graphics_context::type::Unattached };
                    newIndex.set_row(
                        iPresentationModel->item_at(
                            iPresentationModel->item_position(currentIndex, gc) - 
                            item_display_rect().height() + 
                            iPresentationModel->item_height(currentIndex, gc), gc).first);
                }
                break;
            case ScanCode_PAGEDOWN:
                {
                    graphics_context gc{ *this, graphics_context::type::Unattached };
                    newIndex.set_row(
                        iPresentationModel->item_at(
                            iPresentationModel->item_position(currentIndex, gc) + 
                            item_display_rect().height(), gc).first);
                }
                break;
            case ScanCode_HOME:
                if ((aKeyModifier & key_modifier::CTRL) == key_modifier::None)
                    newIndex = selection_model().relative_to_current_index(index_location::StartOfCurrentRow);
                else
                    newIndex = selection_model().relative_to_current_index(index_location::FirstCell);
                break;
            case ScanCode_END:
                if ((aKeyModifier & key_modifier::CTRL) == key_modifier::None)
                    newIndex = selection_model().relative_to_current_index(index_location::EndOfCurrentRow);
                else
                    newIndex = selection_model().relative_to_current_index(index_location::LastCell);
                break;
            default:
                handled = base_type::key_pressed(aScanCode, aKeyCode, aKeyModifier);
                break;
            }
            if (aScanCode == ScanCode_SPACE)
                select(newIndex, aKeyModifier);
            else if (newIndex != currentIndex)
                select(newIndex, item_selection_operation::None);
        }
        else
        {
            switch (aScanCode)
            {
            case ScanCode_LEFT:
            case ScanCode_RIGHT:
            case ScanCode_UP:
            case ScanCode_DOWN:
            case ScanCode_PAGEUP:
            case ScanCode_PAGEDOWN:
            case ScanCode_HOME:
            case ScanCode_END:
                if (presentation_model().rows() > 0 && has_focus())
                    select(item_presentation_model_index{ 0, 0 });
                else
                    handled = false;
                break;
            default:
                handled = base_type::key_pressed(aScanCode, aKeyCode, aKeyModifier);
                break;
            }
        }
        return handled;
    }

    bool item_view::text_input(i_string const& aText)
    {
        bool handled = base_type::text_input(aText);
        if (editing() == std::nullopt && selection_model().has_current_index() && presentation_model().cell_editable(selection_model().current_index()) &&
            aText[0] != '\r' && aText[0] != '\n' && aText[0] != '\t')
        {
            edit(selection_model().current_index());
            if (editing())
            {
                if (editor_has_text_edit())
                {
                    editor_text_edit().set_text(aText);
                    handled = true;
                }
            }
        }
        return handled;
    }

    rect item_view::scroll_area() const
    {
        scoped_units su{ *this, units::Pixels };
        rect const result{ point{}, total_item_area(*this) };
        if (service<i_debug>().layout_item() == this)
            service<debug::logger>() << neolib::logger::severity::Error << typeid(*this).name() << ": scroll_area: " << result << std::endl;
        return result;
    }

    rect item_view::scroll_page() const
    {
        scoped_units su{ *this, units::Pixels };
        auto const result{ item_display_rect() };
        if (service<i_debug>().layout_item() == this)
            service<debug::logger>() << neolib::logger::severity::Error << typeid(*this).name() << ": scroll_page: " << result << std::endl;
        return result;
    }

    void item_view::update_scrollbar_visibility()
    {
        base_type::update_scrollbar_visibility();
        if (iItemToMakeVisible && is_valid(iItemToMakeVisible.value()))
            make_visible(iItemToMakeVisible.value());
    }

    bool item_view::update_scrollbar_visibility(usv_stage_e aStage)
    {
        scoped_units su{ *this, units::Pixels };
        switch (aStage)
        {
        case UsvStageInit:
            iOldPositionForScrollbarVisibility = size{ horizontal_scrollbar().position(), vertical_scrollbar().position() };
            vertical_scrollbar().set_step(font().height() + (has_presentation_model() ? presentation_model().cell_padding(*this).size().cy + presentation_model().cell_spacing(*this).cy : 0.0));
            horizontal_scrollbar().set_step(font().height() + (has_presentation_model() ? presentation_model().cell_padding(*this).size().cy + presentation_model().cell_spacing(*this).cy : 0.0));
            base_type::update_scrollbar_visibility(aStage);
            break;
        case UsvStageDone:
            base_type::update_scrollbar_visibility(aStage);
            vertical_scrollbar().set_position(iOldPositionForScrollbarVisibility.cy);
            horizontal_scrollbar().set_position(iOldPositionForScrollbarVisibility.cx);
            break;
        default:
            return base_type::update_scrollbar_visibility(aStage);
        }

        return true;
    }

    void item_view::scroll_page_updated()
    {
        layout_items();
    }

    bool item_view::use_scrollbar_container_updater() const
    {
        return false;
    }

    void item_view::column_info_changed(item_model_index::value_type)
    {
        layout_items(true);
        update();
        if (editing())
        {
            bool const editorReadOnly = editor_has_text_edit() && editor_text_edit().read_only();
            if (editorReadOnly == presentation_model().cell_editable(*editing()))
                end_edit(false);
        }
    }

    void item_view::item_added(const item_model_index&)
    {
    }

    void item_view::item_changed(const item_model_index&)
    {
    }

    void item_view::item_removed(const item_model_index&)
    {
    }

    void item_view::item_model_changed(const i_item_model&)
    {
        layout_items(true);
        update();
    }

    void item_view::item_added(item_presentation_model_index const& aItemIndex)
    {
        // (an item above those visible: keep them where they are)
        if (vertical_scrollbar().position() > vertical_scrollbar().minimum())
        {
            scoped_units su{ *this, units::Pixels };
            if (presentation_model().item_position(aItemIndex, *this) < vertical_scrollbar().position())
                shift_scroll_position(presentation_model().item_height(aItemIndex, *this));
        }
        invalidate_item(aItemIndex);
        // (rows after it move so any cells' widgets must too; only if there are some, so views without them don't pay for this)
        bool cellWidget = !iCellWidgets.empty();
        for (std::uint32_t col = 0u; !cellWidget && col < presentation_model().columns(); ++col)
            cellWidget = !!presentation_model().cell_widget(aItemIndex.with_column(col));
        if (cellWidget)
            update_cell_widgets();
    }

    void item_view::item_changed(item_presentation_model_index const& aItemIndex)
    {
        // a changed item (e.g. a value shown changing at a high rate) only needs repainting; only if the items' total height has changed 
        // (e.g. the item's text now has more lines) do the items need laying out again (scrollbars etc.) (a change in its column's width 
        // is handled by the header view (see header_view_updated))
        auto const totalHeight = presentation_model().total_height(*this);
        if (totalHeight != iTotalHeight)
        {
            iTotalHeight = totalHeight;
            invalidate_item(aItemIndex);
            return;
        }
        update(row_rect(aItemIndex));
    }

    void item_view::item_removed(item_presentation_model_index const& aItemIndex)
    {
        invalidate_item(aItemIndex);
        if (!iCellWidgets.empty())
            update_cell_widgets();
    }

    void item_view::items_updated()
    {
        iHoverCell = std::nullopt; // (the row it was in may have been removed)
        layout_items(true);
        update();
        update_cell_widgets();
    }

    void item_view::items_sorting()
    {
        if (selection_model().has_current_index())
            iSavedModelIndex = presentation_model().to_item_model_index(selection_model().current_index());
        end_edit(true);
        // sorting again with a predicate (e.g. as an item was added) mustn't move the items being looked at; sorting by a column (e.g. a 
        // header was clicked) reorders everything so there is nothing to keep in place
        iSortAnchor = std::nullopt;
        auto const scrollPosition = vertical_scrollbar().position();
        if (scrollPosition > vertical_scrollbar().minimum() && !presentation_model().updating() && !presentation_model().sorting_by() && 
            presentation_model().rows() != 0u)
        {
            scoped_units su{ *this, units::Pixels };
            iSortAnchor = sort_anchor{ scrollPosition, {} };
            auto const first = presentation_model().item_at(scrollPosition, *this).first;
            for (auto row = first; row < presentation_model().rows() && row < first + 3u; ++row)
            {
                item_presentation_model_index const index{ row, 0u };
                iSortAnchor->items.emplace_back(presentation_model().to_item_model_index(index), presentation_model().item_position(index, *this));
            }
        }
    }

    void item_view::shift_scroll_position(double aDelta)
    {
        // (the scrollbar's maximum isn't updated until the items are next laid out)
        auto const totalHeight = presentation_model().total_height(*this);
        if (vertical_scrollbar().maximum() < totalHeight)
            vertical_scrollbar().set_maximum(totalHeight);
        neolib::scoped_flag sf{ tScrollingToWholeItem };
        auto const shifted = vertical_scrollbar().shift(aDelta);
        if (iWheelScroll)
        {
            iWheelScroll->unaligned += shifted;
            iWheelScroll->target += shifted;
        }
    }

    void item_view::items_sorted()
    {
        if (iSortAnchor && iSortAnchor->scrollPosition == vertical_scrollbar().position())
        {
            scoped_units su{ *this, units::Pixels };
            // (one of them may be the item that was sorted to somewhere else: the others will have moved least)
            std::optional<double> delta;
            for (auto const& item : iSortAnchor->items)
                if (presentation_model().has_item_model_index(item.first))
                {
                    auto const moved = presentation_model().item_position(presentation_model().from_item_model_index(item.first), *this) - item.second;
                    if (!delta || std::abs(moved) < std::abs(*delta))
                        delta = moved;
                }
            if (delta && *delta != 0.0)
                shift_scroll_position(*delta);
        }
        iSortAnchor = std::nullopt;
        if (iSavedModelIndex != std::nullopt && presentation_model().has_item_model_index(*iSavedModelIndex))
            select(presentation_model().from_item_model_index(*iSavedModelIndex));
        iSavedModelIndex = std::nullopt;
        update();
    }

    void item_view::items_filtering()
    {
        end_edit(true);
    }

    void item_view::items_filtered()
    {
        if (presentation_model().rows() != 0)
            select(item_presentation_model_index{});
        items_updated();
    }

    void item_view::presentation_model_added(i_item_presentation_model&)
    {
    }

    void item_view::presentation_model_changed(i_item_presentation_model&, i_item_presentation_model&)
    {
    }

    void item_view::presentation_model_removed(i_item_presentation_model&)
    {
    }

    void item_view::mode_changed(item_selection_mode)
    {
    }

    void item_view::current_index_changed(const optional_item_presentation_model_index& aCurrentIndex, const optional_item_presentation_model_index& aPreviousIndex)
    {
        bool needUpdate = true;
        // (sorting clears the current index then sets it again: that mustn't undo scrolling the current item out of view)
        if (aCurrentIndex == std::nullopt && aPreviousIndex != std::nullopt && selection_model().sorting())
            iCurrentVisibleBeforeSort = is_valid(*aPreviousIndex) && is_visible(*aPreviousIndex);
        if (aCurrentIndex != std::nullopt)
        {
            if ((!selection_model().sorting() || iCurrentVisibleBeforeSort) && make_visible(*aCurrentIndex))
                needUpdate = false;
            if (!selection_model().sorting() && !selection_model().filtering())
            {
                if (aPreviousIndex != std::nullopt)
                {
                    if (editing() && cell_edit_when_focused(presentation_model(), *aCurrentIndex) && editing() != aCurrentIndex && iSavedModelIndex == std::nullopt &&
                        (presentation_model().cell_editable(*aCurrentIndex) || click_edits_read_only_cells()))
                        edit(*aCurrentIndex);
                    else if (editing())
                        end_edit(true);
                } 
            }
        }
        if (needUpdate)
            update();
    }

    void item_view::selection_changed(const item_selection&, const item_selection&)
    {
        update();
    }

    bool item_view::hot_tracking() const
    {
        return iHotTracking;
    }

    void item_view::enable_hot_tracking()
    {
        if (!iHotTracking)
        {
            iHotTracking = true;
            if (&widget_for_mouse_event(mouse_position()) == this)
                iIgnoreNextMouseMove = true;
        }
    }

    void item_view::disable_hot_tracking()
    {
        iHotTracking = false;
    }

    bool item_view::read_only() const
    {
        return iReadOnly;
    }

    void item_view::set_read_only(bool aReadOnly)
    {
        iReadOnly = aReadOnly;
    }

    bool item_view::use_ellipsis() const
    {
        return iUseEllipsis;
    }

    bool item_view::extend_row_background() const
    {
        return iExtendRowBackground;
    }

    void item_view::set_extend_row_background(bool aExtendRowBackground)
    {
        if (iExtendRowBackground != aExtendRowBackground)
        {
            iExtendRowBackground = aExtendRowBackground;
            update();
        }
    }

    bool item_view::click_edits_read_only_cells() const
    {
        return iClickEditsReadOnlyCells;
    }

    void item_view::set_click_edits_read_only_cells(bool aClickEditsReadOnlyCells)
    {
        iClickEditsReadOnlyCells = aClickEditsReadOnlyCells;
    }

    void item_view::set_use_ellipsis(bool aUseEllipsis)
    {
        if (iUseEllipsis != aUseEllipsis)
        {
            iUseEllipsis = aUseEllipsis;
            iElidedCellText.clear();
            update();
        }
    }

    bool item_view::is_valid(item_presentation_model_index const& aItemIndex) const
    {
        return aItemIndex.row() < presentation_model().rows() && aItemIndex.column() < presentation_model().columns();
    }

    bool item_view::is_visible(item_presentation_model_index const& aItemIndex, bool aPartiallyVisible) const
    {
        if (aPartiallyVisible)
            return item_display_rect().intersects(cell_rect(aItemIndex, cell_part::Background));
        else
            return item_display_rect().contains(cell_rect(aItemIndex, cell_part::Background));
    }

    bool item_view::make_visible(item_presentation_model_index const& aItemIndex)
    {
        iItemToMakeVisible = std::nullopt;
        if (!is_valid(aItemIndex))
            return false;
        bool changed = false;
        graphics_context gc{ *this, graphics_context::type::Unattached };
        auto const currentScrollPos = point{ horizontal_scrollbar().position(), vertical_scrollbar().position() };
        auto const& cellRect = cell_rect(aItemIndex, gc, cell_part::Background) + currentScrollPos;
        auto const& displayRect = item_display_rect() + currentScrollPos;
        if (cellRect.top() < displayRect.top())
            changed = vertical_scrollbar().set_position(currentScrollPos.y + (cellRect.top() - displayRect.top())) || changed;
        else if (cellRect.bottom() > displayRect.bottom() && cellRect.height() <= displayRect.height())
            changed = vertical_scrollbar().set_position(currentScrollPos.y + (cellRect.bottom() - displayRect.bottom())) || changed;
        if (cellRect.left() < displayRect.left())
            changed = horizontal_scrollbar().set_position(currentScrollPos.x + (cellRect.left() - displayRect.left())) || changed;
        else if (cellRect.right() > displayRect.right() && cellRect.width() <= displayRect.width())
            changed = horizontal_scrollbar().set_position(currentScrollPos.x + (cellRect.right() - displayRect.right())) || changed;
        // (a cell bigger than the view can only ever be partially visible: don't keep scrolling back to it)
        bool const tooBig = (cellRect.width() > displayRect.width() || cellRect.height() > displayRect.height());
        if (!is_visible(aItemIndex, tooBig))
            iItemToMakeVisible = aItemIndex;
        return changed;
    }

    const optional_item_presentation_model_index& item_view::editing() const
    {
        return iEditing;
    }

    bool item_view::edit(item_presentation_model_index const& aItemIndex)
    {
        if (read_only() || editing() == aItemIndex || beginning_edit() || ending_edit())
            return false;
        bool const cellReadOnly = !presentation_model().cell_editable(aItemIndex);
        iClickedItem = std::nullopt;
        suppress_scrollbar_visibility_updates ssvu{ *this };
        neolib::scoped_flag sf{ iBeginningEdit };
        auto modelIndex = presentation_model().to_item_model_index(aItemIndex);
        end_edit(true);
        auto const& cellInfo = model().cell_info(modelIndex);
        if (cellReadOnly || cellInfo.dataStep == neolib::none)
            iEditor = std::make_shared<item_editor<line_edit>>(*this);
        else
        {
            switch (model().cell_info(presentation_model().to_item_model_index(aItemIndex)).dataType)
            {
            case item_data_type::Int32:
                iEditor = std::make_shared<item_editor<basic_spin_box<std::int32_t>>>(*this);
                static_cast<basic_spin_box<std::int32_t>&>(editor()).set_step(static_variant_cast<std::int32_t>(cellInfo.dataStep));
                static_cast<basic_spin_box<std::int32_t>&>(editor()).set_minimum(static_variant_cast<std::int32_t>(cellInfo.dataMin));
                static_cast<basic_spin_box<std::int32_t>&>(editor()).set_maximum(static_variant_cast<std::int32_t>(cellInfo.dataMax));
                break;
            case item_data_type::UInt32:
                iEditor = std::make_shared<item_editor<basic_spin_box<std::uint32_t>>>(*this);
                static_cast<basic_spin_box<std::uint32_t>&>(editor()).set_step(static_variant_cast<std::uint32_t>(cellInfo.dataStep));
                static_cast<basic_spin_box<std::uint32_t>&>(editor()).set_minimum(static_variant_cast<std::uint32_t>(cellInfo.dataMin));
                static_cast<basic_spin_box<std::uint32_t>&>(editor()).set_maximum(static_variant_cast<std::uint32_t>(cellInfo.dataMax));
                break;
            case item_data_type::Int64:
                iEditor = std::make_shared<item_editor<basic_spin_box<std::int64_t>>>(*this);
                static_cast<basic_spin_box<std::int64_t>&>(editor()).set_step(static_variant_cast<std::int64_t>(cellInfo.dataStep));
                static_cast<basic_spin_box<std::int64_t>&>(editor()).set_minimum(static_variant_cast<std::int64_t>(cellInfo.dataMin));
                static_cast<basic_spin_box<std::int64_t>&>(editor()).set_maximum(static_variant_cast<std::int64_t>(cellInfo.dataMax));
                break;
            case item_data_type::UInt64:
                iEditor = std::make_shared<item_editor<basic_spin_box<std::uint64_t>>>(*this);
                static_cast<basic_spin_box<std::uint64_t>&>(editor()).set_step(static_variant_cast<std::uint64_t>(cellInfo.dataStep));
                static_cast<basic_spin_box<std::uint64_t>&>(editor()).set_minimum(static_variant_cast<std::uint64_t>(cellInfo.dataMin));
                static_cast<basic_spin_box<std::uint64_t>&>(editor()).set_maximum(static_variant_cast<std::uint64_t>(cellInfo.dataMax));
                break;
            case item_data_type::Float:
                iEditor = std::make_shared<item_editor<basic_spin_box<float>>>(*this);
                static_cast<basic_spin_box<float>&>(editor()).set_step(static_variant_cast<float>(cellInfo.dataStep));
                static_cast<basic_spin_box<float>&>(editor()).set_minimum(static_variant_cast<float>(cellInfo.dataMin));
                static_cast<basic_spin_box<float>&>(editor()).set_maximum(static_variant_cast<float>(cellInfo.dataMax));
                break;
            case item_data_type::Double:
                iEditor = std::make_shared<item_editor<basic_spin_box<double>>>(*this);
                static_cast<basic_spin_box<double>&>(editor()).set_step(static_variant_cast<double>(cellInfo.dataStep));
                static_cast<basic_spin_box<double>&>(editor()).set_minimum(static_variant_cast<double>(cellInfo.dataMin));
                static_cast<basic_spin_box<double>&>(editor()).set_maximum(static_variant_cast<double>(cellInfo.dataMax));
                break;
            default:
                throw unknown_editor_type();
            }
        }
        auto newIndex = presentation_model().from_item_model_index(modelIndex);
        if (!selection_model().has_current_index() || selection_model().current_index() != newIndex)
            select(newIndex);
        iEditing = newIndex;
        if (presentation_model().cell_color(newIndex, color_role::Background) != optional_color{})
            editor().set_background_color(presentation_model().cell_color(newIndex, color_role::Background));
        optional_color textColor = presentation_model().cell_color(newIndex, color_role::Text);
        if (textColor == std::nullopt)
            textColor = has_base_color() ? base_color() : service<i_app>().current_style().palette().color(color_role::Text);
        static_cast<framed_widget<>&>(editor()).set_frame_color(textColor);
        auto editorRect = cell_rect(newIndex, cell_part::Editor);
        editor().move(editorRect.position());
        editor().resize(editorRect.extents());
        if (editor_has_text_edit())
        {
            auto& textEdit = editor_text_edit();
            textEdit.set_read_only(cellReadOnly);
            if (presentation_model().cell_color(newIndex, color_role::Background) != optional_color{})
                textEdit.set_background_color(presentation_model().cell_color(newIndex, color_role::Background));
            optional_color backgroundColor = presentation_model().cell_color(newIndex, color_role::Background);
            auto cellFont = presentation_model().cell_font(newIndex);
            textEdit.set_default_style(text_edit::character_style{ cellFont ? *cellFont : presentation_model().default_font(), *textColor, backgroundColor != std::nullopt ? color_or_gradient{ *backgroundColor } : color_or_gradient{} });
            textEdit.set_text(string{ presentation_model().cell_to_string(newIndex) });
            textEdit.Focus([this, newIndex](neogfx::focus_event fe, neogfx::focus_reason)
            {
                if (fe == neogfx::focus_event::FocusLost && !has_focus() && (!root().has_focused_widget() || !root().focused_widget().is_descendent_of(*this) || !selection_model().has_current_index() || selection_model().current_index() != newIndex))
                    end_edit(true);
            });
            textEdit.Keyboard([this, &textEdit, newIndex](neogfx::keyboard_event const& ke)
            {
                if (ke.type() == neogfx::keyboard_event_type::KeyPressed && ke.scan_code() == ScanCode_ESCAPE && textEdit.cursor().position() == textEdit.cursor().anchor())
                    end_edit(false);
            });
        }
        begin_edit();
        return true;
    }

    void item_view::begin_edit()
    {
        if (editing() && !ending_edit() && editor_has_text_edit())
        {
            auto& textEdit = editor_text_edit();
            textEdit.set_focus();
            if (textEdit.client_rect().contains(textEdit.mouse_position()))
                textEdit.set_cursor_position(textEdit.mouse_position(), true, capturing());
            else
                textEdit.cursor().set_anchor(textEdit.cursor().position());
        }
    }

    void item_view::end_edit(bool aCommit)
    {
        if (!editing())
            return;
        if (aCommit && !presentation_model().cell_editable(*editing()))
            aCommit = false;
        suppress_scrollbar_visibility_updates ssvu{ *this };
        neolib::scoped_flag sf{ iEndingEdit };
        bool hadFocus = (editor().has_focus() || (has_root() && root().has_focused_widget() && root().focused_widget().is_descendent_of(editor())));
        if (aCommit)
        {
            auto modelIndex = presentation_model().to_item_model_index(*editing());
            item_cell_data cellData;
            bool error = false;
            if (editor_has_text_edit())
                cellData = presentation_model().string_to_cell_data(*editing(), editor_text_edit().text(), error);
            iEditing = std::nullopt;
            iEditor = nullptr;
            if (!error)
                model().update_cell_data(modelIndex, cellData);
            else
                service<i_basic_services>().system_beep();
        }
        else
        {
            iEditing = std::nullopt;
            iEditor = nullptr;
        }
        if (hadFocus)
            set_focus();
    }

    bool item_view::beginning_edit() const
    {
        return iBeginningEdit;
    }

    bool item_view::ending_edit() const
    {
        return iEndingEdit;
    }
    
    i_widget& item_view::editor() const
    {
        if (iEditor == nullptr)
            throw no_editor();
        return iEditor->as_widget();
    }

    bool item_view::editor_has_text_edit() const
    {
        return iEditor->has_text_edit();
    }

    text_edit& item_view::editor_text_edit() const
    {
        return iEditor->text_edit();
    }

    void item_view::enable_drag_drop_source(bool aEnable)
    {
        if (drag_drop_source_enabled() != aEnable)
        {
            base_type::enable_drag_drop_source(aEnable);
            if (drag_drop_source_enabled())
            {
                iDragDropSink = DraggingObject([&](i_drag_drop_object const&)
                {
#ifdef NEOGFX_DEBUG
                    if (service<i_debug>().item() == this)
                        service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": dragging object." << std::endl;
#endif
                    presentation_model().dragging_item()(*iDragDropItem);
                });
                iDragDropSink += DraggingCancelled([&](i_drag_drop_object const&)
                {
#ifdef NEOGFX_DEBUG
                    if (service<i_debug>().item() == this)
                        service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": dragging cancelled." << std::endl;
#endif
                    presentation_model().dragging_item_cancelled()(*iDragDropItem);
                    iDragDropItem = std::nullopt;
                });
                iDragDropSink += ObjectDroppedOnTarget([&](i_drag_drop_object const&, i_drag_drop_target& aTarget)
                {
#ifdef NEOGFX_DEBUG
                    if (service<i_debug>().item() == this)
                        service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": object dropped." << std::endl;
#endif
                    presentation_model().item_dropped()(*iDragDropItem, aTarget);
                    iDragDropItem = std::nullopt;
                });
            }
            else
            {
                iDragDropSink.clear();
            }
        }
    }

    bool item_view::is_drag_drop_object(point const& aPosition) const
    {
        if (!item_display_rect().contains(aPosition))
            return false;
        auto i = item_at(aPosition);
        return i && (presentation_model().cell_flags(*i) & item_cell_flags::Draggable) == item_cell_flags::Draggable;
    }

    i_drag_drop_object const* item_view::drag_drop_object(point const& aPosition)
    {
        if (!item_display_rect().contains(aPosition))
            return nullptr;
        auto i = item_at(aPosition);
        if (i && (presentation_model().cell_flags(*i) & item_cell_flags::Draggable) == item_cell_flags::Draggable)
        {
            iDragDropItem.emplace(*this, presentation_model(), *i);
            return &*iDragDropItem;
        }
        return nullptr;
    }

    bool item_view::updating_models() const
    {
        return iUpdatingModels;
    }


    void item_view::header_view_updated(header_view&, header_view_update_reason aUpdateReason)
    {
        if (aUpdateReason == header_view_update_reason::FullUpdate)
        {
            if (iItemToMakeVisible && is_valid(iItemToMakeVisible.value()) && is_visible(iItemToMakeVisible.value(), true))
                make_visible(iItemToMakeVisible.value());
        }
        layout_items();
        if (editing())
        {
            auto const editorRect = cell_rect(*editing(), cell_part::Editor);
            editor().move(editorRect.position());
            editor().resize(editorRect.extents());
        }
        update_cell_widgets(); // (cells' widgets are placed as the editor is)
        update(); // (its items are drawn at their columns' new widths)
    }

    rect item_view::row_rect(item_presentation_model_index const& aItemIndex) const
    {
        rect result = item_display_rect();
        result.y = presentation_model().item_position(aItemIndex, *this) - vertical_scrollbar().position();
        result.cy = presentation_model().item_height(aItemIndex, *this);
        return result;
    }

    rect item_view::cell_rect(item_presentation_model_index const& aItemIndex, cell_part aPart) const
    {
        graphics_context gc{ *this, graphics_context::type::Unattached };
        return cell_rect(aItemIndex, gc, aPart);
    }

    rect item_view::cell_rect(item_presentation_model_index const& aItemIndex, i_graphics_context& aGc, cell_part aPart) const
    {
        // (the caller's graphics context is used throughout, rather than a new one made for each part: while painting, cell_rect
        // is asked for every part of every cell)
        switch (aPart)
        {
        case cell_part::Background:
        case cell_part::Base:
            {
                // (while painting, worked out once: see paint)
                size const cellSpacing = iPaintingCellSpacing ? *iPaintingCellSpacing : presentation_model().cell_spacing(*this);
                rect const displayRect = iPaintingItemDisplayRect ? *iPaintingItemDisplayRect : item_display_rect();
                auto const columnWidth = [&](std::uint32_t aColumn)
                    {
                        return aColumn < iPaintingColumnWidths.size() ? iPaintingColumnWidths[aColumn] : column_width(aColumn);
                    };
                coordinate y = presentation_model().item_position(aItemIndex, *this);
                dimension h;
                if (iPaintingItemDisplayRect && tPaintingRowHeight.view == this && tPaintingRowHeight.row == aItemIndex.row())
                    h = tPaintingRowHeight.height;
                else
                {
                    h = presentation_model().item_height(aItemIndex, *this);
                    if (iPaintingItemDisplayRect)
                        tPaintingRowHeight = { this, static_cast<std::uint32_t>(aItemIndex.row()), h };
                }
                coordinate const indent = presentation_model().indent(aItemIndex, aGc);
                coordinate x = indent;
                if (aPart == cell_part::Background && aItemIndex.column() == 0)
                    x = 0.0;
                for (std::uint32_t col = 0; col < presentation_model().columns(); ++col)
                {
                    bool const firstColumn = (col == 0);
                    bool const lastColumn = (col == presentation_model().columns() - 1);
                    if (!firstColumn)
                        x += cellSpacing.cx;
                    else
                        x += cellSpacing.cx / 2.0;
                    if (col == aItemIndex.column())
                    {
                        x -= horizontal_scrollbar().position();
                        y -= vertical_scrollbar().position();
                        rect result{ point{x, y} + displayRect.top_left(), size{ columnWidth(col), h } };
                        switch (aPart)
                        {
                        case cell_part::Background:
                            result.inflate(size{ cellSpacing.cx / 2.0, 0.0 });
                            // (the last column's background (and border) ends where the column does: there is no spacing after it)
                            if (lastColumn)
                                result.cx -= cellSpacing.cx / 2.0;
                            break;
                        case cell_part::Base:
                            result.deflate(size{ 0.0, cellSpacing.cy / 2.0 });
                            break;
                        }
                        if (aPart != cell_part::Background)
                            result.cx -= indent;
                        if (lastColumn)
                        {
                            // (the last column's cells extend to the right of the items' area if they don't reach it but aren't cut short 
                            // by it if they go beyond it (e.g. the column has been resized wider than the view, which is scrolled across it))
                            result.cx = std::max(result.cx, displayRect.right() - result.x);
                            // (a row's background can extend to the right of the view even if its columns don't)
                            if (aPart == cell_part::Background && extend_row_background())
                                result.cx = std::max(result.cx, client_rect(false).right() - result.x);
                        }
                        return result;
                    }
                    x += columnWidth(col);
                }
                throw i_item_presentation_model::bad_index();
            }
        case cell_part::CheckBox:
            {
                auto const& cellCheckBoxSize = presentation_model().cell_check_box_size(aItemIndex, aGc);
                if (!cellCheckBoxSize)
                    throw invalid_cell_part();
                auto cellRect = cell_rect(aItemIndex, aGc);
                cellRect.indent(point{ presentation_model().cell_padding(*this).left, std::ceil((cellRect.cy - cellCheckBoxSize->cy) / 2.0) });
                cellRect.extents() = *cellCheckBoxSize;
                return cellRect;
            }
            break;
        case cell_part::TreeExpander:
            {
                auto const& cellTreeExpanderSize = presentation_model().cell_tree_expander_size(aItemIndex, aGc);
                if (!cellTreeExpanderSize)
                    throw invalid_cell_part();
                auto cellRect = cell_rect(aItemIndex, aGc);
                cellRect.indent(point{ presentation_model().cell_padding(*this).left, std::ceil((cellRect.cy - cellTreeExpanderSize->cy) / 2.0) });
                cellRect.extents() = *cellTreeExpanderSize;
                cellRect.x -= presentation_model().cell_tree_expander_size(aItemIndex, aGc)->cx;
                return cellRect;
            }
            break;
        case cell_part::Image:
            {
                auto const& cellImageSize = presentation_model().cell_image_size(aItemIndex);
                if (!cellImageSize)
                    throw invalid_cell_part();
                auto cellRect = cell_rect(aItemIndex, aGc);
                cellRect.indent(point{ presentation_model().cell_padding(*this).left, std::ceil((cellRect.cy - cellImageSize->cy) / 2.0) });
                cellRect.extents() = *cellImageSize;
                auto const& cellCheckBoxSize = presentation_model().cell_check_box_size(aItemIndex, aGc);
                if (cellCheckBoxSize)
                    cellRect.x += (cellCheckBoxSize->cx + presentation_model().cell_spacing(aGc).cx);
                return cellRect;
            }
            break;
        case cell_part::Text:
            {
                auto cellRect = cell_rect(aItemIndex, aGc);
                auto const& glyphText = presentation_model().cell_glyph_text(aItemIndex);
                auto const textHeight = std::max(glyphText.extents().cy,
                    (presentation_model().cell_font(aItemIndex) == std::nullopt ? presentation_model().default_font() : *presentation_model().cell_font(aItemIndex)).height());
                auto const textAdjust = std::floor((cellRect.height() - textHeight) / 2.0);
                cellRect.deflate(presentation_model().cell_padding(*this).left, textAdjust, presentation_model().cell_padding(*this).right, textAdjust);
                auto const& cellCheckBoxSize = presentation_model().cell_check_box_size(aItemIndex, aGc);
                if (cellCheckBoxSize)
                    cellRect.indent(point{ cellCheckBoxSize->cx + presentation_model().cell_spacing(aGc).cx, 0.0 });
                auto const& cellImageSize = presentation_model().cell_image_size(aItemIndex);
                if (cellImageSize)
                    cellRect.indent(point{ cellImageSize->cx + presentation_model().cell_spacing(aGc).cx, 0.0 });
                return cellRect;
            }
            break;
        case cell_part::Editor:
            {
                auto cellRect = cell_rect(aItemIndex, aGc);
                auto const& cellCheckBoxSize = presentation_model().cell_check_box_size(aItemIndex, aGc);
                if (cellCheckBoxSize)
                    cellRect.indent(point{ cellCheckBoxSize->cx + presentation_model().cell_spacing(aGc).cx, 0.0 });
                auto const& cellImageSize = presentation_model().cell_image_size(aItemIndex);
                if (cellImageSize)
                    cellRect.indent(point{ cellImageSize->cx + presentation_model().cell_spacing(aGc).cx, 0.0 });
                cellRect.inflate(presentation_model().cell_padding(*this));
                cellRect.inflate(size{ 1.0_dip }); // editor frame width
                bool const lastColumn = (aItemIndex.column() == presentation_model().columns() - 1);
                if (lastColumn)
                {
                    // (no further right than the items' area or, if the column goes beyond it (e.g. resized wider than the view), the 
                    // column: as wide as the column)
                    cellRect.cx += presentation_model().cell_spacing(aGc).cx;
                    auto const limit = std::max(item_display_rect().right(), cell_rect(aItemIndex, aGc).right());
                    cellRect.cx = std::min(cellRect.cx, limit - cellRect.x);
                }
                return cellRect;
            }
            break;
        }
        return rect{};
    }

    optional_item_presentation_model_index item_view::item_at(const point& aPosition, bool aIncludeEntireRow) const
    {
        scoped_units su{ *this, units::Pixels };
        if (model().rows() == 0 || !item_display_rect(true).contains(aPosition) && !capturing())
            return optional_item_presentation_model_index{};
        size const cellSpacing = presentation_model().cell_spacing(*this);
        point const adjustedPos = aPosition.max(item_display_rect().top_left()).min(item_display_rect().bottom_right() - size{ 1.0, 1.0 } );
        item_presentation_model_index const rowIndex = presentation_model().item_at(adjustedPos.y - item_display_rect().top() + vertical_scrollbar().position(), *this).first;
        item_presentation_model_index index = rowIndex;
        for (std::uint32_t col = 0; col < presentation_model().columns(); ++col) // TODO: O(n) isn't good enough if lots of columns
        {
            index.set_column(col);
            if (cell_rect(index, cell_part::Background).contains_x(adjustedPos))
            {
                if (aPosition.y < item_display_rect().top() && index.row() > 0)
                    index.set_row(index.row() - 1);
                else if (aPosition.y >= item_display_rect().bottom() && index.row() < presentation_model().rows() - 1)
                    index.set_row(index.row() + 1);
                if (aPosition.x < item_display_rect().left() && index.column() > 0)
                    index.set_column(index.column() - 1);
                else if (aPosition.x >= item_display_rect().right() && index.column() < presentation_model().columns(index.row()) - 1)
                    index.set_column(index.column() + 1);
                return index;
            }
        }
        return aIncludeEntireRow ? rowIndex : optional_item_presentation_model_index{};
    }

    void item_view::init()
    {
        set_padding(neogfx::padding{});
        iSink += service<i_app>().current_style_changed([this](style_aspect aAspect)
        {
            if ((aAspect & (style_aspect::Geometry | style_aspect::Font)) != style_aspect::None)
                if (selection_model().has_current_index())
                    make_visible(selection_model().current_index());
        });
        iSink += vertical_scrollbar().Position.changed_from_to([this](i_scrollbar::value_type const& aFrom, i_scrollbar::value_type const& aTo)
        {
            if (tScrollingToWholeItem || vertical_scrollbar().clicked_element() == scrollbar_element::None || vertical_scrollbar().gliding())
                return;
            neolib::scoped_flag sf{ tScrollingToWholeItem };
            vertical_scrollbar().set_position(whole_item_scroll_position(*this, aFrom, aTo));
            if (vertical_scrollbar().clicked_element() != scrollbar_element::Thumb) // (it glides there: the wheel carries on from there)
                iWheelScroll = wheel_scroll{ vertical_scrollbar().position(), vertical_scrollbar().position(), aTo > aFrom };
        });
    }

    neogfx::glyph_text const& item_view::elided_cell_glyph_text(item_presentation_model_index const& aItemIndex, i_graphics_context& aGc, dimension aAvailableWidth) const
    {
        // the elided text is cached here rather than in the cell's meta as the latter also determines the
        // cell's extents and hence the column width; an entry is reused only for the same width and font
        auto const& cellFont = presentation_model().cell_font(aItemIndex);
        auto const& effectiveFont = (cellFont == std::nullopt ? presentation_model().default_font() : *cellFont);
        auto existing = iElidedCellText.find(aItemIndex);
        if (existing != iElidedCellText.end() && existing->second.availableWidth == aAvailableWidth && existing->second.font == effectiveFont)
            return existing->second.text;

        char32_t constexpr ELLIPSIS = U'\x2026';

        auto const text = neolib::utf8_to_utf32(presentation_model().cell_to_string(aItemIndex).to_std_string());

        // the most characters that fit with the ellipsis in tow
        std::size_t characters = 0u;
        std::size_t lo = 0u;
        std::size_t hi = text.size();
        while (lo <= hi)
        {
            auto const candidateLength = lo + (hi - lo) / 2u;
            auto const candidate = aGc.to_glyph_text(text.substr(0u, candidateLength) + ELLIPSIS, effectiveFont);
            if (aGc.glyph_text_extent(candidate).cx <= aAvailableWidth)
            {
                characters = candidateLength;
                lo = candidateLength + 1u;
            }
            else if (candidateLength == 0u)
                break;
            else
                hi = candidateLength - 1u;
        }

        auto& entry = iElidedCellText.insert_or_assign(aItemIndex, elided_cell_text{ aAvailableWidth, effectiveFont,
            aGc.to_glyph_text(text.substr(0u, characters) + ELLIPSIS, effectiveFont) }).first->second;
        return entry.text;
    }

    void item_view::invalidate_item(item_presentation_model_index const& aItemIndex)
    {
        layout_items(true);
        update();
        if (iHoverCell && iHoverCell->row() >= aItemIndex.row())
            iHoverCell = std::nullopt;
    }

    void item_view::update_hover(const optional_point& aPosition)
    {
        auto oldHoverCell = iHoverCell;
        iHoverCell = aPosition ? item_at(*aPosition) : std::nullopt;
        if (iHoverCell != oldHoverCell || (iHoverCell && (presentation_model().cell_checkable(*iHoverCell))))
        {
            if (oldHoverCell)
                update(cell_rect(*oldHoverCell, cell_part::Background));
            if (iHoverCell)
                update(cell_rect(*iHoverCell, cell_part::Background));
        }
    }

    item_selection_operation item_view::to_selection_operation(key_modifier aKeyModifier) const
    {
        switch (selection_model().mode())
        {
        case item_selection_mode::NoSelection:
            return item_selection_operation::None;
        case item_selection_mode::SingleSelection:
            if ((aKeyModifier & key_modifier::CTRL) != key_modifier::None)
                return item_selection_operation::ClearAndToggle;
            else
                return item_selection_operation::ClearAndSelect;
            break;
        case item_selection_mode::MultipleSelection:
            // todo
            return item_selection_operation::None;
        case item_selection_mode::ExtendedSelection:
            if ((aKeyModifier & key_modifier::CTRL) != key_modifier::None)
                return item_selection_operation::Toggle;
            else
                return item_selection_operation::ClearAndSelect;
            break;
        default:
            return item_selection_operation::None;
        }
    }

    void item_view::select(item_presentation_model_index const& aItemIndex, key_modifier aKeyModifier)
    {
        auto const selectionOperation = to_selection_operation(aKeyModifier);
        select(aItemIndex, selectionOperation);
    }

    void item_view::select(item_presentation_model_index const& aItemIndex, item_selection_operation aSelectionOperation)
    {
        selection_model().set_current_index(aItemIndex);
        selection_model().select(aItemIndex, aSelectionOperation);
    }
}