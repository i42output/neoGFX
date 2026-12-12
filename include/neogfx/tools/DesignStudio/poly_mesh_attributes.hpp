// poly_mesh_attributes.hpp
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

#include <neogfx/tools/DesignStudio/poly_mesh.hpp>

// The mesh editor's normals, texture coordinates (UVs) and tangents
namespace neogfx::DesignStudio::mesh_editing
{
    // (all faces, or those flagged)
    inline bool selected_face(std::vector<bool> const& aFaces, face_index aFace)
    {
        return aFaces.empty() || (aFace < aFaces.size() && aFaces[aFace]);
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // normals

    // Each corner's normal: the angle-weighted normals of the faces around its vertex that are smoothed together with its face
    // (across edges that aren't hard and where the faces meet at no more than aSmoothAngle (radians): 0 flat, pi all smooth)
    inline void recompute_normals(poly_mesh& aMesh, scalar aSmoothAngle = to_rad(60.0), std::vector<bool> const& aFaces = {})
    {
        topology const t{ aMesh };
        std::vector<vec3> faceNormal(aMesh.faces.size());
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            faceNormal[f] = aMesh.face_normal(f);
        auto const cosine = std::cos(std::min(aSmoothAngle, std::numbers::pi));
        // (a face's normal weighted by its angle at a corner)
        auto const weighted = [&](face_index aFace, int aCorner)
        {
            auto const& p = aMesh.position(aFace, aCorner);
            auto const a = aMesh.position(aFace, (aCorner + 1) % 3) - p;
            auto const b = aMesh.position(aFace, (aCorner + 2) % 3) - p;
            auto const ma = a.magnitude(), mb = b.magnitude();
            if (ma <= 0.0 || mb <= 0.0)
                return vec3{};
            return faceNormal[aFace] * std::acos(std::clamp(a.dot(b) / (ma * mb), -1.0, 1.0));
        };
        for (vertex_index v = 0u; v < aMesh.vertices.size(); ++v)
        {
            auto const& around = t.vertex_faces(v);
            if (around.empty())
                continue;
            // (the faces smoothed together: joined across the vertex's edges that are smooth)
            std::vector<std::size_t> parent(around.size());
            std::iota(parent.begin(), parent.end(), 0u);
            auto const find = [&](std::size_t aIndex)
            {
                while (parent[aIndex] != aIndex)
                    aIndex = parent[aIndex] = parent[parent[aIndex]];
                return aIndex;
            };
            for (std::size_t i = 0u; i < around.size(); ++i)
                for (std::size_t j = i + 1u; j < around.size(); ++j)
                {
                    auto const fi = around[i], fj = around[j];
                    // (sharing an edge at v)
                    for (std::uint32_t c = 0u; c < 3u; ++c)
                    {
                        auto const other = aMesh.vertex_of(fi, c);
                        if (other == v || aMesh.corner_at(fj, other) < 0)
                            continue;
                        auto const e = make_edge(v, other);
                        if (!aMesh.hardEdges.contains(e) && t.edge_faces_of(e).size() == 2u && faceNormal[fi].dot(faceNormal[fj]) >= cosine)
                            parent[find(i)] = find(j);
                    }
                }
            std::map<std::size_t, vec3> sums;
            for (std::size_t i = 0u; i < around.size(); ++i)
                sums[find(i)] += weighted(around[i], aMesh.corner_at(around[i], v));
            for (std::size_t i = 0u; i < around.size(); ++i)
            {
                auto const f = around[i];
                if (!selected_face(aFaces, f))
                    continue;
                auto const& sum = sums[find(i)];
                aMesh.faces[f].corners[aMesh.corner_at(f, v)].normal = sum.magnitude() > 0.0 ? sum.normalized() : faceNormal[f];
            }
        }
        aMesh.hasNormals = true;
    }

    // edges marked hard (or soft): normals aren't smoothed across hard edges (normals made again)
    inline void set_hard_edges(poly_mesh& aMesh, std::vector<edge_key> const& aEdges, bool aHard, scalar aSmoothAngle = std::numbers::pi)
    {
        for (auto const e : aEdges)
            if (aHard)
                aMesh.hardEdges.insert(e);
            else
                aMesh.hardEdges.erase(e);
        recompute_normals(aMesh, aSmoothAngle);
    }

    // the edges where faces meet at more than an angle marked hard (the others soft)
    inline void hard_edges_by_angle(poly_mesh& aMesh, scalar aAngle)
    {
        topology const t{ aMesh };
        aMesh.hardEdges.clear();
        auto const cosine = std::cos(aAngle);
        for (auto const& e : t.edges())
            if (e.second.faces.size() == 2u && aMesh.face_normal(e.second.faces[0]).dot(aMesh.face_normal(e.second.faces[1])) < cosine)
                aMesh.hardEdges.insert(e.first);
        recompute_normals(aMesh, std::numbers::pi);
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // texture coordinates

    enum class uv_projection
    {
        Planar,         ///< onto the plane across aAxis
        Box,            ///< each face onto the plane across its normal's main axis
        Cylindrical,    ///< around aAxis
        Spherical       ///< around aCenter
    };

    // texture coordinates by projection (in the mesh's own space): aScale metres to one texture repeat; aAxis 0, 1, 2 (x, y, z)
    inline void project_uvs(poly_mesh& aMesh, uv_projection aProjection, std::uint32_t aAxis, vec2 const& aScale, vec2 const& aOffset,
        std::vector<bool> const& aFaces = {}, std::uint32_t aSet = 0u)
    {
        auto const bounds = aMesh.bounds();
        auto const center = bounds.empty() ? vec3{} : bounds.center();
        auto const plane = [&](vec3 const& aPoint, std::uint32_t aAcross)
        {
            // (the other two axes, as seen looking along aAcross: v down, as glTF's are)
            switch (aAcross)
            {
            case 0u: return vec2{ aPoint.z, -aPoint.y };
            case 1u: return vec2{ aPoint.x, aPoint.z };
            default: return vec2{ aPoint.x, -aPoint.y };
            }
        };
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
        {
            if (!selected_face(aFaces, f))
                continue;
            auto const n = aMesh.face_normal(f);
            auto const across = std::abs(n.x) >= std::abs(n.y) && std::abs(n.x) >= std::abs(n.z) ? 0u : std::abs(n.y) >= std::abs(n.z) ? 1u : 2u;
            std::array<vec2, 3> uv;
            for (std::uint32_t c = 0u; c < 3u; ++c)
            {
                auto const p = aMesh.position(f, c);
                switch (aProjection)
                {
                case uv_projection::Planar:
                    uv[c] = plane(p, aAxis);
                    break;
                case uv_projection::Box:
                    uv[c] = plane(p, across);
                    break;
                case uv_projection::Cylindrical:
                    {
                        auto const local = p - center;
                        auto const height = aAxis == 0u ? local.x : aAxis == 1u ? local.y : local.z;
                        auto const a = aAxis == 0u ? std::atan2(local.z, local.y) : aAxis == 1u ? std::atan2(local.x, local.z) : std::atan2(local.y, local.x);
                        uv[c] = vec2{ a / (2.0 * std::numbers::pi), -height };
                    }
                    break;
                case uv_projection::Spherical:
                    {
                        auto const local = p - center;
                        auto const r = local.magnitude();
                        auto const a = std::atan2(local.x, local.z);
                        auto const b = r > 0.0 ? std::acos(std::clamp(local.y / r, -1.0, 1.0)) : 0.0;
                        uv[c] = vec2{ a / (2.0 * std::numbers::pi), b / std::numbers::pi };
                    }
                    break;
                }
            }
            // (around a seam: a face spanning the wrap moved to one side of it)
            if (aProjection == uv_projection::Cylindrical || aProjection == uv_projection::Spherical)
                for (std::uint32_t c = 1u; c < 3u; ++c)
                    while (uv[c].x - uv[0].x > 0.5) uv[c].x -= 1.0;
            if (aProjection == uv_projection::Cylindrical || aProjection == uv_projection::Spherical)
                for (std::uint32_t c = 1u; c < 3u; ++c)
                    while (uv[0].x - uv[c].x > 0.5) uv[c].x += 1.0;
            for (std::uint32_t c = 0u; c < 3u; ++c)
            {
                auto const scaled = aProjection == uv_projection::Spherical || aProjection == uv_projection::Cylindrical ?
                    vec2{ uv[c].x * aScale.x, uv[c].y / std::max(aScale.y, 1e-9) } :
                    vec2{ uv[c].x / std::max(aScale.x, 1e-9), uv[c].y / std::max(aScale.y, 1e-9) };
                (aSet == 0u ? aMesh.faces[f].corners[c].uv : aMesh.faces[f].corners[c].uv1) = scaled + aOffset;
            }
        }
        (aSet == 0u ? aMesh.hasUv : aMesh.hasUv1) = true;
    }

    // texture coordinates moved, turned (radians, about aPivot) and scaled
    inline void transform_uvs(poly_mesh& aMesh, vec2 const& aOffset, scalar aRotation, vec2 const& aScale, vec2 const& aPivot,
        std::vector<bool> const& aFaces = {}, std::uint32_t aSet = 0u)
    {
        auto const s = std::sin(aRotation), c = std::cos(aRotation);
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            if (selected_face(aFaces, f))
                for (auto& corner : aMesh.faces[f].corners)
                {
                    auto& uv = aSet == 0u ? corner.uv : corner.uv1;
                    auto const p = uv - aPivot;
                    uv = vec2{ (p.x * c - p.y * s) * aScale.x, (p.x * s + p.y * c) * aScale.y } + aPivot + aOffset;
                }
    }

    // Unwraps faces into charts packed into the unit square: a chart grows from a face over edges that aren't seams (hard edges
    // and, if aGroupSeams, the edges between face groups) while its faces face within aAngle of its first; each chart is projected
    // onto the plane across its average normal, then the charts (their sizes kept relative to each other) are packed in rows with
    // aPadding between them. Returns the number of charts.
    inline std::size_t unwrap_uvs(poly_mesh& aMesh, scalar aAngle = to_rad(66.0), bool aGroupSeams = true, scalar aPadding = 0.01,
        std::vector<bool> const& aFaces = {}, std::uint32_t aSet = 0u)
    {
        topology const t{ aMesh };
        std::vector<std::int64_t> chartOf(aMesh.faces.size(), -1);
        std::vector<std::vector<face_index>> charts;
        auto const cosine = std::cos(aAngle);
        for (face_index seed = 0u; seed < aMesh.faces.size(); ++seed)
        {
            if (chartOf[seed] >= 0 || !selected_face(aFaces, seed) || aMesh.face_area(seed) <= 0.0)
                continue;
            auto const chart = static_cast<std::int64_t>(charts.size());
            charts.emplace_back();
            auto const normal = aMesh.face_normal(seed);
            std::vector<face_index> stack{ seed };
            chartOf[seed] = chart;
            while (!stack.empty())
            {
                auto const f = stack.back();
                stack.pop_back();
                charts.back().push_back(f);
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const e = make_edge(aMesh.vertex_of(f, c), aMesh.vertex_of(f, (c + 1u) % 3u));
                    if (aMesh.hardEdges.contains(e))
                        continue;
                    auto const other = t.across(f, e);
                    if (!other || chartOf[*other] >= 0 || !selected_face(aFaces, *other) || aMesh.face_area(*other) <= 0.0)
                        continue;
                    if (aGroupSeams && aMesh.faces[*other].group != aMesh.faces[f].group)
                        continue;
                    if (aMesh.face_normal(*other).dot(normal) < cosine)
                        continue;
                    chartOf[*other] = chart;
                    stack.push_back(*other);
                }
            }
        }
        // (each chart flattened: its faces' corners in the plane across its area-weighted normal)
        struct flat_chart
        {
            std::vector<face_index> faces;
            std::vector<std::array<vec2, 3>> uvs;
            vec2 min, max;
        };
        std::vector<flat_chart> flats;
        for (auto const& chart : charts)
        {
            vec3 normal{};
            for (auto const f : chart)
                normal += aMesh.face_cross(f);
            normal = normal.magnitude() > 0.0 ? normal.normalized() : vec3{ 0.0, 1.0, 0.0 };
            auto const helper = std::abs(normal.y) < 0.9 ? vec3{ 0.0, 1.0, 0.0 } : vec3{ 1.0, 0.0, 0.0 };
            auto const u = helper.cross(normal).normalized();
            auto const v = normal.cross(u);
            flat_chart flat{ chart };
            flat.min = vec2{ std::numeric_limits<scalar>::max(), std::numeric_limits<scalar>::max() };
            flat.max = vec2{ std::numeric_limits<scalar>::lowest(), std::numeric_limits<scalar>::lowest() };
            for (auto const f : chart)
            {
                std::array<vec2, 3> uv;
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    auto const& p = aMesh.position(f, c);
                    uv[c] = vec2{ p.dot(u), -p.dot(v) };
                    flat.min = flat.min.min(uv[c]);
                    flat.max = flat.max.max(uv[c]);
                }
                flat.uvs.push_back(uv);
            }
            flats.push_back(std::move(flat));
        }
        // (packed in rows, tallest first, into a square about as wide as the charts' total area needs)
        std::vector<std::size_t> order(flats.size());
        std::iota(order.begin(), order.end(), 0u);
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return (flats[a].max.y - flats[a].min.y) > (flats[b].max.y - flats[b].min.y); });
        scalar area = 0.0, widest = 0.0;
        for (auto const& flat : flats)
        {
            area += (flat.max.x - flat.min.x) * (flat.max.y - flat.min.y);
            widest = std::max(widest, flat.max.x - flat.min.x);
        }
        auto const width = std::max(widest, std::sqrt(area) * 1.1);
        auto const padding = aPadding * width;
        std::vector<vec2> origin(flats.size());
        scalar x = 0.0, y = 0.0, rowHeight = 0.0, extentX = 0.0;
        for (auto const i : order)
        {
            auto const size = flats[i].max - flats[i].min;
            if (x > 0.0 && x + size.x > width)
            {
                x = 0.0;
                y += rowHeight + padding;
                rowHeight = 0.0;
            }
            origin[i] = vec2{ x, y };
            x += size.x + padding;
            rowHeight = std::max(rowHeight, size.y);
            extentX = std::max(extentX, x);
        }
        auto const extent = std::max({ extentX, y + rowHeight, 1e-9 });
        for (std::size_t i = 0u; i < flats.size(); ++i)
            for (std::size_t k = 0u; k < flats[i].faces.size(); ++k)
                for (std::uint32_t c = 0u; c < 3u; ++c)
                    (aSet == 0u ? aMesh.faces[flats[i].faces[k]].corners[c].uv : aMesh.faces[flats[i].faces[k]].corners[c].uv1) =
                        (flats[i].uvs[k][c] - flats[i].min + origin[i]) / extent;
        (aSet == 0u ? aMesh.hasUv : aMesh.hasUv1) = true;
        return flats.size();
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // tangents

    // Each corner's tangent (xyz) and handedness (w) from its face's texture coordinates (set 0), summed over the corners of a
    // vertex that have the same normal and texture coordinates, made perpendicular to the normal (Gram-Schmidt)
    inline void recompute_tangents(poly_mesh& aMesh)
    {
        if (!aMesh.hasNormals)
            recompute_normals(aMesh);
        struct sum { vec3 tangent; vec3 bitangent; };
        auto const q = [](scalar aValue) { return static_cast<std::int64_t>(std::llround(aValue * 1e5)); };
        typedef std::tuple<vertex_index, std::int64_t, std::int64_t, std::int64_t, std::int64_t, std::int64_t> key_type;
        auto const key = [&](corner const& c) { return key_type{ c.vertex, q(c.normal.x), q(c.normal.y), q(c.normal.z), q(c.uv.x), q(c.uv.y) }; };
        std::map<key_type, sum> sums;
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
        {
            auto const& face = aMesh.faces[f];
            auto const e1 = aMesh.position(f, 1u) - aMesh.position(f, 0u);
            auto const e2 = aMesh.position(f, 2u) - aMesh.position(f, 0u);
            auto const d1 = face.corners[1].uv - face.corners[0].uv;
            auto const d2 = face.corners[2].uv - face.corners[0].uv;
            auto const r = d1.x * d2.y - d2.x * d1.y;
            if (std::abs(r) < 1e-20)
                continue;
            auto const tangent = (e1 * d2.y - e2 * d1.y) / r;
            auto const bitangent = (e2 * d1.x - e1 * d2.x) / r;
            for (auto const& c : face.corners)
            {
                auto& s = sums[key(c)];
                s.tangent += tangent;
                s.bitangent += bitangent;
            }
        }
        for (auto& face : aMesh.faces)
            for (auto& c : face.corners)
            {
                auto const existing = sums.find(key(c));
                auto const n = c.normal.magnitude() > 0.0 ? c.normal.normalized() : vec3{ 0.0, 1.0, 0.0 };
                vec3 tangent = existing != sums.end() ? existing->second.tangent : vec3{};
                tangent = tangent - n * n.dot(tangent);
                if (tangent.magnitude() < 1e-12)
                {
                    auto const helper = std::abs(n.x) < 0.9 ? vec3{ 1.0, 0.0, 0.0 } : vec3{ 0.0, 1.0, 0.0 };
                    tangent = helper - n * n.dot(helper);
                }
                tangent = tangent.normalized();
                auto const w = existing != sums.end() && n.cross(tangent).dot(existing->second.bitangent) < 0.0 ? -1.0 : 1.0;
                c.tangent = vec4{ tangent.x, tangent.y, tangent.z, w };
            }
        aMesh.hasTangents = true;
    }
}
