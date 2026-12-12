// poly_mesh_edit.hpp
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

#include <neogfx/tools/DesignStudio/poly_mesh_attributes.hpp>

// The mesh editor's polygon editing: on faces (by flag), edges and vertices. Each operation leaves the mesh's normals made again
// where it changed it (recompute_normals, with the hard edges kept), and the faces it made in face groups of their own (coplanar
// neighbours among them in one group).
namespace neogfx::DesignStudio::mesh_editing
{
    // ------------------------------------------------------------------------------------------------------------------------
    // helpers

    inline std::set<vertex_index> vertices_of_faces(poly_mesh const& aMesh, std::vector<bool> const& aFaces)
    {
        std::set<vertex_index> result;
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            if (f < aFaces.size() && aFaces[f])
                for (auto const& c : aMesh.faces[f].corners)
                    result.insert(c.vertex);
        return result;
    }

    inline std::set<vertex_index> vertices_of_edges(std::vector<edge_key> const& aEdges)
    {
        std::set<vertex_index> result;
        for (auto const e : aEdges)
        {
            result.insert(edge_v0(e));
            result.insert(edge_v1(e));
        }
        return result;
    }

    inline std::vector<bool> faces_using(poly_mesh const& aMesh, std::set<vertex_index> const& aVertices)
    {
        std::vector<bool> result(aMesh.faces.size(), false);
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            for (auto const& c : aMesh.faces[f].corners)
                if (aVertices.contains(c.vertex))
                    result[f] = true;
        return result;
    }

    // (normals made again on the faces around some vertices)
    inline void refresh_normals(poly_mesh& aMesh, std::set<vertex_index> const& aVertices, scalar aSmoothAngle = to_rad(30.0))
    {
        if (aVertices.empty())
            return;
        recompute_normals(aMesh, aSmoothAngle, faces_using(aMesh, aVertices));
    }

    // the faces flagged (that are in the same element) given groups of their own: one per set of coplanar connected faces
    inline void regroup_coplanar(poly_mesh& aMesh, std::vector<bool> const& aFaces, scalar aAngle = 1e-3)
    {
        topology const t{ aMesh };
        auto next = aMesh.next_group();
        std::vector<bool> done(aMesh.faces.size(), false);
        auto const cosine = std::cos(aAngle);
        for (face_index seed = 0u; seed < aMesh.faces.size(); ++seed)
        {
            if (seed >= aFaces.size() || !aFaces[seed] || done[seed])
                continue;
            auto const normal = aMesh.face_normal(seed);
            std::vector<face_index> stack{ seed };
            done[seed] = true;
            while (!stack.empty())
            {
                auto const f = stack.back();
                stack.pop_back();
                aMesh.faces[f].group = next;
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const e = make_edge(aMesh.vertex_of(f, c), aMesh.vertex_of(f, (c + 1u) % 3u));
                    if (aMesh.hardEdges.contains(e))
                        continue;
                    if (auto const other = t.across(f, e))
                        if (*other < aFaces.size() && aFaces[*other] && !done[*other] && aMesh.faces[*other].element == aMesh.faces[seed].element &&
                            aMesh.face_normal(*other).dot(normal) >= cosine)
                        {
                            done[*other] = true;
                            stack.push_back(*other);
                        }
                }
            }
            ++next;
        }
    }

    // a corner for a new face at a new vertex: the attributes of a face's corner at another vertex (e.g. the vertex it was made from)
    inline corner corner_from(poly_mesh const& aMesh, face_index aFace, vertex_index aFrom, vertex_index aVertex)
    {
        return corner_with(aMesh, aFace, aFrom, aVertex);
    }

    // (a quad (a, b, c, d) as two triangles: degenerate ones (two corners the same vertex) left out)
    inline void add_quad(poly_mesh& aMesh, corner const& aA, corner const& aB, corner const& aC, corner const& aD, std::uint32_t aElement,
        group_index aGroup, std::vector<face_index>* aAdded = nullptr)
    {
        auto const add = [&](corner const& a, corner const& b, corner const& c)
        {
            if (a.vertex == b.vertex || b.vertex == c.vertex || c.vertex == a.vertex)
                return;
            auto const f = aMesh.add_face(a, b, c, aElement, aGroup);
            if (aAdded)
                aAdded->push_back(f);
        };
        // (split along the shorter diagonal)
        auto const& pa = aMesh.position(aA.vertex);
        auto const& pb = aMesh.position(aB.vertex);
        auto const& pc = aMesh.position(aC.vertex);
        auto const& pd = aMesh.position(aD.vertex);
        if ((pa - pc).magnitude() <= (pb - pd).magnitude() || aA.vertex == aB.vertex || aC.vertex == aD.vertex)
        {
            add(aA, aB, aC);
            add(aA, aC, aD);
        }
        else
        {
            add(aA, aB, aD);
            add(aB, aC, aD);
        }
    }

    // (flags of the faces added, as a vector the mesh's size)
    inline std::vector<bool> flags_of(poly_mesh const& aMesh, std::vector<face_index> const& aFaces)
    {
        std::vector<bool> result(aMesh.faces.size(), false);
        for (auto const f : aFaces)
            result[f] = true;
        return result;
    }

    // a polygon (its vertices in order) split into triangles by ear clipping in the plane across its (Newell) normal: the
    // triangles' corners as indices into the polygon
    inline std::vector<std::array<std::size_t, 3>> triangulate_polygon(std::vector<vec3> const& aPoints)
    {
        std::vector<std::array<std::size_t, 3>> result;
        auto const n = aPoints.size();
        if (n < 3u)
            return result;
        vec3 normal{};
        for (std::size_t i = 0u; i < n; ++i)
        {
            auto const& a = aPoints[i];
            auto const& b = aPoints[(i + 1u) % n];
            normal += vec3{ (a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y) };
        }
        if (normal.magnitude() <= 0.0)
            normal = vec3{ 0.0, 0.0, 1.0 };
        normal = normal.normalized();
        auto const helper = std::abs(normal.x) < 0.9 ? vec3{ 1.0, 0.0, 0.0 } : vec3{ 0.0, 1.0, 0.0 };
        auto const u = helper.cross(normal).normalized();
        auto const v = normal.cross(u);
        std::vector<vec2> p(n);
        for (std::size_t i = 0u; i < n; ++i)
            p[i] = vec2{ aPoints[i].dot(u), aPoints[i].dot(v) };
        std::vector<std::size_t> remaining(n);
        std::iota(remaining.begin(), remaining.end(), 0u);
        auto const cross2 = [](vec2 const& o, vec2 const& a, vec2 const& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
        std::size_t guard = 0u;
        while (remaining.size() > 3u && guard++ < n * n)
        {
            bool clipped = false;
            for (std::size_t i = 0u; i < remaining.size(); ++i)
            {
                auto const i0 = remaining[(i + remaining.size() - 1u) % remaining.size()];
                auto const i1 = remaining[i];
                auto const i2 = remaining[(i + 1u) % remaining.size()];
                if (cross2(p[i0], p[i1], p[i2]) <= 1e-14)
                    continue;
                bool inside = false;
                for (auto const j : remaining)
                {
                    if (j == i0 || j == i1 || j == i2)
                        continue;
                    if (cross2(p[i0], p[i1], p[j]) >= 0.0 && cross2(p[i1], p[i2], p[j]) >= 0.0 && cross2(p[i2], p[i0], p[j]) >= 0.0)
                    {
                        inside = true;
                        break;
                    }
                }
                if (inside)
                    continue;
                result.push_back({ i0, i1, i2 });
                remaining.erase(remaining.begin() + i);
                clipped = true;
                break;
            }
            if (!clipped)
            {
                // (not simple: a fan of what is left)
                for (std::size_t i = 1u; i + 1u < remaining.size(); ++i)
                    result.push_back({ remaining[0], remaining[i], remaining[i + 1u] });
                return result;
            }
        }
        if (remaining.size() == 3u)
            result.push_back({ remaining[0], remaining[1], remaining[2] });
        return result;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // moving vertices

    inline void transform_vertices(poly_mesh& aMesh, std::set<vertex_index> const& aVertices, mat44 const& aTransformation)
    {
        for (auto const v : aVertices)
        {
            auto const& p = aMesh.vertices[v].position;
            auto const q = aTransformation * vec4{ p.x, p.y, p.z, 1.0 };
            aMesh.vertices[v].position = vec3{ q.x, q.y, q.z } / (q.w != 0.0 ? q.w : 1.0);
        }
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // extrude

    enum class extrude_direction
    {
        Normal,         ///< all along the region's average normal
        VertexNormals   ///< each vertex along its own normal (the region's faces around it), as a shell
    };

    // Faces moved out (by aDistance) from where they were, joined to it by new side faces along their region's boundary (the
    // edges not shared with other faces flagged). Returns the faces moved (now at the new vertices) flagged.
    inline std::vector<bool> extrude_faces(poly_mesh& aMesh, std::vector<bool> const& aFaces, scalar aDistance,
        extrude_direction aDirection = extrude_direction::Normal)
    {
        std::vector<bool> region(aMesh.faces.size(), false);
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            region[f] = f < aFaces.size() && aFaces[f];
        topology const t{ aMesh };
        auto const loops = region_boundary(aMesh, t, region);
        // (the direction)
        vec3 average{};
        std::map<vertex_index, vec3> vertexNormal;
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            if (region[f])
            {
                auto const n = aMesh.face_cross(f);
                average += n;
                for (auto const& c : aMesh.faces[f].corners)
                    vertexNormal[c.vertex] += n.magnitude() > 0.0 ? n.normalized() : n;
            }
        if (vertexNormal.empty())
            return region;
        average = average.magnitude() > 0.0 ? average.normalized() : vec3{ 0.0, 1.0, 0.0 };
        // (the region's vertices copied, moved)
        std::map<vertex_index, vertex_index> copy;
        for (auto const& vn : vertexNormal)
        {
            auto const direction = aDirection == extrude_direction::Normal ? average :
                (vn.second.magnitude() > 0.0 ? vn.second.normalized() : average);
            auto moved = aMesh.vertices[vn.first];
            moved.position += direction * aDistance;
            copy[vn.first] = aMesh.add_vertex(moved);
        }
        // (the side faces: a quad for each boundary edge a->b of the region (in its winding): a, b, b', a')
        std::vector<face_index> sides;
        auto const firstGroup = aMesh.next_group();
        auto group = firstGroup;
        for (auto const& loop : loops)
        {
            auto const count = loop.vertices.size();
            for (std::size_t i = 0u; i + (loop.closed ? 0u : 1u) < count; ++i)
            {
                auto const a = loop.vertices[i];
                auto const b = loop.vertices[(i + 1u) % count];
                // (the region's face with that edge: its corners' attributes)
                std::optional<face_index> owner;
                for (auto const f : t.edge_faces_of(make_edge(a, b)))
                    if (region[f] && topology::has_directed_edge(aMesh, f, a, b))
                        owner = f;
                if (!owner)
                    continue;
                auto const ca = corner_from(aMesh, *owner, a, a);
                auto const cb = corner_from(aMesh, *owner, b, b);
                auto const ca2 = corner_from(aMesh, *owner, a, copy[a]);
                auto const cb2 = corner_from(aMesh, *owner, b, copy[b]);
                add_quad(aMesh, ca, cb, cb2, ca2, aMesh.faces[*owner].element, group++, &sides);
            }
        }
        // (the region's faces moved to the copies)
        for (face_index f = 0u; f < region.size(); ++f)
            if (region[f])
                for (auto& c : aMesh.faces[f].corners)
                    c.vertex = copy[c.vertex];
        regroup_coplanar(aMesh, flags_of(aMesh, sides));
        std::set<vertex_index> touched;
        for (auto const& c : copy)
        {
            touched.insert(c.first);
            touched.insert(c.second);
        }
        refresh_normals(aMesh, touched);
        region.resize(aMesh.faces.size(), false);
        return region;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // inset

    // Faces made smaller within their region (or, if aIndividual, within each face group separately): their boundary moved in by
    // aDistance (across the region's surface), joined to where it was by a ring of new faces. Returns the inner faces flagged.
    inline std::vector<bool> inset_faces(poly_mesh& aMesh, std::vector<bool> const& aFaces, scalar aDistance, bool aIndividual = false)
    {
        std::vector<std::vector<bool>> regions;
        if (aIndividual)
        {
            std::map<group_index, std::vector<bool>> byGroup;
            for (face_index f = 0u; f < aMesh.faces.size(); ++f)
                if (f < aFaces.size() && aFaces[f])
                {
                    auto& r = byGroup[aMesh.faces[f].group];
                    r.resize(aMesh.faces.size(), false);
                    r[f] = true;
                }
            for (auto& r : byGroup)
                regions.push_back(std::move(r.second));
        }
        else
        {
            std::vector<bool> region(aMesh.faces.size(), false);
            for (face_index f = 0u; f < aMesh.faces.size(); ++f)
                region[f] = f < aFaces.size() && aFaces[f];
            regions.push_back(std::move(region));
        }
        std::vector<bool> inner(aMesh.faces.size(), false);
        std::set<vertex_index> touched;
        for (auto region : regions)
        {
            region.resize(aMesh.faces.size(), false);
            topology const t{ aMesh };
            auto const loops = region_boundary(aMesh, t, region);
            // (the region's normal at each vertex)
            std::map<vertex_index, vec3> vertexNormal;
            for (face_index f = 0u; f < region.size(); ++f)
                if (region[f])
                    for (auto const& c : aMesh.faces[f].corners)
                        vertexNormal[c.vertex] += aMesh.face_cross(f);
            std::map<vertex_index, vertex_index> copy;
            for (auto const& loop : loops)
            {
                auto const count = loop.vertices.size();
                for (std::size_t i = 0u; i < count; ++i)
                {
                    auto const v = loop.vertices[i];
                    if (copy.contains(v))
                        continue;
                    auto const& p = aMesh.position(v);
                    auto n = vertexNormal[v];
                    n = n.magnitude() > 0.0 ? n.normalized() : vec3{ 0.0, 1.0, 0.0 };
                    // (the inward directions across the edges before and after it: left of each, as the region is)
                    std::vector<vec3> lefts;
                    if (loop.closed || i > 0u)
                    {
                        auto const& previous = aMesh.position(loop.vertices[(i + count - 1u) % count]);
                        auto const d = p - previous;
                        if (d.magnitude() > 0.0)
                            lefts.push_back(n.cross(d.normalized()));
                    }
                    if (loop.closed || i + 1u < count)
                    {
                        auto const& following = aMesh.position(loop.vertices[(i + 1u) % count]);
                        auto const d = following - p;
                        if (d.magnitude() > 0.0)
                            lefts.push_back(n.cross(d.normalized()));
                    }
                    vec3 offset{};
                    if (lefts.size() == 1u)
                        offset = lefts[0] * aDistance;
                    else if (lefts.size() == 2u)
                    {
                        auto m = lefts[0] + lefts[1];
                        if (m.magnitude() < 1e-9)
                            m = lefts[0];
                        m = m.normalized();
                        offset = m * (aDistance / std::max(m.dot(lefts[0]), 0.25));
                    }
                    auto moved = aMesh.vertices[v];
                    moved.position += offset;
                    copy[v] = aMesh.add_vertex(moved);
                }
            }
            std::vector<face_index> ring;
            auto const group = aMesh.next_group();
            for (auto const& loop : loops)
            {
                auto const count = loop.vertices.size();
                for (std::size_t i = 0u; i + (loop.closed ? 0u : 1u) < count; ++i)
                {
                    auto const a = loop.vertices[i];
                    auto const b = loop.vertices[(i + 1u) % count];
                    std::optional<face_index> owner;
                    for (auto const f : t.edge_faces_of(make_edge(a, b)))
                        if (region[f] && topology::has_directed_edge(aMesh, f, a, b))
                            owner = f;
                    if (!owner)
                        continue;
                    add_quad(aMesh, corner_from(aMesh, *owner, a, a), corner_from(aMesh, *owner, b, b),
                        corner_from(aMesh, *owner, b, copy[b]), corner_from(aMesh, *owner, a, copy[a]), aMesh.faces[*owner].element, group, &ring);
                }
            }
            for (face_index f = 0u; f < region.size(); ++f)
                if (region[f])
                {
                    for (auto& c : aMesh.faces[f].corners)
                        if (auto const existing = copy.find(c.vertex); existing != copy.end())
                            c.vertex = existing->second;
                    inner.resize(aMesh.faces.size(), false);
                    inner[f] = true;
                }
            regroup_coplanar(aMesh, flags_of(aMesh, ring));
            for (auto const& c : copy)
            {
                touched.insert(c.first);
                touched.insert(c.second);
            }
        }
        refresh_normals(aMesh, touched);
        inner.resize(aMesh.faces.size(), false);
        return inner;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // bevel (edges)

    // Edges cut off (chamfered) by aDistance: each vertex on them split into one vertex per sector of its faces between the edges
    // (moved into the sector), the edges replaced by new faces joining the sectors on their two sides, and, where three or more
    // sectors meet, a new face closing the corner. Returns the new faces flagged.
    inline std::vector<bool> bevel_edges(poly_mesh& aMesh, std::vector<edge_key> const& aEdges, scalar aDistance)
    {
        std::set<edge_key> const selected{ aEdges.begin(), aEdges.end() };
        topology const t{ aMesh };
        // (for each vertex on the edges: each of its faces' sector vertex)
        std::map<std::pair<vertex_index, face_index>, vertex_index> sectorVertex;
        struct cap { std::vector<vertex_index> vertices; face_index like; vertex_index at; };
        std::vector<cap> caps;
        // (an end of the bevelled edges (a vertex with one of them, its fan closed): the two faces beside the edge moved along their 
        // other edges at it (sL, sR), the faces beyond those split where they moved to, and a triangle (sL, v, sR) closing the end)
        struct end { vertex_index v; face_index before; face_index after; vertex_index sL; vertex_index sR; face_index like; };
        std::vector<end> ends;
        std::set<vertex_index> touched;
        for (auto const v : vertices_of_edges(aEdges))
        {
            bool closed = false;
            auto const fan = vertex_fan(aMesh, t, v, &closed);
            if (fan.empty())
                continue;
            auto const p = aMesh.position(v);
            // (the edge from v leading out of a face (to its next vertex) and into it (from its previous vertex))
            auto const next_of = [&](face_index f) { return aMesh.vertex_of(f, (aMesh.corner_at(f, v) + 1) % 3); };
            auto const previous_of = [&](face_index f) { return aMesh.vertex_of(f, (aMesh.corner_at(f, v) + 2) % 3); };
            // (sectors: runs of the fan's faces between the selected edges)
            std::vector<std::vector<face_index>> sectors;
            std::size_t start = 0u;
            if (closed)
            {
                start = fan.size();
                for (std::size_t i = 0u; i < fan.size(); ++i)
                    if (selected.contains(make_edge(v, previous_of(fan[i]))))
                    {
                        start = i;
                        break;
                    }
                if (start == fan.size())
                    continue;
            }
            for (std::size_t k = 0u; k < fan.size(); ++k)
            {
                auto const f = fan[(start + k) % fan.size()];
                if (k == 0u || selected.contains(make_edge(v, previous_of(f))))
                    sectors.emplace_back();
                sectors.back().push_back(f);
            }
            std::size_t selectedHere = 0u;
            for (auto const n : t.neighbours(v))
                if (selected.contains(make_edge(v, n)))
                    ++selectedHere;
            if (sectors.size() < 2u && closed)
            {
                if (fan.size() < 4u)
                    continue;
                auto const n = fan.size();
                std::size_t k = 0u;
                while (k < n && !selected.contains(make_edge(v, next_of(fan[k]))))
                    ++k;
                if (k == n)
                    continue;
                auto const L = fan[k];
                auto const R = fan[(k + 1u) % n];
                auto const other = next_of(L);
                auto const s = (aMesh.position(other) - p).normalized();
                auto const slide_to = [&](vertex_index x)
                {
                    auto const to = aMesh.position(x) - p;
                    auto const length = to.magnitude();
                    auto const dir = to / length;
                    auto const sine = std::sqrt(std::max(0.0, 1.0 - std::pow(dir.dot(s), 2.0)));
                    auto moved = aMesh.vertices[v];
                    moved.position = p + dir * std::min(aDistance / std::max(sine, 0.2), length * 0.9);
                    return aMesh.add_vertex(moved);
                };
                auto const sL = slide_to(previous_of(L));
                auto const sR = slide_to(next_of(R));
                sectorVertex[{ v, L }] = sL;
                sectorVertex[{ v, R }] = sR;
                ends.push_back(end{ v, fan[(k + n - 1u) % n], fan[(k + 2u) % n], sL, sR, L });
                touched.insert(v);
                touched.insert(sL);
                touched.insert(sR);
                continue;
            }
            std::vector<vertex_index> capVertices;
            for (auto const& sector : sectors)
            {
                auto const inEdge = previous_of(sector.front());
                auto const outEdge = next_of(sector.back());
                auto const u1 = (aMesh.position(inEdge) - p);
                auto const u2 = (aMesh.position(outEdge) - p);
                bool const inSelected = selected.contains(make_edge(v, inEdge));
                bool const outSelected = selected.contains(make_edge(v, outEdge));
                if (!inSelected && !outSelected)
                {
                    // (an open fan's sector between its two boundary edges, not beside a selected edge: unchanged)
                    for (auto const f : sector)
                        sectorVertex[{ v, f }] = v;
                    capVertices.push_back(v);
                    continue;
                }
                // (the directions to slide along: the sector's edges that aren't selected (its inner edges, and a boundary edge it ends
                // on); with none (a single face between two selected edges), between the two)
                vec3 slide{};
                // (preferring the sector's inner edges that are edges of the model (between groups), not those within a group's faces)
                for (bool features : { true, false })
                {
                    for (std::size_t i = 1u; i < sector.size(); ++i)
                    {
                        auto const inner = previous_of(sector[i]);
                        if (!features || t.is_feature(make_edge(v, inner)))
                            slide += (aMesh.position(inner) - p).normalized();
                    }
                    if (slide.magnitude() > 1e-9)
                        break;
                }
                if (!inSelected && u1.magnitude() > 0.0)
                    slide += u1.normalized();
                if (!outSelected && u2.magnitude() > 0.0)
                    slide += u2.normalized();
                if (slide.magnitude() < 1e-9 && u1.magnitude() > 0.0 && u2.magnitude() > 0.0)
                    slide = u1.normalized() + u2.normalized();
                if (slide.magnitude() < 1e-9)
                    continue;
                slide = slide.normalized();
                auto const reference = inSelected ? u1 : u2;
                auto const along = reference.magnitude() > 0.0 ? reference.normalized() : slide;
                auto const sine = std::sqrt(std::max(0.0, 1.0 - std::pow(slide.dot(along), 2.0)));
                auto moved = aMesh.vertices[v];
                moved.position = p + slide * (aDistance / std::max(sine, 0.2));
                auto const nv = aMesh.add_vertex(moved);
                touched.insert(nv);
                for (auto const f : sector)
                    sectorVertex[{ v, f }] = nv;
                capVertices.push_back(nv);
            }
            touched.insert(v);
            if (selectedHere >= 3u && capVertices.size() >= 3u)
                caps.push_back(cap{ capVertices, fan.front(), v });
        }
        std::vector<face_index> added;
        auto group = aMesh.next_group();
        // (the faces joining each edge's two sides: a quad (b1, a1, a2, b2) where face 1 has a->b and face 2 b->a)
        for (auto const e : aEdges)
        {
            auto const& adjacent = t.edge_faces_of(e);
            if (adjacent.size() != 2u)
                continue;
            auto a = edge_v0(e), b = edge_v1(e);
            auto f1 = adjacent[0], f2 = adjacent[1];
            if (!topology::has_directed_edge(aMesh, f1, a, b))
                std::swap(f1, f2);
            if (!topology::has_directed_edge(aMesh, f1, a, b))
                continue;
            auto const at = [&](vertex_index aVertex, face_index aFace)
            {
                auto const existing = sectorVertex.find({ aVertex, aFace });
                return existing != sectorVertex.end() ? existing->second : aVertex;
            };
            add_quad(aMesh, corner_from(aMesh, f1, b, at(b, f1)), corner_from(aMesh, f1, a, at(a, f1)), corner_from(aMesh, f2, a, at(a, f2)),
                corner_from(aMesh, f2, b, at(b, f2)), aMesh.faces[f1].element, group++, &added);
        }
        // (the faces moved onto their sector vertices)
        for (auto const& sv : sectorVertex)
        {
            auto const c = aMesh.corner_at(sv.first.second, sv.first.first);
            if (c >= 0)
                aMesh.faces[sv.first.second].corners[c].vertex = sv.second;
        }
        // (the ends: the faces beyond split, and closed)
        for (auto const& e : ends)
        {
            {
                // (before: its edge v -> next split at sL)
                auto const c = aMesh.corner_at(e.before, e.v);
                if (c >= 0)
                {
                    auto const cv = aMesh.faces[e.before].corners[c];
                    auto const cn = aMesh.faces[e.before].corners[(c + 1) % 3];
                    auto const cp = aMesh.faces[e.before].corners[(c + 2) % 3];
                    auto const m = interpolate_corner(aMesh, e.before, aMesh.position(e.sL), e.sL);
                    aMesh.faces[e.before].corners = { cv, m, cp };
                    added.push_back(aMesh.add_face(m, cn, cp, aMesh.faces[e.before].element, aMesh.faces[e.before].group));
                }
            }
            {
                // (after: its edge previous -> v split at sR)
                auto const c = aMesh.corner_at(e.after, e.v);
                if (c >= 0)
                {
                    auto const cv = aMesh.faces[e.after].corners[c];
                    auto const cn = aMesh.faces[e.after].corners[(c + 1) % 3];
                    auto const cp = aMesh.faces[e.after].corners[(c + 2) % 3];
                    auto const m = interpolate_corner(aMesh, e.after, aMesh.position(e.sR), e.sR);
                    aMesh.faces[e.after].corners = { cv, cn, m };
                    added.push_back(aMesh.add_face(m, cn, cp, aMesh.faces[e.after].element, aMesh.faces[e.after].group));
                }
            }
            added.push_back(aMesh.add_face(corner_from(aMesh, e.like, e.sL, e.sL), corner_with(aMesh, e.before, e.v, e.v), 
                corner_from(aMesh, e.like, e.sL, e.sR), aMesh.faces[e.like].element, group++));
        }
        // (the corners closed: the fan's sector vertices, in the winding of the faces around them)
        for (auto const& c : caps)
        {
            std::vector<vec3> points;
            for (auto const v : c.vertices)
                points.push_back(aMesh.position(v));
            std::vector<vertex_index> order{ c.vertices.rbegin(), c.vertices.rend() };
            std::reverse(points.begin(), points.end());
            for (auto const& tri : triangulate_polygon(points))
                added.push_back(aMesh.add_face(corner_from(aMesh, c.like, c.at, order[tri[0]]), corner_from(aMesh, c.like, c.at, order[tri[1]]),
                    corner_from(aMesh, c.like, c.at, order[tri[2]]), aMesh.faces[c.like].element, group));
            ++group;
        }
        // (the old edges no longer hard (they are gone); the new faces' edges with the faces beside them hard)
        for (auto const e : aEdges)
            aMesh.hardEdges.erase(e);
        auto flags = flags_of(aMesh, added);
        regroup_coplanar(aMesh, flags);
        refresh_normals(aMesh, touched);
        return flags;
    }

    // a face region's edges bevelled: its boundary's (Bevel in face mode)
    inline std::vector<bool> bevel_faces(poly_mesh& aMesh, std::vector<bool> const& aFaces, scalar aDistance)
    {
        topology const t{ aMesh };
        std::vector<edge_key> edges;
        for (auto const& loop : region_boundary(aMesh, t, aFaces))
            for (std::size_t i = 0u; i + (loop.closed ? 0u : 1u) < loop.vertices.size(); ++i)
            {
                auto const e = make_edge(loop.vertices[i], loop.vertices[(i + 1u) % loop.vertices.size()]);
                if (t.edge_faces_of(e).size() == 2u)
                    edges.push_back(e);
            }
        return bevel_edges(aMesh, edges, aDistance);
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // chains of edges

    // selected edges joined into chains (each its vertices in order; closed if it is a loop)
    inline std::vector<boundary_loop> edge_chains(std::vector<edge_key> const& aEdges)
    {
        std::multimap<vertex_index, vertex_index> links;
        for (auto const e : aEdges)
        {
            links.emplace(edge_v0(e), edge_v1(e));
            links.emplace(edge_v1(e), edge_v0(e));
        }
        std::set<edge_key> unused{ aEdges.begin(), aEdges.end() };
        std::vector<boundary_loop> result;
        while (!unused.empty())
        {
            // (start at an end of a chain if it has one)
            auto start = edge_v0(*unused.begin());
            {
                std::set<vertex_index> seen;
                auto v = start;
                for (;;)
                {
                    seen.insert(v);
                    std::optional<vertex_index> following;
                    std::size_t degree = 0u;
                    auto const range = links.equal_range(v);
                    for (auto i = range.first; i != range.second; ++i)
                        if (unused.contains(make_edge(v, i->second)))
                        {
                            ++degree;
                            if (!seen.contains(i->second))
                                following = i->second;
                        }
                    if (degree == 1u && v != start)
                    {
                        start = v;
                        break;
                    }
                    if (!following)
                        break;
                    v = *following;
                }
            }
            boundary_loop chain;
            chain.vertices.push_back(start);
            auto v = start;
            for (;;)
            {
                std::optional<vertex_index> following;
                auto const range = links.equal_range(v);
                for (auto i = range.first; i != range.second; ++i)
                    if (unused.contains(make_edge(v, i->second)))
                    {
                        following = i->second;
                        break;
                    }
                if (!following)
                    break;
                unused.erase(make_edge(v, *following));
                if (*following == start)
                {
                    chain.closed = true;
                    break;
                }
                chain.vertices.push_back(*following);
                v = *following;
            }
            result.push_back(std::move(chain));
        }
        return result;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // bridge

    // Two chains of edges (e.g. the rims of two holes) joined by new faces: closed chains of the same length by quads (turned to
    // where the join is shortest), others by a strip of triangles (each step along whichever chain gives the shorter edge). Each
    // chain is followed in the direction that its faces (if it has them on one side) need for the new faces to face as they do.
    // Returns the new faces flagged (none unless exactly two chains are selected).
    inline std::vector<bool> bridge_edges(poly_mesh& aMesh, std::vector<edge_key> const& aEdges)
    {
        auto chains = edge_chains(aEdges);
        if (chains.size() != 2u)
            return std::vector<bool>(aMesh.faces.size(), false);
        topology const t{ aMesh };
        // (a chain's direction: its first edge's face's winding)
        auto const reversed_by_face = [&](boundary_loop const& aChain, bool aSameAsFace)
        {
            if (aChain.vertices.size() < 2u)
                return false;
            auto const a = aChain.vertices[0], b = aChain.vertices[1];
            for (auto const f : t.edge_faces_of(make_edge(a, b)))
                return topology::has_directed_edge(aMesh, f, a, b) != aSameAsFace;
            return false;
        };
        auto& A = chains[0];
        auto& B = chains[1];
        // (new faces have a->a+1 along A (so A's face has it the other way) and b+1->b along B (B's face has b->b+1))
        if (reversed_by_face(A, false))
            std::reverse(A.vertices.begin(), A.vertices.end());
        if (reversed_by_face(B, true))
            std::reverse(B.vertices.begin(), B.vertices.end());
        auto const nA = A.vertices.size(), nB = B.vertices.size();
        auto const pos = [&](vertex_index v) -> vec3 const& { return aMesh.position(v); };
        // (closed chains: B turned so that it starts nearest A's start)
        if (A.closed && B.closed)
        {
            std::size_t best = 0u;
            scalar bestDistance = std::numeric_limits<scalar>::max();
            for (std::size_t offset = 0u; offset < nB; ++offset)
            {
                scalar distance = 0.0;
                for (std::size_t i = 0u; i < std::min(nA, nB); ++i)
                    distance += (pos(A.vertices[i * nA / std::min(nA, nB)]) - pos(B.vertices[(offset + i * nB / std::min(nA, nB)) % nB])).magnitude();
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = offset;
                }
            }
            std::rotate(B.vertices.begin(), B.vertices.begin() + best, B.vertices.end());
        }
        else if ((pos(A.vertices.front()) - pos(B.vertices.front())).magnitude() > (pos(A.vertices.front()) - pos(B.vertices.back())).magnitude() &&
            !A.closed && !B.closed)
            std::reverse(B.vertices.begin(), B.vertices.end());
        auto const owner = [&](vertex_index a, vertex_index b) -> face_index
        {
            auto const& adjacent = t.edge_faces_of(make_edge(a, b));
            return adjacent.empty() ? 0u : adjacent[0];
        };
        auto const element = aMesh.faces.empty() ? 0u : aMesh.faces[owner(A.vertices[0], A.vertices[std::min<std::size_t>(1u, nA - 1u)])].element;
        auto const group = aMesh.next_group();
        std::vector<face_index> added;
        auto const cornerAt = [&](vertex_index v, vertex_index aNeighbour) { return corner_from(aMesh, owner(v, aNeighbour), v, v); };
        auto const endA = A.closed ? nA : nA - 1u;
        auto const endB = B.closed ? nB : nB - 1u;
        if (A.closed && B.closed && nA == nB)
        {
            for (std::size_t i = 0u; i < nA; ++i)
            {
                auto const a0 = A.vertices[i], a1 = A.vertices[(i + 1u) % nA];
                auto const b0 = B.vertices[i], b1 = B.vertices[(i + 1u) % nB];
                add_quad(aMesh, cornerAt(a0, a1), cornerAt(a1, a0), cornerAt(b1, b0), cornerAt(b0, b1), element, group, &added);
            }
        }
        else
        {
            std::size_t i = 0u, j = 0u;
            while (i < endA || j < endB)
            {
                auto const a0 = A.vertices[i % nA], b0 = B.vertices[j % nB];
                bool stepA = j >= endB;
                if (i < endA && j < endB)
                {
                    auto const a1 = A.vertices[(i + 1u) % nA], b1 = B.vertices[(j + 1u) % nB];
                    stepA = (pos(a1) - pos(b0)).magnitude() <= (pos(b1) - pos(a0)).magnitude();
                }
                if (stepA)
                {
                    auto const a1 = A.vertices[(i + 1u) % nA];
                    added.push_back(aMesh.add_face(cornerAt(a0, a1), cornerAt(a1, a0), cornerAt(b0, a0), element, group));
                    ++i;
                }
                else
                {
                    auto const b1 = B.vertices[(j + 1u) % nB];
                    added.push_back(aMesh.add_face(cornerAt(a0, b0), cornerAt(b1, b0), cornerAt(b0, b1), element, group));
                    ++j;
                }
            }
        }
        auto flags = flags_of(aMesh, added);
        regroup_coplanar(aMesh, flags, to_rad(1.0));
        std::set<vertex_index> touched{ A.vertices.begin(), A.vertices.end() };
        touched.insert(B.vertices.begin(), B.vertices.end());
        refresh_normals(aMesh, touched);
        return flags;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // weld, delete, flip

    // vertices made one at their centre (or at the first's position)
    inline vertex_index weld_vertices(poly_mesh& aMesh, std::set<vertex_index> const& aVertices, bool aAtCenter = true)
    {
        if (aVertices.empty())
            return no_vertex;
        auto const target = *aVertices.begin();
        if (aAtCenter)
        {
            vec3 center{};
            for (auto const v : aVertices)
                center += aMesh.position(v);
            aMesh.position(target) = center / static_cast<scalar>(aVertices.size());
        }
        for (auto& f : aMesh.faces)
            for (auto& c : f.corners)
                if (aVertices.contains(c.vertex))
                    c.vertex = target;
        std::set<edge_key> hard;
        for (auto const e : aMesh.hardEdges)
        {
            auto const v0 = aVertices.contains(edge_v0(e)) ? target : edge_v0(e);
            auto const v1 = aVertices.contains(edge_v1(e)) ? target : edge_v1(e);
            if (v0 != v1)
                hard.insert(make_edge(v0, v1));
        }
        aMesh.hardEdges = std::move(hard);
        aMesh.compact();
        return target;
    }

    // vertices within aTolerance of each other made one (those given, or all); returns how many were removed
    inline std::size_t weld_by_distance(poly_mesh& aMesh, scalar aTolerance, std::set<vertex_index> const& aVertices = {})
    {
        auto const before = aMesh.vertices.size();
        std::vector<vertex_index> candidates;
        if (aVertices.empty())
        {
            candidates.resize(aMesh.vertices.size());
            std::iota(candidates.begin(), candidates.end(), 0u);
        }
        else
            candidates.assign(aVertices.begin(), aVertices.end());
        // (a grid of cells aTolerance across)
        auto const cell_of = [&](vec3 const& p)
        {
            auto const s = std::max(aTolerance, 1e-12);
            return std::make_tuple(static_cast<std::int64_t>(std::floor(p.x / s)), static_cast<std::int64_t>(std::floor(p.y / s)), static_cast<std::int64_t>(std::floor(p.z / s)));
        };
        std::map<std::tuple<std::int64_t, std::int64_t, std::int64_t>, std::vector<vertex_index>> cells;
        for (auto const v : candidates)
            cells[cell_of(aMesh.position(v))].push_back(v);
        std::vector<vertex_index> target(aMesh.vertices.size());
        std::iota(target.begin(), target.end(), 0u);
        for (auto const v : candidates)
        {
            if (target[v] != v)
                continue;
            auto const [cx, cy, cz] = cell_of(aMesh.position(v));
            for (std::int64_t dx = -1; dx <= 1; ++dx)
                for (std::int64_t dy = -1; dy <= 1; ++dy)
                    for (std::int64_t dz = -1; dz <= 1; ++dz)
                    {
                        auto const existing = cells.find({ cx + dx, cy + dy, cz + dz });
                        if (existing == cells.end())
                            continue;
                        for (auto const other : existing->second)
                            if (other > v && target[other] == other && (aMesh.position(other) - aMesh.position(v)).magnitude() <= aTolerance)
                                target[other] = v;
                    }
        }
        for (auto& f : aMesh.faces)
            for (auto& c : f.corners)
                c.vertex = target[c.vertex];
        std::set<edge_key> hard;
        for (auto const e : aMesh.hardEdges)
            if (target[edge_v0(e)] != target[edge_v1(e)])
                hard.insert(make_edge(target[edge_v0(e)], target[edge_v1(e)]));
        aMesh.hardEdges = std::move(hard);
        aMesh.compact();
        return before - aMesh.vertices.size();
    }

    inline void delete_faces(poly_mesh& aMesh, std::vector<bool> const& aFaces)
    {
        aMesh.remove_faces(aFaces);
    }

    inline void delete_vertices(poly_mesh& aMesh, std::set<vertex_index> const& aVertices)
    {
        aMesh.remove_faces(faces_using(aMesh, aVertices));
    }

    // Edges taken out: where the faces on their two sides are in different groups (or the edge is hard), the groups made one (and
    // the edge soft); an edge with a face on one side only has that face removed.
    inline void dissolve_edges(poly_mesh& aMesh, std::vector<edge_key> const& aEdges)
    {
        topology const t{ aMesh };
        std::vector<bool> remove(aMesh.faces.size(), false);
        std::map<group_index, group_index> merged;
        auto const find = [&](group_index g)
        {
            while (merged.contains(g) && merged[g] != g)
                g = merged[g];
            return g;
        };
        for (auto const e : aEdges)
        {
            auto const& adjacent = t.edge_faces_of(e);
            aMesh.hardEdges.erase(e);
            if (adjacent.size() == 1u)
                remove[adjacent[0]] = true;
            else if (adjacent.size() == 2u)
            {
                auto const g0 = find(aMesh.faces[adjacent[0]].group);
                auto const g1 = find(aMesh.faces[adjacent[1]].group);
                if (g0 != g1)
                    merged[std::max(g0, g1)] = std::min(g0, g1);
            }
        }
        for (auto& f : aMesh.faces)
            f.group = find(f.group);
        aMesh.remove_faces(remove);
        recompute_normals(aMesh, to_rad(30.0));
    }

    inline void flip_faces(poly_mesh& aMesh, std::vector<bool> const& aFaces)
    {
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            if (f < aFaces.size() && aFaces[f])
            {
                std::swap(aMesh.faces[f].corners[1], aMesh.faces[f].corners[2]);
                for (auto& c : aMesh.faces[f].corners)
                    c.normal = -c.normal;
            }
    }

    // faces made one group
    inline void merge_groups(poly_mesh& aMesh, std::vector<bool> const& aFaces)
    {
        auto const group = aMesh.next_group();
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            if (f < aFaces.size() && aFaces[f])
                aMesh.faces[f].group = group;
    }

    // faces given an element (material slot)
    inline void assign_element(poly_mesh& aMesh, std::vector<bool> const& aFaces, std::uint32_t aElement)
    {
        while (aMesh.elements.size() <= aElement)
            aMesh.elements.push_back(element_info{});
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            if (f < aFaces.size() && aFaces[f])
                aMesh.faces[f].element = aElement;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // cut and fill

    struct plane3
    {
        vec3 point;
        vec3 normal;   ///< unit
        scalar distance(vec3 const& aPoint) const { return (aPoint - point).dot(normal); }
    };

    // Faces (those flagged, or all) split where a plane crosses them; faces beside them that share a split edge are split there too
    // (so no cracks). The split faces' parts on the plane's front are given groups of their own (so the cut is an edge). Returns
    // the new vertices (on the plane).
    inline std::vector<vertex_index> cut_faces(poly_mesh& aMesh, std::vector<bool> const& aFaces, plane3 const& aPlane, scalar aEpsilon = 1e-9)
    {
        // (the edges crossed: a new vertex on each)
        std::map<edge_key, vertex_index> onEdge;
        std::vector<vertex_index> made;
        auto const crossing = [&](vertex_index a, vertex_index b)
        {
            auto const da = aPlane.distance(aMesh.position(a));
            auto const db = aPlane.distance(aMesh.position(b));
            return (da > aEpsilon && db < -aEpsilon) || (da < -aEpsilon && db > aEpsilon);
        };
        auto const faceCount = aMesh.faces.size();
        for (face_index f = 0u; f < faceCount; ++f)
        {
            if (!selected_face(aFaces, f))
                continue;
            for (std::uint32_t c = 0u; c < 3u; ++c)
            {
                auto const a = aMesh.vertex_of(f, c), b = aMesh.vertex_of(f, (c + 1u) % 3u);
                auto const e = make_edge(a, b);
                if (onEdge.contains(e) || !crossing(a, b))
                    continue;
                auto const pa = aMesh.position(a), pb = aMesh.position(b);
                auto const da = aPlane.distance(pa), db = aPlane.distance(pb);
                auto const s = da / (da - db);
                auto v = aMesh.vertices[a];
                v.position = pa + (pb - pa) * s;
                v.weights = aMesh.vertices[a].weights * (1.0 - s) + aMesh.vertices[b].weights * s;
                auto const nv = aMesh.add_vertex(v);
                onEdge[e] = nv;
                made.push_back(nv);
                if (aMesh.hardEdges.contains(e))
                {
                    aMesh.hardEdges.insert(make_edge(a, nv));
                    aMesh.hardEdges.insert(make_edge(nv, b));
                }
            }
        }
        if (onEdge.empty())
            return made;
        std::map<group_index, group_index> frontGroup;
        auto nextGroup = aMesh.next_group();
        std::vector<face> result;
        for (face_index f = 0u; f < faceCount; ++f)
        {
            auto const& face = aMesh.faces[f];
            std::array<std::optional<vertex_index>, 3> split;
            std::size_t splits = 0u;
            for (std::uint32_t c = 0u; c < 3u; ++c)
            {
                auto const existing = onEdge.find(make_edge(face.corners[c].vertex, face.corners[(c + 1u) % 3u].vertex));
                if (existing != onEdge.end())
                {
                    split[c] = existing->second;
                    ++splits;
                }
            }
            if (splits == 0u)
            {
                result.push_back(face);
                continue;
            }
            auto const mid = [&](std::uint32_t c)
            {
                return interpolate_corner(aMesh, f, aMesh.position(*split[c]), *split[c]);
            };
            auto const front_group = [&](group_index g)
            {
                auto existing = frontGroup.find(g);
                if (existing == frontGroup.end())
                    existing = frontGroup.emplace(g, nextGroup++).first;
                return existing->second;
            };
            auto const add = [&](corner const& a, corner const& b, corner const& c)
            {
                auto const centre = (aMesh.position(a.vertex) + aMesh.position(b.vertex) + aMesh.position(c.vertex)) / 3.0;
                auto const group = selected_face(aFaces, f) && aPlane.distance(centre) > 0.0 ? front_group(face.group) : face.group;
                result.push_back(mesh_editing::face{ { a, b, c }, face.element, group });
            };
            if (splits == 1u)
            {
                std::uint32_t c = split[0] ? 0u : split[1] ? 1u : 2u;
                auto const& c0 = face.corners[c];
                auto const& c1 = face.corners[(c + 1u) % 3u];
                auto const& c2 = face.corners[(c + 2u) % 3u];
                auto const m = mid(c);
                add(c0, m, c2);
                add(m, c1, c2);
            }
            else
            {
                // (two edges split: the corner between them on one side, a quad on the other)
                std::uint32_t lone = 0u;
                for (std::uint32_t c = 0u; c < 3u; ++c)
                    if (split[c] && split[(c + 2u) % 3u])
                        lone = c;
                auto const& c0 = face.corners[lone];
                auto const& c1 = face.corners[(lone + 1u) % 3u];
                auto const& c2 = face.corners[(lone + 2u) % 3u];
                auto const m01 = mid(lone);
                auto const m20 = mid((lone + 2u) % 3u);
                add(c0, m01, m20);
                add(m01, c1, c2);
                add(m01, c2, m20);
            }
        }
        aMesh.faces = std::move(result);
        refresh_normals(aMesh, std::set<vertex_index>{ made.begin(), made.end() });
        return made;
    }

    // Holes filled: the open boundary loops that the given edges are on closed with new faces (ear clipped in their plane).
    // Returns the new faces flagged.
    inline std::vector<bool> fill_holes(poly_mesh& aMesh, std::vector<edge_key> const& aEdges)
    {
        topology const t{ aMesh };
        std::vector<bool> all(aMesh.faces.size(), true);
        auto const loops = region_boundary(aMesh, t, all);
        std::set<edge_key> const wanted{ aEdges.begin(), aEdges.end() };
        std::vector<face_index> added;
        for (auto const& loop : loops)
        {
            if (!loop.closed || loop.vertices.size() < 3u)
                continue;
            bool chosen = wanted.empty();
            for (std::size_t i = 0u; i < loop.vertices.size() && !chosen; ++i)
                chosen = wanted.contains(make_edge(loop.vertices[i], loop.vertices[(i + 1u) % loop.vertices.size()]));
            if (!chosen)
                continue;
            // (the hole is the loop the other way round)
            std::vector<vertex_index> order{ loop.vertices.rbegin(), loop.vertices.rend() };
            std::vector<vec3> points;
            for (auto const v : order)
                points.push_back(aMesh.position(v));
            auto const owner = t.edge_faces_of(make_edge(loop.vertices[0], loop.vertices[1]))[0];
            auto const group = aMesh.next_group();
            for (auto const& tri : triangulate_polygon(points))
            {
                auto const make = [&](vertex_index v)
                {
                    face_index like = owner;
                    if (!t.vertex_faces(v).empty())
                        like = t.vertex_faces(v)[0];
                    return corner_from(aMesh, like, v, v);
                };
                added.push_back(aMesh.add_face(make(order[tri[0]]), make(order[tri[1]]), make(order[tri[2]]), aMesh.faces[owner].element, group));
            }
        }
        auto flags = flags_of(aMesh, added);
        std::set<vertex_index> touched;
        for (auto const f : added)
            for (auto const& c : aMesh.faces[f].corners)
                touched.insert(c.vertex);
        refresh_normals(aMesh, touched);
        return flags;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // T-junctions

    // Open edges with another mesh vertex lying on them (where faces meet unevenly, e.g. after a boolean) split there, so the faces
    // share their edges. Returns the number of splits.
    inline std::size_t repair_t_junctions(poly_mesh& aMesh, scalar aEpsilon = 1e-7)
    {
        std::size_t splits = 0u;
        for (std::size_t pass = 0u; pass < 64u; ++pass)
        {
            topology const t{ aMesh };
            std::vector<std::pair<face_index, std::uint32_t>> open;
            std::set<vertex_index> rim;
            for (face_index f = 0u; f < aMesh.faces.size(); ++f)
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const e = make_edge(aMesh.vertex_of(f, c), aMesh.vertex_of(f, (c + 1u) % 3u));
                    if (t.edge_faces_of(e).size() == 1u)
                    {
                        open.emplace_back(f, c);
                        rim.insert(edge_v0(e));
                        rim.insert(edge_v1(e));
                    }
                }
            if (open.empty())
                break;
            std::vector<bool> split(aMesh.faces.size(), false);
            std::size_t splitsThisPass = 0u;
            for (auto const& [f, c] : open)
            {
                if (split[f])
                    continue;
                auto const a = aMesh.vertex_of(f, c), b = aMesh.vertex_of(f, (c + 1u) % 3u);
                auto const pa = aMesh.position(a), pb = aMesh.position(b);
                auto const ab = pb - pa;
                auto const length2 = ab.dot(ab);
                if (length2 <= 0.0)
                    continue;
                std::optional<vertex_index> best;
                scalar bestT = 2.0;
                for (auto const v : rim)
                {
                    if (v == a || v == b)
                        continue;
                    auto const pv = aMesh.position(v);
                    auto const s = (pv - pa).dot(ab) / length2;
                    if (s <= aEpsilon || s >= 1.0 - aEpsilon)
                        continue;
                    if ((pa + ab * s - pv).magnitude() > aEpsilon * std::max(1.0, std::sqrt(length2)))
                        continue;
                    if (s < bestT)
                    {
                        bestT = s;
                        best = v;
                    }
                }
                if (!best)
                    continue;
                auto const c0 = aMesh.faces[f].corners[c];
                auto const c1 = aMesh.faces[f].corners[(c + 1u) % 3u];
                auto const c2 = aMesh.faces[f].corners[(c + 2u) % 3u];
                auto const m = interpolate_corner(aMesh, f, aMesh.position(*best), *best);
                aMesh.faces[f].corners = { c0, m, c2 };
                aMesh.add_face(m, c1, c2, aMesh.faces[f].element, aMesh.faces[f].group);
                split[f] = true;
                split.push_back(true);
                ++splitsThisPass;
            }
            splits += splitsThisPass;
            if (splitsThisPass == 0u)
                break;
        }
        return splits;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // subdivide

    // Faces (those flagged, or all) split into four at their edges' midpoints (faces beside them split where they share an edge,
    // so no cracks); if aSmooth the new and old vertices are moved as Loop's subdivision moves them (the boundary as a curve).
    inline void subdivide_faces(poly_mesh& aMesh, std::vector<bool> const& aFaces, bool aSmooth = false)
    {
        topology const t{ aMesh };
        std::map<edge_key, vertex_index> midpoint;
        auto const faceCount = aMesh.faces.size();
        auto const originalVertices = aMesh.vertices.size();
        std::vector<vec3> original(originalVertices);
        for (vertex_index v = 0u; v < originalVertices; ++v)
            original[v] = aMesh.position(v);
        for (face_index f = 0u; f < faceCount; ++f)
            if (selected_face(aFaces, f))
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const a = aMesh.vertex_of(f, c), b = aMesh.vertex_of(f, (c + 1u) % 3u);
                    auto const e = make_edge(a, b);
                    if (midpoint.contains(e))
                        continue;
                    auto v = aMesh.vertices[a];
                    v.position = (original[a] + original[b]) * 0.5;
                    if (aSmooth)
                    {
                        auto const& adjacent = t.edge_faces_of(e);
                        if (adjacent.size() == 2u && !aMesh.hardEdges.contains(e))
                        {
                            vec3 opposite{};
                            for (auto const af : adjacent)
                                for (std::uint32_t k = 0u; k < 3u; ++k)
                                    if (aMesh.vertex_of(af, k) != a && aMesh.vertex_of(af, k) != b)
                                        opposite += original[aMesh.vertex_of(af, k)];
                            v.position = (original[a] + original[b]) * 0.375 + opposite * 0.125;
                        }
                    }
                    auto const nv = aMesh.add_vertex(v);
                    midpoint[e] = nv;
                    if (aMesh.hardEdges.contains(e))
                    {
                        aMesh.hardEdges.insert(make_edge(a, nv));
                        aMesh.hardEdges.insert(make_edge(nv, b));
                    }
                }
        if (aSmooth)
        {
            std::set<vertex_index> involved;
            for (auto const& m : midpoint)
            {
                involved.insert(edge_v0(m.first));
                involved.insert(edge_v1(m.first));
            }
            for (auto const v : involved)
            {
                auto const neighbours = t.neighbours(v);
                std::vector<vertex_index> rim;
                for (auto const n : neighbours)
                {
                    auto const e = make_edge(v, n);
                    if (t.is_boundary(e) || aMesh.hardEdges.contains(e))
                        rim.push_back(n);
                }
                if (rim.size() == 2u)
                    aMesh.position(v) = original[v] * 0.75 + (original[rim[0]] + original[rim[1]]) * 0.125;
                else if (rim.empty() && neighbours.size() >= 3u)
                {
                    auto const n = static_cast<scalar>(neighbours.size());
                    auto const beta = n == 3.0 ? 3.0 / 16.0 : 3.0 / (8.0 * n);
                    vec3 sum{};
                    for (auto const other : neighbours)
                        sum += original[other];
                    aMesh.position(v) = original[v] * (1.0 - n * beta) + sum * beta;
                }
            }
        }
        std::vector<face> result;
        for (face_index f = 0u; f < faceCount; ++f)
        {
            auto const& face = aMesh.faces[f];
            std::array<std::optional<vertex_index>, 3> m;
            std::size_t count = 0u;
            for (std::uint32_t c = 0u; c < 3u; ++c)
                if (auto const existing = midpoint.find(make_edge(face.corners[c].vertex, face.corners[(c + 1u) % 3u].vertex)); existing != midpoint.end())
                {
                    m[c] = existing->second;
                    ++count;
                }
            if (count == 0u)
            {
                result.push_back(face);
                continue;
            }
            auto const half = [&](std::uint32_t c)
            {
                auto r = face.corners[c];
                auto const& o = face.corners[(c + 1u) % 3u];
                r.vertex = *m[c];
                r.uv = (r.uv + o.uv) * 0.5;
                r.uv1 = (r.uv1 + o.uv1) * 0.5;
                r.color = (r.color + o.color) * 0.5;
                r.normal = (r.normal + o.normal);
                if (r.normal.magnitude() > 0.0)
                    r.normal = r.normal.normalized();
                return r;
            };
            auto const add = [&](corner const& a, corner const& b, corner const& c) { result.push_back(mesh_editing::face{ { a, b, c }, face.element, face.group }); };
            auto const& c0 = face.corners[0];
            auto const& c1 = face.corners[1];
            auto const& c2 = face.corners[2];
            if (count == 3u)
            {
                auto const m0 = half(0u), m1 = half(1u), m2 = half(2u);
                add(c0, m0, m2);
                add(m0, c1, m1);
                add(m2, m1, c2);
                add(m0, m1, m2);
            }
            else if (count == 1u)
            {
                std::uint32_t c = m[0] ? 0u : m[1] ? 1u : 2u;
                auto const mc = half(c);
                add(face.corners[c], mc, face.corners[(c + 2u) % 3u]);
                add(mc, face.corners[(c + 1u) % 3u], face.corners[(c + 2u) % 3u]);
            }
            else
            {
                std::uint32_t lone = 0u;
                for (std::uint32_t c = 0u; c < 3u; ++c)
                    if (m[c] && m[(c + 2u) % 3u])
                        lone = c;
                auto const ma = half(lone);
                auto const mb = half((lone + 2u) % 3u);
                add(face.corners[lone], ma, mb);
                add(ma, face.corners[(lone + 1u) % 3u], face.corners[(lone + 2u) % 3u]);
                add(ma, face.corners[(lone + 2u) % 3u], mb);
            }
        }
        aMesh.faces = std::move(result);
        if (aSmooth)
            recompute_normals(aMesh, to_rad(60.0));
        else
        {
            std::set<vertex_index> touched;
            for (auto const& mp : midpoint)
                touched.insert(mp.second);
            refresh_normals(aMesh, touched);
        }
    }
}
