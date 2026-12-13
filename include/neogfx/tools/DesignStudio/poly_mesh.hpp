// poly_mesh.hpp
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

#include <neogfx/tools/DesignStudio/DesignStudio.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <neogfx/gfx/scene_graph.hpp>

// The mesh editor's model of a mesh: triangles over shared (welded) vertices, each triangle in an element (a glTF primitive: its
// material slot) and a face group (the faces that are edited as one: on loading, each element's connected coplanar triangles). Each
// triangle corner has its own attributes (texture coordinates, normal, colour, tangent), so seams and hard edges are kept. It is
// made from a scene's mesh (from_scene) and written back to it (to_scene); the editing operations are in poly_mesh_*.hpp.
namespace neogfx::DesignStudio::mesh_editing
{
    typedef std::uint32_t vertex_index;
    typedef std::uint32_t face_index;
    typedef std::uint32_t group_index;
    typedef std::uint64_t edge_key;

    constexpr vertex_index no_vertex = std::numeric_limits<vertex_index>::max();

    // an edge by its two vertices (in either order)
    inline edge_key make_edge(vertex_index aV0, vertex_index aV1)
    {
        auto const lo = std::min(aV0, aV1);
        auto const hi = std::max(aV0, aV1);
        return (static_cast<edge_key>(lo) << 32u) | static_cast<edge_key>(hi);
    }
    inline vertex_index edge_v0(edge_key aEdge) { return static_cast<vertex_index>(aEdge >> 32u); }
    inline vertex_index edge_v1(edge_key aEdge) { return static_cast<vertex_index>(aEdge & 0xFFFFFFFFull); }

    struct corner
    {
        vertex_index vertex = no_vertex;
        vec2 uv{};          ///< TEXCOORD_0 (glTF's convention: v down)
        vec2 uv1{};         ///< TEXCOORD_1
        vec3 normal{};
        vec4 color{ 1.0, 1.0, 1.0, 1.0 };
        vec4 tangent{ 1.0, 0.0, 0.0, 1.0 };
    };

    struct face
    {
        std::array<corner, 3> corners;
        std::uint32_t element = 0u;     ///< its primitive (and so its material slot)
        group_index group = 0u;
    };

    struct vertex
    {
        vec3 position{};
        vec4 joints{};      ///< JOINTS_0 (skinned meshes)
        vec4 weights{};     ///< WEIGHTS_0
    };

    struct element_info
    {
        scene_graph::index material = scene_graph::invalid_index;
    };

    struct aabb3
    {
        vec3 min{ std::numeric_limits<scalar>::max(), std::numeric_limits<scalar>::max(), std::numeric_limits<scalar>::max() };
        vec3 max{ std::numeric_limits<scalar>::lowest(), std::numeric_limits<scalar>::lowest(), std::numeric_limits<scalar>::lowest() };
        bool empty() const { return min.x > max.x; }
        void add(vec3 const& aPoint) { min = min.min(aPoint); max = max.max(aPoint); }
        vec3 center() const { return (min + max) * 0.5; }
        vec3 extents() const { return max - min; }
    };

    class poly_mesh
    {
    public:
        std::vector<vertex> vertices;
        std::vector<face> faces;
        std::vector<element_info> elements;
        std::set<edge_key> hardEdges;       ///< edges whose normals aren't smoothed across (see recompute_normals)
        bool hasUv = false;
        bool hasUv1 = false;
        bool hasNormals = false;
        bool hasColors = false;
        bool hasTangents = false;
        bool hasSkin = false;
    public:
        vec3 const& position(vertex_index aVertex) const { return vertices[aVertex].position; }
        vec3& position(vertex_index aVertex) { return vertices[aVertex].position; }
        vec3 const& position(face_index aFace, std::uint32_t aCorner) const { return vertices[faces[aFace].corners[aCorner].vertex].position; }
        vertex_index vertex_of(face_index aFace, std::uint32_t aCorner) const { return faces[aFace].corners[aCorner].vertex; }
        // a face's normal (unit; zero if degenerate) and twice its area
        vec3 face_cross(face_index aFace) const
        {
            auto const& a = position(aFace, 0u);
            return (position(aFace, 1u) - a).cross(position(aFace, 2u) - a);
        }
        vec3 face_normal(face_index aFace) const
        {
            auto const n = face_cross(aFace);
            auto const m = n.magnitude();
            return m > 0.0 ? n / m : vec3{};
        }
        scalar face_area(face_index aFace) const { return face_cross(aFace).magnitude() * 0.5; }
        vec3 face_center(face_index aFace) const { return (position(aFace, 0u) + position(aFace, 1u) + position(aFace, 2u)) / 3.0; }
        aabb3 bounds() const
        {
            aabb3 result;
            for (auto const& f : faces)
                for (auto const& c : f.corners)
                    result.add(vertices[c.vertex].position);
            return result;
        }
        group_index next_group() const
        {
            group_index result = 0u;
            for (auto const& f : faces)
                result = std::max(result, f.group + 1u);
            return result;
        }
        vertex_index add_vertex(vec3 const& aPosition)
        {
            vertices.push_back(vertex{ aPosition });
            return static_cast<vertex_index>(vertices.size() - 1u);
        }
        vertex_index add_vertex(vertex const& aVertex)
        {
            vertices.push_back(aVertex);
            return static_cast<vertex_index>(vertices.size() - 1u);
        }
        face_index add_face(corner const& aC0, corner const& aC1, corner const& aC2, std::uint32_t aElement, group_index aGroup)
        {
            faces.push_back(face{ { aC0, aC1, aC2 }, aElement, aGroup });
            return static_cast<face_index>(faces.size() - 1u);
        }
        // a face of three vertices, its corners' other attributes those of the nearest corner of aLike (if given) or defaults
        face_index add_face(vertex_index aV0, vertex_index aV1, vertex_index aV2, std::uint32_t aElement, group_index aGroup)
        {
            corner c0; c0.vertex = aV0;
            corner c1; c1.vertex = aV1;
            corner c2; c2.vertex = aV2;
            return add_face(c0, c1, c2, aElement, aGroup);
        }
    public:
        // removes faces (by flag), then vertices no face uses (renumbering)
        void remove_faces(std::vector<bool> const& aRemove)
        {
            std::vector<face> kept;
            kept.reserve(faces.size());
            for (face_index f = 0u; f < faces.size(); ++f)
                if (f >= aRemove.size() || !aRemove[f])
                    kept.push_back(faces[f]);
            faces = std::move(kept);
            compact();
        }
        // removes degenerate faces (two corners the same vertex) and vertices no face uses (renumbering; hard edges kept)
        void compact()
        {
            std::erase_if(faces, [](face const& aFace)
            {
                return aFace.corners[0].vertex == aFace.corners[1].vertex || aFace.corners[1].vertex == aFace.corners[2].vertex ||
                    aFace.corners[2].vertex == aFace.corners[0].vertex;
            });
            std::vector<vertex_index> remap(vertices.size(), no_vertex);
            std::vector<vertex> kept;
            for (auto& f : faces)
                for (auto& c : f.corners)
                {
                    if (remap[c.vertex] == no_vertex)
                    {
                        remap[c.vertex] = static_cast<vertex_index>(kept.size());
                        kept.push_back(vertices[c.vertex]);
                    }
                    c.vertex = remap[c.vertex];
                }
            vertices = std::move(kept);
            std::set<edge_key> hard;
            for (auto const e : hardEdges)
                if (edge_v0(e) < remap.size() && edge_v1(e) < remap.size() && remap[edge_v0(e)] != no_vertex && remap[edge_v1(e)] != no_vertex)
                    hard.insert(make_edge(remap[edge_v0(e)], remap[edge_v1(e)]));
            hardEdges = std::move(hard);
        }
        // the corner of a face at a vertex (or -1)
        int corner_at(face_index aFace, vertex_index aVertex) const
        {
            for (int c = 0; c < 3; ++c)
                if (faces[aFace].corners[c].vertex == aVertex)
                    return c;
            return -1;
        }
    };

    // Adjacency, made from a mesh (and out of date once it changes): each edge's faces (in the order of their triangles), each
    // vertex's faces, and the edges that are drawn and picked in edge mode (feature edges: between groups, open edges and hard
    // edges, not those within a group's faces)
    class topology
    {
    public:
        struct edge_faces
        {
            std::vector<face_index> faces;
        };
    public:
        explicit topology(poly_mesh const& aMesh) :
            iMesh{ aMesh }
        {
            iVertexFaces.resize(aMesh.vertices.size());
            for (face_index f = 0u; f < aMesh.faces.size(); ++f)
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const v0 = aMesh.vertex_of(f, c);
                    auto const v1 = aMesh.vertex_of(f, (c + 1u) % 3u);
                    iEdges[make_edge(v0, v1)].faces.push_back(f);
                    iVertexFaces[v0].push_back(f);
                }
        }
    public:
        std::unordered_map<edge_key, edge_faces> const& edges() const { return iEdges; }
        std::vector<face_index> const& edge_faces_of(edge_key aEdge) const
        {
            static std::vector<face_index> const sNone;
            auto const existing = iEdges.find(aEdge);
            return existing != iEdges.end() ? existing->second.faces : sNone;
        }
        std::vector<face_index> const& vertex_faces(vertex_index aVertex) const { return iVertexFaces[aVertex]; }
        bool is_boundary(edge_key aEdge) const { return edge_faces_of(aEdge).size() == 1u; }
        bool is_feature(edge_key aEdge) const
        {
            auto const& adjacent = edge_faces_of(aEdge);
            if (adjacent.size() != 2u)
                return !adjacent.empty();
            auto const& f0 = iMesh.faces[adjacent[0]];
            auto const& f1 = iMesh.faces[adjacent[1]];
            return f0.group != f1.group || f0.element != f1.element || iMesh.hardEdges.contains(aEdge);
        }
        std::vector<edge_key> feature_edges() const
        {
            std::vector<edge_key> result;
            for (auto const& e : iEdges)
                if (is_feature(e.first))
                    result.push_back(e.first);
            std::sort(result.begin(), result.end());
            return result;
        }
        // the vertices sharing an edge with a vertex
        std::vector<vertex_index> neighbours(vertex_index aVertex) const
        {
            std::vector<vertex_index> result;
            for (auto const f : iVertexFaces[aVertex])
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const v = iMesh.vertex_of(f, c);
                    if (v != aVertex && std::find(result.begin(), result.end(), v) == result.end())
                        result.push_back(v);
                }
            return result;
        }
        bool is_boundary_vertex(vertex_index aVertex) const
        {
            for (auto const n : neighbours(aVertex))
                if (is_boundary(make_edge(aVertex, n)))
                    return true;
            return false;
        }
        // the face across an edge from a face (or none)
        std::optional<face_index> across(face_index aFace, edge_key aEdge) const
        {
            for (auto const f : edge_faces_of(aEdge))
                if (f != aFace)
                    return f;
            return {};
        }
        // a face's edge that goes from aV0 to aV1 in its winding
        static bool has_directed_edge(poly_mesh const& aMesh, face_index aFace, vertex_index aV0, vertex_index aV1)
        {
            for (std::uint32_t c = 0u; c < 3u; ++c)
                if (aMesh.vertex_of(aFace, c) == aV0 && aMesh.vertex_of(aFace, (c + 1u) % 3u) == aV1)
                    return true;
            return false;
        }
    private:
        poly_mesh const& iMesh;
        std::unordered_map<edge_key, edge_faces> iEdges;
        std::vector<std::vector<face_index>> iVertexFaces;
    };

    // The boundary of a set of faces: its edges (each directed as in the face that is in the set) chained into loops (or open
    // chains, where the mesh's own boundary or a non-manifold vertex ends one)
    struct boundary_loop
    {
        std::vector<vertex_index> vertices;    ///< in order (each to the next is an edge of the region's faces, in their winding)
        bool closed = false;
    };

    inline std::vector<boundary_loop> region_boundary(poly_mesh const& aMesh, topology const& aTopology, std::vector<bool> const& aInRegion)
    {
        // directed boundary edges: an edge of a face in the region whose other face is not in it (or that has none)
        std::multimap<vertex_index, vertex_index> next;
        std::set<std::pair<vertex_index, vertex_index>> unused;
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            if (aInRegion[f])
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const v0 = aMesh.vertex_of(f, c);
                    auto const v1 = aMesh.vertex_of(f, (c + 1u) % 3u);
                    bool inner = false;
                    for (auto const other : aTopology.edge_faces_of(make_edge(v0, v1)))
                        if (other != f && aInRegion[other])
                            inner = true;
                    if (!inner)
                    {
                        next.emplace(v0, v1);
                        unused.emplace(v0, v1);
                    }
                }
        std::vector<boundary_loop> result;
        while (!unused.empty())
        {
            auto const start = *unused.begin();
            boundary_loop loop;
            loop.vertices.push_back(start.first);
            auto current = start;
            unused.erase(start);
            for (;;)
            {
                loop.vertices.push_back(current.second);
                if (current.second == start.first)
                {
                    loop.vertices.pop_back();
                    loop.closed = true;
                    break;
                }
                std::optional<std::pair<vertex_index, vertex_index>> following;
                auto const range = next.equal_range(current.second);
                for (auto i = range.first; i != range.second; ++i)
                    if (unused.contains(std::make_pair(i->first, i->second)))
                    {
                        following = std::make_pair(i->first, i->second);
                        break;
                    }
                if (!following)
                    break;
                current = *following;
                unused.erase(current);
            }
            result.push_back(std::move(loop));
        }
        return result;
    }

    // the faces around a vertex in winding order (a fan: open where the mesh's boundary is; empty for a non-manifold vertex)
    inline std::vector<face_index> vertex_fan(poly_mesh const& aMesh, topology const& aTopology, vertex_index aVertex, bool* aClosed = nullptr)
    {
        auto const& around = aTopology.vertex_faces(aVertex);
        if (aClosed)
            *aClosed = false;
        if (around.empty())
            return {};
        // each face's corner at the vertex: (previous vertex, next vertex) in its winding
        std::map<vertex_index, face_index> byPrevious;
        std::map<face_index, vertex_index> nextOf;
        for (auto const f : around)
        {
            auto const c = aMesh.corner_at(f, aVertex);
            auto const previous = aMesh.vertex_of(f, (c + 2) % 3);
            auto const following = aMesh.vertex_of(f, (c + 1) % 3);
            if (byPrevious.contains(previous))
                return {};
            byPrevious[previous] = f;
            nextOf[f] = following;
        }
        // (start where no face leads in: the fan is open there)
        face_index start = around[0];
        std::set<vertex_index> nexts;
        for (auto const& n : nextOf)
            nexts.insert(n.second);
        bool closed = true;
        for (auto const& p : byPrevious)
            if (!nexts.contains(p.first))
            {
                start = p.second;
                closed = false;
                break;
            }
        std::vector<face_index> result;
        std::set<face_index> seen;
        auto f = start;
        for (;;)
        {
            result.push_back(f);
            seen.insert(f);
            auto const following = byPrevious.find(nextOf[f]);
            if (following == byPrevious.end() || seen.contains(following->second))
                break;
            f = following->second;
        }
        if (result.size() != around.size())
            return {};
        if (aClosed)
            *aClosed = closed;
        return result;
    }

    // (face groups made again: each element's connected faces that are coplanar (within aAngle radians) with their neighbours)
    inline void group_coplanar(poly_mesh& aMesh, scalar aAngle = 1e-3)
    {
        topology const t{ aMesh };
        std::vector<group_index> group(aMesh.faces.size(), std::numeric_limits<group_index>::max());
        group_index next = 0u;
        auto const cosine = std::cos(aAngle);
        for (face_index seed = 0u; seed < aMesh.faces.size(); ++seed)
        {
            if (group[seed] != std::numeric_limits<group_index>::max())
                continue;
            auto const normal = aMesh.face_normal(seed);
            std::vector<face_index> stack{ seed };
            group[seed] = next;
            while (!stack.empty())
            {
                auto const f = stack.back();
                stack.pop_back();
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const e = make_edge(aMesh.vertex_of(f, c), aMesh.vertex_of(f, (c + 1u) % 3u));
                    if (aMesh.hardEdges.contains(e))
                        continue;
                    auto const& adjacent = t.edge_faces_of(e);
                    if (adjacent.size() != 2u)
                        continue;
                    for (auto const other : adjacent)
                        if (group[other] == std::numeric_limits<group_index>::max() && aMesh.faces[other].element == aMesh.faces[seed].element &&
                            aMesh.face_normal(other).dot(normal) >= cosine)
                        {
                            group[other] = next;
                            stack.push_back(other);
                        }
                }
            }
            ++next;
        }
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            aMesh.faces[f].group = group[f];
    }

    // the faces of the given groups
    inline std::vector<bool> faces_of_groups(poly_mesh const& aMesh, std::set<group_index> const& aGroups)
    {
        std::vector<bool> result(aMesh.faces.size(), false);
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            result[f] = aGroups.contains(aMesh.faces[f].group);
        return result;
    }

    // a point's corner attributes on a face, by barycentric interpolation of its corners' (its vertex left as given)
    inline corner interpolate_corner(poly_mesh const& aMesh, face_index aFace, vec3 const& aPoint, vertex_index aVertex)
    {
        auto const& f = aMesh.faces[aFace];
        auto const& a = aMesh.position(f.corners[0].vertex);
        auto const& b = aMesh.position(f.corners[1].vertex);
        auto const& c = aMesh.position(f.corners[2].vertex);
        auto const v0 = b - a;
        auto const v1 = c - a;
        auto const v2 = aPoint - a;
        auto const d00 = v0.dot(v0), d01 = v0.dot(v1), d11 = v1.dot(v1), d20 = v2.dot(v0), d21 = v2.dot(v1);
        auto const denominator = d00 * d11 - d01 * d01;
        scalar w1 = 1.0 / 3.0, w2 = 1.0 / 3.0;
        if (std::abs(denominator) > 1e-30)
        {
            w1 = (d11 * d20 - d01 * d21) / denominator;
            w2 = (d00 * d21 - d01 * d20) / denominator;
        }
        auto const w0 = 1.0 - w1 - w2;
        corner result;
        result.vertex = aVertex;
        result.uv = f.corners[0].uv * w0 + f.corners[1].uv * w1 + f.corners[2].uv * w2;
        result.uv1 = f.corners[0].uv1 * w0 + f.corners[1].uv1 * w1 + f.corners[2].uv1 * w2;
        auto const n = f.corners[0].normal * w0 + f.corners[1].normal * w1 + f.corners[2].normal * w2;
        result.normal = n.magnitude() > 0.0 ? n.normalized() : n;
        result.color = f.corners[0].color * w0 + f.corners[1].color * w1 + f.corners[2].color * w2;
        result.tangent = f.corners[0].tangent;
        return result;
    }

    // a corner of a face at one of its vertices, with that vertex replaced (its other attributes kept)
    inline corner corner_with(poly_mesh const& aMesh, face_index aFace, vertex_index aAt, vertex_index aVertex)
    {
        auto const c = aMesh.corner_at(aFace, aAt);
        corner result = c >= 0 ? aMesh.faces[aFace].corners[c] : corner{};
        result.vertex = aVertex;
        return result;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // to and from a scene's mesh

    // a mesh's triangles (each primitive an element; TRIANGLES, TRIANGLE_STRIP and TRIANGLE_FAN primitives; others are skipped),
    // its vertices welded where their positions (and skins) are the same; groups made by group_coplanar
    inline poly_mesh from_scene(scene_graph::i_scene_graph const& aGraph, scene_graph::index aMesh)
    {
        namespace sg = scene_graph;
        poly_mesh result;
        auto const& mesh = aGraph.mesh(aMesh);
        struct weld_key
        {
            std::array<std::int64_t, 3> position;
            std::array<std::int64_t, 4> joints;
            bool operator<(weld_key const& aOther) const { return std::tie(position, joints) < std::tie(aOther.position, aOther.joints); }
        };
        std::map<weld_key, vertex_index> welded;
        for (std::uint32_t p = 0u; p < mesh.primitive_count(); ++p)
        {
            auto const& primitive = mesh.primitive(p);
            result.elements.push_back(element_info{ primitive.has_material() ? primitive.material() : sg::invalid_index });
            auto const& attributes = primitive.attributes();
            if (!attributes.has_attribute(sg::vertex_attribute::POSITION))
                continue;
            auto const mode = primitive.mode();
            if (mode != sg::rendering_mode::TRIANGLES && mode != sg::rendering_mode::TRIANGLE_STRIP && mode != sg::rendering_mode::TRIANGLE_FAN)
                continue;
            std::uint32_t components = 0u;
            auto const positions = sg::read_accessor(aGraph, attributes.attribute(sg::vertex_attribute::POSITION), components);
            if (components != 3u)
                continue;
            auto const count = positions.size() / 3u;
            auto const read = [&](sg::vertex_attribute aAttribute, std::uint32_t aWanted, std::vector<scalar>& aValues) -> bool
            {
                if (!attributes.has_attribute(aAttribute))
                    return false;
                std::uint32_t c = 0u;
                aValues = sg::read_accessor(aGraph, attributes.attribute(aAttribute), c);
                if (c < aWanted || aValues.size() / c != count)
                    return aValues.clear(), false;
                if (c != aWanted)
                {
                    std::vector<scalar> trimmed;
                    for (std::size_t i = 0u; i < count; ++i)
                        for (std::uint32_t k = 0u; k < aWanted; ++k)
                            trimmed.push_back(aValues[i * c + k]);
                    aValues = std::move(trimmed);
                }
                return true;
            };
            std::vector<scalar> normals, uvs, uvs1, colors, tangents, joints, weights;
            bool const hasNormals = read(sg::vertex_attribute::NORMAL, 3u, normals);
            bool const hasUv = read(sg::vertex_attribute::TEXCOORD_0, 2u, uvs);
            bool const hasUv1 = read(sg::vertex_attribute::TEXCOORD_1, 2u, uvs1);
            bool hasColors = false;
            if (attributes.has_attribute(sg::vertex_attribute::COLOR_0))
            {
                std::uint32_t c = 0u;
                colors = sg::read_accessor(aGraph, attributes.attribute(sg::vertex_attribute::COLOR_0), c);
                if ((c == 3u || c == 4u) && colors.size() / c == count)
                {
                    hasColors = true;
                    if (c == 3u)
                    {
                        std::vector<scalar> rgba;
                        for (std::size_t i = 0u; i < count; ++i)
                            rgba.insert(rgba.end(), { colors[i * 3u], colors[i * 3u + 1u], colors[i * 3u + 2u], 1.0 });
                        colors = std::move(rgba);
                    }
                }
            }
            bool const hasTangents = read(sg::vertex_attribute::TANGENT, 4u, tangents);
            bool const hasSkin = read(sg::vertex_attribute::JOINTS_0, 4u, joints) && read(sg::vertex_attribute::WEIGHTS_0, 4u, weights);
            result.hasNormals = result.hasNormals || hasNormals;
            result.hasUv = result.hasUv || hasUv;
            result.hasUv1 = result.hasUv1 || hasUv1;
            result.hasColors = result.hasColors || hasColors;
            result.hasTangents = result.hasTangents || hasTangents;
            result.hasSkin = result.hasSkin || hasSkin;
            // the vertices (welded)
            std::vector<vertex_index> vertexOf(count);
            for (std::size_t i = 0u; i < count; ++i)
            {
                vec3 const position{ positions[i * 3u], positions[i * 3u + 1u], positions[i * 3u + 2u] };
                auto const q = [](scalar aValue) { return static_cast<std::int64_t>(std::llround(aValue * 1e6)); };
                weld_key key{ { q(position.x), q(position.y), q(position.z) }, {} };
                if (hasSkin)
                    for (std::size_t k = 0u; k < 4u; ++k)
                        key.joints[k] = static_cast<std::int64_t>(joints[i * 4u + k]);
                auto existing = welded.find(key);
                if (existing == welded.end())
                {
                    vertex v{ position };
                    if (hasSkin)
                    {
                        v.joints = vec4{ joints[i * 4u], joints[i * 4u + 1u], joints[i * 4u + 2u], joints[i * 4u + 3u] };
                        v.weights = vec4{ weights[i * 4u], weights[i * 4u + 1u], weights[i * 4u + 2u], weights[i * 4u + 3u] };
                    }
                    existing = welded.emplace(key, result.add_vertex(v)).first;
                }
                vertexOf[i] = existing->second;
            }
            auto const make_corner = [&](std::size_t i)
            {
                corner c;
                c.vertex = vertexOf[i];
                if (hasNormals)
                    c.normal = vec3{ normals[i * 3u], normals[i * 3u + 1u], normals[i * 3u + 2u] };
                if (hasUv)
                    c.uv = vec2{ uvs[i * 2u], uvs[i * 2u + 1u] };
                if (hasUv1)
                    c.uv1 = vec2{ uvs1[i * 2u], uvs1[i * 2u + 1u] };
                if (hasColors)
                    c.color = vec4{ colors[i * 4u], colors[i * 4u + 1u], colors[i * 4u + 2u], colors[i * 4u + 3u] };
                if (hasTangents)
                    c.tangent = vec4{ tangents[i * 4u], tangents[i * 4u + 1u], tangents[i * 4u + 2u], tangents[i * 4u + 3u] };
                return c;
            };
            std::vector<std::uint32_t> indices;
            if (primitive.has_indices())
                indices = sg::read_indices(aGraph, primitive.indices());
            else
            {
                indices.resize(count);
                std::iota(indices.begin(), indices.end(), 0u);
            }
            auto const add = [&](std::uint32_t aI0, std::uint32_t aI1, std::uint32_t aI2)
            {
                if (aI0 >= count || aI1 >= count || aI2 >= count)
                    return;
                result.add_face(make_corner(aI0), make_corner(aI1), make_corner(aI2), p, 0u);
            };
            if (mode == sg::rendering_mode::TRIANGLES)
                for (std::size_t i = 0u; i + 2u < indices.size(); i += 3u)
                    add(indices[i], indices[i + 1u], indices[i + 2u]);
            else if (mode == sg::rendering_mode::TRIANGLE_STRIP)
                for (std::size_t i = 0u; i + 2u < indices.size(); ++i)
                    (i % 2u == 0u) ? add(indices[i], indices[i + 1u], indices[i + 2u]) : add(indices[i + 1u], indices[i], indices[i + 2u]);
            else
                for (std::size_t i = 1u; i + 1u < indices.size(); ++i)
                    add(indices[0], indices[i], indices[i + 1u]);
        }
        // (hard edges: where the normals of the two faces' corners differ)
        if (result.hasNormals)
        {
            topology const t{ result };
            for (auto const& e : t.edges())
            {
                if (e.second.faces.size() != 2u)
                    continue;
                for (auto const v : { edge_v0(e.first), edge_v1(e.first) })
                {
                    auto const c0 = result.corner_at(e.second.faces[0], v);
                    auto const c1 = result.corner_at(e.second.faces[1], v);
                    if ((result.faces[e.second.faces[0]].corners[c0].normal - result.faces[e.second.faces[1]].corners[c1].normal).magnitude() > 1e-3)
                    {
                        result.hardEdges.insert(e.first);
                        break;
                    }
                }
            }
        }
        result.compact();
        group_coplanar(result);
        return result;
    }

    // A mesh's distinct corners, as a scene mesh's vertices (see to_scene): a corner is distinct by its vertex and its attributes 
    // (uvs, normal, color, tangent: rounded); numbered in the order first met. Grouped by vertex (each a few: where uv seams or hard 
    // edges split it), so a corner is compared only with those already met at its vertex: no hashing or ordering.
    class distinct_corners
    {
    private:
        using key = std::array<std::int64_t, 15>;
        static constexpr std::uint32_t None = ~0u;
    public:
        explicit distinct_corners(poly_mesh const& aPolyMesh) :
            iFirst(aPolyMesh.vertices.size(), None)
        {
        }
    public:
        // (those met so far forgotten: e.g. for another element's)
        void clear()
        {
            for (auto const v : iVertices)
                iFirst[v] = None;
            iVertices.clear();
            iNext.clear();
            iKeys.clear();
        }
        // a corner's distinct corner: its index, and whether it is new (met for the first time)
        std::pair<std::uint32_t, bool> add(corner const& aCorner)
        {
            auto const q = [](scalar aValue) { return static_cast<std::int64_t>(std::llround(aValue * 1e6)); };
            key const k{ q(aCorner.uv.x), q(aCorner.uv.y), q(aCorner.uv1.x), q(aCorner.uv1.y), q(aCorner.normal.x), q(aCorner.normal.y), 
                q(aCorner.normal.z), q(aCorner.color.x), q(aCorner.color.y), q(aCorner.color.z), q(aCorner.color.w), q(aCorner.tangent.x), 
                q(aCorner.tangent.y), q(aCorner.tangent.z), q(aCorner.tangent.w) };
            for (auto index = iFirst[aCorner.vertex]; index != None; index = iNext[index])
                if (iKeys[index] == k)
                    return { index, false };
            auto const index = static_cast<std::uint32_t>(iKeys.size());
            iKeys.push_back(k);
            iVertices.push_back(aCorner.vertex);
            iNext.push_back(iFirst[aCorner.vertex]);
            iFirst[aCorner.vertex] = index;
            return { index, true };
        }
        // how many distinct corners have been met
        std::uint32_t count() const
        {
            return static_cast<std::uint32_t>(iKeys.size());
        }
    private:
        std::vector<std::uint32_t> iFirst;      ///< (by vertex: its latest distinct corner, else None)
        std::vector<std::uint32_t> iNext;       ///< (by distinct corner: the one met before it at its vertex, else None)
        std::vector<vertex_index> iVertices;    ///< (by distinct corner: its vertex)
        std::vector<key> iKeys;                 ///< (by distinct corner: its attributes)
    };

    // Writes a mesh back over a scene's mesh: one primitive per element that has faces (with its material), its vertices the
    // distinct corners; the attributes the mesh has (normals always: made by recompute_normals beforehand if it had none). The
    // data is appended to the scene's binary buffer; the accessors the mesh used before are left (unused). Morph targets are dropped.
    inline void to_scene(poly_mesh const& aPolyMesh, scene_graph::scene_graph_model& aGraph, scene_graph::index aMesh)
    {
        namespace sg = scene_graph;
        auto& mesh = aGraph.mesh(aMesh);
        std::vector<sg::mesh_primitive> primitives;
        distinct_corners distinct{ aPolyMesh };
        for (std::uint32_t element = 0u; element < std::max<std::size_t>(aPolyMesh.elements.size(), 1u); ++element)
        {
            std::vector<vec3f> positions, normals;
            std::vector<vec2f> uvs, uvs1;
            std::vector<vec4f> colors, tangents, joints, weights;
            std::vector<std::uint32_t> indices;
            distinct.clear();
            for (auto const& f : aPolyMesh.faces)
            {
                if (f.element != element)
                    continue;
                for (auto const& c : f.corners)
                {
                    auto const [index, isNew] = distinct.add(c);
                    if (isNew)
                    {
                        auto const& v = aPolyMesh.vertices[c.vertex];
                        positions.push_back(v.position.as<float>());
                        normals.push_back(c.normal.as<float>());
                        uvs.push_back(c.uv.as<float>());
                        uvs1.push_back(c.uv1.as<float>());
                        colors.push_back(c.color.as<float>());
                        tangents.push_back(c.tangent.as<float>());
                        joints.push_back(v.joints.as<float>());
                        weights.push_back(v.weights.as<float>());
                    }
                    indices.push_back(index);
                }
            }
            if (indices.empty())
                continue;
            sg::mesh_primitive primitive;
            primitive.attributes().set_attribute(sg::vertex_attribute::POSITION, aGraph.add_positions(positions));
            primitive.attributes().set_attribute(sg::vertex_attribute::NORMAL, aGraph.add_normals(normals));
            if (aPolyMesh.hasUv)
                primitive.attributes().set_attribute(sg::vertex_attribute::TEXCOORD_0, aGraph.add_tex_coords(uvs));
            if (aPolyMesh.hasUv1)
                primitive.attributes().set_attribute(sg::vertex_attribute::TEXCOORD_1, aGraph.add_tex_coords(uvs1));
            if (aPolyMesh.hasColors)
                primitive.attributes().set_attribute(sg::vertex_attribute::COLOR_0, aGraph.add_colors(colors));
            auto const add_vec4 = [&](std::vector<vec4f> const& aValues, sg::accessor_component_type aType)
            {
                sg::accessor accessor;
                if (aType == sg::accessor_component_type::FLOAT)
                    accessor.set_buffer_view(aGraph.add_buffer_view(aValues.data(), aValues.size() * sizeof(vec4f), sg::buffer_view_target::ARRAY_BUFFER));
                else
                {
                    std::vector<std::uint16_t> values;
                    for (auto const& v : aValues)
                        for (std::uint32_t k = 0u; k < 4u; ++k)
                            values.push_back(static_cast<std::uint16_t>(std::max(0.0f, v[k])));
                    accessor.set_buffer_view(aGraph.add_buffer_view(values.data(), values.size() * sizeof(std::uint16_t), sg::buffer_view_target::ARRAY_BUFFER));
                }
                accessor.set_component_type(aType);
                accessor.set_count(aValues.size());
                accessor.set_type(sg::accessor_type::VEC4);
                return aGraph.add(accessor);
            };
            if (aPolyMesh.hasTangents)
                primitive.attributes().set_attribute(sg::vertex_attribute::TANGENT, add_vec4(tangents, sg::accessor_component_type::FLOAT));
            if (aPolyMesh.hasSkin)
            {
                primitive.attributes().set_attribute(sg::vertex_attribute::JOINTS_0, add_vec4(joints, sg::accessor_component_type::UNSIGNED_SHORT));
                primitive.attributes().set_attribute(sg::vertex_attribute::WEIGHTS_0, add_vec4(weights, sg::accessor_component_type::FLOAT));
            }
            primitive.set_indices(aGraph.add_indices(indices));
            if (element < aPolyMesh.elements.size() && aPolyMesh.elements[element].material != sg::invalid_index)
                primitive.set_material(aPolyMesh.elements[element].material);
            primitives.push_back(primitive);
        }
        mesh.primitives() = std::move(primitives);
        mesh.weights().clear();
        aGraph.touch();
    }

    // a new mesh in a scene, of a poly mesh
    inline scene_graph::index add_to_scene(poly_mesh const& aPolyMesh, scene_graph::scene_graph_model& aGraph, std::optional<std::string> const& aName = {})
    {
        scene_graph::mesh newMesh;
        if (aName)
            newMesh.set_name(*aName);
        auto const index = aGraph.add(newMesh);
        to_scene(aPolyMesh, aGraph, index);
        return index;
    }
}
