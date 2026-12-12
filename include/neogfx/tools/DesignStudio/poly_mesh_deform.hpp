// poly_mesh_deform.hpp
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

#include <functional>
#include <random>

#include <neogfx/tools/DesignStudio/poly_mesh_edit.hpp>

// The mesh editor's deformations: smoothing, a lattice, bending, twisting and tapering, displacement and sculpting brushes. Each
// moves vertices only (those given, or all) and makes the normals again.
namespace neogfx::DesignStudio::mesh_editing
{
    inline std::vector<vertex_index> chosen_vertices(poly_mesh const& aMesh, std::set<vertex_index> const& aVertices)
    {
        if (!aVertices.empty())
            return { aVertices.begin(), aVertices.end() };
        std::vector<vertex_index> all(aMesh.vertices.size());
        std::iota(all.begin(), all.end(), 0u);
        return all;
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // smooth

    // Laplacian smoothing: each vertex moved aStrength (0..1) of the way to its neighbours' centre, aIterations times; with
    // aPreserveVolume, each step followed by one the other way (Taubin's lambda/mu) so the mesh doesn't shrink; boundary and hard
    // edge vertices kept unless aBoundary.
    inline void smooth(poly_mesh& aMesh, std::set<vertex_index> const& aVertices, scalar aStrength = 0.5, std::uint32_t aIterations = 5u,
        bool aPreserveVolume = true, bool aBoundary = false)
    {
        topology const t{ aMesh };
        auto const chosen = chosen_vertices(aMesh, aVertices);
        std::vector<std::vector<vertex_index>> neighbours(aMesh.vertices.size());
        std::vector<bool> fixed(aMesh.vertices.size(), false);
        for (auto const v : chosen)
        {
            neighbours[v] = t.neighbours(v);
            if (!aBoundary)
                for (auto const n : neighbours[v])
                {
                    auto const e = make_edge(v, n);
                    if (t.is_boundary(e))
                        fixed[v] = true;
                }
        }
        auto const step = [&](scalar aFactor)
        {
            std::vector<vec3> moved(aMesh.vertices.size());
            for (auto const v : chosen)
            {
                if (fixed[v] || neighbours[v].empty())
                    continue;
                vec3 center{};
                for (auto const n : neighbours[v])
                    center += aMesh.position(n);
                center = center / static_cast<scalar>(neighbours[v].size());
                moved[v] = aMesh.position(v) + (center - aMesh.position(v)) * aFactor;
            }
            for (auto const v : chosen)
                if (!fixed[v] && !neighbours[v].empty())
                    aMesh.position(v) = moved[v];
        };
        auto const lambda = std::clamp(aStrength, 0.0, 1.0);
        auto const mu = -lambda / (1.0 - 0.1 * lambda);
        for (std::uint32_t i = 0u; i < aIterations; ++i)
        {
            step(lambda);
            if (aPreserveVolume)
                step(mu);
        }
        refresh_normals(aMesh, std::set<vertex_index>{ chosen.begin(), chosen.end() }, to_rad(60.0));
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // lattice

    // A lattice around vertices (their bounds, a little bigger): aResolution control points along each axis; moving them (points())
    // and applying the lattice moves the vertices with them (a Bezier volume: Sederberg and Parry's free-form deformation).
    class lattice
    {
    public:
        lattice() = default;
        lattice(poly_mesh const& aMesh, std::set<vertex_index> const& aVertices, std::array<std::uint32_t, 3> const& aResolution = { 3u, 3u, 3u })
        {
            iResolution = { std::max(aResolution[0], 2u), std::max(aResolution[1], 2u), std::max(aResolution[2], 2u) };
            iVertices = chosen_vertices(aMesh, aVertices);
            aabb3 bounds;
            for (auto const v : iVertices)
                bounds.add(aMesh.position(v));
            if (bounds.empty())
                bounds.add(vec3{});
            auto const margin = std::max(bounds.extents().magnitude() * 0.01, 1e-4);
            iOrigin = bounds.min - vec3{ margin, margin, margin };
            iSize = bounds.extents() + vec3{ margin, margin, margin } * 2.0;
            for (std::uint32_t k = 0u; k < iResolution[2]; ++k)
                for (std::uint32_t j = 0u; j < iResolution[1]; ++j)
                    for (std::uint32_t i = 0u; i < iResolution[0]; ++i)
                        iPoints.push_back(iOrigin + vec3{ iSize.x * i / (iResolution[0] - 1u), iSize.y * j / (iResolution[1] - 1u), iSize.z * k / (iResolution[2] - 1u) });
            iRest = iPoints;
            for (auto const v : iVertices)
            {
                auto const local = aMesh.position(v) - iOrigin;
                iParameters.push_back(vec3{ local.x / iSize.x, local.y / iSize.y, local.z / iSize.z });
            }
        }
    public:
        std::array<std::uint32_t, 3> const& resolution() const { return iResolution; }
        std::vector<vec3> const& points() const { return iPoints; }
        std::vector<vec3>& points() { return iPoints; }
        std::size_t point_index(std::uint32_t i, std::uint32_t j, std::uint32_t k) const { return (k * iResolution[1] + j) * iResolution[0] + i; }
        // the vertices put where the lattice (as its points are now) takes them
        void apply(poly_mesh& aMesh) const
        {
            auto const bernstein = [](std::uint32_t n, std::uint32_t i, scalar t)
            {
                scalar binomial = 1.0;
                for (std::uint32_t k = 1u; k <= i; ++k)
                    binomial = binomial * (n - k + 1u) / k;
                return binomial * std::pow(t, static_cast<scalar>(i)) * std::pow(1.0 - t, static_cast<scalar>(n - i));
            };
            for (std::size_t index = 0u; index < iVertices.size(); ++index)
            {
                auto const& s = iParameters[index];
                vec3 p{};
                for (std::uint32_t k = 0u; k < iResolution[2]; ++k)
                {
                    auto const bk = bernstein(iResolution[2] - 1u, k, std::clamp(s.z, 0.0, 1.0));
                    for (std::uint32_t j = 0u; j < iResolution[1]; ++j)
                    {
                        auto const bj = bernstein(iResolution[1] - 1u, j, std::clamp(s.y, 0.0, 1.0));
                        for (std::uint32_t i = 0u; i < iResolution[0]; ++i)
                        {
                            auto const bi = bernstein(iResolution[0] - 1u, i, std::clamp(s.x, 0.0, 1.0));
                            p += iPoints[point_index(i, j, k)] * (bi * bj * bk);
                        }
                    }
                }
                aMesh.position(iVertices[index]) = p;
            }
            refresh_normals(aMesh, std::set<vertex_index>{ iVertices.begin(), iVertices.end() }, to_rad(60.0));
        }
        void reset() { iPoints = iRest; }
    private:
        std::array<std::uint32_t, 3> iResolution = { 2u, 2u, 2u };
        std::vector<vertex_index> iVertices;
        std::vector<vec3> iParameters;
        std::vector<vec3> iPoints;
        std::vector<vec3> iRest;
        vec3 iOrigin;
        vec3 iSize;
    };

    // ------------------------------------------------------------------------------------------------------------------------
    // warp: bend, twist, taper

    enum class warp_kind
    {
        Bend,   ///< aAmount radians over the vertices' length along aAxis, bending towards aDirection axis
        Twist,  ///< aAmount radians about aAxis over the vertices' length along it
        Taper   ///< scaled across aAxis from 1 at its start to 1 + aAmount at its end
    };

    inline void warp(poly_mesh& aMesh, std::set<vertex_index> const& aVertices, warp_kind aKind, std::uint32_t aAxis, scalar aAmount,
        std::uint32_t aDirection = 0u)
    {
        auto const chosen = chosen_vertices(aMesh, aVertices);
        aabb3 bounds;
        for (auto const v : chosen)
            bounds.add(aMesh.position(v));
        if (bounds.empty())
            return;
        auto const lo = bounds.min[aAxis];
        auto const length = std::max(bounds.max[aAxis] - lo, 1e-12);
        auto const center = bounds.center();
        if (aDirection == aAxis)
            aDirection = (aAxis + 1u) % 3u;
        for (auto const v : chosen)
        {
            auto p = aMesh.position(v) - center;
            auto const t = (aMesh.position(v)[aAxis] - lo) / length;
            switch (aKind)
            {
            case warp_kind::Twist:
                {
                    auto const a = aAmount * t;
                    auto const u = (aAxis + 1u) % 3u, w = (aAxis + 2u) % 3u;
                    auto const pu = p[u], pw = p[w];
                    p[u] = pu * std::cos(a) - pw * std::sin(a);
                    p[w] = pu * std::sin(a) + pw * std::cos(a);
                }
                break;
            case warp_kind::Taper:
                {
                    auto const s = 1.0 + aAmount * t;
                    for (std::uint32_t k = 0u; k < 3u; ++k)
                        if (k != aAxis)
                            p[k] *= s;
                }
                break;
            case warp_kind::Bend:
                if (std::abs(aAmount) > 1e-9)
                {
                    // (the axis bent into an arc of aAmount radians, its length kept, curving towards +aDirection)
                    auto const radius = length / aAmount;
                    auto const along = p[aAxis] + center[aAxis] - lo;
                    auto const theta = along / radius;
                    auto const offset = p[aDirection];
                    auto const r = radius - offset;
                    p[aAxis] = r * std::sin(theta) - (center[aAxis] - lo);
                    p[aDirection] = radius - r * std::cos(theta);
                }
                break;
            }
            aMesh.position(v) = p + center;
        }
        refresh_normals(aMesh, std::set<vertex_index>{ chosen.begin(), chosen.end() }, to_rad(60.0));
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // displace

    // (smooth value noise in 3D, about -1..1, with octaves)
    inline scalar value_noise(vec3 const& aPoint, std::uint32_t aSeed, std::uint32_t aOctaves = 4u)
    {
        auto const hash = [aSeed](std::int64_t x, std::int64_t y, std::int64_t z)
        {
            std::uint64_t h = static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ull ^ static_cast<std::uint64_t>(y) * 0xC2B2AE3D27D4EB4Full ^
                static_cast<std::uint64_t>(z) * 0x165667B19E3779F9ull ^ (static_cast<std::uint64_t>(aSeed) << 17u);
            h ^= h >> 33u; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 33u; h *= 0xC4CEB9FE1A85EC53ull; h ^= h >> 33u;
            return static_cast<scalar>(h & 0xFFFFFFull) / static_cast<scalar>(0xFFFFFFull) * 2.0 - 1.0;
        };
        auto const fade = [](scalar t) { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); };
        scalar total = 0.0, amplitude = 1.0, frequency = 1.0, norm = 0.0;
        for (std::uint32_t o = 0u; o < aOctaves; ++o)
        {
            auto const p = aPoint * frequency;
            auto const x0 = static_cast<std::int64_t>(std::floor(p.x)), y0 = static_cast<std::int64_t>(std::floor(p.y)), z0 = static_cast<std::int64_t>(std::floor(p.z));
            auto const fx = fade(p.x - x0), fy = fade(p.y - y0), fz = fade(p.z - z0);
            auto const lerp = [](scalar a, scalar b, scalar t) { return a + (b - a) * t; };
            auto const v = lerp(
                lerp(lerp(hash(x0, y0, z0), hash(x0 + 1, y0, z0), fx), lerp(hash(x0, y0 + 1, z0), hash(x0 + 1, y0 + 1, z0), fx), fy),
                lerp(lerp(hash(x0, y0, z0 + 1), hash(x0 + 1, y0, z0 + 1), fx), lerp(hash(x0, y0 + 1, z0 + 1), hash(x0 + 1, y0 + 1, z0 + 1), fx), fy), fz);
            total += v * amplitude;
            norm += amplitude;
            amplitude *= 0.5;
            frequency *= 2.0;
        }
        return norm > 0.0 ? total / norm : 0.0;
    }

    // each vertex moved along its normal by aAmount times noise at aFrequency (or, with aHeight, by aAmount times the height
    // aHeight gives for its texture coordinates (0..1))
    inline void displace(poly_mesh& aMesh, std::set<vertex_index> const& aVertices, scalar aAmount, scalar aFrequency = 1.0, std::uint32_t aSeed = 1u,
        std::function<scalar(vec2 const&)> const& aHeight = {})
    {
        auto const chosen = chosen_vertices(aMesh, aVertices);
        topology const t{ aMesh };
        std::vector<vec3> normal(aMesh.vertices.size());
        std::vector<vec2> uv(aMesh.vertices.size());
        for (face_index f = 0u; f < aMesh.faces.size(); ++f)
            for (auto const& c : aMesh.faces[f].corners)
            {
                normal[c.vertex] += aMesh.face_cross(f);
                uv[c.vertex] = c.uv;
            }
        std::vector<vec3> moved;
        for (auto const v : chosen)
        {
            auto const n = normal[v].magnitude() > 0.0 ? normal[v].normalized() : vec3{};
            auto const h = aHeight ? aHeight(uv[v]) : value_noise(aMesh.position(v) * aFrequency, aSeed);
            moved.push_back(aMesh.position(v) + n * (h * aAmount));
        }
        for (std::size_t i = 0u; i < chosen.size(); ++i)
            aMesh.position(chosen[i]) = moved[i];
        refresh_normals(aMesh, std::set<vertex_index>{ chosen.begin(), chosen.end() }, to_rad(60.0));
    }

    // ------------------------------------------------------------------------------------------------------------------------
    // sculpting

    enum class sculpt_brush
    {
        Draw,       ///< raised along the surface's normal (lowered with a negative strength)
        Inflate,    ///< each vertex along its own normal
        Smooth,     ///< towards its neighbours' centre
        Flatten,    ///< towards the plane of the brushed area
        Pinch,      ///< towards the brush's centre (across the surface)
        Grab        ///< moved with the brush (by aDelta)
    };

    struct sculpt_stroke
    {
        sculpt_brush brush = sculpt_brush::Draw;
        scalar radius = 0.5;
        scalar strength = 0.1;      ///< metres (Draw, Inflate), or a fraction (Smooth, Flatten, Pinch)
        bool symmetry = false;      ///< also applied mirrored across x = 0
    };

    // One dab of a sculpting brush at a point on the surface (aNormal its normal there): the vertices within the radius moved
    // as the brush moves them, more nearer the centre (a smooth falloff). Returns the vertices moved.
    inline std::set<vertex_index> sculpt(poly_mesh& aMesh, topology const& aTopology, sculpt_stroke const& aStroke, vec3 const& aCenter,
        vec3 const& aNormal, vec3 const& aDelta = {})
    {
        std::set<vertex_index> moved;
        auto const dab = [&](vec3 const& aAt, vec3 const& aUp, vec3 const& aMove)
        {
            std::vector<std::pair<vertex_index, scalar>> within;
            vec3 planePoint{}, planeNormal{};
            scalar total = 0.0;
            for (vertex_index v = 0u; v < aMesh.vertices.size(); ++v)
            {
                auto const d = (aMesh.position(v) - aAt).magnitude();
                if (d >= aStroke.radius || aTopology.vertex_faces(v).empty())
                    continue;
                auto const x = d / aStroke.radius;
                auto const falloff = (1.0 - x * x) * (1.0 - x * x);
                within.emplace_back(v, falloff);
                planePoint += aMesh.position(v) * falloff;
                total += falloff;
                for (auto const f : aTopology.vertex_faces(v))
                    planeNormal += aMesh.face_cross(f) * falloff;
            }
            if (within.empty())
                return;
            planePoint = planePoint / total;
            planeNormal = planeNormal.magnitude() > 0.0 ? planeNormal.normalized() : aUp;
            std::vector<vec3> next;
            for (auto const& [v, falloff] : within)
            {
                auto const& p = aMesh.position(v);
                vec3 q = p;
                switch (aStroke.brush)
                {
                case sculpt_brush::Draw:
                    q = p + aUp * (aStroke.strength * falloff);
                    break;
                case sculpt_brush::Inflate:
                    {
                        vec3 n{};
                        for (auto const f : aTopology.vertex_faces(v))
                            n += aMesh.face_cross(f);
                        if (n.magnitude() > 0.0)
                            q = p + n.normalized() * (aStroke.strength * falloff);
                    }
                    break;
                case sculpt_brush::Smooth:
                    {
                        auto const neighbours = aTopology.neighbours(v);
                        if (!neighbours.empty())
                        {
                            vec3 center{};
                            for (auto const n : neighbours)
                                center += aMesh.position(n);
                            center = center / static_cast<scalar>(neighbours.size());
                            q = p + (center - p) * std::clamp(aStroke.strength * falloff, 0.0, 1.0);
                        }
                    }
                    break;
                case sculpt_brush::Flatten:
                    q = p - planeNormal * ((p - planePoint).dot(planeNormal) * std::clamp(aStroke.strength * falloff, 0.0, 1.0));
                    break;
                case sculpt_brush::Pinch:
                    {
                        auto to = aAt - p;
                        to = to - planeNormal * to.dot(planeNormal);
                        q = p + to * std::clamp(aStroke.strength * falloff, 0.0, 1.0);
                    }
                    break;
                case sculpt_brush::Grab:
                    q = p + aMove * falloff;
                    break;
                }
                next.push_back(q);
            }
            for (std::size_t i = 0u; i < within.size(); ++i)
            {
                aMesh.position(within[i].first) = next[i];
                moved.insert(within[i].first);
            }
        };
        dab(aCenter, aNormal, aDelta);
        if (aStroke.symmetry && std::abs(aCenter.x) > 1e-9)
            dab(vec3{ -aCenter.x, aCenter.y, aCenter.z }, vec3{ -aNormal.x, aNormal.y, aNormal.z }, vec3{ -aDelta.x, aDelta.y, aDelta.z });
        return moved;
    }
}
