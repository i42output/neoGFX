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
#include "code_images.hpp"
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
        script_editor(i_layout& aLayout);
    public:
        void set_font(optional_font const& aFont) override;
        void set_indentation(bool aInsertSpaces, position_type aTabSize);
        void set_breakpoint_query(std::function<breakpoint_state(std::uint32_t)> aQuery);
        void set_statement(std::optional<statement> const& aStatement);
        std::uint32_t line_of(position_type aPosition) const;
        position_type line_start(std::uint32_t aLine) const;
        position_type to_position(std::uint32_t aLine, std::uint32_t aColumn) const;
        std::uint32_t column_of(position_type aPosition) const;
    protected:
        void paint(i_graphics_context& aGc) const override;
        void mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        bool key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override;
    private:
        void indent(bool aUnindent);
        void update_gutter();
        static bool lead_byte(char aByte);
        std::size_t byte_of(position_type aPosition) const;
        std::vector<position_type> const& line_starts() const;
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
        script_widget(i_element& aElement, i_widget& aParent, window_style aStyle);
        void close() override;
    protected:
        void moved() override;
        void resized() override;
    public:
        ~script_widget();
    private:
        static bool is_file(std::string const& aPath);
        void open_file(std::string const& aPath);
        // (a script's node graph's layout (where its nodes have been dragged to: see script_graph::node_layout), kept between sessions in 
        // a file of its own, in the app's data folder (by its path), as lines: a header, its path, then each node's offset and key)
        static constexpr std::string_view LayoutHeader = "DesignStudio script graph layout 1";
        std::string canonical_path() const;
        std::filesystem::path layout_file() const;
        std::map<std::u32string, point> load_layout() const;
        void save_layout() const;
        void save_panel_widths();
        // (where a script's window is in the workspace, and its size, when it is closed: kept between sessions, as its node graph's 
        // layout is (beside it), as lines: a header, its path, then its position and its size (if it is maximized or iconized: where it was 
        // last, when it was neither: where it is restored to))
        static constexpr std::string_view PlacementHeader = "DesignStudio script window 1";
        std::filesystem::path placement_file() const;
        std::optional<rect> load_placement() const;
        void update_placement();
        void save_placement();
        void run(bool aDebug);
        void open_console();
        void connect_debugger();
        void update_debug_actions();
        void step(i_script_debugger::command aCommand);
        void show_location(bool aFollow, bool aActivate);
        std::size_t column_byte(text_edit::position_type aPosition) const;
        static bool same_file(std::string const& aLhs, std::string const& aRhs);
        static std::vector<script_widget*>& editors();
        void open_script(std::string const& aPath);
        void update_title();
        void save_file();
        void poll_highlighting();
        void poll_references();
        void apply_highlighting(std::vector<span> const& aSpans);
    private:
        static image toolbar_image(char const* aPattern);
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
        std::optional<rect> iPlacement;                 ///< (where it is there, when it is neither maximized nor iconized: see save_placement)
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
