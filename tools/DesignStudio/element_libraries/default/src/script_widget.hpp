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

#include <chrono>
#include <filesystem>
#include <fstream>
#include <locale>
#include <map>
#include <mutex>
#include <optional>
#include <functional>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

#include <boost/format.hpp>

#include <neolib/core/service.hpp>
#include <neolib/core/vector.hpp>
#include <neolib/task/timer.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/app/settings.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/gui/window/window.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gui/widget/splitter.hpp>
#include <neogfx/gui/widget/toolbar.hpp>
#include <neogfx/app/action.hpp>
#include <neogfx/tools/DesignStudio/i_element.hpp>
#include <neogfx/tools/DesignStudio/i_project.hpp>
#include <neogfx/tools/DesignStudio/i_element_library.hpp>
#include <neogfx/tools/DesignStudio/script.hpp>
#include <neogfx/tools/DesignStudio/i_script_highlighter.hpp>
#include <neogfx/tools/DesignStudio/i_script_debugger.hpp>
#include <neogfx/tools/DesignStudio/settings.hpp>
#include "script_graph.hpp"
#include "code_menu.hpp"
#include "console_widget.hpp"
#include "editor_panels.hpp"

namespace neogfx::DesignStudio
{
    // a script's code (see script_widget): its editor, with a gutter (beside the text: the editor's left padding) that shows the 
    // lines' numbers and, to their left, the script's breakpoints (clicked: a breakpoint toggled on the line) and, while a program being debugged is stopped in the script, 
    // the statement that it is at (highlighted, and an arrow in the gutter)
    class script_editor : public text_edit
    {
        typedef text_edit base_type;
    public:
        using breakpoint_state = i_script_debugger::breakpoint_state;
        // (a statement: its text [first, last) (code points); top: the program's innermost frame is at it (else a frame that called it))
        struct statement
        {
            position_type first;
            position_type last;
            bool top;
        };
    public:
        define_event(GutterClicked, gutter_clicked, std::uint32_t) ///< (a line (1-based))
    private:
        static constexpr dimension BreakpointsWidth = 16.0; ///< (device-independent pixels)
        static constexpr dimension NumbersGap = 8.0;        ///< (between the line numbers and the text; device-independent pixels)
        static constexpr std::size_t MinimumDigits = 3u;    ///< (the line numbers' width: the text does not move as a short script grows)
    public:
        script_editor(i_layout& aLayout) :
            base_type{ aLayout },
            iPadding{ padding() }
        {
            set_focus_policy(focus_policy() | neogfx::focus_policy::ConsumeTabKey); // (Tab indents: see key_pressed)
            update_gutter();
            iSink += TextChanged([this]() { iLineStarts.reset(); update_gutter(); });
        }
    public:
        void set_font(optional_font const& aFont) override
        {
            base_type::set_font(aFont);
            update_gutter();
        }
        // (what Tab inserts (see key_pressed): spaces or a tab; the tab stops' spacing in characters)
        void set_indentation(bool aInsertSpaces, position_type aTabSize)
        {
            iInsertSpaces = aInsertSpaces;
            iTabSize = std::max<position_type>(aTabSize, 1);
            set_tab_stop_hint(string{ std::string(iTabSize, '0') });
        }
        // (the state of the breakpoints on a line (1-based), as the gutter shows them)
        void set_breakpoint_query(std::function<breakpoint_state(std::uint32_t)> aQuery)
        {
            iBreakpointAt = std::move(aQuery);
            update();
        }
        void set_statement(std::optional<statement> const& aStatement)
        {
            iStatement = aStatement;
            update();
        }
        // (a position's line (1-based); the position of a line's start; positions and (1-based) columns in bytes of the text (UTF-8))
        std::uint32_t line_of(position_type aPosition) const
        {
            auto const& starts = line_starts();
            return static_cast<std::uint32_t>(std::upper_bound(starts.begin(), starts.end(), aPosition) - starts.begin());
        }
        position_type line_start(std::uint32_t aLine) const
        {
            auto const& starts = line_starts();
            return starts[std::clamp<std::size_t>(aLine, 1u, starts.size()) - 1u];
        }
        position_type to_position(std::uint32_t aLine, std::uint32_t aColumn) const
        {
            auto const text = plain_text().to_std_string_view();
            auto const start = line_start(aLine);
            auto result = start;
            // (the column's byte, in the line (not past its end): its code point)
            for (auto byte = byte_of(start); aColumn > 1u && byte < text.size() && text[byte] != '\n'; --aColumn)
                if (++byte < text.size() && lead_byte(text[byte]))
                    ++result;
            return result;
        }
        std::uint32_t column_of(position_type aPosition) const
        {
            return static_cast<std::uint32_t>(byte_of(aPosition) - byte_of(line_start(line_of(aPosition))) + 1u);
        }
    protected:
        void paint(i_graphics_context& aGc) const override
        {
            base_type::paint(aGc);
            auto const inner = client_rect(false);
            auto const breakpointsWidth = dpi_scale(BreakpointsWidth);
            auto const gutterWidth = breakpointsWidth + iNumbersWidth;
            rect const gutter{ point{ inner.left() - gutterWidth, client_rect().top() }, size{ gutterWidth, client_rect().cy } };
            // (the gutter, and what is left of it, in the text's background (the text, scrolled horizontally, is not drawn there))
            auto const& paper = default_style().character().paper_color();
            aGc.fill_rect(rect{ client_rect().top_left(), point{ inner.left(), client_rect().bottom() } }, std::holds_alternative<color>(paper) ? std::get<color>(paper) : background_color());
            auto const numberColour = default_text_color().with_alpha(0.5);
            auto const& starts = line_starts();
            auto const firstVisible = line_of(document_hit_test(point{ inner.left(), inner.top() }));
            auto const statementFirst = iStatement ? line_of(iStatement->first) : 0u;
            auto const statementLast = iStatement ? std::max(statementFirst, line_of(std::max(iStatement->first, iStatement->last - 1))) : 0u;
            color const statementColour = iStatement && iStatement->top ? color{ 0xFF, 0xE0, 0x66 } : color{ 0x8C, 0xD8, 0x8C };
            for (auto line = std::max(firstVisible, 1u); line <= starts.size(); ++line)
            {
                auto const r = line_rect(starts[line - 1u]);
                if (!r || r->top() > client_rect().bottom())
                    break;
                if (r->bottom() < client_rect().top())
                    continue;
                point const centre{ gutter.left() + breakpointsWidth / 2.0, r->top() + r->cy / 2.0 };
                auto const radius = std::max(2.0, std::min(breakpointsWidth, r->cy) * 0.33);
                if (line >= statementFirst && line <= statementLast)
                    aGc.fill_rect(rect{ point{ inner.left(), r->top() }, size{ inner.cx, r->cy } }, statementColour.with_alpha(0.3));
                // (its number: right-aligned)
                string const number{ std::to_string(line) };
                auto const numberExtents = aGc.text_extent(number, font());
                aGc.draw_text(point{ inner.left() - dpi_scale(NumbersGap) - numberExtents.cx, r->top() + (r->cy - numberExtents.cy) / 2.0 }, 
                    number, font(), numberColour);
                if (iBreakpointAt)
                    switch (iBreakpointAt(line))
                    {
                    case breakpoint_state::Enabled:
                        aGc.fill_circle(centre, radius, color{ 0xE5, 0x14, 0x00 });
                        break;
                    case breakpoint_state::Disabled:
                        aGc.draw_circle(centre, radius, pen{ color{ 0xE5, 0x14, 0x00 }, std::max(1.0, dpi_scale(1.0)) });
                        break;
                    default:
                        break;
                    }
                if (line == statementFirst)
                {
                    // (the arrow: on the breakpoint, if there is one)
                    auto const half = radius * 1.1;
                    aGc.fill_triangle(
                        point{ centre.x - half, centre.y - half }, point{ centre.x + half, centre.y }, point{ centre.x - half, centre.y + half },
                        statementColour);
                    aGc.draw_triangle(
                        point{ centre.x - half, centre.y - half }, point{ centre.x + half, centre.y }, point{ centre.x - half, centre.y + half },
                        pen{ statementColour.darker(0x60), 1.0 });
                }
            }
        }
        void mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override
        {
            auto const inner = client_rect(false);
            if (aButton == mouse_button::Left && aPosition.x < inner.left() && aPosition.x >= inner.left() - dpi_scale(BreakpointsWidth) - iNumbersWidth)
            {
                // (the line beside the click)
                GutterClicked(line_of(document_hit_test(point{ inner.left(), aPosition.y })));
                return;
            }
            base_type::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        }
        bool key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override
        {
            if (aScanCode != ScanCode_TAB || (aKeyModifier & (key_modifier::CTRL | key_modifier::ALT)) != key_modifier::None)
                return base_type::key_pressed(aScanCode, aKeyCode, aKeyModifier);
            if (!read_only())
                indent((aKeyModifier & key_modifier::SHIFT) != key_modifier::None);
            return true;
        }
    private:
        // (Tab: indents the cursor to the next tab stop or, if more than one line is selected, the lines selected; Shift+Tab: unindents the 
        // cursor's line or the lines selected; with spaces or tabs: see set_indentation)
        void indent(bool aUnindent)
        {
            auto position = static_cast<position_type>(cursor().position());
            auto anchor = static_cast<position_type>(cursor().anchor());
            auto const first = std::min(position, anchor);
            auto const last = std::max(position, anchor);
            if (!aUnindent && line_of(first) == line_of(last))
            {
                position_type column = 0;
                for (auto i = line_start(line_of(first)); i < first; ++i)
                    column += (character_at(i) == U'\t' ? iTabSize - column % iTabSize : 1);
                if (first != last)
                    delete_selected();
                insert_text(string{ iInsertSpaces ? std::string(iTabSize - column % iTabSize, ' ') : std::string(1u, '\t') }, true);
                return;
            }
            // (from the last line to the first, so that the starts of the lines still to do don't move; a line that the selection ends at 
            // the start of isn't in it, and empty lines aren't indented)
            auto const starts = line_starts();
            auto const firstLine = line_of(first);
            for (auto line = line_of(first != last ? last - 1 : last); line >= firstLine; --line)
            {
                auto const start = starts[line - 1u];
                auto const at = [&](position_type aIndex) { return aIndex < static_cast<position_type>(document_length()) ? character_at(aIndex) : U'\n'; };
                position_type amount = 0;
                if (!aUnindent)
                {
                    if (at(start) == U'\n')
                        continue;
                    amount = (iInsertSpaces ? iTabSize : 1);
                    insert_text(start, string{ std::string(amount, iInsertSpaces ? ' ' : '\t') });
                }
                else
                {
                    if (at(start) == U'\t')
                        amount = -1;
                    else while (amount > -iTabSize && at(start - amount) == U' ')
                        --amount;
                    delete_text(start, start - amount);
                }
                for (auto p : { &position, &anchor })
                    if (*p > start)
                        *p = std::max(start, *p + amount);
            }
            cursor().set_anchor(anchor);
            cursor().set_position(position, false);
        }
        // (the gutter made as wide as the last line's number needs)
        void update_gutter()
        {
            auto const digits = std::max(MinimumDigits, std::to_string(line_starts().size()).size());
            iNumbersWidth = graphics_context{ *this, graphics_context::type::Unattached }.text_extent(string{ std::string(digits, '0') }, font()).cx + 
                dpi_scale(NumbersGap);
            auto gutter = iPadding;
            gutter.left += dpi_scale(BreakpointsWidth) + iNumbersWidth;
            set_padding(gutter);
        }
        static bool lead_byte(char aByte)
        {
            return (static_cast<unsigned char>(aByte) & 0xC0u) != 0x80u;
        }
        // (the byte (of the text: UTF-8) that a position's code point begins at)
        std::size_t byte_of(position_type aPosition) const
        {
            auto const text = plain_text().to_std_string_view();
            position_type character = -1;
            for (std::size_t byte = 0u; byte < text.size(); ++byte)
                if (lead_byte(text[byte]) && ++character == aPosition)
                    return byte;
            return text.size();
        }
        // (the position (code point) of each line's start)
        std::vector<position_type> const& line_starts() const
        {
            if (!iLineStarts)
            {
                iLineStarts.emplace(1u, position_type{ 0 });
                for (position_type i = 0, end = document_length(); i < end; ++i)
                    if (character_at(i) == U'\n')
                        iLineStarts->push_back(i + 1);
            }
            return *iLineStarts;
        }
    private:
        neogfx::padding iPadding;       ///< (the editor's, without the gutter)
        bool iInsertSpaces = true;
        position_type iTabSize = 4;
        dimension iNumbersWidth = 0.0;  ///< (with the gap between them and the text)
        std::function<breakpoint_state(std::uint32_t)> iBreakpointAt;
        std::optional<statement> iStatement;
        mutable std::optional<std::vector<position_type>> iLineStarts;
        sink iSink;
    };

    // a script's editor; a script file (the element's id is its path) is opened in it and, if there is a script highlighter for its 
    // language (see i_script_highlighter), syntax highlighted and outlined (its node graph, beside the code (see script_graph), shown or 
    // hidden by the toolbar's Node Graph button): on a worker thread once typing has paused, the highlighting being applied only if the 
    // text has not changed since; a script that has changed (its title is marked "*") is saved when the project is (File|Save: the project 
    // is modified when it is)
    class script_widget : public window
    {
        typedef window base_type;
    private:
        // (how long typing must pause before the script is highlighted again; how often the highlighting is checked for)
        static constexpr std::chrono::milliseconds HighlightDelay{ 400 };
        static constexpr std::chrono::milliseconds HighlightPoll{ 50 };
        using span = i_script_highlighter::span;
        using outline_node = i_script_highlighter::outline_node;
        // (the highlighting (and outlining) that the worker thread has done: of the text's version)
        struct highlighting
        {
            std::uint64_t version = 0u;
            std::optional<std::vector<span>> spans;             ///< (none: the script could not be highlighted)
            std::optional<std::vector<outline_node>> outline;   ///< (none: the script could not be outlined (e.g. it does not parse))
        };
        // (the references that the node graph wants (see script_graph::ReferencesWanted): of the name at a position of a script (as it 
        // was then); found by a worker thread (the script is compiled: see i_script_highlighter::references); none: not known)
        struct references
        {
            std::string script;
            std::uint32_t position = 0u;
            std::optional<std::vector<std::uint32_t>> found;
        };
    public:
        script_widget(i_element& aElement, i_widget& aParent, window_style aStyle) :
            window{ aParent, window_placement{ rect{ point{}, is_file(aElement.id().to_std_string()) ? size{ 1024.0_dip, 600.0_dip } : size{ 256.0_dip, 160.0_dip } } }, aStyle },
            iElement{ aElement },
            iToolbar{ client_layout() },
            iSplitter{ client_layout(), splitter_style::Horizontal | splitter_style::DrawGrip },
            iEditor{ iSplitter.layout() },
            iGraph{ iSplitter.layout() },
            iDebug{ "Debug"_t, debug_image() },
            iRun{ "Run"_t, run_image() },
            iStepInto{ "Step Into"_t, svg_image("script_step_into.svg", sStepIntoImage) },
            iStepOver{ "Step Over"_t, svg_image("script_step_over.svg", sStepOverImage) },
            iStepOut{ "Step Out"_t, svg_image("script_step_out.svg", sStepOutImage) },
            iShowGraph{ "Node Graph"_t, toolbar_image(sNodeGraphImagePattern) },
            iFitGraph{ "Zoom to Fit"_t, toolbar_image(sZoomToFitImagePattern) },
            iWrapGraph{ "Wrap Layout"_t, toolbar_image(sWrapLayoutImagePattern) },
            iResetGraph{ "Reset Layout"_t, toolbar_image(sResetLayoutImagePattern) }
        {
            set_minimum_size(size{ 256.0_dip, 160.0_dip });
            // (a script's file: once nested (MDI) in the workspace its window is put where it was, at the size it was, when it was last 
            // closed (see save_placement), else it is sized to 75% of the workspace, clear of the others in it (see 
            // editor_panels::place_editor); and where it is when it is closed is kept for when it is next opened)
            if (is_file(aElement.id().to_std_string()) && has_native_window())
            {
                iSink += native_window().added_to_nest([this]()
                {
                    auto& nest = service<i_surface_manager>().find_nest(native_window());
                    if (nest.type() != nest_type::MDI)
                        return;
                    iInWorkspace = true;
                    if (iSizedToWorkspace)
                        return;
                    iSizedToWorkspace = true;
                    auto const workspace = nest.widget().client_rect(false).extents();
                    auto const remembered = load_placement();
                    editor_panels::place_editor(*this, remembered ? remembered->extents() : workspace * 0.75, 
                        remembered ? optional_point{ remembered->top_left() } : optional_point{});
                });
                iSink += closed([this]() { save_placement(); });
            }
            title_bar().set_icon(aElement.library().element_icon(aElement.type()));
            title_bar().set_title(""_s);
            create_status_bar<neogfx::status_bar>(
                neogfx::status_bar::style::DisplayMessage | neogfx::status_bar::style::DisplaySizeGrip | neogfx::status_bar::style::BackgroundAsWindowBorder );
            iDocInfo = status_bar().add_permanent_widget<text_widget>();
            iCursorInfo = status_bar().add_permanent_widget<text_widget>();
            iDocInfo->set_font_role(font_role::StatusBar);
            iCursorInfo->set_font_role(font_role::StatusBar);
            // (the text is UTF-8; its length and the cursor's position are in characters (code points), as the editor's positions are)
            auto const lead_byte = [](char aByte) { return (static_cast<unsigned char>(aByte) & 0xC0u) != 0x80u; };
            auto text_changed = [&, lead_byte]()
            {
                auto const text = iEditor.plain_text().to_std_string_view();
                iDocInfo->set_text(string{ boost::str(boost::format("Length: %1%  Lines: %2%") %
                    std::count_if(text.begin(), text.end(), lead_byte) %
                    (std::count(text.begin(), text.end(), '\n') + 1)) });
            };
            iEditor.TextChanged(text_changed);
            auto position_changed = [&, lead_byte]()
            {
                auto const text = iEditor.plain_text().to_std_string_view();
                auto const position = iEditor.cursor().position();
                std::size_t line = 1u;
                std::size_t column = 1u;
                std::size_t character = 0u;
                for (std::size_t i = 0u; i < text.size() && character < position; ++i)
                {
                    if (!lead_byte(text[i]))
                        continue;
                    ++character;
                    if (text[i] == '\n')
                    {
                        ++line;
                        column = 1u;
                    }
                    else
                        ++column;
                }
                iCursorInfo->set_text(string{ boost::str(boost::format("Ln: %1%  Col: %2%  Pos: %3%") % line % column % (position + 1)) });
            };
            iEditor.cursor().PositionChanged(position_changed); 
            iEditor.set_word_wrap(false);
            // (the code and its node graph, side by side (the code narrower); the graph's node selected as the code's cursor moves, and the 
            // code of the graph's node selected selected; the graph's edits of the script are the editor's)
            iSplitter.set_size_policy(size_constraint::Expanding); // (a horizontal splitter's height is otherwise its minimum)
            iEditor.set_size_policy(size_constraint::Expanding); // (as the graph's: it otherwise keeps its height once the splitter has been dragged)
            iEditor.set_weight(size{ 2.0, 1.0 });
            iGraph.set_weight(size{ 3.0, 1.0 });
            // a script's file: the panes' widths as they were when the project's script editors' panes were last resized (or one was 
            // last closed)
            if (is_file(aElement.id().to_std_string()))
            {
                iPanels = editor_panels::locate(aElement.project());
                if (auto const widths = editor_panels::load(iPanels, "script"); widths.size() == 2u)
                {
                    iEditor.set_weight(size{ widths[0], 1.0 });
                    iGraph.set_weight(size{ widths[1], 1.0 });
                }
                iSink += iSplitter.Mouse([this](neogfx::mouse_event const& aEvent)
                {
                    if (aEvent.type() == neogfx::mouse_event_type::ButtonReleased)
                    {
                        iPanels = editor_panels::locate(iElement.project());
                        save_panel_widths();
                    }
                });
                // (when closed, possibly after the project (and this editor's element) have gone, e.g. as the app closes: so only 
                // what the editor keeps itself is used (see iPanels), and as the widths are only a convenience, nothing thrown is let out)
                iSink += closed([this]()
                {
                    try
                    {
                        save_panel_widths();
                    }
                    catch (...) {}
                });
            }
            iToolbar.add_action(iDebug);
            iToolbar.add_action(iRun);
            iToolbar.add_separator();
            iToolbar.add_action(iStepInto);
            iToolbar.add_action(iStepOver);
            iToolbar.add_action(iStepOut);
            iToolbar.add_separator();
            iToolbar.add_action(iShowGraph);
            iToolbar.add_action(iFitGraph);
            iToolbar.add_action(iWrapGraph);
            iToolbar.add_action(iResetGraph);
            iShowGraph.set_checkable(true);
            iShowGraph.set_checked(true);
            iShowGraph.set_tool_tip_text("Show or hide the script's node graph"_t);
            iRun.set_tool_tip_text("Run the script in a neos console, without debugging it (Ctrl+F5)"_t);
            iRun.set_enabled(false); // (unless its language is one that neos runs: see open_file)
            iSink += iRun.triggered([this]() { run(false); });
            iDebug.set_tool_tip_text("Debug the script in a neos console, or continue it if it is being debugged (F5)"_t);
            iDebug.set_enabled(false);
            iSink += iDebug.triggered([this]() 
            { 
                // (the program being debugged (stopped) continued, else the script debugged)
                if (iDebugger && iDebugger->debugging())
                    iDebugger->execute(i_script_debugger::command::Continue);
                else
                    run(true); 
            });
            // (the program being debugged stepped (see update_debug_actions))
            iStepInto.set_tool_tip_text("Step into the next statement (F11)"_t);
            iStepOver.set_tool_tip_text("Step over the next statement (F10)"_t);
            iStepOut.set_tool_tip_text("Step out of the current function (Shift+F11)"_t);
            iStepInto.set_enabled(false);
            iStepOver.set_enabled(false);
            iStepOut.set_enabled(false);
            iSink += iStepInto.triggered([this]() { step(i_script_debugger::command::StepInto); });
            iSink += iStepOver.triggered([this]() { step(i_script_debugger::command::StepOver); });
            iSink += iStepOut.triggered([this]() { step(i_script_debugger::command::StepOut); });
            iFitGraph.set_tool_tip_text("Zoom the node graph to fit"_t);
            iWrapGraph.set_tool_tip_text("Lay out the node graph left to right, then top to bottom, wrapped to fit its window at its current zoom"_t);
            iResetGraph.set_tool_tip_text("Reset the node graph to its automatic layout"_t);
            iSink += iShowGraph.checked([this]() { iGraph.show(); iFitGraph.enable(); iWrapGraph.enable(); iResetGraph.enable(); });
            iSink += iShowGraph.unchecked([this]() { iGraph.hide(); iFitGraph.disable(); iWrapGraph.disable(); iResetGraph.disable(); });
            iSink += iFitGraph.triggered([this]() { iGraph.zoom_to_fit(); });
            iSink += iWrapGraph.triggered([this]() { iGraph.wrap_layout(); });
            iSink += iResetGraph.triggered([this]() { iGraph.reset_layout(); });
            iSink += iEditor.cursor().PositionChanged([this]()
            {
                if (!iSelectingFromGraph)
                    iGraph.select_at(static_cast<script_graph::position_type>(iEditor.cursor().position()));
            });
            iSink += iGraph.NodeSelected([this](script_graph::position_type aFirst, script_graph::position_type aLast)
            {
                iSelectingFromGraph = true;
                iEditor.cursor().set_position(aLast);
                iEditor.cursor().set_position(aFirst, false);
                iSelectingFromGraph = false;
            });
            iSink += iGraph.ScriptEdit([this](script_graph::position_type aFirst, script_graph::position_type aLast, i_string const& aText)
            {
                iEditor.delete_text(aFirst, aLast);
                if (!aText.empty())
                    iEditor.insert_text(static_cast<text_edit::position_type>(aFirst), aText);
            });
            // (found by a worker thread (see poll_references): the last wanted, if more are wanted before it is free)
            iSink += iGraph.ReferencesWanted([this](i_string const& aScript, script_graph::position_type aPosition)
            {
                if (iScriptHighlighter)
                    iReferencesWanted = references{ aScript.to_std_string(), aPosition };
            });
            // (the script in the coding font (a setting))
            ref_ptr<i_settings> settings{ aElement.library().application() };
            auto& codingFont = settings->setting("environment.fonts_and_colors.coding_font"_s);
            auto coding_font_changed = [this, &codingFont]()
            {
                iEditor.set_font(neogfx::font{ codingFont.value<font_info>(true) });
                iGraph.set_font(neogfx::font{ codingFont.value<font_info>(true) });
                iGraph.refresh_layout();
            };
            iSink += codingFont.changing(coding_font_changed);
            iSink += codingFont.changed(coding_font_changed);
            coding_font_changed();
            // (what Tab inserts: settings)
            auto& insertSpaces = settings->setting("text_editor.tabs_and_indentation.insert_spaces"_s);
            auto& tabSize = settings->setting("text_editor.tabs_and_indentation.tab_size"_s);
            auto indentation_changed = [this, &insertSpaces, &tabSize]()
            {
                iEditor.set_indentation(insertSpaces.value<bool>(true), tabSize.value<std::uint32_t>(true));
            };
            iSink += insertSpaces.changing(indentation_changed);
            iSink += insertSpaces.changed(indentation_changed);
            iSink += tabSize.changing(indentation_changed);
            iSink += tabSize.changed(indentation_changed);
            indentation_changed();
            // (the graph's grid in the workspace's grid colour (a setting))
            auto& gridColour = settings->setting("environment.workspace.grid_color"_s);
            auto grid_colour_changed = [this, &gridColour]()
            {
                iGraph.set_grid_colour(gridColour.value<neogfx::gradient>(true));
            };
            iSink += gridColour.changing(grid_colour_changed);
            iSink += gridColour.changed(grid_colour_changed);
            grid_colour_changed();
            // (the toolbar's icons in the script editors' icon size (a setting))
            auto& iconSize = settings->setting("environment.toolbars.script_editor_icon_size"_s);
            auto icon_size_changed = [this, &iconSize]()
            {
                switch (iconSize.value<toolbar_icon_size>(true))
                {
                case toolbar_icon_size::Size8x8:
                    iToolbar.set_button_image_extents(size{ 8.0_dip, 8.0_dip });
                    break;
                case toolbar_icon_size::Size16x16:
                default:
                    iToolbar.set_button_image_extents(size{ 16.0_dip, 16.0_dip });
                    break;
                case toolbar_icon_size::Size24x24:
                    iToolbar.set_button_image_extents(size{ 24.0_dip, 24.0_dip });
                    break;
                case toolbar_icon_size::Size32x32:
                    iToolbar.set_button_image_extents(size{ 32.0_dip, 32.0_dip });
                    break;
                case toolbar_icon_size::Size48x48:
                    iToolbar.set_button_image_extents(size{ 48.0_dip, 48.0_dip });
                    break;
                case toolbar_icon_size::Size64x64:
                    iToolbar.set_button_image_extents(size{ 64.0_dip, 64.0_dip });
                    break;
                }
            };
            iSink += iconSize.changing(icon_size_changed);
            iSink += iconSize.changed(icon_size_changed);
            icon_size_changed();
            open_file(aElement.id().to_std_string());
            if (!iScriptHighlighter || iElement.group() == element_group::SourceFile)
            {
                // (a script that is not highlighted (nor outlined) has no node graph; nor has a source file, nor does neos run it)
                iToolbar.hide();
                iGraph.hide();
            }
            text_changed();
            position_changed();
            if (!iPath.empty())
                connect_debugger();
            // (the Code perspective, in which we are shown, if it isn't the one chosen)
            iSink += Activated([this]() { code_menu::editor_activated(iElement); });
            if (has_native_window())
                iSink += native_window().added_to_nest([this]() { code_menu::editor_activated(iElement); });
            if (!iPath.empty())
            {
                iSink += iEditor.TextChanged([this, &aElement]()
                {
                    if (!iModified)
                    {
                        iModified = true;
                        update_title();
                    }
                    if (!aElement.project().dirty())
                        aElement.project().set_dirty();
                });
                iSink += service<i_app>().action_file_save().triggered([this]()
                {
                    save_file();
                });
            }
        }
        // (closed by its title bar, or as its element is deleted: its changes, if it has any that haven't been saved, are asked about)
        void close() override
        {
            if (iModified)
                switch (editor_panels::ask_to_save(*this, iElement.project(), iPath))
                {
                case standard_button::Save:
                    save_file();
                    if (iModified)
                        return;
                    break;
                case standard_button::Discard:
                    iModified = false;
                    if (service<i_app>().in_exec())
                        update_title();
                    break;
                default:
                    return;
                }
            base_type::close();
        }
        ~script_widget()
        {
            if (!is_closed())
                save_placement();
            std::erase(editors(), this);
            if (iDebugger && iDebugger->active_script().to_std_string() == iPath)
                iDebugger->set_active_script(string{});
            if (iHighlighter.joinable())
                iHighlighter.join();
            if (iReferencer.joinable())
                iReferencer.join();
        }
    private:
        // (whether an element's id is a file's path (the window that a file is opened in is larger: its size is placed when it is made 
        // (it cannot be resized until it is nested)))
        static bool is_file(std::string const& aPath)
        {
            std::error_code ec;
            return !aPath.empty() && std::filesystem::is_regular_file(std::filesystem::path{ aPath }, ec);
        }
        // (the script's file: the element's id is its path (an element whose id is not a file's path is a new, empty, script))
        void open_file(std::string const& aPath)
        {
            if (!is_file(aPath))
                return;
            std::filesystem::path const file{ aPath };
            std::ifstream input{ file, std::ios::binary };
            std::ostringstream contents;
            contents << input.rdbuf();
            iCrLf = contents.str().find("\r\n") != std::string::npos;
            iEditor.set_plain_text(string{ contents.str() });
            iEditor.cursor().set_position(0);
            iPath = aPath;
            update_title();
            iExtension = file.extension().string();
            // (a source file's: a .h file is highlighted as C++ (a schema's extensions include it, but it is C's))
            if (iElement.group() == element_group::SourceFile && iExtension == ".h")
                iExtension = ".hpp";
            if (!neolib::services::get_service_provider().service_registered(i_script_highlighter::iid()))
                return;
            auto& highlighter = neolib::services::get_service_provider().service<i_script_highlighter>();
            if (!highlighter.can_highlight(string{ iExtension }))
                return;
            iScriptHighlighter = &highlighter;
            // (its node graph's nodes where they were dragged to (when it was last open), and kept as they are dragged)
            iGraph.set_node_layout(load_layout());
            iSink += iGraph.LayoutChanged([this]() { save_layout(); });
            // (it can be run (its syntax errors, if any, are neos's to report when it is compiled: the highlighter's grammar, which the 
            // node graph's outline comes from, need not be all of the language's))
            iRun.set_enabled(iElement.group() == element_group::Script);
            iLastEdit = std::chrono::steady_clock::now() - HighlightDelay; // (the file as opened: highlighted straight away)
            iSink += iEditor.TextChanged([this]()
            {
                ++iVersion;
                iLastEdit = std::chrono::steady_clock::now();
                iGraph.script_changed();
            });
            iHighlightPoller.emplace(neolib::service<neolib::i_async_task>(), [this](neolib::callback_timer& aTimer)
            {
                poll_highlighting();
                aTimer.again();
            }, HighlightPoll);
        }
        // (a script's node graph's layout (where its nodes have been dragged to: see script_graph::node_layout), kept between sessions in 
        // a file of its own, in the app's data folder (by its path), as lines: a header, its path, then each node's offset and key)
        static constexpr std::string_view LayoutHeader = "DesignStudio script graph layout 1";
        std::string canonical_path() const
        {
            std::error_code ec;
            auto const canonical = std::filesystem::canonical(std::filesystem::path{ iPath }, ec);
            auto const path = (ec ? std::filesystem::path{ iPath } : canonical).generic_u8string();
            return std::string{ path.begin(), path.end() };
        }
        std::filesystem::path layout_file() const
        {
            std::uint64_t hash = 14695981039346656037ull; // (FNV-1a: the same in every build)
            for (unsigned char ch : canonical_path())
            {
                hash ^= ch;
                hash *= 1099511628211ull;
            }
            std::ostringstream name;
            name << std::hex << hash << ".layout";
            return std::filesystem::path{ service<i_app>().info().data_folder().to_std_string() } / "script graphs" / name.str();
        }
        std::map<std::u32string, point> load_layout() const
        {
            std::map<std::u32string, point> result;
            std::ifstream input{ layout_file(), std::ios::binary };
            std::string line;
            if (!std::getline(input, line) || line != LayoutHeader || !std::getline(input, line) || line != canonical_path())
                return result;
            while (std::getline(input, line))
            {
                std::istringstream entry{ line };
                entry.imbue(std::locale::classic());
                point offset;
                if (!(entry >> offset.x >> offset.y) || entry.get() != ' ')
                    continue;
                std::string key;
                for (char ch; entry.get(ch);)
                    key += (ch == '\\' && entry.get(ch)) ? (ch == 'n' ? '\n' : ch == 'r' ? '\r' : ch) : ch;
                result[neolib::utf8_to_utf32(key)] = offset;
            }
            return result;
        }
        // (if it cannot be written, the layout is not kept: it is only a convenience)
        void save_layout() const
        {
            auto const layout = iGraph.node_layout();
            auto const file = layout_file();
            std::error_code ec;
            if (layout.empty())
            {
                std::filesystem::remove(file, ec);
                return;
            }
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream output{ file, std::ios::binary | std::ios::trunc };
            output.imbue(std::locale::classic());
            output.precision(10);
            output << LayoutHeader << '\n' << canonical_path() << '\n';
            for (auto const& [key, offset] : layout)
            {
                output << offset.x << ' ' << offset.y << ' ';
                for (char ch : neolib::utf32_to_utf8(key))
                    output << (ch == '\\' ? "\\\\" : ch == '\n' ? "\\n" : ch == '\r' ? "\\r" : std::string(1, ch));
                output << '\n';
            }
        }
        // (not while its node graph is hidden: its code's pane is then the window's width)
        void save_panel_widths()
        {
            if (iGraph.visible())
                editor_panels::save(iPanels, "script", { iEditor.extents().cx, iGraph.extents().cx });
        }
        // (where a script's window is in the workspace, and its size, when it is closed: kept between sessions, as its node graph's 
        // layout is (beside it), as lines: a header, its path, then its position and its size; not while it is maximized or iconized 
        // (where it was last, when it was neither, is kept))
        static constexpr std::string_view PlacementHeader = "DesignStudio script window 1";
        std::filesystem::path placement_file() const
        {
            return layout_file().replace_extension(".window");
        }
        std::optional<rect> load_placement() const
        {
            std::ifstream input{ placement_file(), std::ios::binary };
            std::string line;
            if (!std::getline(input, line) || line != PlacementHeader || !std::getline(input, line) || line != canonical_path())
                return std::nullopt;
            input.imbue(std::locale::classic());
            rect result;
            if (!(input >> result.x >> result.y >> result.cx >> result.cy) || result.cx <= 0.0 || result.cy <= 0.0)
                return std::nullopt;
            return result;
        }
        // (if it cannot be written, the placement is not kept: it is only a convenience)
        void save_placement()
        {
            if (iPath.empty() || !iInWorkspace || !has_native_window() || native_window().is_maximized() || native_window().is_iconic())
                return;
            auto const file = placement_file();
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream output{ file, std::ios::binary | std::ios::trunc };
            output.imbue(std::locale::classic());
            output.precision(10);
            output << PlacementHeader << '\n' << canonical_path() << '\n' << 
                position().x << ' ' << position().y << ' ' << extents().cx << ' ' << extents().cy << '\n';
        }
        // (the script (saved, if it has changed) run (debugged, if aDebug) in a neos console: the one that it was last run in, if it is 
        // still open (its neos session reused if it has one), else a new one (opened in the workspace as a console dropped on it is); a 
        // beep if it cannot be (e.g. the script is still running))
        void run(bool aDebug)
        {
            if (iPath.empty() || !has_parent())
            {
                service<i_basic_services>().system_beep();
                return;
            }
            save_file();
            if (iDebugger)
                iDebugger->set_active_script(string{ iPath }); // (if it stops in another script, we open it (see show_location))
            if (!iConsole)
                open_console();
            // (a neos session that only runs programs (only the script's input and output is shown in the console))
            if (!iConsole || !(iConsole->has_session() ? 
                iConsole->execute((aDebug ? "debug " : "run ") + iPath) : iConsole->start_session((aDebug ? "neos -g " : "neos ") + iPath)))
            {
                service<i_basic_services>().system_beep();
                return;
            }
            iConsole->activate_console();
        }
        // (a console opened in the workspace (its view stack: our parent) beside us, as a window opened in it is (see the main window's 
        // Open Script); its element is the script's child (removing the script closes it))
        void open_console()
        {
            auto& workspace = parent();
            auto& project = iElement.project();
            auto& element = project.create_element(iElement, "console"_s);
            auto scratch = make_ref<widget<>>(workspace.root().as_widget());
            element.create_layout_item(*scratch);
            if (!element.has_layout_item() || !element.layout_item().is_widget())
                return;
            auto consoleWindow = ref_ptr<i_widget>{ element.layout_item().as_widget() };
            workspace.add(consoleWindow);
            if (consoleWindow->is_root() && consoleWindow->root().is_nested())
                service<i_surface_manager>().nest_for(workspace, nest_type::MDI).add(consoleWindow->root().native_window());
            consoleWindow->move(position() + point{ 48.0_dip, 48.0_dip });
            iConsole = &static_cast<console_widget&>(*consoleWindow); // (a console element's window is a console_widget)
            iConsoleSink.clear();
            iConsoleSink += iConsole->destroying([this]() { iConsole = nullptr; });
        }
        // (the script's, or source file's (see code_debugger), debugging (see i_script_debugger), if there is a debugger: its breakpoints in the gutter and the node graph, the 
        // statement that the program being debugged is at, and the debugger's requests of the active script's editor (ours, once we are 
        // activated (or our code or graph has the focus)))
        void connect_debugger()
        {
            editors().push_back(this);
            // (closed (its element stays in the project, to be opened again (see the main window's Object Explorer)): no longer an 
            // editor that a script is open in)
            iSink += closed([this]()
            {
                std::erase(editors(), this);
                if (iDebugger && iDebugger->active_script().to_std_string() == iPath)
                    iDebugger->set_active_script(string{});
            });
            if (iElement.group() == element_group::SourceFile)
                iDebugger = code_debugger::instance();
            else if (neolib::services::get_service_provider().service_registered(i_script_debugger::iid()))
                iDebugger = &neolib::services::get_service_provider().service<i_script_debugger>();
            if (!iDebugger)
                return;
            iEditor.set_breakpoint_query([this](std::uint32_t aLine) { return iDebugger->breakpoint_at(string{ iPath }, aLine); });
            iGraph.set_breakpoint_query([this](script_graph::position_type aFirst)
            {
                // (a statement's (its column's), or (its line's first statement) its line's)
                auto const position = static_cast<text_edit::position_type>(aFirst);
                auto const line = iEditor.line_of(position);
                auto const column = iEditor.column_of(position);
                auto const statement = iDebugger->breakpoint_at(string{ iPath }, line, column);
                if (statement != i_script_debugger::breakpoint_state::None)
                    return statement;
                auto const text = iEditor.plain_text().to_std_string_view();
                auto const lineByte = column_byte(iEditor.line_start(line));
                auto const firstByte = text.find_first_not_of(" \t", lineByte);
                if (firstByte == std::string_view::npos || column != firstByte - lineByte + 1u)
                    return i_script_debugger::breakpoint_state::None;
                return iDebugger->breakpoint_at(string{ iPath }, line);
            });
            iSink += iEditor.GutterClicked([this](std::uint32_t aLine) { iDebugger->toggle_breakpoint(string{ iPath }, aLine); });
            auto activated = [this]() { iDebugger->set_active_script(string{ iPath }); };
            iSink += Activated(activated);
            iSink += iEditor.Focus([activated](neogfx::focus_event aEvent, focus_reason) { if (aEvent == neogfx::focus_event::FocusGained) activated(); });
            iSink += iGraph.Focus([activated](neogfx::focus_event aEvent, focus_reason) { if (aEvent == neogfx::focus_event::FocusGained) activated(); });
            iSink += iDebugger->requested([this](i_script_debugger::request aRequest)
            {
                if (iDebugger->active_script().to_std_string() != iPath)
                    return;
                switch (aRequest)
                {
                case i_script_debugger::request::Start:
                case i_script_debugger::request::StartWithoutDebugging:
                    if (iRun.is_enabled())
                        run(aRequest == i_script_debugger::request::Start);
                    else
                        service<i_basic_services>().system_beep(); // (it is not in a language that neos runs)
                    break;
                case i_script_debugger::request::ToggleBreakpoint:
                    // (the graph's node selected (its statement), if the graph has the focus; else the cursor's line)
                    if (iGraph.has_focus())
                    {
                        if (auto const first = iGraph.selected_statement())
                        {
                            auto const position = static_cast<text_edit::position_type>(*first);
                            iDebugger->toggle_breakpoint(string{ iPath }, iEditor.line_of(position), iEditor.column_of(position));
                        }
                    }
                    else
                        iDebugger->toggle_breakpoint(string{ iPath }, iEditor.line_of(static_cast<text_edit::position_type>(iEditor.cursor().position())));
                    break;
                }
            });
            iSink += iDebugger->breakpoints_changed([this]()
            {
                iEditor.update();
                iGraph.update();
            });
            iSink += iDebugger->location_changed([this]() 
            { 
                show_location(true, true); 
                update_debug_actions();
            });
            show_location(true, false);
            update_debug_actions();
        }
        // (Debug: the script debugged, if none is being debugged (and it can be run), else the program continued if it is stopped; Step Into 
        // and Step Over, if it is stopped (or the script can be debugged: it is, stopping at its first statement); Step Out, if it is stopped)
        void update_debug_actions()
        {
            bool const stopped = iDebugger->stopped();
            bool const canStart = !iDebugger->debugging() && iRun.is_enabled();
            iDebug.set_enabled(stopped || canStart);
            iStepInto.set_enabled(stopped || canStart);
            iStepOver.set_enabled(stopped || canStart);
            iStepOut.set_enabled(stopped);
        }
        // (a step: if no program is being debugged, ours is to be the one started (the debugger's requests are the active script's))
        void step(i_script_debugger::command aCommand)
        {
            if (!iDebugger)
                return;
            if (!iDebugger->debugging())
                iDebugger->set_active_script(string{ iPath });
            iDebugger->execute(aCommand);
        }
        // (the statement that the program being debugged is at (in its frame selected), shown if it is in our script (aFollow: the cursor 
        // moved to it; aActivate: and we are activated); if no editor has its script open, the active script's editor opens it (a source 
        // file's is opened by the Code menu))
        void show_location(bool aFollow, bool aActivate)
        {
            neolib::string path;
            std::uint32_t line = 0u, column = 0u, endLine = 0u, endColumn = 0u;
            bool top = true;
            if (!iDebugger->location(path, line, column, endLine, endColumn, top) || !same_file(path.to_std_string(), iPath))
            {
                iEditor.set_statement({});
                iGraph.set_statement({}, true);
                if (aActivate && iElement.group() == element_group::Script && !path.empty() && iDebugger->active_script().to_std_string() == iPath &&
                    std::none_of(editors().begin(), editors().end(), [&](script_widget* aEditor) { return same_file(path.to_std_string(), aEditor->iPath); }))
                    open_script(path.to_std_string());
                return;
            }
            auto const first = column != 0u ? iEditor.to_position(line, column) : iEditor.line_start(line);
            auto const last = endLine != 0u && endColumn != 0u ? iEditor.to_position(endLine, endColumn) : 
                (line < iEditor.line_of(static_cast<text_edit::position_type>(iEditor.plain_text().size())) ? iEditor.line_start(line + 1u) - 1 : 
                    static_cast<text_edit::position_type>(iEditor.plain_text().size()));
            iEditor.set_statement(script_editor::statement{ first, std::max(first + 1, last), top });
            iGraph.set_statement(std::make_pair(static_cast<script_graph::position_type>(first), static_cast<script_graph::position_type>(std::max(first + 1, last))), top);
            if (aFollow)
            {
                iEditor.cursor().set_position(static_cast<neogfx::cursor::position_type>(first));
                // (the start of a line: an editor that has just been opened, so has yet to be given its size, will have scrolled past it)
                if (column == 0u)
                    iEditor.horizontal_scrollbar().set_position(0.0);
            }
            // (activated for the innermost frame (where it has stopped), not as callers' frames are selected in the call stack)
            if (aActivate && top)
            {
                code_menu::editor_activated(iElement); // (shown, if it isn't)
                root().activate();
                iEditor.set_focus();
            }
        }
        // (the byte that a position's code point begins at, in the text)
        std::size_t column_byte(text_edit::position_type aPosition) const
        {
            auto const text = iEditor.plain_text().to_std_string_view();
            text_edit::position_type character = -1;
            for (std::size_t byte = 0u; byte < text.size(); ++byte)
                if ((static_cast<unsigned char>(text[byte]) & 0xC0u) != 0x80u && ++character == aPosition)
                    return byte;
            return text.size();
        }
        static bool same_file(std::string const& aLhs, std::string const& aRhs)
        {
            if (aLhs == aRhs)
                return true;
            std::error_code ec;
            return std::filesystem::equivalent(std::filesystem::path{ aLhs }, std::filesystem::path{ aRhs }, ec) && !ec;
        }
        // (the script editors (of this library) open)
        static std::vector<script_widget*>& editors()
        {
            static std::vector<script_widget*> sEditors;
            return sEditors;
        }
        // (a script opened in the workspace (our parent) beside us, as the main window's Open Script opens one)
        void open_script(std::string const& aPath)
        {
            if (!has_parent())
                return;
            auto& workspace = parent();
            auto& project = iElement.project();
            // (the script's element, if it has one (its editor has been closed), else a new one (opened beside the project, not added to it))
            i_element* existing = nullptr;
            for (auto const& child : project.root().children())
                if (child->type().to_std_string_view() == "script" && same_file(child->id().to_std_string(), aPath))
                    existing = &*child;
            auto& element = existing ? *existing : project.open_element("script"_s, string{ aPath });
            auto scratch = make_ref<widget<>>(workspace.root().as_widget());
            element.create_layout_item(*scratch);
            if (!element.has_layout_item() || !element.layout_item().is_widget())
                return;
            auto scriptWindow = ref_ptr<i_widget>{ element.layout_item().as_widget() };
            workspace.add(scriptWindow);
            // (placed, then nested: once nested, a window that was open before is put back where it was (see our constructor))
            scriptWindow->move(position() + point{ 32.0_dip, 32.0_dip });
            if (scriptWindow->is_root() && scriptWindow->root().is_nested())
                service<i_surface_manager>().nest_for(workspace, nest_type::MDI).add(scriptWindow->root().native_window());
            if (scriptWindow->is_root())
                scriptWindow->root().activate();
        }
        void update_title()
        {
            set_title_text(string{ std::filesystem::path{ iPath }.filename().string() + (iModified ? " *" : "") });
            // (and Object Explorer shows it changed)
            iElement.project().set_element_modified(iElement, iModified);
        }
        // (the script, if it has changed, written to its file)
        void save_file()
        {
            if (!iModified)
                return;
            std::ofstream output{ std::filesystem::path{ iPath }, std::ios::binary | std::ios::trunc };
            // (its line endings are as they were: the editor's are "\n")
            std::string text;
            for (char ch : iEditor.plain_text().to_std_string_view())
                if (ch != '\r')
                    text += (ch == '\n' && iCrLf) ? "\r\n" : std::string(1u, ch);
            output.write(text.data(), static_cast<std::streamsize>(text.size()));
            output.close();
            if (!output)
            {
                service<i_surface_manager>().display_error_message("Save Script"_t, string{ "Unable to write file: " + iPath });
                iElement.project().set_dirty(); // (still not saved)
                return;
            }
            iModified = false;
            update_title();
        }
        // GUI thread: the worker thread's highlighting applied (if the text has not changed since), or the text highlighted again (once 
        // typing has paused, if it has changed since it was last highlighted)
        void poll_highlighting()
        {
            poll_references();
            std::optional<highlighting> done;
            {
                std::lock_guard<std::mutex> lock{ iHighlightingMutex };
                done = std::exchange(iHighlighted, std::nullopt);
            }
            if (done)
            {
                iHighlighting = false;
                if (iHighlighter.joinable())
                    iHighlighter.join();
                if (done->version == iVersion)
                {
                    iHighlightedVersion = iVersion;
                    if (done->spans)
                        apply_highlighting(*done->spans);
                    // (the graph shows the last outline (the script may not parse as it is being edited))
                    if (done->outline)
                        iGraph.set_script(neolib::utf8_to_utf32(iEditor.plain_text().to_std_string()), done->spans ? *done->spans : std::vector<span>{}, *done->outline);
                }
            }
            if (iHighlighting || iHighlightedVersion == iVersion || std::chrono::steady_clock::now() - iLastEdit < HighlightDelay)
                return;
            iHighlighting = true;
            iHighlighter = std::thread{ [this, highlighter = iScriptHighlighter, outlined = (iElement.group() == element_group::Script), extension = iExtension, script = iEditor.plain_text().to_std_string(), version = iVersion]()
            {
                highlighting result{ version };
                try
                {
                    neolib::vector<span> spans;
                    if (highlighter->highlight(string{ extension }, string{ script }, spans))
                    {
                        result.spans.emplace();
                        for (auto const& s : spans)
                            result.spans->push_back(s);
                    }
                    neolib::vector<outline_node> outline;
                    if (outlined && highlighter->outline(string{ extension }, string{ script }, outline))
                        result.outline.emplace(outline.begin(), outline.end());
                }
                catch (...)
                {
                }
                std::lock_guard<std::mutex> lock{ iHighlightingMutex };
                iHighlighted = std::move(result);
            } };
        }
        // GUI thread: the references that a worker thread has found given to the node graph that wanted them, and those that it wants 
        // now (if any) found by one (a thread of its own: finding them (the script is compiled) does not wait for the highlighting, nor 
        // the highlighting for it)
        void poll_references()
        {
            std::optional<references> done;
            {
                std::lock_guard<std::mutex> lock{ iHighlightingMutex };
                done = std::exchange(iReferenced, std::nullopt);
            }
            if (done)
            {
                iReferencing = false;
                if (iReferencer.joinable())
                    iReferencer.join();
                iGraph.set_references(done->position, done->found);
            }
            if (iReferencing || !iReferencesWanted)
                return;
            iReferencing = true;
            iReferencer = std::thread{ [this, highlighter = iScriptHighlighter, extension = iExtension, path = iPath, 
                wanted = *std::exchange(iReferencesWanted, std::nullopt)]()
            {
                references result{ {}, wanted.position };
                try
                {
                    neolib::vector<std::uint32_t> found;
                    if (highlighter->references(string{ extension }, string{ path }, string{ wanted.script }, wanted.position, found))
                        result.found.emplace(found.begin(), found.end());
                }
                catch (...)
                {
                }
                std::lock_guard<std::mutex> lock{ iHighlightingMutex };
                iReferenced = std::move(result);
            } };
        }
        // GUI thread: each run of the text (code points) in the style of its category (else the editor's default style); the styles of 
        // characters are changed in place (see text_edit::apply_style): the text, the cursor and the undo history are unchanged
        void apply_highlighting(std::vector<span> const& aSpans)
        {
            auto const& text = iEditor.plain_text().to_std_string_view();
            std::size_t length = 0u;
            for (auto ch : text)
                if ((static_cast<unsigned char>(ch) & 0xC0u) != 0x80u)
                    ++length;
            // (later spans (e.g. the AST's) replace earlier ones (e.g. the tokens'))
            std::vector<std::optional<i_script_highlighter::category>> categories(length);
            for (auto const& s : aSpans)
                for (auto i = std::min<std::size_t>(s.first, length); i < std::min<std::size_t>(s.last, length); ++i)
                    categories[i] = s.kind;
            if (!iCategoryStyles)
            {
                // (the syntax highlighting configuration's colours (see i_script_highlighter::colours): its dark theme's if the text is light; 
                // a category without a colour is in the editor's default style)
                string const theme{ iEditor.default_text_color().light() ? "dark" : "light" };
                neolib::vector<neolib::string> colours;
                iScriptHighlighter->colours(string{ iExtension }, theme, colours);
                iCategoryStyles.emplace();
                std::vector<std::optional<color>> graphColours;
                for (std::uint32_t c = 0u; c <= static_cast<std::uint32_t>(i_script_highlighter::category::Variable); ++c)
                {
                    iCategoryStyles->push_back(c < colours.size() && !colours[c].empty() ? 
                        text_edit::style{ text_edit::character_style{}.set_text_color(color{ colours[c].to_std_string() }) } : iEditor.default_style());
                    graphColours.push_back(c < colours.size() && !colours[c].empty() ? std::optional<color>{ color{ colours[c].to_std_string() } } : std::nullopt);
                }
                // (the graph's kinds of node's colours: the theme's outline colours (see i_script_highlighter::outline_colours))
                neolib::vector<neolib::string> outlineColours;
                iScriptHighlighter->outline_colours(string{ iExtension }, theme, outlineColours);
                std::vector<std::optional<color>> kindColours;
                for (auto const& colour : outlineColours)
                    kindColours.push_back(!colour.empty() ? std::optional<color>{ color{ colour.to_std_string() } } : std::nullopt);
                // (the graph's background the editor's: its paper colour, else its background colour)
                auto const& paper = iEditor.default_style().character().paper_color();
                iGraph.set_colours(graphColours, kindColours, iEditor.default_text_color(), 
                    std::holds_alternative<color>(paper) ? std::get<color>(paper) : iEditor.background_color());
            }
            for (std::size_t first = 0u; first < length;)
            {
                auto last = first + 1u;
                while (last < length && categories[last] == categories[first])
                    ++last;
                auto const& style = categories[first] ? (*iCategoryStyles)[static_cast<std::size_t>(*categories[first])] : iEditor.default_style();
                iEditor.apply_style(static_cast<text_edit::position_type>(first), static_cast<text_edit::position_type>(last), style);
                first = last;
            }
        }
    private:
        // (the toolbar's buttons' images: an image of a pattern in the text's colour)
        static image toolbar_image(char const* aPattern)
        {
            return image{ string{ aPattern }, { { "paper", color{} }, { "ink1", service<i_app>().current_style().palette().color(color_role::Text) } } };
        }
        // (a toolbar image (an SVG, a resource of its own, as the Run button's is))
        static image svg_image(char const* aName, char const* aSvg)
        {
            string const uri{ std::string{ ":/neogfx/DesignStudio/default_nel/resources/" } + aName };
            static std::set<std::string> sAdded;
            if (sAdded.insert(uri.to_std_string()).second)
                service<i_resource_manager>().add_resource(uri, aSvg, std::char_traits<char>::length(aSvg));
            return image{ uri };
        }
        // (Step Into: an arrow down into a statement (a dot); Step Over: an arc over it; Step Out: an arrow up out of it)
        static constexpr char const* sStepIntoImage
        {
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M12 2.5 V13\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\"/>"
            "<path d=\"M7.5 9 L12 13.5 L16.5 9\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<circle cx=\"12\" cy=\"19\" r=\"2.5\" fill=\"#75BEFF\"/>"
            "</svg>"
        };
        static constexpr char const* sStepOutImage
        {
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M12 14.5 V3\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\"/>"
            "<path d=\"M7.5 7 L12 2.5 L16.5 7\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<circle cx=\"12\" cy=\"19.5\" r=\"2.5\" fill=\"#75BEFF\"/>"
            "</svg>"
        };
        static constexpr char const* sStepOverImage
        {
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M4 13 A8 8 0 0 1 19.5 10\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\"/>"
            "<path d=\"M20.5 4.5 L19.7 10.4 L14 9.2\" fill=\"none\" stroke=\"#75BEFF\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
            "<circle cx=\"12\" cy=\"19\" r=\"2.5\" fill=\"#75BEFF\"/>"
            "</svg>"
        };
        // (the Debug button's image: the Run button's triangle, filled)
        static image debug_image()
        {
            static string const sUri{ ":/neogfx/DesignStudio/default_nel/resources/script_debug.svg" };
            static bool const sAdded = (service<i_resource_manager>().add_resource(sUri, sDebugImage, std::char_traits<char>::length(sDebugImage)), true);
            (void)sAdded;
            return image{ sUri };
        }
        static constexpr char const* sDebugImage
        {
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M6.5 6 Q6.5 4.5 7.82 5.21 L19.18 11.29 Q20.5 12 19.18 12.71 L7.82 18.79 Q6.5 19.5 6.5 18 Z\" fill=\"#94F591\" stroke=\"#94F591\" stroke-width=\"2\" stroke-linejoin=\"round\"/>"
            "</svg>"
        };
        // (the Run button's image: a light green outlined play triangle, its corners slightly rounded (an SVG, a resource of its own: 
        // rasterised larger than the largest toolbar icon size, so that it is sharp at any))
        static image run_image()
        {
            static string const sUri{ ":/neogfx/DesignStudio/default_nel/resources/script_run.svg" };
            static bool const sAdded = (service<i_resource_manager>().add_resource(sUri, sRunImage, std::char_traits<char>::length(sRunImage)), true);
            (void)sAdded;
            return image{ sUri };
        }
        static constexpr char const* sRunImage
        {
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 24 24\">"
            "<path d=\"M6.5 6 Q6.5 4.5 7.82 5.21 L19.18 11.29 Q20.5 12 19.18 12.71 L7.82 18.79 Q6.5 19.5 6.5 18 Z\" fill=\"none\" stroke=\"#94F591\" stroke-width=\"2\" stroke-linejoin=\"round\"/>"
            "</svg>"
        };
        static constexpr char const* sNodeGraphImagePattern
        {
            "[16,16]"
            "{0,paper}"
            "{1,ink1}"

            "0000000000000000"
            "0111110000000000"
            "0100010000000000"
            "0100011111100000"
            "0100010000100000"
            "0111110000100000"
            "0000000000100000"
            "0000000000100000"
            "0000000000100000"
            "0000000001111100"
            "0000000001000100"
            "0000000001000100"
            "0000000001000100"
            "0000000001111100"
            "0000000000000000"
            "0000000000000000"
        };
        static constexpr char const* sZoomToFitImagePattern
        {
            "[16,16]"
            "{0,paper}"
            "{1,ink1}"

            "0000000000000000"
            "0111100000011110"
            "0100000000000010"
            "0100000000000010"
            "0100000000000010"
            "0000000000000000"
            "0000000000000000"
            "0000000000000000"
            "0000000000000000"
            "0000000000000000"
            "0000000000000000"
            "0100000000000010"
            "0100000000000010"
            "0100000000000010"
            "0111100000011110"
            "0000000000000000"
        };
        static constexpr char const* sWrapLayoutImagePattern
        {
            "[16,16]"
            "{0,paper}"
            "{1,ink1}"

            "0000000000000000"
            "0000000000000000"
            "0111001110011100"
            "0101001010010100"
            "0111001110011100"
            "0000000000001000"
            "0000000000001000"
            "0011111111111000"
            "0010000000000000"
            "0010000000000000"
            "0111001110000000"
            "0101001010000000"
            "0111001110000000"
            "0000000000000000"
            "0000000000000000"
            "0000000000000000"
        };
        static constexpr char const* sResetLayoutImagePattern
        {
            "[16,16]"
            "{0,paper}"
            "{1,ink1}"

            "0000000000000000"
            "0111110001111100"
            "0100010001000100"
            "0100010001000100"
            "0100010001000100"
            "0111110001111100"
            "0000000000000000"
            "0000000000000000"
            "0000000000000000"
            "0000000000000000"
            "0111110001111100"
            "0100010001000100"
            "0100010001000100"
            "0100010001000100"
            "0111110001111100"
            "0000000000000000"
        };
    private:
        i_element& iElement;
        // where the project keeps its editors' pane widths (see editor_panels), as last found (the project may have gone when the 
        // editor is closed)
        std::optional<editor_panels::location> iPanels;
        neogfx::toolbar iToolbar;
        splitter iSplitter;
        script_editor iEditor;
        script_graph iGraph;
        neogfx::action iDebug;
        neogfx::action iRun;
        neogfx::action iStepInto;
        neogfx::action iStepOver;
        neogfx::action iStepOut;
        neogfx::action iShowGraph;
        neogfx::action iFitGraph;
        neogfx::action iWrapGraph;
        neogfx::action iResetGraph;
        bool iSelectingFromGraph = false;
        ref_ptr<text_widget> iDocInfo;
        ref_ptr<text_widget> iCursorInfo;
        std::string iPath;
        bool iModified = false;
        bool iCrLf = false;                             ///< (the script's file's line endings are "\r\n")
        std::string iExtension;
        i_script_highlighter const* iScriptHighlighter = nullptr;
        std::uint64_t iVersion = 0u;
        std::uint64_t iHighlightedVersion = ~std::uint64_t{ 0u };
        std::chrono::steady_clock::time_point iLastEdit;
        bool iHighlighting = false;
        std::mutex iHighlightingMutex;
        std::optional<highlighting> iHighlighted;
        std::thread iHighlighter;
        std::optional<references> iReferencesWanted;    ///< (by the node graph: not yet being found)
        bool iReferencing = false;
        std::optional<references> iReferenced;          ///< (found by iReferencer (as iHighlighted is by iHighlighter: iHighlightingMutex))
        std::thread iReferencer;
        std::optional<std::vector<text_edit::style>> iCategoryStyles;
        std::optional<neolib::callback_timer> iHighlightPoller;
        console_widget* iConsole = nullptr;             ///< (the console that the script was last run in (while it is open))
        i_script_debugger* iDebugger = nullptr;
        bool iSizedToWorkspace = false;
        bool iInWorkspace = false;                      ///< (nested (MDI) in the workspace: where it is there is kept when it is closed)
        sink iConsoleSink;
        sink iSink;
    };

    template <>
    struct element_traits<script_widget> : element_traits<i_element>
    {
        typedef script base;
        static constexpr bool needsCaddy = false;
    };
}
