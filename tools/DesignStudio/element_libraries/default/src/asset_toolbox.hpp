// asset_toolbox.hpp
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

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <regex>
#include <set>
#include <thread>

#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/app/file_dialog.hpp>
#include <neogfx/gui/widget/list_view.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/toolbar.hpp>
#include <neogfx/gui/widget/group_box.hpp>
#include <neogfx/gui/layout/flow_layout.hpp>
#include <neogfx/app/action.hpp>
#include <neogfx/tools/DesignStudio/settings.hpp>
#include <neogfx/tools/DesignStudio/i_ide.hpp>

#include "scene_editor.hpp"

// The asset toolbox (in the IDE's Assets pane, above the Toolbox: see i_ide::asset_toolbox_layout): the textures, materials and
// meshes of the active scene (its glTF file's) or of the project's assets folder (<project folder>/assets: image files, model files
// (.gltf, .glb) and material files (*.material.gltf: glTF with a material and no meshes)), each with a thumbnail. Assets are dragged
// into a scene editor's view (see scene_editor::drop_asset), and can be imported (into the assets folder), made (a new material),
// renamed, duplicated and deleted; a mesh is edited by Edit mesh (or a double click): a scene's in the scene editor (modeling mode),
// a project's model file in a mesh editor (a scene editor of its own, opened on the file, modeling).
namespace neogfx::DesignStudio
{
    class asset_toolbox : public widget<>
    {
    public:
        // (a project's model file to be edited in a mesh editor: see default_element_library::ide_ready)
        std::function<void(std::string const&)> OnEditModelFile;
    private:
        typedef basic_item_model<asset_ref> asset_model;
        class asset_presentation_model : public basic_item_presentation_model<asset_model>
        {
        public:
            std::function<optional_texture(asset_ref const&, item_presentation_model_index const&)> Thumbnail;
        public:
            optional_size cell_image_size(item_presentation_model_index const&) const override
            {
                return size{ 40.0_dip, 40.0_dip };
            }
            optional_texture cell_image(item_presentation_model_index const& aIndex) const override
            {
                if (!Thumbnail)
                    return {};
                return Thumbnail(item_model().item(to_item_model_index(aIndex)), aIndex);
            }
        };
    public:
        asset_toolbox(i_layout& aLayout, i_ide& aIde, i_settings& aSettings);
        ~asset_toolbox();
    public:
        void refresh();
    private:
        asset_kind kind() const;
        static std::optional<asset_kind> kind_of_file(std::filesystem::path const& aFile);
        std::optional<std::filesystem::path> assets_folder() const;
        std::optional<asset_ref> current() const;
        std::string name_of(asset_ref const& aAsset) const;
        optional_texture thumbnail(asset_ref const& aAsset, item_presentation_model_index const& aIndex);
        std::string thumbnail_key(asset_ref const& aAsset) const;
        std::function<neogfx::image const*(scene_graph::index)> texture_of(scene_graph::i_scene_graph const& aScene);
        neogfx::image render_material(scene_graph::i_scene_graph const& aScene, scene_graph::index aMaterial, std::uint32_t aPixels);
        void request_thumbnail(std::string const& aKey, asset_ref const& aAsset, item_presentation_model_index const& aIndex, std::uint32_t aPixels);
        void make_thumbnails();
        void update_thumbnails();
        void update_buttons();
        void message(std::string const& aMessage);
    private:
        void import();
        void new_material();
        void duplicate();
        void remove();
        void rename();
        void edit_mesh();
    private:
        i_ide& iIde;
        vertical_layout iLayout;
        group_box iSourceBox;   ///< (each group of radio buttons in a (title-less) group box of its own: one of each on)
        flow_layout iSourceRow;
        radio_button iScene;
        radio_button iProject;
        group_box iKindBox;
        flow_layout iKindRow;
        radio_button iTextures;
        radio_button iMaterials;
        radio_button iMeshes;
        list_view iList;
        toolbar iToolbar;
        neogfx::action iImport;
        neogfx::action iNewMaterial;
        neogfx::action iDuplicate;
        neogfx::action iDelete;
        neogfx::action iRename;
        neogfx::action iEditMesh;
        line_edit iName;
        label iMessage;
        asset_model iModel;
        asset_presentation_model iPresentationModel;
        std::map<std::string, texture> iThumbnails;
        std::map<std::string, std::optional<neogfx::image>> iImages;
        // (a project's files' thumbnails are made by a thread (see make_thumbnails), as a file can take far longer than a frame to load:
        // one at a time, and only while its row is visible (see update_thumbnails))
        struct thumbnail_job
        {
            std::string key;
            asset_kind kind;
            std::string path;
            item_presentation_model_index index;
            std::uint32_t extent;               ///< (the thumbnail's, in pixels, square)
            std::vector<std::uint8_t> pixels;   ///< (made: RGBA; empty if it couldn't be)
            size extents;                       ///< (made: the pixels')
        };
        std::set<std::string> iFailedThumbnails;
        std::deque<thumbnail_job> iWantedThumbnails;
        std::string iMakingThumbnail;           ///< (the key of the one the thread has; empty if none)
        std::optional<widget_timer> iThumbnailTimer;
        bool iAwaitingThumbnails = false;
        std::thread iThumbnailThread;
        std::mutex iThumbnailMutex;             ///< (guards what follows)
        std::condition_variable iThumbnailWake;
        std::optional<thumbnail_job> iThumbnailToMake;
        std::optional<thumbnail_job> iThumbnailMade;
        bool iStopMakingThumbnails = false;
        std::string iDeleting;
        std::chrono::steady_clock::time_point iDeletingAt;
        sink iSink;
    };
}
