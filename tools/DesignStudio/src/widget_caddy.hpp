// widget_caddy.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2020 Leigh Johnston
  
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

#include <neogfx/tools/DesignStudio/DesignStudio.hpp>
#include <neogfx/app/i_clipboard.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/widget/widget.hpp>
#include <neogfx/tools/DesignStudio/i_element.hpp>
#include <neogfx/tools/DesignStudio/i_project.hpp>
#include <neogfx/tools/DesignStudio/context_menu.hpp>

namespace neolib
{
    class i_setting;
}

namespace neogfx
{
    extern template class widget<DesignStudio::i_element_caddy>;
}

namespace neogfx::DesignStudio
{
    class widget_caddy : public widget<i_element_caddy>, private i_clipboard_sink
    {
    private:
        struct drag_info
        {
            cardinal part;
            point dragFrom;
            bool wasDragged;
        };
    public:
        // (aDragged: an element being dragged from the toolbox, which may be one that can only be made in its container (e.g. a status bar) or 
        // can't be made (yet): its caddy then has no item)
        widget_caddy(i_project& aProject, i_element& aElement, i_widget& aParent, const point& aPosition, bool aDragged = false);
        ~widget_caddy();
    public:
        bool has_element() const;
        i_element& element() const;
        bool has_item() const;
        i_layout_item& item() const;
    public:
        bool nested() const;
    public:
        neogfx::size_policy size_policy() const override;
        size minimum_size(optional_size const& aAvailableSpace = {}) const override;
        size maximum_size(optional_size const& aAvailableSpace = {}) const override;
        bool has_fixed_size() const noexcept override;
        size fixed_size(optional_size const& aAvailableSpace = {}) const override;
    protected:
        neogfx::widget_type widget_type() const override;
        neogfx::padding padding() const override;
    protected:
        void layout_items(bool aDefer = false) override;
    protected:
        layer_t layer() const override;
    protected:
        layer_t render_layer() const override;
        void paint(i_graphics_context& aGc) const override;
        void paint_non_client_after(i_graphics_context& aGc) const override;
    protected:
        neogfx::focus_policy focus_policy() const override;
        void focus_gained(focus_reason aFocusReason) override;
        void focus_lost(focus_reason aFocusReason) override;
    protected:
        bool key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier) override;
    protected:
        bool ignore_mouse_events(bool aConsiderAncestors = true) const override;
        void mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_button_released(mouse_button aButton, const point& aPosition) override;
        void mouse_moved(const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_entered(const point& aPosition) override;
        void mouse_left() override;
        bool hovered() const; // the mouse is over this caddy (rather than entered() which a window being designed can leave stale)
        neogfx::mouse_cursor mouse_cursor() const override;
    private:
        void apply_preview_mode();
        void end_text_edit(bool aCommit);
        point design_position(point const& aPosition) const; // a position in this caddy as a design (canvas) position
        void update_rubber_band(point const& aDesignPosition);
        void end_rubber_band();
        bool can_be_dropped() const;
        bool capturing_drop() const;
        void update_drop_target(point const& aPosition);
        void move_to(i_element& aContainer, point const& aDropPosition);
        void move_to_canvas(point const& aDropPosition);
    public:
        void begin_text_edit() override;
        void begin_text_edit(i_element& aElement) override;
    protected:
        void start_drag(cardinal aPart, point const& aPosition) override;
        void drag(point const& aPosition, bool aIgnoreConstraints) override;
        void end_drag() override;
    protected:
        bool can_undo() const override;
        bool can_redo() const override;
        bool can_cut() const override;
        bool can_copy() const override;
        bool can_paste() const override;
        bool can_delete_selected() const override;
        bool can_select_all() const override;
        void undo(i_clipboard& aClipboard) override;
        void redo(i_clipboard& aClipboard) override;
        void cut(i_clipboard& aClipboard) override;
        void copy(i_clipboard& aClipboard) override;
        void paste(i_clipboard& aClipboard) override;
        void delete_selected() override;
        void select_all() override;
    private:
        std::optional<cardinal> cardinal_at(point const& aPosition) const;
        std::optional<cardinal> cardinal_at(point const& aPosition, key_modifier aKeyModifier) const;
        rect cardinal_rect(cardinal aPart, bool aForHitTest = true) const;
    private:
        sink iSink;
        i_project& iProject;
        weak_ref_ptr<i_element> iElement;
        weak_ref_ptr<i_layout_item> iItem;
        widget_timer iAnimator;
        std::optional<drag_info> iDragInfo;
        neolib::i_setting* iShowLayoutIcons = nullptr;
        i_element* iDropTarget = nullptr;
        point iDropPosition;
        ref_ptr<i_widget> iDropHighlight;
        bool iDropCandidate = false;
        ref_ptr<i_widget> iTextEditor;
        sink iTextEditorSink; // clicks elsewhere end the in-place edit
        std::optional<bool> iEndTextEdit; // end in-place text edit (true: commit) at next opportunity
        i_element* iTextElement = nullptr; // the element whose text is being edited in place (this caddy's or a child's without a caddy, e.g. a tab page)
        std::optional<point> iRubberBandAnchor; // shift+click+move within a design selects the elements within the rubber band (design position)
        ref_ptr<i_widget> iRubberBand; // overlay showing it (in the window the elements are in)
        std::optional<size> iPreDragSize; // a top level caddy's size before a design drag (during which it may grow)
        std::optional<double> iTextAreaOpacity; // the opacity of the element's text widget, hidden (made transparent) while its text is edited in place
    };

    // preview mode: widgets behave as in a running application (no editing)
    bool preview_mode();
    void set_preview_mode(bool aPreview);
    neolib::i_event<> const& preview_mode_changed();
    // display ids rather than text in the editor (never in preview mode)
    bool display_ids();
    void set_display_ids(bool aDisplayIds);
    neolib::i_event<> const& display_ids_changed();
    bool show_ids();
    // a design drag/drop (from the toolbox or of elements on the canvas) is in progress: layouts show editor padding, guidelines and icons
    bool design_drag_active();
    void set_design_drag_active(bool aActive);
    // (a Toolbox tool selected, to place what it makes with a rubber band on the design surface: caddies ignore the mouse meanwhile)
    bool tool_placement_active();
    void set_tool_placement_active(bool aActive);
    neolib::i_event<> const& design_drag_active_changed();
    void set_text_attribute(i_element& aElement, std::string const& aText);

    // design surface helpers
    rect design_rect(i_widget const& aWidget);
    i_element* find_drop_container(i_element& aRoot, i_element const& aDropped, point const& aDropPosition);
    void add_to_container(i_project& aProject, i_element& aElement, optional_point const& aDropPosition = {});
    // opens (on the design surface) the top level design element (e.g. a window) that aElement is or is in, if it isn't already, 
    // and brings it to the front; false if aElement isn't a design element or in one
    bool create_caddy(i_project& aProject, i_element& aElement, i_widget& aWorkspace);
    void show_drop_highlight(i_element& aContainer, i_string const& aChildType, ref_ptr<i_widget>& aHighlight, point const& aDropPosition, i_widget const* aExclude = nullptr);
    void hide_drop_highlight(ref_ptr<i_widget>& aHighlight);
    bool can_be_moved(i_element const& aElement);
    void move_element_to_container(i_project& aProject, i_element& aElement, i_element& aContainer, i_element const* aBefore = nullptr);
    void move_element_to(i_project& aProject, i_element& aElement, i_element& aContainer, point const& aDropPosition);
    void move_element_to_canvas(i_project& aProject, i_element& aElement, i_element& aNewParent, i_widget& aWorkspace, point const& aDropPosition);
    void remove_caddies(i_project& aProject);
    // an element dragged on the design surface and released elsewhere (e.g. over Object Explorer): the handler (if any) is given the 
    // element and the (screen) position it was released at and returns true if it was released over something that handles it
    void set_external_element_drop(std::function<bool(i_element& aElement, point const& aPosition)> aHandler);
    // and while it is dragged: the handler (if any) is given the (screen) position it is dragged over (none: the drag has ended)
    void set_external_element_drag(std::function<void(i_element& aElement, optional_point const& aPosition)> aHandler);
}
