// poly_mesh_ops.hpp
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

#include <memory>
#include <queue>

#include <neogfx/tools/DesignStudio/poly_mesh_deform.hpp>

// The mesh editor's operations on whole meshes: booleans, remeshing, simplifying, mirroring, cutting with a plane, merging and
// separating
namespace neogfx::DesignStudio::mesh_editing
{
    // ------------------------------------------------------------------------------------------------------------------------
    // merge and separate

    // another mesh (moved by aTransformation into this one's space) added to a mesh: its elements after this one's, its groups
    // after this one's
    inline void append_mesh(poly_mesh& aMesh, poly_mesh const& aOther, mat44 const& aTransformation = mat44::identity())
    {
        auto const vertexBase = static_cast<vertex_index>(aMesh.vertices.size());
        auto const elementBase = static_cast<std::uint32_t>(aMesh.elements.size());
        auto const groupBase = aMesh.next_group();
        // (normals by the inverse transpose)
        mat33 normalMatrix;
        for (std::uint32_t r = 0u; r < 3u; ++r)
            for (std::uint32_t c = 0u; c < 3u; ++c)
                normalMatrix[c][r] = aTransformation[c][r];
        auto const det = normalMatrix[0][0] * (normalMatrix[1][1] * normalMatrix[2][2] - normalMatrix[2][1] * normalMatrix[1][2]) -
            normalMatrix[1][0] * (normalMatrix[0][1] * normalMatrix[2][2] - normalMatrix[2][1] * normalMatrix[0][2]) +
            normalMatrix[2][0] * (normalMatrix[0][1] * normalMatrix[1][2] - normalMatrix[1][1] * normalMatrix[0][2]);
        auto const transform_normal = [&](vec3 const& n)
        {
            // (cofactor matrix: the inverse transpose up to scale)
            auto const& m = normalMatrix;
            auto const c0 = vec3{ m[0][0], m[0][1], m[0][2] }, c1 = vec3{ m[1][0], m[1][1], m[1][2] }, c2 = vec3{ m[2][0], m[2][1], m[2][2] };
            auto const r = c1.cross(c2) * n.x + c2.cross(c0) * n.y + c0.cross(c1) * n.z;
            auto const s = det < 0.0 ? -r : r;
            return s.magnitude() > 0.0 ? s.normalized() : s;
        };
        for (auto const& v : aOther.vertices)
        {
            auto moved = v;
            auto const q = aTransformation * vec4{ v.position.x, v.position.y, v.position.z, 1.0 };
            moved.position = vec3{ q.x, q.y, q.z };
            aMesh.vertices.push_back(moved);
        }
        for (auto const& e : aOther.elements)
            aMesh.elements.push_back(e);
        for (auto f : aOther.faces)
        {
            for (auto& c : f.corners)
            {
                c.vertex += vertexBase;
                c.normal = transform_normal(c.normal);
            }
            if (det < 0.0)
                std::swap(f.corners[1], f.corners[2]);
            f.element += elementBase;
            f.group += groupBase;
            aMesh.faces.push_back(f);
        }
        for (auto const e : aOther.hardEdges)
            aMesh.hardEdges.insert(make_edge(edge_v0(e) + vertexBase, edge_v1(e) + vertexBase));
        aMesh.hasUv = aMesh.hasUv || aOther.hasUv;
        aMesh.hasUv1 = aMesh.hasUv1 || aOther.hasUv1;
        aMesh.hasNormals = aMesh.hasNormals || aOther.hasNormals;
        aMesh.hasColors = aMesh.hasColors || aOther.hasColors;
        aMesh.hasTangents = aMesh.hasTangents || aOther.hasTangents;
        aMesh.hasSkin = aMesh.hasSkin && aOther.hasSkin;
    }

    // the faces flagged, as a mesh of their own (its elements those of the original)
    inline poly_mesh extract_faces(poly_mesh const& aMesh, std::vector<bool> const& aFaces)
    {
        poly_mesh result = aMesh;
        std::vector<bool> remove(aMesh.faces.size(), false);
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            remove[f] = !(f < aFaces.size() && aFaces[f]);
        result.remove_faces(remove);
        return result;
    }

    // the mesh's connected parts (faces joined by edges), each as face flags
    inline std::vector<std::vector<bool>> connected_parts(poly_mesh const& aMesh)
    {
        topology const t{ aMesh };
        std::vector<std::int64_t> part(aMesh.faces.size(), -1);
        std::vector<std::vector<bool>> result;
        for (face_index seed = 0u; seed < aMesh.faces.size(); ++seed)
        {
            if (part[seed] >= 0)
                continue;
            result.emplace_back(aMesh.faces.size(), false);
            std::vector<face_index> stack{ seed };
            part[seed] = static_cast<std::int64_t>(result.size() - 1u);
            while (!stack.empty())
            {
                auto const f = stack.back();
                stack.pop_back();
                result.back()[f] = true;
                for (auto const& c : aMesh.faces[f].corners)
                    for (auto const other : t.vertex_faces(c.vertex))
                        if (part[other] < 0)
                        {
                            part[other] = part[seed];
                            stack.push_back(other);
                        }
            }
        }
        return result;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // mirror

    // The mesh (or the faces flagged) mirrored across the plane through aOrigin across aAxis: copied (and, if aWeld, joined to the
    // original where they meet on the plane), or, without aCopy, flipped where they are
    inline void mirror(poly_mesh& aMesh, std::vector<bool> const& aFaces, std::uint32_t aAxis, scalar aOrigin = 0.0, bool aCopy = true,
        bool aWeld = true, scalar aWeldTolerance = 1e-4)
    {
        auto const faceCount = aMesh.faces.size();
        auto const reflect = [&](vec3 p) { p[aAxis] = 2.0 * aOrigin - p[aAxis]; return p; };
        std::map<vertex_index, vertex_index> copy;
        auto const mirror_of = [&](vertex_index v)
        {
            if (!aCopy)
                return v;
            auto existing = copy.find(v);
            if (existing == copy.end())
            {
                auto moved = aMesh.vertices[v];
                moved.position = reflect(moved.position);
                existing = copy.emplace(v, aMesh.add_vertex(moved)).first;
            }
            return existing->second;
        };
        if (!aCopy)
        {
            for (auto const v : vertices_of_faces(aMesh, aFaces.empty() ? std::vector<bool>(faceCount, true) : aFaces))
                aMesh.position(v) = reflect(aMesh.position(v));
        }
        auto const groupBase = aMesh.next_group();
        for (face_index f = 0u; f < faceCount; ++f)
        {
            if (!selected_face(aFaces, f))
                continue;
            auto face = aMesh.faces[f];
            for (auto& c : face.corners)
            {
                c.vertex = mirror_of(c.vertex);
                c.normal[aAxis] = -c.normal[aAxis];
                c.tangent[aAxis] = -c.tangent[aAxis];
            }
            std::swap(face.corners[1], face.corners[2]);
            if (aCopy)
            {
                face.group += groupBase;
                aMesh.faces.push_back(face);
            }
            else
                aMesh.faces[f] = face;
        }
        if (aCopy)
        {
            for (auto const e : std::set<edge_key>{ aMesh.hardEdges })
                if (copy.contains(edge_v0(e)) && copy.contains(edge_v1(e)))
                    aMesh.hardEdges.insert(make_edge(copy[edge_v0(e)], copy[edge_v1(e)]));
            if (aWeld)
            {
                std::set<vertex_index> onPlane;
                for (auto const& c : copy)
                    if (std::abs(aMesh.position(c.first)[aAxis] - aOrigin) <= aWeldTolerance)
                    {
                        onPlane.insert(c.first);
                        onPlane.insert(c.second);
                    }
                if (!onPlane.empty())
                    weld_by_distance(aMesh, aWeldTolerance * 2.0, onPlane);
            }
        }
        recompute_normals(aMesh, to_rad(30.0));
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // plane cut

    enum class plane_cut_keep
    {
        Back,   ///< the side behind the plane (its normal pointing away)
        Front,
        Both    ///< split only
    };

    // the mesh cut by a plane, the side not kept removed, and (if aFill) the cut's openings closed
    inline void plane_cut(poly_mesh& aMesh, plane3 const& aPlane, plane_cut_keep aKeep = plane_cut_keep::Back, bool aFill = true)
    {
        auto const made = cut_faces(aMesh, {}, aPlane);
        if (aKeep == plane_cut_keep::Both)
            return;
        std::vector<bool> remove(aMesh.faces.size(), false);
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
        {
            auto const d = aPlane.distance(aMesh.face_center(f));
            remove[f] = aKeep == plane_cut_keep::Back ? d > 0.0 : d < 0.0;
        }
        aMesh.remove_faces(remove);
        if (!aFill)
            return;
        // (the openings on the plane: boundary edges whose two vertices lie on it)
        topology const t{ aMesh };
        std::vector<edge_key> rim;
        for (auto const& e : t.edges())
            if (e.second.faces.size() == 1u && std::abs(aPlane.distance(aMesh.position(edge_v0(e.first)))) < 1e-6 &&
                std::abs(aPlane.distance(aMesh.position(edge_v1(e.first)))) < 1e-6)
                rim.push_back(e.first);
        if (!rim.empty())
        {
            auto const filled = fill_holes(aMesh, rim);
            regroup_coplanar(aMesh, filled);
        }
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // booleans (constructive solid geometry with binary space partitioning trees (Thibault and Naylor's method))

    enum class boolean_operation
    {
        Union,
        Subtract,   ///< the first minus the second
        Intersect
    };

    namespace csg_detail
    {
        struct csg_vertex
        {
            vec3 position;
            corner attributes;  ///< (its vertex unused)
            csg_vertex interpolate(csg_vertex const& aOther, scalar aT) const
            {
                csg_vertex result;
                result.position = position + (aOther.position - position) * aT;
                result.attributes = attributes;
                result.attributes.uv = attributes.uv + (aOther.attributes.uv - attributes.uv) * aT;
                result.attributes.uv1 = attributes.uv1 + (aOther.attributes.uv1 - attributes.uv1) * aT;
                result.attributes.color = attributes.color + (aOther.attributes.color - attributes.color) * aT;
                auto const n = attributes.normal + (aOther.attributes.normal - attributes.normal) * aT;
                result.attributes.normal = n.magnitude() > 0.0 ? n.normalized() : n;
                return result;
            }
            void flip() { attributes.normal = -attributes.normal; }
        };

        struct csg_plane
        {
            vec3 normal;
            scalar w = 0.0;
            static constexpr scalar epsilon = 1e-6;
            static std::optional<csg_plane> from_points(vec3 const& a, vec3 const& b, vec3 const& c)
            {
                auto const n = (b - a).cross(c - a);
                if (n.magnitude() < 1e-14)
                    return {};
                auto const unit = n.normalized();
                return csg_plane{ unit, unit.dot(a) };
            }
            void flip() { normal = -normal; w = -w; }
        };

        struct csg_polygon
        {
            std::vector<csg_vertex> vertices;
            csg_plane plane;
            std::uint32_t element = 0u;
            group_index group = 0u;
            void flip()
            {
                std::reverse(vertices.begin(), vertices.end());
                for (auto& v : vertices)
                    v.flip();
                plane.flip();
            }
        };

        // (a polygon put into the lists for its side of a plane, split if it spans it)
        inline void split_polygon(csg_plane const& aPlane, csg_polygon const& aPolygon, std::vector<csg_polygon>& aCoplanarFront,
            std::vector<csg_polygon>& aCoplanarBack, std::vector<csg_polygon>& aFront, std::vector<csg_polygon>& aBack)
        {
            enum { Coplanar = 0, Front = 1, Back = 2, Spanning = 3 };
            int polygonType = 0;
            std::vector<int> types;
            types.reserve(aPolygon.vertices.size());
            for (auto const& v : aPolygon.vertices)
            {
                auto const t = aPlane.normal.dot(v.position) - aPlane.w;
                auto const type = t < -csg_plane::epsilon ? Back : t > csg_plane::epsilon ? Front : Coplanar;
                polygonType |= type;
                types.push_back(type);
            }
            switch (polygonType)
            {
            case Coplanar:
                (aPlane.normal.dot(aPolygon.plane.normal) > 0.0 ? aCoplanarFront : aCoplanarBack).push_back(aPolygon);
                break;
            case Front:
                aFront.push_back(aPolygon);
                break;
            case Back:
                aBack.push_back(aPolygon);
                break;
            case Spanning:
                {
                    std::vector<csg_vertex> f, b;
                    auto const n = aPolygon.vertices.size();
                    for (std::size_t i = 0u; i < n; ++i)
                    {
                        auto const j = (i + 1u) % n;
                        auto const ti = types[i], tj = types[j];
                        auto const& vi = aPolygon.vertices[i];
                        auto const& vj = aPolygon.vertices[j];
                        if (ti != Back)
                            f.push_back(vi);
                        if (ti != Front)
                            b.push_back(vi);
                        if ((ti | tj) == Spanning)
                        {
                            auto const t = (aPlane.w - aPlane.normal.dot(vi.position)) / aPlane.normal.dot(vj.position - vi.position);
                            auto const v = vi.interpolate(vj, t);
                            f.push_back(v);
                            b.push_back(v);
                        }
                    }
                    if (f.size() >= 3u)
                        aFront.push_back(csg_polygon{ std::move(f), aPolygon.plane, aPolygon.element, aPolygon.group });
                    if (b.size() >= 3u)
                        aBack.push_back(csg_polygon{ std::move(b), aPolygon.plane, aPolygon.element, aPolygon.group });
                }
                break;
            }
        }

        class csg_node
        {
        public:
            csg_node() = default;
            explicit csg_node(std::vector<csg_polygon> const& aPolygons) { build(aPolygons); }
        public:
            void invert()
            {
                for (auto& p : iPolygons)
                    p.flip();
                if (iPlane)
                    iPlane->flip();
                if (iFront)
                    iFront->invert();
                if (iBack)
                    iBack->invert();
                std::swap(iFront, iBack);
            }
            // the polygons (of another tree) not inside this tree's solid
            std::vector<csg_polygon> clip_polygons(std::vector<csg_polygon> const& aPolygons) const
            {
                if (!iPlane)
                    return aPolygons;
                std::vector<csg_polygon> front, back;
                for (auto const& p : aPolygons)
                    split_polygon(*iPlane, p, front, back, front, back);
                if (iFront)
                    front = iFront->clip_polygons(front);
                if (iBack)
                    back = iBack->clip_polygons(back);
                else
                    back.clear();
                front.insert(front.end(), back.begin(), back.end());
                return front;
            }
            void clip_to(csg_node const& aOther)
            {
                iPolygons = aOther.clip_polygons(iPolygons);
                if (iFront)
                    iFront->clip_to(aOther);
                if (iBack)
                    iBack->clip_to(aOther);
            }
            std::vector<csg_polygon> all_polygons() const
            {
                std::vector<csg_polygon> result = iPolygons;
                if (iFront)
                {
                    auto const more = iFront->all_polygons();
                    result.insert(result.end(), more.begin(), more.end());
                }
                if (iBack)
                {
                    auto const more = iBack->all_polygons();
                    result.insert(result.end(), more.begin(), more.end());
                }
                return result;
            }
            void build(std::vector<csg_polygon> const& aPolygons)
            {
                if (aPolygons.empty())
                    return;
                if (!iPlane)
                    iPlane = aPolygons[0].plane;
                std::vector<csg_polygon> front, back;
                for (auto const& p : aPolygons)
                    split_polygon(*iPlane, p, iPolygons, iPolygons, front, back);
                if (!front.empty())
                {
                    if (!iFront)
                        iFront = std::make_unique<csg_node>();
                    iFront->build(front);
                }
                if (!back.empty())
                {
                    if (!iBack)
                        iBack = std::make_unique<csg_node>();
                    iBack->build(back);
                }
            }
        private:
            std::optional<csg_plane> iPlane;
            std::unique_ptr<csg_node> iFront;
            std::unique_ptr<csg_node> iBack;
            std::vector<csg_polygon> iPolygons;
        };

        inline std::vector<csg_polygon> to_polygons(poly_mesh const& aMesh, std::uint32_t aElementBase)
        {
            std::vector<csg_polygon> result;
            for (auto const& f : aMesh.faces)
            {
                csg_polygon p;
                for (auto const& c : f.corners)
                    p.vertices.push_back(csg_vertex{ aMesh.position(c.vertex), c });
                auto const plane = csg_plane::from_points(p.vertices[0].position, p.vertices[1].position, p.vertices[2].position);
                if (!plane)
                    continue;
                p.plane = *plane;
                p.element = f.element + aElementBase;
                p.group = f.group;
                result.push_back(std::move(p));
            }
            return result;
        }
    }

    // Two closed meshes combined (aB moved by aBToA into aA's space): their union, the first minus the second, or their
    // intersection. The result's elements are aA's then aB's; its vertices are welded and its faces grouped again.
    inline poly_mesh boolean(poly_mesh const& aA, poly_mesh const& aB, boolean_operation aOperation, mat44 const& aBToA = mat44::identity())
    {
        using namespace csg_detail;
        poly_mesh b;
        append_mesh(b, aB, aBToA);
        csg_node a{ to_polygons(aA, 0u) };
        csg_node bb{ to_polygons(b, static_cast<std::uint32_t>(aA.elements.size())) };
        switch (aOperation)
        {
        case boolean_operation::Union:
            a.clip_to(bb);
            bb.clip_to(a);
            bb.invert();
            bb.clip_to(a);
            bb.invert();
            a.build(bb.all_polygons());
            break;
        case boolean_operation::Subtract:
            a.invert();
            a.clip_to(bb);
            bb.clip_to(a);
            bb.invert();
            bb.clip_to(a);
            bb.invert();
            a.build(bb.all_polygons());
            a.invert();
            break;
        case boolean_operation::Intersect:
            a.invert();
            bb.clip_to(a);
            bb.invert();
            a.clip_to(bb);
            bb.clip_to(a);
            a.build(bb.all_polygons());
            a.invert();
            break;
        }
        poly_mesh result;
        result.elements = aA.elements;
        result.elements.insert(result.elements.end(), aB.elements.begin(), aB.elements.end());
        result.hasUv = aA.hasUv || aB.hasUv;
        result.hasUv1 = aA.hasUv1 || aB.hasUv1;
        result.hasColors = aA.hasColors || aB.hasColors;
        result.hasNormals = true;
        std::map<std::tuple<std::int64_t, std::int64_t, std::int64_t>, vertex_index> welded;
        auto const vertex_at = [&](vec3 const& p)
        {
            auto const q = [](scalar aValue) { return static_cast<std::int64_t>(std::llround(aValue * 1e6)); };
            auto const key = std::make_tuple(q(p.x), q(p.y), q(p.z));
            auto existing = welded.find(key);
            if (existing == welded.end())
                existing = welded.emplace(key, result.add_vertex(p)).first;
            return existing->second;
        };
        for (auto const& polygon : a.all_polygons())
            for (std::size_t i = 1u; i + 1u < polygon.vertices.size(); ++i)
            {
                auto c0 = polygon.vertices[0].attributes, c1 = polygon.vertices[i].attributes, c2 = polygon.vertices[i + 1u].attributes;
                c0.vertex = vertex_at(polygon.vertices[0].position);
                c1.vertex = vertex_at(polygon.vertices[i].position);
                c2.vertex = vertex_at(polygon.vertices[i + 1u].position);
                result.add_face(c0, c1, c2, polygon.element, 0u);
            }
        result.compact();
        repair_t_junctions(result);
        group_coplanar(result);
        hard_edges_by_angle(result, to_rad(30.0));
        return result;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // remesh (voxel)

    // The mesh made again as an even surface: the inside of the mesh (a closed one) sampled on a grid of cells aCellSize across
    // (signed distances near the surface; inside by counting crossings along each grid row), and a surface made from it (surface
    // nets: a vertex in each cell the surface passes through, at the average of its edges' crossings, a quad across each crossed
    // edge). The result has the first element's material, no texture coordinates (see project_uvs), and smoothed normals.
    inline poly_mesh voxel_remesh(poly_mesh const& aMesh, scalar aCellSize, std::uint32_t aSmoothing = 0u)
    {
        poly_mesh result;
        result.elements.push_back(aMesh.elements.empty() ? element_info{} : aMesh.elements[0]);
        auto bounds = aMesh.bounds();
        if (bounds.empty() || aCellSize <= 0.0)
            return result;
        auto const pad = aCellSize * 2.0;
        bounds.min -= vec3{ pad, pad, pad };
        bounds.max += vec3{ pad, pad, pad };
        auto const ext = bounds.extents();
        std::int64_t const nx = static_cast<std::int64_t>(std::ceil(ext.x / aCellSize)) + 1;
        std::int64_t const ny = static_cast<std::int64_t>(std::ceil(ext.y / aCellSize)) + 1;
        std::int64_t const nz = static_cast<std::int64_t>(std::ceil(ext.z / aCellSize)) + 1;
        if (nx * ny * nz > 64ll * 1024ll * 1024ll)
            return result; // (too fine)
        auto const idx = [&](std::int64_t x, std::int64_t y, std::int64_t z) { return static_cast<std::size_t>((z * ny + y) * nx + x); };
        auto const at = [&](std::int64_t x, std::int64_t y, std::int64_t z) { return bounds.min + vec3{ x * aCellSize, y * aCellSize, z * aCellSize }; };
        std::vector<float> distance(static_cast<std::size_t>(nx * ny * nz), std::numeric_limits<float>::max());
        // (unsigned distance near each triangle)
        auto const point_triangle = [](vec3 const& p, vec3 const& a, vec3 const& b, vec3 const& c)
        {
            // (closest point on a triangle: Ericson's method)
            auto const ab = b - a, ac = c - a, ap = p - a;
            auto const d1 = ab.dot(ap), d2 = ac.dot(ap);
            if (d1 <= 0.0 && d2 <= 0.0) return (p - a).magnitude();
            auto const bp = p - b;
            auto const d3 = ab.dot(bp), d4 = ac.dot(bp);
            if (d3 >= 0.0 && d4 <= d3) return (p - b).magnitude();
            auto const vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) return (p - (a + ab * (d1 / (d1 - d3)))).magnitude();
            auto const cp = p - c;
            auto const d5 = ab.dot(cp), d6 = ac.dot(cp);
            if (d6 >= 0.0 && d5 <= d6) return (p - c).magnitude();
            auto const vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) return (p - (a + ac * (d2 / (d2 - d6)))).magnitude();
            auto const va = d3 * d6 - d5 * d4;
            if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) return (p - (b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))))).magnitude();
            auto const denom = 1.0 / (va + vb + vc);
            return (p - (a + ab * (vb * denom) + ac * (vc * denom))).magnitude();
        };
        auto const cell = [&](scalar aValue, scalar aMin, std::int64_t aCount) { return std::clamp<std::int64_t>(static_cast<std::int64_t>(std::floor((aValue - aMin) / aCellSize)), 0, aCount - 1); };
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
        {
            auto const& a = aMesh.position(f, 0u);
            auto const& b = aMesh.position(f, 1u);
            auto const& c = aMesh.position(f, 2u);
            auto const lo = a.min(b).min(c) - vec3{ aCellSize * 1.5, aCellSize * 1.5, aCellSize * 1.5 };
            auto const hi = a.max(b).max(c) + vec3{ aCellSize * 1.5, aCellSize * 1.5, aCellSize * 1.5 };
            for (auto z = cell(lo.z, bounds.min.z, nz); z <= cell(hi.z, bounds.min.z, nz) + 1 && z < nz; ++z)
                for (auto y = cell(lo.y, bounds.min.y, ny); y <= cell(hi.y, bounds.min.y, ny) + 1 && y < ny; ++y)
                    for (auto x = cell(lo.x, bounds.min.x, nx); x <= cell(hi.x, bounds.min.x, nx) + 1 && x < nx; ++x)
                    {
                        auto& d = distance[idx(x, y, z)];
                        d = std::min(d, static_cast<float>(point_triangle(at(x, y, z), a, b, c)));
                    }
        }
        // (inside: crossings along +x of each row (y, z), counted)
        std::vector<std::vector<face_index>> rowFaces(static_cast<std::size_t>(ny * nz));
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
        {
            auto const& a = aMesh.position(f, 0u);
            auto const& b = aMesh.position(f, 1u);
            auto const& c = aMesh.position(f, 2u);
            auto const lo = a.min(b).min(c), hi = a.max(b).max(c);
            for (auto z = cell(lo.z, bounds.min.z, nz); z <= cell(hi.z, bounds.min.z, nz) + 1 && z < nz; ++z)
                for (auto y = cell(lo.y, bounds.min.y, ny); y <= cell(hi.y, bounds.min.y, ny) + 1 && y < ny; ++y)
                    rowFaces[static_cast<std::size_t>(z * ny + y)].push_back(f);
        }
        std::vector<bool> inside(distance.size(), false);
        for (std::int64_t z = 0; z < nz; ++z)
            for (std::int64_t y = 0; y < ny; ++y)
            {
                // (jittered a little so rows don't pass exactly through vertices and edges)
                auto const py = bounds.min.y + y * aCellSize + aCellSize * 1.234e-4;
                auto const pz = bounds.min.z + z * aCellSize + aCellSize * 2.345e-4;
                std::vector<scalar> crossings;
                for (auto const f : rowFaces[static_cast<std::size_t>(z * ny + y)])
                {
                    auto const& a = aMesh.position(f, 0u);
                    auto const& b = aMesh.position(f, 1u);
                    auto const& c = aMesh.position(f, 2u);
                    // (the row's line (y, z fixed) against the triangle, in the yz plane)
                    auto const e0 = (b.y - a.y) * (pz - a.z) - (b.z - a.z) * (py - a.y);
                    auto const e1 = (c.y - b.y) * (pz - b.z) - (c.z - b.z) * (py - b.y);
                    auto const e2 = (a.y - c.y) * (pz - c.z) - (a.z - c.z) * (py - c.y);
                    if (!((e0 >= 0.0 && e1 >= 0.0 && e2 >= 0.0) || (e0 <= 0.0 && e1 <= 0.0 && e2 <= 0.0)))
                        continue;
                    auto const sum = e0 + e1 + e2;
                    if (std::abs(sum) < 1e-30)
                        continue;
                    crossings.push_back((a.x * e1 + b.x * e2 + c.x * e0) / sum);
                }
                std::sort(crossings.begin(), crossings.end());
                std::size_t k = 0u;
                for (std::int64_t x = 0; x < nx; ++x)
                {
                    auto const px = bounds.min.x + x * aCellSize;
                    while (k < crossings.size() && crossings[k] < px)
                        ++k;
                    inside[idx(x, y, z)] = (k % 2u) == 1u;
                }
            }
        std::vector<float> sdf(distance.size());
        for (std::size_t i = 0u; i < distance.size(); ++i)
        {
            auto const d = std::min(distance[i], static_cast<float>(aCellSize * 3.0));
            sdf[i] = inside[i] ? -d : d;
        }
        // (surface nets: a vertex per crossed cell)
        std::unordered_map<std::size_t, vertex_index> cellVertex;
        for (std::int64_t z = 0; z + 1 < nz; ++z)
            for (std::int64_t y = 0; y + 1 < ny; ++y)
                for (std::int64_t x = 0; x + 1 < nx; ++x)
                {
                    std::array<float, 8> v;
                    int mask = 0;
                    for (int c = 0; c < 8; ++c)
                    {
                        v[c] = sdf[idx(x + (c & 1), y + ((c >> 1) & 1), z + ((c >> 2) & 1))];
                        if (v[c] < 0.0f)
                            mask |= 1 << c;
                    }
                    if (mask == 0 || mask == 0xFF)
                        continue;
                    vec3 sum{};
                    int count = 0;
                    static constexpr int edges[12][2] = { {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7} };
                    for (auto const& e : edges)
                    {
                        auto const a = v[e[0]], b = v[e[1]];
                        if ((a < 0.0f) == (b < 0.0f))
                            continue;
                        auto const t = a / (a - b);
                        auto const pa = at(x + (e[0] & 1), y + ((e[0] >> 1) & 1), z + ((e[0] >> 2) & 1));
                        auto const pb = at(x + (e[1] & 1), y + ((e[1] >> 1) & 1), z + ((e[1] >> 2) & 1));
                        sum += pa + (pb - pa) * static_cast<scalar>(t);
                        ++count;
                    }
                    cellVertex[idx(x, y, z)] = result.add_vertex(sum / static_cast<scalar>(count));
                }
        // (a quad across each crossed grid edge, between the four cells around it)
        auto const quad = [&](std::size_t c0, std::size_t c1, std::size_t c2, std::size_t c3, bool aFlip)
        {
            auto const i0 = cellVertex.find(c0), i1 = cellVertex.find(c1), i2 = cellVertex.find(c2), i3 = cellVertex.find(c3);
            if (i0 == cellVertex.end() || i1 == cellVertex.end() || i2 == cellVertex.end() || i3 == cellVertex.end())
                return;
            auto a = i0->second, b = i1->second, c = i2->second, d = i3->second;
            if (aFlip)
                std::swap(b, d);
            result.add_face(a, b, c, 0u, 0u);
            result.add_face(a, c, d, 0u, 0u);
        };
        for (std::int64_t z = 1; z + 1 < nz; ++z)
            for (std::int64_t y = 1; y + 1 < ny; ++y)
                for (std::int64_t x = 1; x + 1 < nx; ++x)
                {
                    bool const here = sdf[idx(x, y, z)] < 0.0f;
                    // (edge along +x)
                    if (here != (sdf[idx(x + 1, y, z)] < 0.0f))
                        quad(idx(x, y - 1, z - 1), idx(x, y, z - 1), idx(x, y, z), idx(x, y - 1, z), !here);
                    if (here != (sdf[idx(x, y + 1, z)] < 0.0f))
                        quad(idx(x - 1, y, z - 1), idx(x - 1, y, z), idx(x, y, z), idx(x, y, z - 1), !here);
                    if (here != (sdf[idx(x, y, z + 1)] < 0.0f))
                        quad(idx(x - 1, y - 1, z), idx(x, y - 1, z), idx(x, y, z), idx(x - 1, y, z), !here);
                }
        result.compact();
        if (aSmoothing > 0u)
            smooth(result, {}, 0.5, aSmoothing, true, true);
        result.hardEdges.clear();
        group_coplanar(result);
        recompute_normals(result, std::numbers::pi);
        return result;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // simplify (quadric error metrics: Garland and Heckbert)

    // The mesh's edges collapsed, cheapest first (by the squared distance of the new vertex to its faces' planes), until it has
    // aTargetFaces faces (or no collapse is safe: none that would turn a face over or join the mesh to itself). Its boundary, hard
    // edges and the edges between elements are kept in place (heavily weighted). Returns the number of faces.
    inline std::size_t simplify(poly_mesh& aMesh, std::size_t aTargetFaces)
    {
        typedef std::array<scalar, 10> quadric; // (symmetric 4x4: a2 ab ac ad b2 bc bd c2 cd d2)
        auto const plane_quadric = [](vec3 const& n, scalar d, scalar w)
        {
            return quadric{ n.x * n.x * w, n.x * n.y * w, n.x * n.z * w, n.x * d * w, n.y * n.y * w, n.y * n.z * w, n.y * d * w, n.z * n.z * w, n.z * d * w, d * d * w };
        };
        auto const add = [](quadric& a, quadric const& b) { for (std::size_t i = 0u; i < 10u; ++i) a[i] += b[i]; };
        auto const error = [](quadric const& q, vec3 const& p)
        {
            return q[0] * p.x * p.x + 2.0 * q[1] * p.x * p.y + 2.0 * q[2] * p.x * p.z + 2.0 * q[3] * p.x + q[4] * p.y * p.y + 2.0 * q[5] * p.y * p.z +
                2.0 * q[6] * p.y + q[7] * p.z * p.z + 2.0 * q[8] * p.z + q[9];
        };
        std::vector<quadric> Q(aMesh.vertices.size(), quadric{});
        std::vector<bool> alive(aMesh.faces.size(), true);
        std::vector<std::vector<face_index>> vertexFaces(aMesh.vertices.size());
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
        {
            auto const n = aMesh.face_cross(f);
            auto const area = n.magnitude();
            if (area <= 0.0)
                continue;
            auto const unit = n / area;
            auto const q = plane_quadric(unit, -unit.dot(aMesh.position(f, 0u)), area);
            for (auto const& c : aMesh.faces[f].corners)
            {
                add(Q[c.vertex], q);
                vertexFaces[c.vertex].push_back(f);
            }
        }
        {
            // (constraints: planes through the boundary, hard and element edges, across their faces, weighted heavily)
            topology const t{ aMesh };
            for (auto const& e : t.edges())
            {
                bool constrained = e.second.faces.size() == 1u || aMesh.hardEdges.contains(e.first);
                if (e.second.faces.size() == 2u && aMesh.faces[e.second.faces[0]].element != aMesh.faces[e.second.faces[1]].element)
                    constrained = true;
                if (!constrained)
                    continue;
                for (auto const f : e.second.faces)
                {
                    auto const a = aMesh.position(edge_v0(e.first));
                    auto const b = aMesh.position(edge_v1(e.first));
                    auto const n = (b - a).cross(aMesh.face_normal(f));
                    if (n.magnitude() <= 0.0)
                        continue;
                    auto const unit = n.normalized();
                    auto const q = plane_quadric(unit, -unit.dot(a), 1000.0 * (b - a).magnitude() * (b - a).magnitude());
                    add(Q[edge_v0(e.first)], q);
                    add(Q[edge_v1(e.first)], q);
                }
            }
        }
        std::vector<std::uint64_t> version(aMesh.vertices.size(), 0u);
        struct candidate
        {
            scalar cost;
            vertex_index a;
            vertex_index b;
            std::uint64_t versionA;
            std::uint64_t versionB;
            vec3 position;
            bool operator>(candidate const& aOther) const { return cost > aOther.cost; }
        };
        std::priority_queue<candidate, std::vector<candidate>, std::greater<candidate>> heap;
        auto const best_position = [&](vertex_index a, vertex_index b, scalar& aCost)
        {
            quadric q = Q[a];
            add(q, Q[b]);
            // (solve the 3x3 system for the minimum; else the best of the ends and the middle)
            auto const& m = q;
            auto const det = m[0] * (m[4] * m[7] - m[5] * m[5]) - m[1] * (m[1] * m[7] - m[5] * m[2]) + m[2] * (m[1] * m[5] - m[4] * m[2]);
            std::vector<vec3> tries{ aMesh.position(a), aMesh.position(b), (aMesh.position(a) + aMesh.position(b)) * 0.5 };
            if (std::abs(det) > 1e-12)
            {
                auto const bx = -m[3], by = -m[6], bz = -m[8];
                auto const x = (bx * (m[4] * m[7] - m[5] * m[5]) - m[1] * (by * m[7] - m[5] * bz) + m[2] * (by * m[5] - m[4] * bz)) / det;
                auto const y = (m[0] * (by * m[7] - bz * m[5]) - bx * (m[1] * m[7] - m[5] * m[2]) + m[2] * (m[1] * bz - by * m[2])) / det;
                auto const z = (m[0] * (m[4] * bz - m[5] * by) - m[1] * (m[1] * bz - by * m[2]) + bx * (m[1] * m[5] - m[4] * m[2])) / det;
                vec3 const solved{ x, y, z };
                // (only if it is near the edge: a far one is a sign of a nearly singular system)
                auto const length = (aMesh.position(a) - aMesh.position(b)).magnitude();
                if ((solved - tries[2]).magnitude() <= length * 2.0)
                    tries.push_back(solved);
            }
            vec3 best = tries[0];
            aCost = std::numeric_limits<scalar>::max();
            for (auto const& p : tries)
                if (auto const e = error(q, p); e < aCost)
                {
                    aCost = e;
                    best = p;
                }
            return best;
        };
        auto const push = [&](vertex_index a, vertex_index b)
        {
            scalar cost = 0.0;
            auto const p = best_position(a, b, cost);
            heap.push(candidate{ cost, a, b, version[a], version[b], p });
        };
        {
            std::set<edge_key> seen;
            for (auto const& f : aMesh.faces)
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const e = make_edge(f.corners[c].vertex, f.corners[(c + 1u) % 3u].vertex);
                    if (seen.insert(e).second)
                        push(edge_v0(e), edge_v1(e));
                }
        }
        std::size_t faceCount = std::count(alive.begin(), alive.end(), true);
        auto const neighbours = [&](vertex_index v)
        {
            std::set<vertex_index> result;
            for (auto const f : vertexFaces[v])
                if (alive[f])
                    for (auto const& c : aMesh.faces[f].corners)
                        if (c.vertex != v)
                            result.insert(c.vertex);
            return result;
        };
        while (faceCount > aTargetFaces && !heap.empty())
        {
            auto const top = heap.top();
            heap.pop();
            if (top.versionA != version[top.a] || top.versionB != version[top.b])
                continue;
            auto const a = top.a, b = top.b;
            // (link condition: the edge's two ends share only the vertices opposite it)
            auto const na = neighbours(a), nb = neighbours(b);
            if (!na.contains(b))
                continue;
            std::size_t shared = 0u;
            for (auto const v : na)
                if (nb.contains(v))
                    ++shared;
            std::size_t edgeFaces = 0u;
            for (auto const f : vertexFaces[a])
                if (alive[f] && aMesh.corner_at(f, b) >= 0)
                    ++edgeFaces;
            if (shared != edgeFaces)
                continue;
            // (no face turned over)
            bool flips = false;
            for (auto const v : { a, b })
                for (auto const f : vertexFaces[v])
                {
                    if (!alive[f] || (aMesh.corner_at(f, a) >= 0 && aMesh.corner_at(f, b) >= 0))
                        continue;
                    auto const before = aMesh.face_cross(f);
                    std::array<vec3, 3> p;
                    for (std::uint32_t c = 0u; c < 3u; ++c)
                    {
                        auto const cv = aMesh.vertex_of(f, c);
                        p[c] = (cv == a || cv == b) ? top.position : aMesh.position(cv);
                    }
                    auto const after = (p[1] - p[0]).cross(p[2] - p[0]);
                    if (after.dot(before) <= 0.0 || after.magnitude() < before.magnitude() * 1e-3)
                    {
                        flips = true;
                        break;
                    }
                }
            if (flips)
                continue;
            // (b collapsed into a)
            aMesh.position(a) = top.position;
            add(Q[a], Q[b]);
            for (auto const f : vertexFaces[b])
            {
                if (!alive[f])
                    continue;
                if (aMesh.corner_at(f, a) >= 0)
                {
                    alive[f] = false;
                    --faceCount;
                    continue;
                }
                aMesh.faces[f].corners[aMesh.corner_at(f, b)].vertex = a;
                vertexFaces[a].push_back(f);
            }
            vertexFaces[b].clear();
            std::erase_if(vertexFaces[a], [&](face_index f) { return !alive[f]; });
            for (auto const e : std::set<edge_key>{ aMesh.hardEdges })
                if (edge_v0(e) == b || edge_v1(e) == b)
                {
                    aMesh.hardEdges.erase(e);
                    auto const other = edge_v0(e) == b ? edge_v1(e) : edge_v0(e);
                    if (other != a)
                        aMesh.hardEdges.insert(make_edge(a, other));
                }
            ++version[a];
            ++version[b];
            for (auto const n : neighbours(a))
                push(a, n);
        }
        std::vector<bool> remove(aMesh.faces.size());
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            remove[f] = !alive[f];
        aMesh.remove_faces(remove);
        recompute_normals(aMesh, to_rad(30.0));
        return aMesh.faces.size();
    }
}
