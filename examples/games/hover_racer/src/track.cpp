/*
neogfx C++ App/Game Engine - Examples - Games - Hover Racer
Copyright(C) 2026 Leigh Johnston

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

#include <hover_racer/track.hpp>

#include <algorithm>
#include <cmath>

namespace hover_racer
{
    namespace
    {
        struct circuit
        {
            std::string name;
            std::string description;
            // (x, y, z): +y up, -z "north"
            std::vector<vec3> controlPoints;
            // the start line is at the spline point nearest this
            vec3 start;
            // boost pads (on straights): where (as a fraction of the lap) and lateral offset
            std::vector<std::pair<scalar, scalar>> boostPads;
            std::vector<track::water_area> water;
        };

        // "Neon Eight": a figure of eight; the first crossing (the bridge) is 16m above the second (the underpass)
        std::vector<vec3> const sNeonEight =
        {
            vec3{  300.0,  0.0,  230.0 },
            vec3{  150.0,  0.0,  150.0 },  // start/finish straight (through the underpass)
            vec3{    0.0,  0.0,    0.0 },  // underpass
            vec3{ -150.0,  0.0, -150.0 },
            vec3{ -300.0,  3.0, -245.0 },
            vec3{ -470.0,  8.0, -215.0 },
            vec3{ -575.0, 12.0,  -70.0 },  // climbing left hand sweeper
            vec3{ -560.0, 16.0,   95.0 },
            vec3{ -430.0, 19.0,  215.0 },
            vec3{ -270.0, 19.0,  205.0 },
            vec3{ -150.0, 17.0,  150.0 },
            vec3{    0.0, 16.0,    0.0 },  // bridge
            vec3{  150.0, 13.0, -150.0 },
            vec3{  290.0,  9.0, -235.0 },
            vec3{  440.0,  5.0, -215.0 },
            vec3{  550.0,  2.0,  -95.0 },  // right hand hairpin
            vec3{  575.0,  0.0,   55.0 },
            vec3{  510.0,  0.0,  190.0 },
            vec3{  425.0,  0.0,  190.0 },  // chicane
            vec3{  365.0,  0.0,  250.0 }
        };

        // "Docklands": flat and technical (clockwise), round the docks: esses, and a hairpin at the end of a spur into the infield
        std::vector<vec3> const sDocklands =
        {
            vec3{  380.0,  0.0,  250.0 },
            vec3{  150.0,  0.0,  262.0 },  // start/finish straight
            vec3{ -120.0,  0.0,  255.0 },
            vec3{ -290.0,  0.0,  225.0 },  // right hander
            vec3{ -345.0,  0.0,  140.0 },
            vec3{ -320.0,  1.0,   40.0 },  // esses
            vec3{ -370.0,  2.0,  -50.0 },
            vec3{ -340.0,  3.0, -150.0 },
            vec3{ -270.0,  4.0, -225.0 },
            vec3{ -140.0,  5.0, -255.0 },
            vec3{   10.0,  5.0, -215.0 },  // kink
            vec3{  130.0,  4.0, -255.0 },
            vec3{  280.0,  3.0, -245.0 },
            vec3{  360.0,  2.0, -175.0 },  // right hander
            vec3{  350.0,  1.0, -100.0 },
            vec3{  250.0,  0.0,  -75.0 },
            vec3{  130.0,  0.0,  -70.0 },  // spur into the infield
            vec3{   50.0,  0.0,  -40.0 },  // hairpin
            vec3{   60.0,  0.0,   20.0 },
            vec3{  150.0,  0.0,   40.0 },
            vec3{  300.0,  0.0,   55.0 },
            vec3{  420.0,  0.0,  120.0 },
            vec3{  440.0,  0.0,  200.0 }
        };

        // "Skyline": fast and high (anticlockwise): a long climbing sweep to 36m, an S-bend and a hairpin on the way back down
        std::vector<vec3> const sSkyline =
        {
            vec3{ -500.0,  2.0,  250.0 },
            vec3{ -200.0,  0.0,  282.0 },
            vec3{  100.0,  6.0,  272.0 },  // start/finish straight, climbing
            vec3{  350.0, 15.0,  230.0 },
            vec3{  560.0, 23.0,  120.0 },
            vec3{  625.0, 29.0,  -40.0 },  // left hand sweeper
            vec3{  560.0, 34.0, -200.0 },
            vec3{  380.0, 36.0, -290.0 },
            vec3{  170.0, 35.0, -285.0 },
            vec3{   60.0, 32.0, -160.0 },
            vec3{  -80.0, 29.0, -110.0 },  // S-bend
            vec3{ -230.0, 29.0, -200.0 },
            vec3{ -400.0, 26.0, -200.0 },
            vec3{ -580.0, 21.0, -110.0 },
            vec3{ -720.0, 16.0,  -10.0 },
            vec3{ -770.0, 14.0,   70.0 },  // hairpin
            vec3{ -720.0, 11.0,  140.0 },
            vec3{ -620.0,  6.0,  200.0 }
        };

        // Docklands' docks: two basins in the infield joined by a cut, and a canal from the southern one under the start/finish
        // straight to the river
        std::vector<track::water_area> const sDocklandsWater =
        {
            { -230.0, -175.0,  290.0, -115.0 },  // north basin
            { -250.0,   95.0,  300.0,  212.0 },  // south basin
            { -150.0, -115.0, -110.0,   95.0 },  // cut
            {  110.0,  212.0,  160.0,  330.0 },  // canal
            { -7000.0, 330.0, 7000.0, 1100.0 }   // river
        };

        std::vector<circuit> const sCircuits =
        {
            { "NEON EIGHT", "a figure of eight, crossing itself on a bridge", sNeonEight, vec3{ 165.0, 0.0, 160.0 }, { { 0.07, 0.0 }, { 0.24, -5.0 }, { 0.47, 5.0 }, { 0.585, 0.0 }, { 0.86, -4.0 } }, {} },
            { "DOCKLANDS", "flat and technical, round the docks: esses and a hairpin", sDocklands, vec3{ 200.0, 0.0, 260.0 }, { { 0.04, 0.0 }, { 0.12, -5.0 }, { 0.505, 4.0 }, { 0.77, 0.0 }, { 0.96, -4.0 } }, sDocklandsWater },
            { "SKYLINE", "fast and high: a long climb, an S-bend and a hairpin", sSkyline, vec3{ -330.0, 0.0, 268.0 }, { { 0.06, 0.0 }, { 0.2, -5.0 }, { 0.42, 5.0 }, { 0.73, 0.0 }, { 0.93, -4.0 } }, {} }
        };

        vec3 catmull_rom(vec3 const& p0, vec3 const& p1, vec3 const& p2, vec3 const& p3, scalar t)
        {
            // centripetal parameterisation
            auto knot = [](scalar ti, vec3 const& a, vec3 const& b) { return ti + std::sqrt(std::max((b - a).magnitude(), 1e-6)); };
            scalar const t0 = 0.0;
            scalar const t1 = knot(t0, p0, p1);
            scalar const t2 = knot(t1, p1, p2);
            scalar const t3 = knot(t2, p2, p3);
            scalar const u = t1 + (t2 - t1) * t;
            auto const a1 = p0 * ((t1 - u) / (t1 - t0)) + p1 * ((u - t0) / (t1 - t0));
            auto const a2 = p1 * ((t2 - u) / (t2 - t1)) + p2 * ((u - t1) / (t2 - t1));
            auto const a3 = p2 * ((t3 - u) / (t3 - t2)) + p3 * ((u - t2) / (t3 - t2));
            auto const b1 = a1 * ((t2 - u) / (t2 - t0)) + a2 * ((u - t0) / (t2 - t0));
            auto const b2 = a2 * ((t3 - u) / (t3 - t1)) + a3 * ((u - t1) / (t3 - t1));
            return b1 * ((t2 - u) / (t2 - t1)) + b2 * ((u - t1) / (t2 - t1));
        }

        std::vector<scalar> moving_average(std::vector<scalar> const& aValues, std::size_t aHalfWindow)
        {
            auto const n = aValues.size();
            std::vector<scalar> result(n, 0.0);
            for (std::size_t i = 0; i < n; ++i)
            {
                scalar sum = 0.0;
                for (std::size_t j = 0; j <= aHalfWindow * 2; ++j)
                    sum += aValues[(i + n + j - aHalfWindow) % n];
                result[i] = sum / static_cast<scalar>(aHalfWindow * 2 + 1);
            }
            return result;
        }
    }

    track::track(layout aLayout) :
        iLayout{ aLayout }
    {
        auto const& c = sCircuits[static_cast<std::size_t>(aLayout)];
        build(c.controlPoints, c.start, c.boostPads);
    }

    track::layout track::which() const
    {
        return iLayout;
    }

    std::string const& track::name() const
    {
        return sCircuits[static_cast<std::size_t>(iLayout)].name;
    }

    std::string const& track::description() const
    {
        return sCircuits[static_cast<std::size_t>(iLayout)].description;
    }

    scalar track::length() const
    {
        return iLength;
    }

    scalar track::half_width() const
    {
        return iHalfWidth;
    }

    scalar track::wrap(scalar aS) const
    {
        auto result = std::fmod(aS, iLength);
        if (result < 0.0)
            result += iLength;
        return result;
    }

    scalar track::delta(scalar aFrom, scalar aTo) const
    {
        auto d = wrap(aTo - aFrom);
        if (d > iLength / 2.0)
            d -= iLength;
        return d;
    }

    track::frame track::at(scalar aS) const
    {
        auto const s = wrap(aS) / SampleSpacing;
        auto const i0 = static_cast<std::size_t>(s) % iSamples.size();
        auto const i1 = (i0 + 1) % iSamples.size();
        auto const f = s - std::floor(s);
        auto const& a = iSamples[i0];
        auto const& b = iSamples[i1];
        frame result;
        result.position = a.position * (1.0 - f) + b.position * f;
        result.tangent = (a.tangent * (1.0 - f) + b.tangent * f).normalized();
        result.up = (a.up * (1.0 - f) + b.up * f).normalized();
        result.right = result.tangent.cross(result.up).normalized();
        result.up = result.right.cross(result.tangent).normalized();
        result.curvature = a.curvature * (1.0 - f) + b.curvature * f;
        result.bank = a.bank * (1.0 - f) + b.bank * f;
        return result;
    }

    vec3 track::point(scalar aS, scalar aX, scalar aHeight) const
    {
        auto const f = at(aS);
        return f.position + f.right * aX + f.up * aHeight;
    }

    std::vector<track::frame> const& track::samples() const
    {
        return iSamples;
    }

    scalar track::sample_lerp(std::vector<scalar> const& aValues, scalar aS) const
    {
        auto const s = wrap(aS) / SampleSpacing;
        auto const i0 = static_cast<std::size_t>(s) % aValues.size();
        auto const i1 = (i0 + 1) % aValues.size();
        auto const f = s - std::floor(s);
        return aValues[i0] * (1.0 - f) + aValues[i1] * f;
    }

    scalar track::smoothed_curvature(scalar aS) const
    {
        return sample_lerp(iSmoothedCurvature, aS);
    }

    std::vector<track::boost_pad> const& track::boost_pads() const
    {
        return iBoostPads;
    }

    std::vector<track::water_area> const& track::water() const
    {
        return sCircuits[static_cast<std::size_t>(iLayout)].water;
    }

    scalar track::ground_level() const
    {
        scalar lowest = iSamples.empty() ? 0.0 : iSamples[0].position.y;
        for (auto const& sample : iSamples)
            lowest = std::min(lowest, sample.position.y);
        return lowest - 3.0;
    }

    void track::build(std::vector<vec3> const& aControlPoints, vec3 const& aStart, std::vector<std::pair<scalar, scalar>> const& aBoostPads)
    {
        // densely sample the spline...
        std::size_t const n = aControlPoints.size();
        std::size_t const perSegment = 128;
        std::vector<vec3> dense;
        dense.reserve(n * perSegment + 1);
        for (std::size_t i = 0; i < n; ++i)
        {
            auto const& p0 = aControlPoints[(i + n - 1) % n];
            auto const& p1 = aControlPoints[i];
            auto const& p2 = aControlPoints[(i + 1) % n];
            auto const& p3 = aControlPoints[(i + 2) % n];
            for (std::size_t j = 0; j < perSegment; ++j)
                dense.push_back(catmull_rom(p0, p1, p2, p3, static_cast<scalar>(j) / static_cast<scalar>(perSegment)));
        }
        // start at the dense point nearest the start line...
        auto const startIter = std::min_element(dense.begin(), dense.end(),
            [&](vec3 const& a, vec3 const& b) { return (a - aStart).magnitude() < (b - aStart).magnitude(); });
        std::rotate(dense.begin(), startIter, dense.end());
        dense.push_back(dense.front());
        // ...and resample at equal arc length
        std::vector<scalar> cumulative(dense.size(), 0.0);
        for (std::size_t i = 1; i < dense.size(); ++i)
            cumulative[i] = cumulative[i - 1] + (dense[i] - dense[i - 1]).magnitude();
        auto const totalLength = cumulative.back();
        auto const sampleCount = static_cast<std::size_t>(std::round(totalLength / SampleSpacing));
        iLength = static_cast<scalar>(sampleCount) * SampleSpacing;
        std::vector<vec3> positions;
        positions.reserve(sampleCount);
        std::size_t j = 0;
        for (std::size_t i = 0; i < sampleCount; ++i)
        {
            // (the small stretch of totalLength to iLength is spread evenly)
            auto const target = static_cast<scalar>(i) * totalLength / static_cast<scalar>(sampleCount);
            while (j + 1 < cumulative.size() - 1 && cumulative[j + 1] < target)
                ++j;
            auto const segment = std::max(cumulative[j + 1] - cumulative[j], 1e-9);
            auto const f = std::clamp((target - cumulative[j]) / segment, 0.0, 1.0);
            positions.push_back(dense[j] * (1.0 - f) + dense[j + 1] * f);
        }

        // frames
        vec3 const worldUp{ 0.0, 1.0, 0.0 };
        iSamples.assign(sampleCount, frame{});
        for (std::size_t i = 0; i < sampleCount; ++i)
        {
            auto& sample = iSamples[i];
            sample.position = positions[i];
            sample.tangent = (positions[(i + 1) % sampleCount] - positions[(i + sampleCount - 1) % sampleCount]).normalized();
        }
        std::vector<scalar> curvature(sampleCount, 0.0);
        for (std::size_t i = 0; i < sampleCount; ++i)
        {
            auto horizontal = [&](std::size_t aIndex)
            {
                auto const& t = iSamples[aIndex % sampleCount].tangent;
                return vec3{ t.x, 0.0, t.z }.normalized();
            };
            auto const h0 = horizontal(i + sampleCount - 1);
            auto const h1 = horizontal(i + 1);
            auto const right = iSamples[i].tangent.cross(worldUp).normalized();
            curvature[i] = (h1 - h0).dot(right) / (2.0 * SampleSpacing);
        }
        auto const bankCurvature = moving_average(curvature, 15);
        iSmoothedCurvature = moving_average(curvature, 8);
        for (std::size_t i = 0; i < sampleCount; ++i)
        {
            auto& sample = iSamples[i];
            sample.curvature = curvature[i];
            sample.bank = std::clamp(bankCurvature[i] * 24.0, -0.38, 0.38);
            auto const flatRight = sample.tangent.cross(worldUp).normalized();
            auto const flatUp = flatRight.cross(sample.tangent).normalized();
            // banked: the inside of the turn is lower
            sample.up = (flatUp * std::cos(sample.bank) + flatRight * std::sin(sample.bank)).normalized();
            sample.right = sample.tangent.cross(sample.up).normalized();
        }

        // boost pads, on straights
        iBoostPads.clear();
        for (auto const& [fraction, x] : aBoostPads)
            iBoostPads.push_back(boost_pad{ std::round(fraction * iLength / SampleSpacing) * SampleSpacing, x, 10.0, 2.75 });
    }
}
