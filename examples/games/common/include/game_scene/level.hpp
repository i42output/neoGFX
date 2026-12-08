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
//   "collider": {}                       the box bounding the node's mesh (in the node's space: turned with it) blocks
//                                        movement and shots (a node with no mesh (e.g. one referring to a model): each
//                                        of its descendants'); or a shape (in the node's space, centred on it, or on
//                                        "centre": [x, y, z]; heights along its y):
//               { "extents": [x, y, z] } a box ("shape": "box")
//               { "shape": "sphere", "radius": r }
//               { "shape": "capsule", "radius": r, "height": h }    (h: between the ends' centres)
//               { "shape": "cylinder", "radius": r, "height": h }
//               { "shape": "plane", "size": [x, z], "doubleSided": b } (normal y; without a size, infinite: a one-sided
//                                        plane is solid behind it, a double-sided one can't be crossed)
//               { "shape": "convex", "mesh": m }   the convex hull of a mesh (by default the node's)
//               { "shape": "mesh", "mesh": m }     a mesh's triangles (by default the node's)
//   (glTF physics extensions' colliders (KHR_physics_rigid_bodies, OMI_physics_body) are read as "collider"s: see
//   neogfx::game::apply_physics_colliders)
//   "spawn_point": { "team": "<team>" }  where a player (of that team, or of any if no team) appears, facing the
//                                        node's -z
//   "model": { "uri": "<file>" }         a model (a .gltf or .glb, relative to the level's file) added as the node's
//                                        children when the level is loaded (see neogfx::game::model_component); its 
//                                        own components count, its colliders unless "colliders": false
//
// y is up (glTF). Boxes are axis aligned in world space: a rotated collider is bounded by its axis aligned box.

#include <array>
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

    // a solid's exact shape, in world space (its box (see level::solids()) bounds it)
    struct shape
    {
        enum class kind
        {
            Box,        // centre +/- each of axes (each half its size): a box (a parallelepiped, if sheared)
            Sphere,     // centre, radius
            Capsule,    // radius about the segment centre +/- axes[1]
            Cylinder,   // radius about the segment centre +/- axes[1] (its ends' centres)
            HalfSpace,  // behind the plane through centre with normal: an infinite one-sided plane
            Slab,       // the plane through centre with normal, as a wall: an infinite double-sided plane
            Convex,     // the convex hull of points (and triangles: its surface, for ray casts)
            Triangles   // triangles (three points each): a mesh's surface
        };
        kind type = kind::Box;
        vec3 centre;
        std::array<vec3, 3> axes;
        scalar radius = 0.0;
        vec3 normal;
        std::vector<vec3> points;
        std::vector<vec3> triangles;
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
        // the solids' boxes (bounding their shapes: see shapes())
        std::vector<box> const& solids() const;
        // the solids' shapes (as solids())
        std::vector<shape> const& shapes() const;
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
        void add_solid(shape aShape, std::string const& aName);
        static box body(vec3 const& aFeet, scalar aRadius, scalar aHeight);
        // the lowest height of an upright box's feet, from aFeet up to aLimit higher, at which it is clear
        std::optional<scalar> lowest_clear(vec3 const& aFeet, scalar aRadius, scalar aHeight, scalar aLimit) const;
    private:
        std::string iUri;
        std::shared_ptr<neogfx::scene_graph::scene_graph_model> iModel;
        std::vector<std::string> iWarnings;
        std::vector<box> iSolids;
        std::vector<shape> iShapes;
        std::vector<spawn_point> iSpawnPoints;
        box iBounds;
    };
}
