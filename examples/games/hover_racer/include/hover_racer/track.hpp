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

#pragma once

#include <hover_racer/hover_racer.hpp>

#include <string>
#include <vector>

namespace hover_racer
{
    // A closed circuit: a centripetal Catmull-Rom spline through control points, resampled at equal arc length.
    // World space is right-handed, +y up (as scene_graph_3d). Distance along the centreline is s (wrapping at
    // length()); lateral offset x is along the (banked) right vector, positive to the right of the direction of travel.
    class track
    {
    public:
        struct frame
        {
            vec3 position;  // centreline
            vec3 tangent;   // direction of travel (unit)
            vec3 right;     // banked right (unit)
            vec3 up;        // banked up (unit; the deck normal)
            scalar curvature = 0.0; // signed horizontal curvature (1/m), positive when turning right
            scalar bank = 0.0;      // radians, positive when the right (inside of a right hand turn) edge is lower
        };
        struct boost_pad
        {
            scalar s;
            scalar x;
            scalar length;
            scalar halfWidth;
        };
        // water (docks, a river) on the ground beside and under the circuit: an axis aligned rectangle (x, z)
        struct water_area
        {
            scalar minX;
            scalar minZ;
            scalar maxX;
            scalar maxZ;
        };
        // the circuits
        enum class layout
        {
            NeonEight,  // a figure of eight, crossing itself on a bridge
            Docklands,  // flat and technical: hairpins and a chicane
            Skyline,    // fast and hilly, looping over itself
            COUNT
        };
    public:
        static constexpr scalar SampleSpacing = 2.0;
    public:
        explicit track(layout aLayout = layout::NeonEight);
    public:
        layout which() const;
        std::string const& name() const;
        std::string const& description() const;
        scalar length() const;
        scalar half_width() const;
        // the (interpolated) frame at distance aS along the centreline
        frame at(scalar aS) const;
        // a point on (or above) the deck
        vec3 point(scalar aS, scalar aX, scalar aHeight = 0.0) const;
        // wraps aS into [0, length())
        scalar wrap(scalar aS) const;
        // the signed shortest distance from aFrom to aTo along the circuit
        scalar delta(scalar aFrom, scalar aTo) const;
        std::vector<frame> const& samples() const;
        // curvature smoothed over a few tens of metres (for the AI's racing line and speed profile)
        scalar smoothed_curvature(scalar aS) const;
        // linear interpolation of a per sample value at aS
        scalar sample_lerp(std::vector<scalar> const& aValues, scalar aS) const;
        std::vector<boost_pad> const& boost_pads() const;
        std::vector<water_area> const& water() const;
        // height of the ground plane (the world below the circuit)
        scalar ground_level() const;
    private:
        void build(std::vector<vec3> const& aControlPoints, vec3 const& aStart, std::vector<std::pair<scalar, scalar>> const& aBoostPads);
    private:
        layout iLayout;
        scalar iLength = 0.0;
        scalar iHalfWidth = 11.0;
        std::vector<frame> iSamples;
        std::vector<scalar> iSmoothedCurvature;
        std::vector<boost_pad> iBoostPads;
    };
}
