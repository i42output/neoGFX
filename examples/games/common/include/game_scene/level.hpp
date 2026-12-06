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

// A level: a glTF scene (as made in Design Studio, Blender or code) and what the example games need from its game
// components (neogfx/game/scene_components.hpp), for a server (no rendering) as much as a client:
//
//   "collider": {}                       the node's mesh, as a box in world space, blocks movement and shots; or
//               { "extents": [x, y, z] } a box of those extents centred on the node
//   "spawn_point": { "team": "<team>" }  where a player (of that team, or of any if no team) appears, facing the
//                                        node's -z
//
// y is up (glTF). Boxes are axis aligned in world space: a rotated collider is bounded by its axis aligned box.

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <neogfx/core/numerical.hpp>
#include <neogfx/gfx/scene_graph.hpp>

namespace neogames::scene
{
    using neogfx::vec3;
    using neogfx::scalar;

    struct box
    {
        vec3 min;
        vec3 max;
        std::string node;   // the node's name

        bool contains(vec3 const& aPoint) const;
        bool intersects(box const& aOther) const;
    };

    struct spawn_point
    {
        vec3 position;
        scalar yaw = 0.0;   // radians about +y, 0 facing -z, increasing towards -x (counter-clockwise from above)
        std::string team;
    };

    struct ray_hit
    {
        scalar distance;
        vec3 point;
        vec3 normal;
        std::size_t solid;  // index into solids()
    };

    class level
    {
    public:
        struct load_error : std::runtime_error { using std::runtime_error::runtime_error; };
    public:
        // a .gltf or .glb file
        explicit level(std::string const& aUri);
        explicit level(std::shared_ptr<neogfx::scene_graph::scene_graph_model> aModel);
    public:
        neogfx::scene_graph::scene_graph_model const& model() const;
        // the file it was loaded from (empty if it was made from a model)
        std::string const& uri() const;
        std::shared_ptr<neogfx::scene_graph::scene_graph_model> const& shared_model() const;
        std::vector<std::string> const& warnings() const;
        std::vector<box> const& solids() const;
        // all of them (aTeam empty), else those of the team and those of no team
        std::vector<spawn_point> spawn_points(std::string_view aTeam = {}) const;
        // the bounds of the solids
        box const& bounds() const;
    public:
        // the nearest solid a ray hits within aMaxDistance (aDirection need not be unit length)
        std::optional<ray_hit> raycast(vec3 const& aOrigin, vec3 const& aDirection, scalar aMaxDistance) const;
        // is a box (e.g. a player's) clear of every solid?
        bool clear(box const& aBox) const;
        // Move an upright box (a player: aRadius across, aHeight tall, aFeet the centre of its base) by aDelta, sliding
        // along what it hits, each axis separately (y first, so landing comes before walking). aGrounded tells whether
        // it ended standing on something (it was stopped moving down). Steps up to aStepHeight are climbed.
        vec3 move(vec3 const& aFeet, vec3 const& aDelta, scalar aRadius, scalar aHeight, scalar aStepHeight, bool& aGrounded) const;
    private:
        void build();
        static box body(vec3 const& aFeet, scalar aRadius, scalar aHeight);
    private:
        std::string iUri;
        std::shared_ptr<neogfx::scene_graph::scene_graph_model> iModel;
        std::vector<std::string> iWarnings;
        std::vector<box> iSolids;
        std::vector<spawn_point> iSpawnPoints;
        box iBounds;
    };
}
