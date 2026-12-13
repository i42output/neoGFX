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
        // (the mesh of a node: read from the scene)
        mesh_modeling(scene_graph::i_scene_graph const& aScene, node_index aNode, scene_graph::index aMesh, mat44 const& aWorld) :
            iNode{ aNode }, iMesh{ aMesh }, iWorld{ aWorld }
        {
            iInverseWorld = inverse_of(aWorld);
            reload(aScene);
        }
    public:
        node_index node() const { return iNode; }
        scene_graph::index mesh_index() const { return iMesh; }
        me::poly_mesh const& mesh() const { return iPoly; }
        me::poly_mesh& mesh() { return iPoly; }
        mat44 const& world() const { return iWorld; }
        void set_world(mat44 const& aWorld) { iWorld = aWorld; iInverseWorld = inverse_of(aWorld); }
        mesh_element_mode mode() const { return iMode; }
        void set_mode(mesh_element_mode aMode)
        {
            if (iMode == aMode)
                return;
            // (the selection carried over: what the old one touches)
            auto const vertices = selected_vertices();
            iMode = aMode;
            clear_selection();
            if (aMode == mesh_element_mode::Vertex)
                iVertices = vertices;
            else if (aMode == mesh_element_mode::Edge)
            {
                for (auto const e : feature_edges())
                    if (vertices.contains(me::edge_v0(e)) && vertices.contains(me::edge_v1(e)))
                        iEdges.insert(e);
            }
            else
                for (auto const& f : iPoly.faces)
                    if (vertices.contains(f.corners[0].vertex) && vertices.contains(f.corners[1].vertex) && vertices.contains(f.corners[2].vertex))
                        iGroups.insert(f.group);
        }
        // (read again from the scene: e.g. after undo (the selection cleared))
        void reload(scene_graph::i_scene_graph const& aScene)
        {
            iPoly = me::from_scene(aScene, iMesh);
            if (!iPoly.hasNormals)
                me::recompute_normals(iPoly);
            iStoredPositionSources.clear();
            clear_selection();
            changed();
        }
        // the mesh written back to the scene (its topology may have changed)
        void store(scene_graph::scene_graph_model& aScene)
        {
            me::to_scene(iPoly, aScene, iMesh);
            iStoredTopology = topology_stamp();
            iStoredPositionSources.clear();
            changed();
        }
        // (only its vertices moved since the last store: their positions written over the scene's (quicker, and no buffer data added); 
        // aTouch: the scene touched (its revision changed, so all that is built from it is made again), else not (e.g. during a drag, 
        // for which only the mesh's own entities are made again: see scene_graph_canvas::mesh_changed))
        void store_positions(scene_graph::scene_graph_model& aScene, bool aTouch = true)
        {
            if (iStoredTopology != topology_stamp())
            {
                store(aScene);
                return;
            }
            namespace sg = scene_graph;
            auto& mesh = aScene.mesh(iMesh);
            auto const elementCount = std::max<std::size_t>(iPoly.elements.size(), 1u);
            if (iStoredPositionSources.size() != elementCount)
            {
                // (each element's scene vertices' sources: the corners, distinct as to_scene makes them (see me::distinct_corners), in 
                // the same order (only their positions change until the next store, so found once, not on every move of a drag))
                iStoredPositionSources.assign(elementCount, {});
                me::distinct_corners distinct{ iPoly };
                for (std::uint32_t element = 0u; element < elementCount; ++element)
                {
                    auto& sources = iStoredPositionSources[element];
                    distinct.clear();
                    for (auto const& f : iPoly.faces)
                    {
                        if (f.element != element)
                            continue;
                        for (auto const& c : f.corners)
                            if (distinct.add(c).second)
                                sources.push_back(c.vertex);
                    }
                }
            }
            std::uint32_t primitiveIndex = 0u;
            for (std::uint32_t element = 0u; element < elementCount; ++element)
            {
                auto const& sources = iStoredPositionSources[element];
                std::vector<vec3f> positions;
                positions.reserve(sources.size());
                for (auto const v : sources)
                    positions.push_back(iPoly.position(v).as<float>());
                if (positions.empty())
                    continue;
                if (primitiveIndex >= mesh.primitives().size())
                    return store(aScene);
                auto const accessor = mesh.primitives()[primitiveIndex++].attributes().attribute(sg::vertex_attribute::POSITION);
                auto& a = aScene.accessor(accessor);
                if (a.count() != positions.size() || !a.has_buffer_view())
                    return store(aScene);
                auto& view = aScene.buffer_view(a.buffer_view());
                auto& buffer = aScene.buffer(view.buffer());
                auto* const data = static_cast<std::byte*>(buffer.data()) + view.byte_offset() + a.byte_offset();
                std::memcpy(data, positions.data(), positions.size() * sizeof(vec3f));
                vec3f lo = positions[0], hi = positions[0];
                for (auto const& p : positions)
                {
                    lo = lo.min(p);
                    hi = hi.max(p);
                }
                a.min() = neolib::vector<scalar>{ lo.x, lo.y, lo.z };
                a.max() = neolib::vector<scalar>{ hi.x, hi.y, hi.z };
            }
            if (aTouch)
                aScene.touch();
        }
    public:
        // ---- selection ----
        std::set<me::vertex_index> const& vertices() const { return iVertices; }
        std::set<me::edge_key> const& edges() const { return iEdges; }
        std::set<me::group_index> const& groups() const { return iGroups; }
        bool has_selection() const { return !iVertices.empty() || !iEdges.empty() || !iGroups.empty(); }
        void clear_selection()
        {
            iVertices.clear();
            iEdges.clear();
            iGroups.clear();
        }
        void select_all()
        {
            clear_selection();
            if (iMode == mesh_element_mode::Vertex)
                for (me::vertex_index v = 0u; v < iPoly.vertices.size(); ++v)
                    iVertices.insert(v);
            else if (iMode == mesh_element_mode::Edge)
                for (auto const e : feature_edges())
                    iEdges.insert(e);
            else
                for (auto const& f : iPoly.faces)
                    iGroups.insert(f.group);
        }
        // the faces selected (face mode), or those whose corners are all selected vertices (vertex mode) or that touch selected
        // edges (edge mode)
        std::vector<bool> selected_faces() const
        {
            std::vector<bool> result(iPoly.faces.size(), false);
            auto const vertices = selected_vertices();
            for (me::face_index f = 0u; f < iPoly.faces.size(); ++f)
            {
                auto const& face = iPoly.faces[f];
                if (iMode == mesh_element_mode::Face)
                    result[f] = iGroups.contains(face.group);
                else
                    result[f] = vertices.contains(face.corners[0].vertex) && vertices.contains(face.corners[1].vertex) && vertices.contains(face.corners[2].vertex);
            }
            return result;
        }
        bool any_face_selected() const
        {
            auto const faces = selected_faces();
            return std::find(faces.begin(), faces.end(), true) != faces.end();
        }
        std::vector<me::edge_key> selected_edges() const
        {
            if (iMode == mesh_element_mode::Edge)
                return { iEdges.begin(), iEdges.end() };
            // (the model's edges between selected vertices)
            std::vector<me::edge_key> result;
            auto const vertices = selected_vertices();
            for (auto const e : feature_edges())
                if (vertices.contains(me::edge_v0(e)) && vertices.contains(me::edge_v1(e)))
                    result.push_back(e);
            return result;
        }
        std::set<me::vertex_index> selected_vertices() const
        {
            if (iMode == mesh_element_mode::Vertex)
                return iVertices;
            if (iMode == mesh_element_mode::Edge)
                return me::vertices_of_edges({ iEdges.begin(), iEdges.end() });
            return me::vertices_of_faces(iPoly, me::faces_of_groups(iPoly, iGroups));
        }
        // the selection made the faces given (face mode: their groups; else their vertices or edges)
        void select_faces(std::vector<bool> const& aFaces)
        {
            clear_selection();
            for (me::face_index f = 0u; f < iPoly.faces.size() && f < aFaces.size(); ++f)
                if (aFaces[f])
                    iGroups.insert(iPoly.faces[f].group);
            if (iMode != mesh_element_mode::Face)
            {
                auto const groups = iGroups;
                iGroups.clear();
                auto const vertices = me::vertices_of_faces(iPoly, aFaces);
                if (iMode == mesh_element_mode::Vertex)
                    iVertices = vertices;
                else
                    for (auto const e : feature_edges())
                        if (vertices.contains(me::edge_v0(e)) && vertices.contains(me::edge_v1(e)))
                            iEdges.insert(e);
            }
        }
        // the selection's centre (world), if it has one
        std::optional<vec3> selection_center() const
        {
            auto const vertices = selected_vertices();
            if (vertices.empty())
                return {};
            vec3 sum{};
            for (auto const v : vertices)
                sum += iPoly.position(v);
            return to_world(sum / static_cast<scalar>(vertices.size()));
        }
        // a click: the element under the mouse selected (with Shift or Ctrl: added to the selection, or taken out of it)
        bool pick(modeling_view const& aView, point const& aPosition, bool aToggle)
        {
            if (!aToggle)
                clear_selection();
            if (iMode == mesh_element_mode::Face)
            {
                auto const hit = pick_face(aView, aPosition);
                if (!hit)
                    return false;
                auto const g = iPoly.faces[hit->first].group;
                if (aToggle && iGroups.contains(g))
                    iGroups.erase(g);
                else
                    iGroups.insert(g);
                return true;
            }
            auto const eye = aView.eye();
            if (iMode == mesh_element_mode::Vertex)
            {
                std::optional<me::vertex_index> nearest;
                scalar nearestDistance = 10.0_dip;
                scalar nearestDepth = std::numeric_limits<scalar>::max();
                for (me::vertex_index v = 0u; v < iPoly.vertices.size(); ++v)
                {
                    auto const world = to_world(iPoly.position(v));
                    auto const at = aView.project(world);
                    if (!at)
                        continue;
                    auto const d = (*at - aPosition).magnitude();
                    auto const depth = (world - eye).magnitude();
                    if (d < nearestDistance - 2.0_dip || (d < nearestDistance + 2.0_dip && depth < nearestDepth))
                    {
                        nearest = v;
                        nearestDistance = std::min(d, nearestDistance);
                        nearestDepth = depth;
                    }
                }
                if (!nearest)
                    return false;
                if (aToggle && iVertices.contains(*nearest))
                    iVertices.erase(*nearest);
                else
                    iVertices.insert(*nearest);
                return true;
            }
            std::optional<me::edge_key> nearest;
            scalar nearestDistance = 8.0_dip;
            for (auto const e : feature_edges())
            {
                auto const a = aView.project(to_world(iPoly.position(me::edge_v0(e))));
                auto const b = aView.project(to_world(iPoly.position(me::edge_v1(e))));
                if (!a || !b)
                    continue;
                auto const d = distance_to_segment(aPosition, *a, *b);
                if (d < nearestDistance)
                {
                    nearest = e;
                    nearestDistance = d;
                }
            }
            if (!nearest)
                return false;
            if (aToggle && iEdges.contains(*nearest))
                iEdges.erase(*nearest);
            else
                iEdges.insert(*nearest);
            return true;
        }
        // the face under the mouse, and where on it (the mesh's own space)
        std::optional<std::pair<me::face_index, vec3>> pick_face(modeling_view const& aView, point const& aPosition) const
        {
            auto const ray = aView.ray(aPosition);
            if (!ray)
                return {};
            auto const origin = to_local(ray->first);
            auto const through = to_local(ray->first + ray->second);
            auto const direction = through - origin;
            std::optional<std::pair<me::face_index, vec3>> result;
            scalar nearest = std::numeric_limits<scalar>::max();
            for (me::face_index f = 0u; f < iPoly.faces.size(); ++f)
            {
                // (Moller-Trumbore)
                auto const& a = iPoly.position(f, 0u);
                auto const e1 = iPoly.position(f, 1u) - a;
                auto const e2 = iPoly.position(f, 2u) - a;
                auto const p = direction.cross(e2);
                auto const det = e1.dot(p);
                if (std::abs(det) < 1e-14)
                    continue;
                auto const s = origin - a;
                auto const u = s.dot(p) / det;
                if (u < 0.0 || u > 1.0)
                    continue;
                auto const q = s.cross(e1);
                auto const v = direction.dot(q) / det;
                if (v < 0.0 || u + v > 1.0)
                    continue;
                auto const t = e2.dot(q) / det;
                if (t > 0.0 && t < nearest)
                {
                    nearest = t;
                    result = std::make_pair(f, origin + direction * t);
                }
            }
            return result;
        }
    public:
        // ---- moving the selection (by the gizmo) ----
        void begin_transform()
        {
            iStart.clear();
            for (auto const v : selected_vertices())
                iStart.emplace_back(v, iPoly.position(v));
            if (iLattice)
                iLatticeStart = iLattice->points();
        }
        // the selection (or, with a lattice, the selected lattice points) moved by a world transformation from where it was
        void transform(mat44 const& aWorldTransformation)
        {
            auto const local = iInverseWorld * aWorldTransformation * iWorld;
            auto const apply = [&](vec3 const& p)
            {
                auto const r = local * vec4{ p.x, p.y, p.z, 1.0 };
                return vec3{ r.x, r.y, r.z };
            };
            if (iLattice && !iLatticePoints.empty())
            {
                for (auto const i : iLatticePoints)
                    if (i < iLatticeStart.size())
                        iLattice->points()[i] = apply(iLatticeStart[i]);
                iLattice->apply(iPoly);
                return;
            }
            for (auto const& [v, p] : iStart)
                iPoly.position(v) = apply(p);
        }
        void end_transform()
        {
            me::refresh_normals(iPoly, selected_vertices(), to_rad(30.0));
            iStart.clear();
        }
    public:
        // ---- lattice ----
        bool has_lattice() const { return iLattice.has_value(); }
        void begin_lattice(std::array<std::uint32_t, 3> const& aResolution)
        {
            auto const vertices = selected_vertices();
            iLattice.emplace(iPoly, vertices, aResolution);
            iLatticeBefore = iPoly;
            iLatticePoints.clear();
        }
        void end_lattice(bool aApply)
        {
            if (!aApply && iLatticeBefore)
                iPoly = *iLatticeBefore;
            iLattice = std::nullopt;
            iLatticeBefore = std::nullopt;
            iLatticePoints.clear();
        }
        std::set<std::size_t> const& lattice_points() const { return iLatticePoints; }
        bool pick_lattice_point(modeling_view const& aView, point const& aPosition, bool aToggle)
        {
            if (!iLattice)
                return false;
            std::optional<std::size_t> nearest;
            scalar nearestDistance = 10.0_dip;
            for (std::size_t i = 0u; i < iLattice->points().size(); ++i)
                if (auto const at = aView.project(to_world(iLattice->points()[i])))
                    if (auto const d = (*at - aPosition).magnitude(); d < nearestDistance)
                    {
                        nearest = i;
                        nearestDistance = d;
                    }
            if (!aToggle)
                iLatticePoints.clear();
            if (!nearest)
                return false;
            if (aToggle && iLatticePoints.contains(*nearest))
                iLatticePoints.erase(*nearest);
            else
                iLatticePoints.insert(*nearest);
            return true;
        }
        std::optional<vec3> lattice_selection_center() const
        {
            if (!iLattice || iLatticePoints.empty())
                return {};
            vec3 sum{};
            for (auto const i : iLatticePoints)
                sum += iLattice->points()[i];
            return to_world(sum / static_cast<scalar>(iLatticePoints.size()));
        }
    public:
        // ---- drawing (over the view) ----
        void paint(i_graphics_context& aGc, modeling_view const& aView, std::function<point(point const&)> const& aToGc) const
        {
            color const edgeColor{ 0x40, 0xC0, 0xFF };
            color const selectedColor{ 0xFF, 0xA0, 0x20 };
            auto const line = [&](vec3 const& a, vec3 const& b, pen const& aPen)
            {
                auto const pa = aView.project(to_world(a));
                auto const pb = aView.project(to_world(b));
                if (pa && pb)
                    aGc.draw_line(aToGc(*pa), aToGc(*pb), aPen);
            };
            // (each vertex projected once, as it is first needed, not once for each edge it is on: projecting isn't cheap (see 
            // scene_graph_canvas::project) and this is drawn every frame)
            std::vector<std::optional<point>> projected(iPoly.vertices.size());
            std::vector<bool> isProjected(iPoly.vertices.size(), false);
            auto const at = [&](me::vertex_index v) -> std::optional<point> const&
            {
                if (!isProjected[v])
                {
                    isProjected[v] = true;
                    if (auto const p = aView.project(to_world(iPoly.position(v))))
                        projected[v] = aToGc(*p);
                }
                return projected[v];
            };
            auto const vertex_line = [&](me::vertex_index a, me::vertex_index b, pen const& aPen)
            {
                auto const& pa = at(a);
                auto const& pb = at(b);
                if (pa && pb)
                    aGc.draw_line(*pa, *pb, aPen);
            };
            auto const& features = feature_edges();
            pen const featurePen{ edgeColor.with_alpha(0.55), 1.0 };
            for (auto const e : features)
                vertex_line(me::edge_v0(e), me::edge_v1(e), featurePen);
            // (the selected faces' triangles' edges, the selected edges)
            if (iMode == mesh_element_mode::Face && !iGroups.empty())
            {
                pen const facePen{ selectedColor.with_alpha(0.5), 1.0 };
                for (auto const& f : iPoly.faces)
                    if (iGroups.contains(f.group))
                        for (std::uint32_t c = 0u; c < 3u; ++c)
                            vertex_line(f.corners[c].vertex, f.corners[(c + 1u) % 3u].vertex, facePen);
                pen const outlinePen{ selectedColor, 2.0 };
                me::topology const& t = topology();
                for (auto const e : features)
                {
                    bool on = false;
                    for (auto const f : t.edge_faces_of(e))
                        on = on || iGroups.contains(iPoly.faces[f].group);
                    if (on)
                        vertex_line(me::edge_v0(e), me::edge_v1(e), outlinePen);
                }
            }
            pen const edgePen{ selectedColor, 3.0 };
            for (auto const e : iEdges)
                vertex_line(me::edge_v0(e), me::edge_v1(e), edgePen);
            if (iMode == mesh_element_mode::Vertex)
                for (me::vertex_index v = 0u; v < iPoly.vertices.size(); ++v)
                    if (auto const& p = at(v))
                    {
                        bool const on = iVertices.contains(v);
                        aGc.fill_circle(*p, on ? 4.0_dip : 2.5_dip, on ? selectedColor : edgeColor);
                    }
            if (iLattice)
            {
                auto const& r = iLattice->resolution();
                auto const& points = iLattice->points();
                for (std::uint32_t k = 0u; k < r[2]; ++k)
                    for (std::uint32_t j = 0u; j < r[1]; ++j)
                        for (std::uint32_t i = 0u; i < r[0]; ++i)
                        {
                            auto const p = points[iLattice->point_index(i, j, k)];
                            if (i + 1u < r[0]) line(p, points[iLattice->point_index(i + 1u, j, k)], pen{ color::White.with_alpha(0.6), 1.0 });
                            if (j + 1u < r[1]) line(p, points[iLattice->point_index(i, j + 1u, k)], pen{ color::White.with_alpha(0.6), 1.0 });
                            if (k + 1u < r[2]) line(p, points[iLattice->point_index(i, j, k + 1u)], pen{ color::White.with_alpha(0.6), 1.0 });
                        }
                for (std::size_t i = 0u; i < points.size(); ++i)
                    if (auto const at = aView.project(to_world(points[i])))
                        aGc.fill_circle(aToGc(*at), iLatticePoints.contains(i) ? 5.0_dip : 3.5_dip, iLatticePoints.contains(i) ? selectedColor : color::White);
            }
        }
    public:
        // (cached: made again after a change (see changed))
        me::topology const& topology() const
        {
            if (!iTopology)
                iTopology.emplace(iPoly);
            return *iTopology;
        }
        std::vector<me::edge_key> const& feature_edges() const
        {
            if (!iFeatureEdges)
                iFeatureEdges = topology().feature_edges();
            return *iFeatureEdges;
        }
        // (the mesh changed: what is made from it made again, and a selection no longer in it dropped)
        void changed()
        {
            iTopology = std::nullopt;
            iFeatureEdges = std::nullopt;
            std::erase_if(iVertices, [&](me::vertex_index v) { return v >= iPoly.vertices.size(); });
            std::erase_if(iEdges, [&](me::edge_key e) { return me::edge_v0(e) >= iPoly.vertices.size() || me::edge_v1(e) >= iPoly.vertices.size(); });
        }
        vec3 to_world(vec3 const& aLocal) const
        {
            auto const r = iWorld * vec4{ aLocal.x, aLocal.y, aLocal.z, 1.0 };
            return vec3{ r.x, r.y, r.z };
        }
        vec3 to_local(vec3 const& aWorld) const
        {
            auto const r = iInverseWorld * vec4{ aWorld.x, aWorld.y, aWorld.z, 1.0 };
            return vec3{ r.x, r.y, r.z };
        }
        vec3 to_local_direction(vec3 const& aWorld) const
        {
            auto const r = iInverseWorld * vec4{ aWorld.x, aWorld.y, aWorld.z, 0.0 };
            return vec3{ r.x, r.y, r.z };
        }
    private:
        std::uint64_t topology_stamp() const
        {
            // (faces and their corners' vertices and attributes: changed by any edit that isn't only moving vertices)
            std::uint64_t h = iPoly.faces.size() * 0x9E3779B97F4A7C15ull ^ iPoly.vertices.size();
            for (auto const& f : iPoly.faces)
                for (auto const& c : f.corners)
                {
                    h = (h ^ c.vertex) * 0x100000001B3ull;
                    h = (h ^ static_cast<std::uint64_t>(std::llround(c.uv.x * 1e6) + std::llround(c.normal.x * 1e6) * 7 + std::llround(c.normal.y * 1e6) * 13)) * 0x100000001B3ull;
                }
            return h;
        }
        static mat44 inverse_of(mat44 const& aMatrix)
        {
            // (affine: the 3x3's inverse and the translation)
            mat33 m;
            for (std::uint32_t c = 0u; c < 3u; ++c)
                for (std::uint32_t r = 0u; r < 3u; ++r)
                    m[c][r] = aMatrix[c][r];
            auto const det = m[0][0] * (m[1][1] * m[2][2] - m[2][1] * m[1][2]) - m[1][0] * (m[0][1] * m[2][2] - m[2][1] * m[0][2]) +
                m[2][0] * (m[0][1] * m[1][2] - m[1][1] * m[0][2]);
            if (std::abs(det) < 1e-30)
                return mat44::identity();
            mat33 inv;
            inv[0][0] = (m[1][1] * m[2][2] - m[2][1] * m[1][2]) / det;
            inv[1][0] = -(m[1][0] * m[2][2] - m[2][0] * m[1][2]) / det;
            inv[2][0] = (m[1][0] * m[2][1] - m[2][0] * m[1][1]) / det;
            inv[0][1] = -(m[0][1] * m[2][2] - m[2][1] * m[0][2]) / det;
            inv[1][1] = (m[0][0] * m[2][2] - m[2][0] * m[0][2]) / det;
            inv[2][1] = -(m[0][0] * m[2][1] - m[2][0] * m[0][1]) / det;
            inv[0][2] = (m[0][1] * m[1][2] - m[1][1] * m[0][2]) / det;
            inv[1][2] = -(m[0][0] * m[1][2] - m[1][0] * m[0][2]) / det;
            inv[2][2] = (m[0][0] * m[1][1] - m[1][0] * m[0][1]) / det;
            vec3 const t{ aMatrix[3][0], aMatrix[3][1], aMatrix[3][2] };
            mat44 result = mat44::identity();
            for (std::uint32_t c = 0u; c < 3u; ++c)
                for (std::uint32_t r = 0u; r < 3u; ++r)
                    result[c][r] = inv[c][r];
            for (std::uint32_t r = 0u; r < 3u; ++r)
                result[3][r] = -(inv[0][r] * t.x + inv[1][r] * t.y + inv[2][r] * t.z);
            return result;
        }
        static scalar distance_to_segment(point const& p, point const& a, point const& b)
        {
            auto const dx = b.x - a.x, dy = b.y - a.y;
            auto const length2 = dx * dx + dy * dy;
            if (length2 <= 0.0)
                return (p - a).magnitude();
            auto const t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length2, 0.0, 1.0);
            return (p - point{ a.x + dx * t, a.y + dy * t }).magnitude();
        }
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
        modeling_panel(i_layout& aLayout) :
            widget<>{ aLayout },
            iLayout{ *this }
        {
            set_size_policy(size_constraint::Expanding);
            iLayout.set_padding(neogfx::padding{ 4.0_dip });
            iLayout.set_spacing(size{ 3.0_dip });
            // (the selection)
            {
                auto& r = group(row(iLayout));
                vertexMode = &make<radio_button>(r, "Vertex"_t);
                edgeMode = &make<radio_button>(r, "Edge"_t);
                faceMode = &make<radio_button>(r, "Face"_t);
                faceMode->set_on();
                iSink += vertexMode->On([this]() { if (OnMode) OnMode(mesh_element_mode::Vertex); });
                iSink += edgeMode->On([this]() { if (OnMode) OnMode(mesh_element_mode::Edge); });
                iSink += faceMode->On([this]() { if (OnMode) OnMode(mesh_element_mode::Face); });
                auto& r2 = row(iLayout);
                auto& select = group(r2);
                tool(select, "All", "select_all");
                tool(select, "None", "select_none");
                tool(r2, "Done", "done");
            }
            // ---- polygon editing ----
            auto& edit = section("Edit");
            {
                auto& r = group(row(edit));
                tool(r, "Extrude", "extrude");
                extrudeDistance = &number(r, -100.0, 100.0, 0.1, 0.5);
                extrudeShell = &make<check_box>(r, "Shell"_t);
            }
            {
                auto& r = group(row(edit));
                tool(r, "Inset", "inset");
                insetDistance = &number(r, 0.0, 100.0, 0.05, 0.1);
                insetIndividual = &make<check_box>(r, "Each face"_t);
            }
            {
                auto& r = group(row(edit));
                tool(r, "Bevel", "bevel");
                bevelDistance = &number(r, 0.0, 100.0, 0.01, 0.05);
            }
            {
                auto& r = row(edit);
                tool(r, "Bridge", "bridge");
                tool(r, "Fill hole", "fill");
                tool(r, "Flip", "flip");
            }
            {
                // (welding: the selection's vertices together, or those within a distance of each other)
                auto& weld = group(row(edit));
                tool(weld, "Weld", "weld");
                tool(weld, "Weld within", "weld_distance");
                weldDistance = &number(weld, 0.0, 10.0, 0.001, 0.001);
            }
            {
                auto& r = row(edit);
                tool(r, "Delete", "delete");
                tool(r, "Dissolve", "dissolve");
                tool(r, "Join faces", "merge_groups");
            }
            {
                auto& r = row(edit);
                auto& cut = group(r);
                tool(cut, "Cut", "cut");
                cutAxis = &axis(cut);
                auto& subdivide = group(r);
                tool(subdivide, "Subdivide", "subdivide");
                subdivideSmooth = &make<check_box>(subdivide, "Smooth"_t);
            }
            {
                auto& r = group(row(edit));
                tool(r, "Hard edges", "hard");
                tool(r, "Soft edges", "soft");
            }
            // ---- deforming ----
            auto& deform = section("Deform");
            {
                auto& r = box(row(deform));
                auto& smooth = keep(r);
                tool(smooth, "Smooth", "smooth");
                smoothStrength = &number(smooth, 0.0, 1.0, 0.05, 0.5);
                smoothIterations = &number(smooth, 1.0, 100.0, 1.0, 5.0);
                smoothVolume = &make<check_box>(r, "Keep volume"_t);
                smoothVolume->set_checked(true);
            }
            {
                auto& r = box(row(deform));
                auto& lattice = keep(r);
                tool(lattice, "Lattice", "lattice");
                latticeResolution = &number(lattice, 2.0, 8.0, 1.0, 3.0);
                auto& finish = keep(r);
                tool(finish, "Apply", "lattice_apply");
                tool(finish, "Cancel", "lattice_cancel");
            }
            {
                // (bend, twist and taper, and their settings (kept with them): the axis and the amount (bend and twist: degrees; 
                // taper: percent))
                auto& warp = group(row(deform));
                tool(warp, "Bend", "bend");
                tool(warp, "Twist", "twist");
                tool(warp, "Taper", "taper");
                warpAxis = &axis(warp);
                warpAmount = &number(warp, -1000.0, 1000.0, 5.0, 45.0);
            }
            {
                auto& r = group(row(deform));
                tool(r, "Displace", "displace");
                displaceAmount = &number(r, -10.0, 10.0, 0.01, 0.05);
                displaceFrequency = &number(r, 0.01, 100.0, 0.5, 2.0);
                displaceSeed = &number(r, 0.0, 9999.0, 1.0, 1.0);
            }
            {
                // (sculpting and its brush's settings)
                auto& r = box(row(deform));
                auto& brush = keep(r);
                sculpt = &make<check_box>(brush, "Sculpt"_t);
                sculptBrush = &make<drop_list>(brush);
                for (auto const& name : { "Draw", "Inflate", "Smooth", "Flatten", "Pinch", "Grab" })
                    sculptBrush->model().insert_item(item_model_index{ sculptBrush->model().rows() }, string{ name });
                select_row(*sculptBrush, 0u);
                iSink += sculpt->Checked([this]() { if (OnTool) OnTool("sculpt_on"); });
                iSink += sculpt->Unchecked([this]() { if (OnTool) OnTool("sculpt_off"); });
                auto& radius = keep(r);
                make<label>(radius, "Radius"_t);
                sculptRadius = &number(radius, 0.01, 100.0, 0.05, 0.5);
                auto& strength = keep(r);
                make<label>(strength, "Strength"_t);
                sculptStrength = &number(strength, -10.0, 10.0, 0.01, 0.05);
                sculptSymmetry = &make<check_box>(r, "Mirror x"_t);
            }
            // ---- whole meshes ----
            auto& mesh = section("Mesh");
            {
                // (combining with another node: Boolean and Merge, and whether the other is removed after)
                auto& r = box(row(mesh));
                auto& operation = keep(r);
                tool(operation, "Boolean", "boolean");
                booleanOperation = &make<drop_list>(operation);
                for (auto const& name : { "Union", "Subtract", "Intersect" })
                    booleanOperation->model().insert_item(item_model_index{ booleanOperation->model().rows() }, string{ name });
                select_row(*booleanOperation, 1u);
                auto& with = keep(r);
                make<label>(with, "with"_t);
                otherNode = &make<drop_list>(with);
                otherNode->set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
                tool(r, "Merge with", "merge");
                removeOther = &make<check_box>(r, "Remove other"_t);
                removeOther->set_checked(true);
            }
            {
                auto& r = group(row(mesh));
                tool(r, "Separate", "separate");
                tool(r, "Separate parts", "separate_parts");
            }
            {
                auto& r = group(row(mesh));
                tool(r, "Remesh", "remesh");
                remeshCell = &number(r, 0.001, 10.0, 0.01, 0.05);
                remeshSmoothing = &number(r, 0.0, 20.0, 1.0, 2.0);
            }
            {
                auto& percent = group(row(mesh));
                tool(percent, "Simplify", "simplify");
                simplifyPercent = &number(percent, 1.0, 100.0, 5.0, 50.0);
                make<label>(percent, "%"_t);
            }
            {
                auto& r = group(row(mesh));
                tool(r, "Mirror", "mirror");
                mirrorAxis = &axis(r);
                mirrorWeld = &make<check_box>(r, "Weld"_t);
                mirrorWeld->set_checked(true);
            }
            {
                auto& r = box(row(mesh));
                auto& cut = keep(r);
                tool(cut, "Plane cut", "plane_cut");
                planeCutAxis = &axis(cut);
                auto& kept = keep(r);
                planeCutKeep = &make<drop_list>(kept);
                for (auto const& name : { "Keep below", "Keep above", "Keep both" })
                    planeCutKeep->model().insert_item(item_model_index{ planeCutKeep->model().rows() }, string{ name });
                select_row(*planeCutKeep, 0u);
                planeCutFill = &make<check_box>(kept, "Fill"_t);
                planeCutFill->set_checked(true);
            }
            // ---- UVs and normals ----
            auto& uvs = section("UVs and normals");
            {
                auto& r = box(row(uvs));
                auto& project = keep(r);
                tool(project, "Project", "project_uv");
                uvProjection = &make<drop_list>(project);
                for (auto const& name : { "Planar", "Box", "Cylinder", "Sphere" })
                    uvProjection->model().insert_item(item_model_index{ uvProjection->model().rows() }, string{ name });
                select_row(*uvProjection, 1u);
                auto& where = keep(r);
                uvAxis = &axis(where);
                uvScale = &number(where, 0.001, 1000.0, 0.1, 1.0);
            }
            {
                auto& angle = group(row(uvs));
                tool(angle, "Unwrap", "unwrap");
                unwrapAngle = &number(angle, 1.0, 180.0, 5.0, 66.0);
                make<label>(angle, "deg"_t);
            }
            {
                // (Normals and Hard by angle: both by the angle)
                auto& r = box(row(uvs));
                auto& angle = keep(r);
                tool(angle, "Normals", "normals");
                normalsAngle = &number(angle, 0.0, 180.0, 5.0, 30.0);
                make<label>(angle, "deg"_t);
                tool(r, "Hard by angle", "hard_by_angle");
            }
            {
                auto& r = row(uvs);
                tool(r, "Tangents", "tangents");
            }
            // (the help in short lines, so it doesn't widen the panel)
            for (auto const& line : { "Click: select"_t, "Shift/Ctrl+click: add or remove"_t, "Drag the gizmo: move"_t, "1-3: vertex, edge, face"_t, 
                "Ctrl+A: all; Esc: done"_t })
                make<label>(iLayout, line);
            iLayout.add_spacer();
        }
        ~modeling_panel()
        {
            iSink.clear();
            while (!iItems.empty())
                iItems.pop_back();
        }
    public:
        void set_mode(mesh_element_mode aMode)
        {
            auto* const button = aMode == mesh_element_mode::Vertex ? vertexMode : aMode == mesh_element_mode::Edge ? edgeMode : faceMode;
            if (!button->is_on())
                button->set_on();
        }
        // (the other nodes with meshes, for Boolean and Merge)
        void set_other_nodes(std::vector<std::pair<scene_graph::index, std::string>> const& aNodes)
        {
            iOtherNodes = aNodes;
            otherNode->model().clear();
            for (auto const& n : aNodes)
                otherNode->model().insert_item(item_model_index{ otherNode->model().rows() }, string{ n.second });
            if (!aNodes.empty())
                select_row(*otherNode, 0u);
        }
        std::optional<scene_graph::index> other_node() const
        {
            if (!otherNode->has_selection() || otherNode->selection().row() >= iOtherNodes.size())
                return {};
            return iOtherNodes[otherNode->selection().row()].first;
        }
        static std::uint32_t row_of(drop_list const& aList)
        {
            return aList.has_selection() ? aList.selection().row() : 0u;
        }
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
        i_layout& row(i_layout& aParent)
        {
            auto& r = make<flow_layout>(aParent);
            r.set_spacing(size{ 3.0_dip });
            r.set_padding(neogfx::padding{});
            r.set_alignment(alignment::Left | alignment::VCenter);
            return r;
        }
        // (items in a row kept on one line together (e.g. a label and its value))
        i_layout& keep(i_layout& aParent)
        {
            auto& g = make<horizontal_layout>(aParent);
            g.set_spacing(size{ 3.0_dip });
            g.set_padding(neogfx::padding{});
            g.set_alignment(alignment::Left | alignment::VCenter);
            return g;
        }
        // (a group box without a title, in a row, for related controls (e.g. a tool and its settings))
        group_box& titleless_group_box(i_layout& aRow)
        {
            auto& g = make<group_box>(aRow);
            g.label().hide();
            return g;
        }
        // (related controls kept on one line together, in a group box (without a title))
        i_layout& group(i_layout& aRow)
        {
            return keep(titleless_group_box(aRow).item_layout());
        }
        // (related controls in a group box (without a title), flowing onto more lines when the Toolbox is narrow (those to be kept 
        // together in a keep))
        i_layout& box(i_layout& aRow)
        {
            auto& f = make<flow_layout>(titleless_group_box(aRow).item_layout());
            f.set_spacing(size{ 3.0_dip });
            f.set_padding(neogfx::padding{});
            f.set_alignment(alignment::Left | alignment::VCenter);
            return f;
        }
        // (a section: its header (clicked: its content shown or hidden; its expander arrow the scene inspector's (see inspector_node)) 
        // and its content)
        i_layout& section(std::string const& aTitle)
        {
            auto& header = make<push_button>(iLayout, string{ aTitle }, push_button_style::Toolbar);
            header.set_focus_policy(focus_policy::NoFocus);
            header.set_image_extents(size{ 12.0_dip, 12.0_dip });
            header.label().layout().set_alignment(alignment::Left | alignment::VCenter);
            header.label().text_widget().set_alignment(alignment::Left | alignment::VCenter);
            auto const set_arrow = [&header](bool aExpanded)
            {
                header.set_image(image{ string{ aExpanded ? 
                    ":/neogfx/DesignStudio/default_nel/resources/scene_editor/tree_expanded.svg" :
                    ":/neogfx/DesignStudio/default_nel/resources/scene_editor/tree_collapsed.svg" } });
            };
            set_arrow(true);
            auto& content = make<widget<>>(iLayout);
            // (its height its minimum (its rows' as wrapped): not squeezed below it, which would cut its rows off)
            content.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
            auto& layout = make<vertical_layout>(content);
            layout.set_padding(neogfx::padding{ 8.0_dip, 0.0, 0.0, 0.0 });
            layout.set_spacing(size{ 3.0_dip });
            iSink += header.Clicked([&content, set_arrow]()
            {
                content.show(!content.visible());
                set_arrow(content.visible());
            });
            return layout;
        }
        void tool(i_layout& aLayout, std::string const& aText, std::string const& aTool)
        {
            auto& button = make<push_button>(aLayout, string{ aText });
            button.set_focus_policy(focus_policy::NoFocus);
            iSink += button.Clicked([this, aTool]() { if (OnTool) OnTool(aTool); });
        }
        double_spin_box& number(i_layout& aLayout, scalar aMinimum, scalar aMaximum, scalar aStep, scalar aValue)
        {
            auto& box = make<double_spin_box>(aLayout);
            box.set_minimum(aMinimum);
            box.set_maximum(aMaximum);
            box.set_step(aStep);
            box.set_value(aValue);
            box.set_size_policy(size_constraint::Minimum, size_constraint::Minimum);
            return box;
        }
        drop_list& axis(i_layout& aLayout)
        {
            auto& list = make<drop_list>(aLayout);
            for (auto const& name : { "X", "Y", "Z" })
                list.model().insert_item(item_model_index{ list.model().rows() }, string{ name });
            select_row(list, 1u);
            return list;
        }
        static void select_row(drop_list& aList, std::uint32_t aRow)
        {
            aList.selection_model().set_current_index(aList.presentation_model().from_item_model_index(item_model_index{ aRow }));
            aList.accept_selection();
        }
    private:
        vertical_layout iLayout;
        std::vector<std::shared_ptr<void>> iItems;
        std::vector<std::pair<scene_graph::index, std::string>> iOtherNodes;
        sink iSink;
    };
}
