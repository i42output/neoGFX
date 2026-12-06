/*
neogfx C++ App/Game Engine - Examples - Games - Common - Scenes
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

// A level's sky: its root's "sky" game component,
//
//   "sky": { "hdr": "<a Radiance .hdr panorama, relative to the level's file>", "blur": <0 (sharp) to 1>, "intensity": <1> }
//
// an equirectangular HDR panorama that is drawn behind the scene and lights it (the physically based shader's environment:
// image based lighting). The level's directional light (its sun) should shine from where the panorama's sun is.

#include <cstddef>
#include <future>
#include <optional>
#include <string>
#include <vector>

#include <neogfx/core/geometrical.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>

#include <game_scene/level.hpp>

namespace neogames::scene
{
    struct sky_image
    {
        neogfx::size_u32 extents;
        std::vector<float> pixels;  // linear RGBA, row 0 at the top
    };

    struct sky
    {
        std::string file;           // (absolute)
        scalar blur = 0.0;
        scalar intensity = 1.0;
    };

    // a Radiance RGBE (.hdr) panorama ("-Y height +X width", flat or run length encoded scanlines) as linear RGBA floats
    std::optional<sky_image> load_radiance_hdr(void const* aData, std::size_t aSize);
    std::optional<sky_image> load_radiance_hdr(std::string const& aFile);

    // the level's sky (its root's sky component), if it has one
    std::optional<sky> sky_of(level const& aLevel);

    // A level's sky for a canvas: read (from its file, on another thread, so as not to keep the GUI waiting) and then, by
    // apply_when_ready (called on the GUI thread, e.g. as each frame is drawn), made the physically based shader's environment
    // and the canvas's background. N.B. the shader prefilters the environment as it is applied (about a second for a large
    // panorama).
    class sky_loader
    {
    public:
        explicit sky_loader(level const& aLevel);
    public:
        bool has_sky() const;
        // true once it has been applied (or there is no sky, or it couldn't be read)
        bool apply_when_ready(neogfx::scene_graph_canvas& aCanvas);
    private:
        std::optional<sky> iSky;
        std::future<std::optional<sky_image>> iImage;
        bool iDone = false;
    };
}
