// mesh_modeling.hpp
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

#include <deque>
#include <functional>
#include <memory>
#include <optional>

#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/flow_layout.hpp>
#include <neogfx/gui/layout/grid_layout.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/check_box.hpp>
#include <neogfx/gui/widget/radio_button.hpp>
#include <neogfx/gui/widget/spin_box.hpp>
#include <neogfx/gui/widget/drop_list.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/group_box.hpp>
#include <neogfx/gui/widget/scrollable_widget.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/tools/DesignStudio/poly_mesh_ops.hpp>

// The scene editor's modeling mode (and the mesh editor window's, which is a scene editor opened on a model file in that mode): a
// node's mesh edited as a poly_mesh (see poly_mesh*.hpp): its vertices, edges (the model's: between face groups, open and hard
// edges) or face groups selected in the view and moved with the gizmo, and the tools in the Toolbox's Modeling panel.
namespace neogfx::DesignStudio
{
    namespace me = mesh_editing;

    enum class mesh_element_mode
    {
        Vertex,
        Edge,
        Face
    };

    // what modeling needs of the view: world points to view points (y up, as the mouse's) and back as rays
    struct modeling_view
    {
        std::function<std::optional<point>(vec3 const&)> project;
        std::function<std::optional<std::pair<vec3, vec3>>(point const&)> ray;
        std::function<vec3()> eye;
    };

    class mesh_modeling
    {
    public:
        typedef scene_graph::index node_index;
    public:
        mesh_modeling(scene_graph::i_scene_graph const& aScene, node_index aNode, scene_graph::index aMesh, mat44 const& aWorld);
    public:
        node_index node() const { return iNode; }
        scene_graph::index mesh_index() const { return iMesh; }
        me::poly_mesh const& mesh() const { return iPoly; }
        me::poly_mesh& mesh() { return iPoly; }
        mat44 const& world() const { return iWorld; }
        void set_world(mat44 const& aWorld) { iWorld = aWorld; iInverseWorld = inverse_of(aWorld); }
        mesh_element_mode mode() const { return iMode; }
        void set_mode(mesh_element_mode aMode);
        void reload(scene_graph::i_scene_graph const& aScene);
        void store(scene_graph::scene_graph_model& aScene);
        void store_positions(scene_graph::scene_graph_model& aScene, bool aTouch = true);
    public:
        // ---- selection ----
        std::set<me::vertex_index> const& vertices() const { return iVertices; }
        std::set<me::edge_key> const& edges() const { return iEdges; }
        std::set<me::group_index> const& groups() const { return iGroups; }
        bool has_selection() const { return !iVertices.empty() || !iEdges.empty() || !iGroups.empty(); }
        void clear_selection();
        void select_all();
        std::vector<bool> selected_faces() const;
        bool any_face_selected() const;
        std::vector<me::edge_key> selected_edges() const;
        std::set<me::vertex_index> selected_vertices() const;
        void select_faces(std::vector<bool> const& aFaces);
        std::optional<vec3> selection_center() const;
        bool pick(modeling_view const& aView, point const& aPosition, bool aToggle);
        std::optional<std::pair<me::face_index, vec3>> pick_face(modeling_view const& aView, point const& aPosition) const;
    public:
        void begin_transform();
        void transform(mat44 const& aWorldTransformation);
        void end_transform();
    public:
        // ---- lattice ----
        bool has_lattice() const { return iLattice.has_value(); }
        void begin_lattice(std::array<std::uint32_t, 3> const& aResolution);
        void end_lattice(bool aApply);
        std::set<std::size_t> const& lattice_points() const { return iLatticePoints; }
        bool pick_lattice_point(modeling_view const& aView, point const& aPosition, bool aToggle);
        std::optional<vec3> lattice_selection_center() const;
    public:
        void paint(i_graphics_context& aGc, modeling_view const& aView, std::function<point(point const&)> const& aToGc) const;
    public:
        me::topology const& topology() const;
        std::vector<me::edge_key> const& feature_edges() const;
        void changed();
        vec3 to_world(vec3 const& aLocal) const;
        vec3 to_local(vec3 const& aWorld) const;
        vec3 to_local_direction(vec3 const& aWorld) const;
    private:
        std::uint64_t topology_stamp() const;
        static mat44 inverse_of(mat44 const& aMatrix);
        static scalar distance_to_segment(point const& p, point const& a, point const& b);
    private:
        node_index iNode;
        scene_graph::index iMesh;
        std::vector<std::vector<me::vertex_index>> iStoredPositionSources; ///< (see store_positions: found once a store)
        mat44 iWorld;
        mat44 iInverseWorld;
        me::poly_mesh iPoly;
        mesh_element_mode iMode = mesh_element_mode::Face;
        std::set<me::vertex_index> iVertices;
        std::set<me::edge_key> iEdges;
        std::set<me::group_index> iGroups;
        std::vector<std::pair<me::vertex_index, vec3>> iStart;
        std::optional<me::lattice> iLattice;
        std::optional<me::poly_mesh> iLatticeBefore;
        std::set<std::size_t> iLatticePoints;
        std::vector<vec3> iLatticeStart;
        std::uint64_t iStoredTopology = 0u;
        mutable std::optional<me::topology> iTopology;
        mutable std::optional<std::vector<me::edge_key>> iFeatureEdges;
    };

    // The Modeling panel (in the Toolbox while modeling): the selection mode, and the tools in sections (each expanded or collapsed
    // by its header) with their settings; a tool's button calls OnTool with its name (see scene_editor::modeling_tool). Its rows flow 
    // onto more lines when the Toolbox is narrow (a label and its value kept together), so the panel is no wider than its widest item
// (and when the Toolbox is narrower than that, it scrolls: see flow_layout::do_minimum_size).
    class modeling_panel : public widget<>
    {
    public:
        std::function<void(std::string const&)> OnTool;
        std::function<void(mesh_element_mode)> OnMode;
    public:
        modeling_panel(i_layout& aLayout);
        ~modeling_panel();
    public:
        void set_mode(mesh_element_mode aMode);
        void set_other_nodes(std::vector<std::pair<scene_graph::index, std::string>> const& aNodes);
        std::optional<scene_graph::index> other_node() const;
        static std::uint32_t row_of(drop_list const& aList);
    public:
        radio_button* vertexMode = nullptr;
        radio_button* edgeMode = nullptr;
        radio_button* faceMode = nullptr;
        double_spin_box* extrudeDistance = nullptr;
        check_box* extrudeShell = nullptr;
        double_spin_box* insetDistance = nullptr;
        check_box* insetIndividual = nullptr;
        double_spin_box* bevelDistance = nullptr;
        double_spin_box* weldDistance = nullptr;
        drop_list* cutAxis = nullptr;
        check_box* subdivideSmooth = nullptr;
        double_spin_box* smoothStrength = nullptr;
        double_spin_box* smoothIterations = nullptr;
        check_box* smoothVolume = nullptr;
        double_spin_box* latticeResolution = nullptr;
        drop_list* warpAxis = nullptr;
        double_spin_box* warpAmount = nullptr;
        double_spin_box* displaceAmount = nullptr;
        double_spin_box* displaceFrequency = nullptr;
        double_spin_box* displaceSeed = nullptr;
        check_box* sculpt = nullptr;
        drop_list* sculptBrush = nullptr;
        double_spin_box* sculptRadius = nullptr;
        double_spin_box* sculptStrength = nullptr;
        check_box* sculptSymmetry = nullptr;
        drop_list* booleanOperation = nullptr;
        drop_list* otherNode = nullptr;
        check_box* removeOther = nullptr;
        double_spin_box* remeshCell = nullptr;
        double_spin_box* remeshSmoothing = nullptr;
        double_spin_box* simplifyPercent = nullptr;
        drop_list* mirrorAxis = nullptr;
        check_box* mirrorWeld = nullptr;
        drop_list* planeCutAxis = nullptr;
        drop_list* planeCutKeep = nullptr;
        check_box* planeCutFill = nullptr;
        drop_list* uvProjection = nullptr;
        drop_list* uvAxis = nullptr;
        double_spin_box* uvScale = nullptr;
        double_spin_box* unwrapAngle = nullptr;
        double_spin_box* normalsAngle = nullptr;
    private:
        // (the panel's widgets and layouts: destroyed in the reverse of the order they were made (so a widget before the layout it is 
        // in, and a layout before the widget it belongs to))
        template <typename Widget, typename Parent, typename... Args>
        Widget& make(Parent& aParent, Args&&... aArgs)
        {
            auto w = std::make_shared<Widget>(aParent, std::forward<Args>(aArgs)...);
            iItems.push_back(w);
            return *w;
        }
        i_layout& row(i_layout& aParent);
        i_layout& keep(i_layout& aParent);
        group_box& titleless_group_box(i_layout& aRow);
        i_layout& group(i_layout& aRow);
        i_layout& box(i_layout& aRow);
        i_layout& section(std::string const& aTitle);
        void tool(i_layout& aLayout, std::string const& aText, std::string const& aTool);
        double_spin_box& number(i_layout& aLayout, scalar aMinimum, scalar aMaximum, scalar aStep, scalar aValue);
        drop_list& axis(i_layout& aLayout);
        static void select_row(drop_list& aList, std::uint32_t aRow);
    private:
        vertical_layout iLayout;
        std::vector<std::shared_ptr<void>> iItems;
        std::vector<std::pair<scene_graph::index, std::string>> iOtherNodes;
        sink iSink;
    };
}
