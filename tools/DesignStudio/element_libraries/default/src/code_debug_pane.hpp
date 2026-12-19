// code_debug_pane.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2026 Leigh Johnston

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

#include <filesystem>
#include <initializer_list>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/widget/tab_page_container.hpp>
#include <neogfx/gui/widget/tab_page.hpp>
#include <neogfx/gui/widget/table_view.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/text_widget.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>
#include "native_debugger.hpp"

namespace neogfx::DesignStudio
{
    // the code debugger's panes (docked in the main window while a program is being debugged): its call stack (and why it stopped), the
    // variables of the frame selected, its watches (expressions evaluated in that frame), its threads and its breakpoints
    class code_debug_pane : public tab_page_container<>
    {
    public:
        using value = debug_value;
    public:
        define_event(FrameSelected, frame_selected, std::size_t)
        define_event(ThreadSelected, thread_selected, std::uint32_t)
        define_event(WatchAdded, watch_added, std::string const&)
        define_event(WatchRemoved, watch_removed, std::size_t)
        define_event(BreakpointAdded, breakpoint_added, std::string const&)
        define_event(BreakpointRemoved, breakpoint_removed, std::uint32_t)
        define_event(BreakpointToggled, breakpoint_toggled, std::uint32_t)
    private:
        // (a tree of values (Locals, Watch): the values expanded stay expanded (by their names' paths) as they are shown again)
        class value_table
        {
        public:
            value_table(i_layout& aLayout) :
                iView{ aLayout, true, frame_style::NoFrame }
            {
                iModel.set_column_name(0u, "Name"_t);
                iModel.set_column_name(1u, "Value"_t);
                iModel.set_column_name(2u, "Type"_t);
                iPresentation.set_item_model(iModel);
                for (item_model_index::column_type c = 0u; c < 3u; ++c)
                    iPresentation.set_column_read_only(c);
                iPresentation.set_alternating_row_color(true);
                iView.set_minimum_size(size{ 128.0_dip, 96.0_dip });
                iView.set_presentation_model(iPresentation);
                iView.column_header().set_expand_last_column(last_column_expansion::ExpandToFitView);
                iSink += iPresentation.ItemExpanded([this](item_presentation_model_index const& aIndex)
                {
                    if (auto const path = path_of(aIndex))
                        iExpanded.insert(*path);
                });
                iSink += iPresentation.ItemCollapsed([this](item_presentation_model_index const& aIndex)
                {
                    if (auto const path = path_of(aIndex))
                        iExpanded.erase(*path);
                });
            }
        public:
            table_view& view() { return iView; }
            std::optional<std::size_t> selected_row() const
            {
                if (!iView.selection_model().has_current_index())
                    return {};
                // (the top-level row that it is in: its place among the top-level rows)
                auto index = iPresentation.to_item_model_index(iView.selection_model().current_index());
                while (iModel.has_parent(index))
                    index = iModel.parent(index);
                std::size_t result = 0u;
                for (item_model_index::row_type row = 0u; row < index.row(); ++row)
                    if (!iModel.has_parent(item_model_index{ row, 0u }))
                        ++result;
                return result;
            }
            void set(std::vector<value> const& aValues)
            {
                iUpdating = true;
                {
                    scoped_item_update update{ iPresentation }; // (the view is updated once: not for each value)
                    iModel.clear();
                    iPaths.clear();
                    std::vector<std::uint32_t> collapse;
                    for (auto const& v : aValues)
                        add(std::nullopt, v, v.name, collapse);
                    // (added expanded, so a value's row is its place in iPaths; collapsed from the last back, those before it stay so)
                    for (auto row = collapse.rbegin(); row != collapse.rend(); ++row)
                        iPresentation.collapse(item_presentation_model_index{ *row, 0u });
                }
                iUpdating = false;
            }
        private:
            void add(std::optional<i_item_model::iterator> const& aParent, value const& aValue, std::string const& aPath, std::vector<std::uint32_t>& aCollapse)
            {
                iPaths.push_back(aPath);
                auto* const tag = reinterpret_cast<void*>(iPaths.size()); // (its path: iPaths[tag - 1])
                auto const node = aParent ?
                    iModel.append_item(*aParent, tag, item_cell_data{ string{ aValue.name } }) :
                    iModel.append_item(tag, item_cell_data{ string{ aValue.name } });
                iModel.insert_cell_data(node, 1u, item_cell_data{ string{ aValue.text } });
                iModel.insert_cell_data(node, 2u, item_cell_data{ string{ aValue.type } });
                if (!aValue.parts.empty() && !iExpanded.contains(aPath))
                    aCollapse.push_back(static_cast<std::uint32_t>(iPaths.size() - 1u));
                for (auto const& part : aValue.parts)
                    add(node, part, aPath + '\x1F' + part.name, aCollapse);
            }
            std::optional<std::string> path_of(item_presentation_model_index const& aIndex) const
            {
                if (iUpdating)
                    return {};
                auto const tag = reinterpret_cast<std::size_t>(iModel.item(iPresentation.to_item_model_index(aIndex)));
                if (tag == 0u || tag > iPaths.size())
                    return {};
                return iPaths[tag - 1u];
            }
        private:
            table_view iView;
            item_tree_model iModel;
            basic_item_presentation_model<item_tree_model> iPresentation;
            std::vector<std::string> iPaths;
            std::set<std::string> iExpanded;
            bool iUpdating = false;
            sink iSink;
        };
        // (a table of rows (Call Stack, Threads, Breakpoints): the row selected is reported (not as it is filled))
        class row_table
        {
        public:
            row_table(i_layout& aLayout, std::initializer_list<string> aColumns) :
                iView{ aLayout, true, frame_style::NoFrame }
            {
                item_model_index::column_type column = 0u;
                for (auto const& name : aColumns)
                    iModel.set_column_name(column++, name);
                iPresentation.set_item_model(iModel);
                for (item_model_index::column_type c = 0u; c < column; ++c)
                    iPresentation.set_column_read_only(c);
                iPresentation.set_alternating_row_color(true);
                iView.set_minimum_size(size{ 128.0_dip, 96.0_dip });
                iView.set_presentation_model(iPresentation);
                iView.column_header().set_expand_last_column(last_column_expansion::ExpandToFitView);
                iSink += iView.selection_model().current_index_changed([this](optional_item_presentation_model_index const& aCurrent, optional_item_presentation_model_index const&)
                {
                    if (!iUpdating && aCurrent)
                        RowSelected(iPresentation.to_item_model_index(*aCurrent).row());
                });
            }
        public:
            define_event(RowSelected, row_selected, std::size_t)
        public:
            table_view& view() { return iView; }
            std::optional<std::size_t> selected_row() const
            {
                if (!iView.selection_model().has_current_index())
                    return {};
                return iPresentation.to_item_model_index(iView.selection_model().current_index()).row();
            }
            void set(std::vector<std::vector<std::string>> const& aRows, std::optional<std::size_t> aSelected = {})
            {
                iUpdating = true;
                iModel.clear();
                for (auto const& row : aRows)
                {
                    auto const item = iModel.append_item(static_cast<void*>(nullptr), item_cell_data{ string{ row.empty() ? std::string{} : row[0] } });
                    for (std::size_t c = 1u; c < row.size(); ++c)
                        iModel.insert_cell_data(item, static_cast<item_model_index::column_type>(c), item_cell_data{ string{ row[c] } });
                }
                if (aSelected && *aSelected < aRows.size())
                    iView.selection_model().set_current_index(iPresentation.from_item_model_index(item_model_index{ static_cast<item_model_index::row_type>(*aSelected), 0u }));
                iUpdating = false;
            }
        private:
            table_view iView;
            item_model iModel;
            item_presentation_model iPresentation;
            bool iUpdating = false;
            sink iSink;
        };
    public:
        code_debug_pane() :
            tab_page_container<>{ false, tab_container_style::TabAlignmentBottom },
            iCallStackTab{ *this, "Call Stack"_t },
            iCallStackLayout{ iCallStackTab },
            iStatus{ iCallStackLayout },
            iCallStack{ iCallStackLayout, { "Function"_t, "Location"_t } },
            iLocalsTab{ *this, "Locals"_t },
            iLocalsLayout{ iLocalsTab },
            iLocals{ iLocalsLayout },
            iWatchTab{ *this, "Watch"_t },
            iWatchLayout{ iWatchTab },
            iWatchEntryLayout{ iWatchLayout },
            iWatchEntry{ iWatchEntryLayout },
            iAddWatch{ iWatchEntryLayout, "Add"_t },
            iRemoveWatch{ iWatchEntryLayout, "Remove"_t },
            iWatches{ iWatchLayout },
            iThreadsTab{ *this, "Threads"_t },
            iThreadsLayout{ iThreadsTab },
            iThreads{ iThreadsLayout, { "Thread"_t, "State"_t, "Location"_t } },
            iBreakpointsTab{ *this, "Breakpoints"_t },
            iBreakpointsLayout{ iBreakpointsTab },
            iBreakpointHelp{ iBreakpointsLayout, "A breakpoint: [file:]line [if condition]"_t },
            iBreakpointEntryLayout{ iBreakpointsLayout },
            iBreakpointEntry{ iBreakpointEntryLayout },
            iAddBreakpoint{ iBreakpointEntryLayout, "Add"_t },
            iRemoveBreakpoint{ iBreakpointEntryLayout, "Remove"_t },
            iToggleBreakpoint{ iBreakpointEntryLayout, "Enable/Disable"_t },
            iBreakpoints{ iBreakpointsLayout, { "Breakpoint"_t, "Condition"_t, "Hits"_t, "State"_t } }
        {
            for (i_layout* layout : std::initializer_list<i_layout*>{ &iCallStackLayout, &iLocalsLayout, &iWatchLayout, &iThreadsLayout, &iBreakpointsLayout })
            {
                layout->set_padding(neogfx::padding{});
                layout->set_spacing(size{});
            }
            iWatchEntry.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
            iBreakpointEntry.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
            iSink += iCallStack.RowSelected([this](std::size_t aRow) { FrameSelected(aRow); });
            iSink += iThreads.RowSelected([this](std::size_t aRow)
            {
                if (aRow < iThreadIds.size())
                    ThreadSelected(iThreadIds[aRow]);
            });
            iSink += iAddWatch.Clicked([this]()
            {
                auto const text = trimmed(iWatchEntry.text().to_std_string());
                if (text.empty())
                    return;
                iWatchEntry.set_text(string{});
                WatchAdded(text);
            });
            iSink += iRemoveWatch.Clicked([this]()
            {
                if (auto const row = iWatches.selected_row())
                    WatchRemoved(*row);
            });
            iSink += iAddBreakpoint.Clicked([this]()
            {
                auto const text = trimmed(iBreakpointEntry.text().to_std_string());
                if (text.empty())
                    return;
                iBreakpointEntry.set_text(string{});
                BreakpointAdded(text);
            });
            iSink += iRemoveBreakpoint.Clicked([this]()
            {
                if (auto const row = iBreakpoints.selected_row(); row && *row < iBreakpointIds.size())
                    BreakpointRemoved(iBreakpointIds[*row]);
            });
            iSink += iToggleBreakpoint.Clicked([this]()
            {
                if (auto const row = iBreakpoints.selected_row(); row && *row < iBreakpointIds.size())
                    BreakpointToggled(iBreakpointIds[*row]);
            });
            set_status({});
        }
    public:
        void set_status(std::string const& aStatus)
        {
            iStatus.set_text(string{ aStatus });
            iStatus.show(!aStatus.empty());
        }
        void set_call_stack(std::vector<std::vector<std::string>> const& aRows, std::size_t aSelected)
        {
            iCallStack.set(aRows, aSelected);
        }
        void set_locals(std::vector<value> const& aValues)
        {
            iLocals.set(aValues);
        }
        void set_watches(std::vector<value> const& aValues)
        {
            iWatches.set(aValues);
        }
        void set_threads(std::vector<std::uint32_t> const& aIds, std::vector<std::vector<std::string>> const& aRows, std::optional<std::size_t> aSelected)
        {
            iThreadIds = aIds;
            iThreads.set(aRows, aSelected);
        }
        void set_breakpoints(std::vector<debug_breakpoint> const& aBreakpoints)
        {
            iBreakpointIds.clear();
            std::vector<std::vector<std::string>> rows;
            for (auto const& b : aBreakpoints)
            {
                iBreakpointIds.push_back(b.id);
                rows.push_back({ std::filesystem::path{ std::u8string{ b.file.begin(), b.file.end() } }.filename().string() + ":" + std::to_string(b.at.value_or(b.line)), 
                    b.condition, std::to_string(b.hits), b.enabled ? "Enabled"_t.to_std_string() : "Disabled"_t.to_std_string() });
            }
            iBreakpoints.set(rows);
        }
        // (the program is running (or has ended): what it was stopped at is no longer shown)
        void clear_stop()
        {
            iCallStack.set({});
            iLocals.set({});
            iThreads.set({});
            iThreadIds.clear();
        }
        void show_breakpoints()
        {
            iBreakpointsTab.tab().select();
            iBreakpointEntry.set_focus();
        }
    private:
        static std::string trimmed(std::string const& aText)
        {
            auto const first = aText.find_first_not_of(" \t");
            if (first == std::string::npos)
                return {};
            return aText.substr(first, aText.find_last_not_of(" \t") - first + 1u);
        }
    private:
        neogfx::tab_page iCallStackTab;
        vertical_layout iCallStackLayout;
        text_widget iStatus;
        row_table iCallStack;
        neogfx::tab_page iLocalsTab;
        vertical_layout iLocalsLayout;
        value_table iLocals;
        neogfx::tab_page iWatchTab;
        vertical_layout iWatchLayout;
        horizontal_layout iWatchEntryLayout;
        line_edit iWatchEntry;
        push_button iAddWatch;
        push_button iRemoveWatch;
        value_table iWatches;
        neogfx::tab_page iThreadsTab;
        vertical_layout iThreadsLayout;
        row_table iThreads;
        std::vector<std::uint32_t> iThreadIds;
        neogfx::tab_page iBreakpointsTab;
        vertical_layout iBreakpointsLayout;
        text_widget iBreakpointHelp;
        horizontal_layout iBreakpointEntryLayout;
        line_edit iBreakpointEntry;
        push_button iAddBreakpoint;
        push_button iRemoveBreakpoint;
        push_button iToggleBreakpoint;
        row_table iBreakpoints;
        std::vector<std::uint32_t> iBreakpointIds;
        sink iSink;
    };
}
