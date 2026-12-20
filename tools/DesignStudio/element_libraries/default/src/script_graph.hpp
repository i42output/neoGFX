// script_graph.hpp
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

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <functional>
#include <queue>
#include <utility>
#include <string>
#include <vector>

#include <neolib/core/string_utf.hpp>
#include <neolib/task/timer.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i_basic_services.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gui/widget/widget.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/tools/DesignStudio/i_script_highlighter.hpp>
#include <neogfx/tools/DesignStudio/i_script_debugger.hpp>

namespace neogfx::DesignStudio
{
    // a script's node graph: the outline of its structure (see i_script_highlighter::outline) as nodes, flowing left to right: a 
    // statement whose body has statements (a function, a loop, a branch) contains them, its parameters (a function's) before them, a
    // branch's alternatives (e.g. its else) below them, each on a lane of its own; the statements of a body are joined, in order, by 
    // its flow (white arrows), and a function's parameters to the statements that use them (wires in the parameters' colour); nodes
    // are in the colours of their syntax highlighting categories. The graph is zoomed by the mouse wheel (initially to fit) and panned
    // by dragging it. A node is dragged (with its contents) to where it is dropped (within its container, which encloses it). It 
    // edits the script: a node's code is edited in place (double click or F2; Return accepts, Escape cancels), a statement is inserted
    // after a node (Insert), a node is deleted (Delete) or duplicated (Ctrl+D), and a statement dragged past another statement of the
    // same body is moved before or after it; a parameter, a variable or a function renamed in it has a button (in its node's header)
    // that renames its uses too; each edit is of the script's text (see ScriptEdit), whose outline the graph then shows (the 
    // script's changes are told it (see script_changed)).
    class script_graph : public widget<>
    {
        typedef widget<> base_type;
    public:
        using category = i_script_highlighter::category;
        using span = i_script_highlighter::span;
        using outline_node = i_script_highlighter::outline_node;
        using outline_kind = i_script_highlighter::outline_kind;
        using position_type = std::uint32_t; ///< (a code point of the script, as the editor's positions are)
    public:
        // (a node selected: its text [first, last))
        define_event(NodeSelected, node_selected, position_type, position_type)
        // (an edit of the script: its text [first, last) replaced (edits of one change are in the order that they are made))
        define_event(ScriptEdit, script_edit, position_type, position_type, i_string const&)
        // (its nodes have been dragged (or put back): where they are (see node_layout) is to be kept with the script)
        define_event(LayoutChanged, layout_changed)
        // (a function is being renamed in it: what its name (at a position of the script as it is (given): before it is edited) is 
        // elsewhere in the script, by meaning (see i_script_highlighter::references), is wanted (see set_references))
        define_event(ReferencesWanted, references_wanted, i_string const&, position_type)
    private:
        static constexpr std::uint32_t NoNode = ~std::uint32_t{};
        static constexpr std::size_t MaxHeaderLength = 64u;
        static constexpr double MinZoom = 0.1;
        static constexpr double MaxZoom = 4.0;
        static constexpr double MaxFitZoom = 1.5;
        static constexpr double GridSubdivisions = 8.0;     ///< (minor grid lines to a major one (as the workspace's grid's default))
        static constexpr dimension MinTextHeight = 5.0;     ///< (text smaller than this (in pixels) is not drawn: it cannot be read)
        static constexpr std::size_t WrapLength = 28u;      ///< (a node's code is wrapped to lines of at most this many characters (see wrap))
        static inline const std::u32string WrappedKey = U"wrapped"; ///< (in a node layout: the width that it is wrapped to (see node_layout))
        static constexpr dimension IconSpace = 18.0;        ///< (before a node's kind, in its title bar: its kind's icon)
        static constexpr dimension CodeInset = 20.0;        ///< (a node's code from its sides: its pins are beside it)
        static constexpr dimension PinInset = 10.0;         ///< (a node's pins' centres from its sides)
        static constexpr dimension PinSize = 5.0;           ///< (half a pin's height)
        static constexpr dimension RouteMargin = 14.0;      ///< (how far a flow that is routed keeps from nodes)
        static constexpr dimension CornerRadius = 28.0;     ///< (a routed flow rounded where it turns)
        static constexpr dimension WrapRoom = 24.0;         ///< (right of a row's last statement, for its flow to the row below it to turn back in)
        // (a run of a node's header in one syntax highlighting category: its text, its offset from its line's start (graph coordinates) 
        // and its line (the header's code is wrapped: see wrap))
        struct run
        {
            string text;
            std::optional<category> kind;
            dimension offset = 0.0;
            std::uint32_t line = 0u;
        };
        struct node
        {
            outline_node outline;
            std::vector<std::uint32_t> parameters;
            std::vector<std::uint32_t> children;            ///< (the statements of its body, in order)
            std::vector<std::uint32_t> alternatives;        ///< (a branch's alternatives (e.g. its else), in order: each on a lane of its own, below its body)
            std::u32string header;                          ///< (its header's code, on one line)
            std::vector<std::optional<category>> headerCategories;
            std::vector<run> runs;                          ///< (its header's runs, measured when laid out: painting only draws them)
            std::vector<dimension> zoomedOffsets;           ///< (its runs' offsets as measured in the zoomed font (see measure_zoomed))
            dimension textWidth = 0.0;                      ///< (its header's code's width (its widest line's), in the font (unzoomed))
            std::uint32_t lineCount = 0u;                   ///< (its header's code's lines, below its title row (its kind): none, a module's)
            string label;                                   ///< (its kind)
            dimension labelWidth = 0.0;                     ///< (graph coordinates: as measured in its font (see label_font))
            dimension zoomedLabelWidth = 0.0;
            dimension headerWidth = 0.0;                    ///< (graph coordinates: its code's, its label's and its inputs', as measured 
                                                            ///< unzoomed (see header_width))
            std::u32string key;                             ///< (which node it is, as the script is edited: where it was dragged to is kept by it)
            point offset;                                   ///< (where it has been dragged to: from its place (graph coordinates))
            dimension parametersWidth = 0.0;
            dimension parametersTop = 0.0;                  ///< (its parameters' top: below its body's statements (from its body's top))
            neogfx::size laneExtents;
            std::vector<std::uint32_t> uses;                ///< (a parameter: the nodes whose headers use it)
            std::vector<std::uint32_t> inputs;              ///< (the parameters that its header uses: each on a row of its own, below its code)
            std::vector<string> inputNames;
            dimension inputsWidth = 0.0;                    ///< (its inputs' names' width (graph coordinates))
            point place;                                    ///< (where it is (from its container's lane's start) if it has not been dragged: 
                                                            ///< a statement is after the one before it, wherever that is)
            bool flowsOut = false;                          ///< (the flow passes from it to another (its out pin is connected))
            std::size_t firstFlow = 0u;                     ///< (its flows (see flow): iFlows [firstFlow, firstFlow + flowCount))
            std::size_t flowCount = 0u;
            neogfx::size extents;                           ///< (graph coordinates)
            neogfx::rect bounds;
            neogfx::rect lane;                              ///< (its body's statements)
        };
        struct drag
        {
            point from;
            std::uint32_t node;
            point offset;                                   ///< (the node's offset when the drag began)
            bool dragging = false;
            std::optional<std::size_t> dropIndex;           ///< (the place among its siblings that it would be moved to)
        };
        struct pan
        {
            point from;
            point offset;
        };
        // (a parameter or a variable (a header that starts with its name edited), or a function (its name in its header edited), renamed 
        // in the graph: the uses of its old name, which can be renamed too (propagated); a function's are those that the language's 
        // compiler resolves to it (see ReferencesWanted): until they are known its rename is a query (the end of its header as it was, 
        // and how much longer the script became when it was edited: its references are of the script as it was))
        struct pending_rename
        {
            position_type definition;                       ///< (where it is (as renamed))
            position_type name;                             ///< (where its name is (as renamed): there, or in its header (a function's))
            std::u32string from;
            std::u32string to;
            std::vector<position_type> uses;                ///< (where its old name is used (in the script as renamed), in order)
        };
        struct rename_query
        {
            pending_rename rename;
            position_type headerEnd;
            std::ptrdiff_t delta;
        };
        // (a flow in a node's body: its route (graph coordinates), from its start to its end: an S-curve between them if it has two 
        // points, else straight lines, rounded where they turn; an entry's start dotted; a loop's flow back to its start dashed)
        struct flow
        {
            std::vector<point> route;
            bool entry = false;
            bool loop = false;
        };
        struct inline_edit
        {
            std::uint32_t node;
            bool insert;                                    ///< (a statement inserted after the node (else its header replaced))
        };
    public:
        script_graph(i_layout& aLayout);
        ~script_graph();
    public:
        void set_script(std::u32string const& aText, std::vector<span> const& aSpans, std::vector<outline_node> const& aOutline);
        bool has_script() const;
        void set_references(position_type aPosition, std::optional<std::vector<position_type>> const& aReferences);
        void set_colours(std::vector<std::optional<color>> const& aCategoryColours, std::vector<std::optional<color>> const& aKindColours, 
            color const& aText, color const& aBackground);
        void set_grid_colour(neogfx::gradient const& aGridColour);
        std::map<std::u32string, point> node_layout() const;
        void set_node_layout(std::map<std::u32string, point> const& aLayout);
        void refresh_layout();
        void script_changed();
        void reset_layout();
        void wrap_layout();
        void zoom_to_fit();
        void set_breakpoint_query(std::function<i_script_debugger::breakpoint_state(position_type)> aQuery);
        void set_statement(std::optional<std::pair<position_type, position_type>> const& aStatement, bool aTop);
        std::optional<position_type> selected_statement() const;
        void select_at(position_type aPosition);
    protected:
        void resized() override;
        void paint(i_graphics_context& aGc) const override;
    protected:
        bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) override;
        void mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_moved(const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_button_released(mouse_button aButton, const point& aPosition) override;
        bool key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override;
    private:
        void make_header(node& aNode) const;
        void find_rename();
        void find_uses();
        bool is_descendant(std::uint32_t aNode, std::uint32_t aAncestor) const;
        static bool is_space(char32_t aCh);
        static bool is_operator(char32_t aCh);
        static bool is_name(char32_t aCh);
    private:
        dimension padding_x() const { return 10.0; }
        dimension gap() const { return 36.0; }
        // (a node's header: its title bar (its kind), then its code's lines (if it has code), above and below which is CodePadding, then 
        // a row for each parameter that its code uses (its inputs))
        static constexpr dimension CodePadding = 4.0;
        dimension title_height() const { return std::ceil(label_font().height()) + 10.0; }
        dimension line_height() const { return std::ceil(graph_font().height()) + 2.0; }
        dimension code_height(node const& aNode) const;
        dimension header_height(node const& aNode) const;
        dimension header_width(dimension aTextWidth, dimension aLabelWidth, dimension aInputsWidth) const;
        dimension flow_y(node const& aNode) const;
        point in_pin(node const& aNode) const { return point{ aNode.bounds.x + PinInset - PinSize * 0.8, flow_y(aNode) }; }
        point out_pin(node const& aNode) const { return point{ aNode.bounds.right() - PinInset + PinSize, flow_y(aNode) }; }
        dimension input_y(node const& aNode, std::size_t aInput) const;
        std::vector<std::pair<std::size_t, std::size_t>> wrap(node const& aNode) const;
        void layout_nodes(i_graphics_context const& aGc);
        void measure_zoomed(i_graphics_context const& aGc);
        void arrange_nodes();
        void route_flows();
        std::vector<point> route(point const& aFrom, point const& aTo, std::vector<rect> const& aObstacles, rect const& aArea, bool aIntoRight) const;
        point moved_offset(node const& aNode, point const& aPlace) const;
        static bool in_row(node const& aNode, point const& aPoint);
        std::optional<std::size_t> drop_index(std::uint32_t aNode) const;
        void fit();
        void wrap();
        point to_screen(point const& aPoint) const;
        rect to_screen(rect const& aRect) const;
        point to_graph(point const& aPoint) const;
        std::uint32_t node_at(point const& aPosition) const;
        neogfx::font const& zoomed_font() const;
        neogfx::font const& graph_font() const;
        neogfx::font const& label_font() const;
        neogfx::font const& zoomed_label_font() const;
        neogfx::gradient const& title_gradient(color const& aAccent) const;
        neogfx::gradient const& gloss_gradient() const;
        void draw_route(i_graphics_context& aGc, std::vector<point> const& aRoute, pen const& aPen) const;
        void draw_pin(i_graphics_context& aGc, point const& aCentre, bool aConnected, color const& aColour) const;
        void draw_icon(i_graphics_context& aGc, node const& aNode, point const& c, dimension h, color const& aColour) const;
    private:
        color text_colour() const;
        color background_colour() const;
        color category_colour(std::optional<category> const& aCategory) const;
        color accent_colour(node const& aNode) const;
        color node_colour(node const& aNode) const;
        string kind_label(node const& aNode) const;
    private:
        void select(std::uint32_t aNode);
        std::pair<std::pair<position_type, position_type>, bool> line_span(std::uint32_t aNode) const;
        std::u32string indentation_of(std::uint32_t aNode) const;
        void edit(position_type aFirst, position_type aLast, std::u32string const& aText);
        void delete_node(std::uint32_t aNode);
        void duplicate_node(std::uint32_t aNode);
        void move_node(std::uint32_t aNode, std::size_t aIndex);
        void begin_edit(std::uint32_t aNode, bool aInsert);
        void end_edit(bool aAccept);
        static std::u32string leading_name(std::u32string const& aText);
        std::optional<position_type> function_name(position_type aFirst, position_type aEnd) const;
        void begin_rename(std::uint32_t aNode, position_type aEnd, std::u32string const& aText);
        void propagate();
        rect propagate_rect(node const& aNode) const;
        void draw_propagate(i_graphics_context& aGc, rect const& aRect, color const& aColour) const;
    private:
        std::u32string iText;
        std::vector<std::optional<category>> iCategories;
        std::vector<node> iNodes;
        std::uint32_t iSelected = NoNode;
        std::function<i_script_debugger::breakpoint_state(position_type)> iBreakpointAt;
        std::optional<std::pair<position_type, position_type>> iStatement;
        bool iStatementTop = true;
        std::vector<std::optional<color>> iCategoryColours;
        std::vector<std::optional<color>> iKindColours;
        std::optional<color> iTextColour;
        std::optional<color> iBackgroundColour;
        std::optional<neogfx::gradient> iGridColour;
        double iZoom = 1.0;
        point iOffset;
        bool iUserView = false;                     ///< (zoomed or panned by the user: not fitted when resized)
        mutable bool iLayoutPending = false;
        mutable bool iFitPending = true;
        mutable bool iWrapPending = false;
        std::vector<dimension> iWrap;               ///< (while wrapping (see wrap): each node's lane's width)
        std::optional<dimension> iWrapWidth;        ///< (wrapped (see wrap): the width, in graph coordinates, that it is wrapped to)
        mutable std::optional<neogfx::font> iZoomedFont;
        mutable std::optional<neogfx::font> iZoomedLabelFont;
        mutable std::optional<neogfx::font> iLabelFont;
        mutable std::optional<neogfx::font> iGraphFont;
        mutable std::map<color, neogfx::gradient> iTitleGradients;    ///< (by colour (see title_gradient))
        mutable std::optional<neogfx::gradient> iGloss;
        double iMeasuredZoom = 0.0;     ///< (the zoom that the nodes' headers were last measured at (see measure_zoomed))
        std::map<std::u32string, point> iMoved;     ///< (where nodes have been dragged to (by key))
        std::vector<flow> iFlows;                   ///< (by the node whose body they are in (see route_flows))
        std::vector<flow> iWires;                   ///< (the parameters' wires to their uses (see route_flows))
        std::optional<drag> iDrag;
        std::optional<pan> iPan;
        std::optional<inline_edit> iEditing;
        std::optional<pending_rename> iRename;
        std::optional<rename_query> iRenameQuery;   ///< (a function's rename whose uses are not yet known (see ReferencesWanted))
        std::uint32_t iRenameNode = NoNode;         ///< (the node whose header was renamed (see pending_rename))
        bool iScriptStale = false;                  ///< (the script has changed since it was last outlined)
        std::optional<bool> iEndEdit;
        ref_ptr<text_edit> iInlineEditor;
        std::optional<neolib::callback_timer> iEditEnder;
        sink iSink;
    };
}
