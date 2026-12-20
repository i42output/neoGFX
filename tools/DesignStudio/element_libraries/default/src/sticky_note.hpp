// sticky_note.hpp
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

#include <neogfx/neogfx.hpp>

#include <random>

#include <neogfx/app/action.hpp>
#include <neogfx/app/file_dialog.hpp>
#include <neogfx/gui/widget/widget.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gui/dialog/color_dialog.hpp>
#include <neogfx/gui/dialog/font_dialog.hpp>
#include <neogfx/gui/dialog/paragraph_dialog.hpp>
#include <neogfx/tools/DesignStudio/i_element.hpp>

namespace neogfx::DesignStudio
{
    class sticky_note_text : public text_edit
    {
    public:
        template <typename... Args>
        sticky_note_text(Args&&... aArgs) : 
            text_edit{ std::forward<Args>(aArgs)... }
        {
        }
    protected:
        color scrollbar_color(const i_scrollbar&) const override;
    };

    class sticky_note : public image_widget, private default_clipboard_sink
    {
        typedef image_widget base_type;
    public:
        sticky_note(i_element& aElement);
    protected:
        widget_part part(const point& aPosition) const override;
    protected:
        void layout_items(bool aDefer = false) override;
    protected:
        void focus_gained(focus_reason) override;
    protected:
        void paint(i_graphics_context& aGc) const override;
    protected:
        bool has_background_opacity() const override;
        double background_opacity() const override;
        color palette_color(color_role aColorRole) const override;
    protected:
        const i_widget& get_widget_at(const point& aPosition) const override;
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
        ref_ptr<sticky_note_text> iDefaultItem;
        sink iSink;
    };
}
