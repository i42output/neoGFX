// scene_graph_canvas.hpp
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

#include <neogfx/neogfx.hpp>

#include <chrono>

#include <neogfx/gfx/i_scene_graph.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/gfx/i_vertex_shader.hpp>
#include <neogfx/gfx/i_fragment_shader.hpp>
#include <neogfx/game/canvas.hpp>
#include <neogfx/game/mesh.hpp>
#include <neogfx/game/texture.hpp>

namespace neogfx::game
{
    // how the directional light's shadow maps are fitted (see scene_graph_canvas::set_shadow_algorithm)
    enum class scene_shadow_algorithm : std::uint32_t
    {
        Scene,      // one shadow map covering the whole scene
        Cascaded,   // four shadow maps fitted to slices of the camera's view, the nearest (to the camera) the finest
        Camera      // one shadow map following the camera: covering its view to scene_graph_canvas::shadow_distance()
    };

    // Renders a glTF compatible scene graph. Each triangle primitive of each mesh node in the
    // displayed scene becomes an ECS entity on the canvas's own ECS; node transformations are
    // re-evaluated whenever the canvas is painted, so animating a scene graph is a matter of
    // changing node transformations and calling update().
    // 2D: drawn with an affine view transformation (scene origin at the centre of the canvas,
    //     y up); z translation is drawing order. Entities are pickable (box colliders): see
    //     canvas::EntityClicked and entity_node. Emissive primitives glow (see set_glow).
    // 3D: drawn through the scene's camera (or a default camera framing the scene), depth tested
    //     and back face culled (unless any material is double sided); lit (on the GPU, by their normals) by a
    //     fixed directional light: per vertex (the default) or physically based (per pixel, glTF metallic-roughness
    //     with metallic-roughness, normal, occlusion and emissive textures, plus image based lighting from the
    //     environment of the PBR shader, i_pbr_shader::set_environment; see set_lighting_model).
    // The view (and 3D projection) is applied on the GPU (canvas::set_entity_transformation) so moving
    // the camera does not change entity vertices: they only change when a node's world transformation does.
    // Base colour textures (PNG or JPEG; from buffer views, data URIs or files) are drawn using TEXCOORD_0/1.
    // Skinned meshes (glTF skins) are skinned on the GPU and glTF animations can be played.
    // Mouse camera control (enabled by default):
    //     3D: left drag orbits, right drag (or shift + left drag) pans, wheel dollies
    //     2D: drag pans, wheel zooms
    //     double click resets to the scene's own camera/view
    // Colliders (3D): each "collider" component's shape (see scene_colliders) is an entity on the canvas's ECS with a box_collider_3d
    //     (mask SceneColliderMask, so they don't collide with each other; no rigid body: static) placed where its node is as each
    //     frame is drawn, so that a collision_detector_3d on the canvas's ECS (ecs().system<collision_detector_3d>()) reports
    //     what collides with the scene's solids, or a physics engine's system (e.g. jolt_physics_3d: see engine_physics) has
    //     them as static bodies; entity_node gives a collider entity's node (the collider's).
    // Animation: change node transformations in an Animating handler (it is triggered as each frame is rendered, so
    // animation sampled from a clock there matches the frame shown) and call update() regularly to request frames.
    class scene_graph_canvas : public canvas
    {
    public:
        define_event(Animating, animating)
        // as the entities are made (see build_entities): the steps done (each node made, each texture decoded), of about how many
        define_event(Building, building, std::uint32_t, std::uint32_t)
    public:
        // the mask of the scene's colliders' entities (see box_collider_3d::mask)
        static constexpr std::uint64_t SceneColliderMask = 0x8000000000000000ull;
    public:
        scene_graph_canvas();
        scene_graph_canvas(i_widget& aParent);
        scene_graph_canvas(i_layout& aLayout);
        ~scene_graph_canvas();
    public:
        bool has_graph() const;
        neogfx::scene_graph::i_scene_graph const& graph() const;
        neogfx::scene_graph::i_scene_graph& graph();
        void set_graph(neogfx::scene_graph::i_scene_graph& aGraph);
        void set_graph(std::shared_ptr<neogfx::scene_graph::i_scene_graph> aGraph);
        void clear_graph();
        // re-create the entities (done automatically when the graph's revision changes; when a node's mesh changes, which doesn't
        // change the revision, just that node's entities are updated: they are stable, their components replaced)
        void rebuild();
        // the entities made now, if they are due (they are otherwise made as the scene is next drawn): e.g. so that their making's 
        // progress can be shown (see Building); n.b. drawn while being made (e.g. as events are processed in a Building handler), it 
        // is drawn with those made so far
        void build_entities();
        // a material changed (e.g. by an editor: n.b. that doesn't change the graph's revision): the entities of the nodes whose 
        // meshes use it made again (in place, as when a node's mesh changes: see update_entities), not the whole scene
        void material_changed(neogfx::scene_graph::index aMaterial);
        // a mesh's data changed in place (e.g. its vertices moved by an editor, without touching the graph, so its revision is the 
        // same): the entities of the nodes using it made again (in place), not the whole scene (its textures kept); n.b. not the 
        // colliders (made again when the graph's revision changes)
        void mesh_changed(neogfx::scene_graph::index aMesh);
        // nodes added to the graph (appended: its nodes before them unchanged; aRevision: its revision before): their entities 
        // made (and the colliders again), not all of them; if the graph was not built as of aRevision, all made as usual
        void nodes_added(std::uint64_t aRevision);
        // nodes not drawn (e.g. hidden in an editor), by index (those beyond its size are drawn); n.b. their colliders are kept
        void set_hidden_nodes(std::vector<bool> aHidden);
        // nodes removed from the graph (aRemoved: their indices before, ascending; the others renumbered, in order; aRevision: its 
        // revision before): their entities destroyed and the others' renumbered (and the colliders made again), not all made again; 
        // if the graph was not built as of aRevision (or an animation is playing), all made as usual; n.b. the scene's bounds (see 
        // reset_view) are as they were until then
        void nodes_removed(std::uint64_t aRevision, std::vector<neogfx::scene_graph::index> const& aRemoved);
        // the node of one of the canvas's entities (e.g. from EntityClicked), or invalid_index
        neogfx::scene_graph::index entity_node(entity_id aEntity) const;
        // 2D: the glow of emissive primitives (drawn again, in their emissive colour, blurred and lightening what is drawn): its
        // extent (scene units; 0 for none) and intensity (its opacity: at 1.0 the blurred emission's own, so a diffuse glow)
        scalar glow_extent() const;
        scalar glow_intensity() const;
        void set_glow(scalar aExtent, scalar aIntensity = 1.0);
    public:
        // the scene displayed; invalid_index (the default) means the graph's active scene
        neogfx::scene_graph::index displayed_scene() const;
        void set_displayed_scene(neogfx::scene_graph::index aScene);
        // the camera node used for 3D (and optionally 2D); invalid_index (the default) means the first camera node in the scene
        neogfx::scene_graph::index camera_node() const;
        void set_camera_node(neogfx::scene_graph::index aNode);
        // 2D view scale (logical units per scene unit); std::nullopt (the default) fits the scene to the canvas
        std::optional<scalar> const& view_scale() const;
        void set_view_scale(std::optional<scalar> const& aScale);
        bool lighting() const;
        void set_lighting(bool aLighting);
        // scene_lighting::PerVertex (the default) or scene_lighting::PhysicallyBased (scene_lighting::None is the same as set_lighting(false))
        scene_lighting lighting_model() const;
        void set_lighting_model(scene_lighting aLightingModel);
        // the directional light (e.g. the sun): world space, towards the light ((-0.4, 0.8, 0.45) normalized by default). A
        // directional light in the scene (glTF KHR_lights_punctual) is used instead, its colour times intensity its radiance.
        vec3 const& light_direction() const;
        void set_light_direction(vec3 const& aDirection);
        // point lights (3D, lit) at nodes' positions, e.g. ones with emissive meshes: radiance (colour times intensity; the
        // directional light's is 2.8 by default) falls off with the square of the distance and, if a range is given, smoothly to
        // zero at that range. Shadows are cast (if enabled, physically based shading only) by up to eight of them; aSize is the
        // radius of what emits the light (e.g. the node's own emissive mesh), which casts no shadow from it. The scene's own
        // point and spot lights (glTF KHR_lights_punctual) are lit too, as well as those added here.
        void add_point_light(neogfx::scene_graph::index aNode, vec3 const& aRadiance, scalar aRange = 0.0, bool aCastsShadows = true, scalar aSize = 0.0);
        void clear_point_lights();
        // shadows (shadow mapping; physically based shading only) cast by the directional light and the point lights
        bool shadows() const;
        void set_shadows(bool aShadows);
        // how the directional light's shadow maps are fitted (Scene by default); n.b. Cascaded and Camera need a perspective
        // camera (otherwise Scene is used)
        scene_shadow_algorithm shadow_algorithm() const;
        void set_shadow_algorithm(scene_shadow_algorithm aAlgorithm);
        // how far (from the camera) the Camera shadow algorithm's shadow map covers (100 by default)
        scalar shadow_distance() const;
        void set_shadow_distance(scalar aDistance);
        // how the Cascaded shadow algorithm's slices of the camera's view are spaced: 0 (the default) logarithmically, the finest 
        // nearest the camera (for a camera near what it looks at, e.g. a game's); 1 uniformly; between, a blend (e.g. 0.5 for a 
        // camera looking at a scene from a distance, e.g. an editor's, which logarithmic spacing would leave in the coarsest, 
        // the finest covering the space in front of the camera); n.b. the larger the scene, the coarser a uniform part makes 
        // the nearest
        scalar shadow_cascade_uniformity() const;
        void set_shadow_cascade_uniformity(scalar aUniformity);
        // the environment (see i_pbr_shader::set_environment) drawn as the background (3D, in place of the background colour):
        // from the prefiltered environment texture or the background texture (see i_pbr_shader::set_background_texture), blurred
        // from 0 (sharp) to 1; std::nullopt (the default) for none
        std::optional<pbr_background_source> const& environment_background() const;
        scalar environment_background_blur() const;
        void set_environment_background(std::optional<pbr_background_source> const& aSource, scalar aBlur = 0.0);
        bool mouse_camera_control() const;
        void set_mouse_camera_control(bool aEnable);
        // discard any mouse camera changes
        void reset_view();
        // 3D: a camera of the canvas's owner (e.g. an editor's orbit or fly camera), in place of the scene's camera and mouse
        // camera control: its world transformation (it looks along its -z, its +y up) and its perspective projection (or, given 
        // ymag (half the view's height, as glTF's), its orthographic projection: e.g. an isometric camera)
        struct camera_view
        {
            mat44 world;
            scalar yfov;
            scalar znear;
            scalar zfar;
            std::optional<scalar> ymag = {};
        };
        std::optional<camera_view> const& camera_view_override() const;
        // (a camera_view's projection, for an aspect ratio)
        static mat44 camera_view_projection(camera_view const& aView, scalar aAspectRatio);
        void set_camera_view(std::optional<camera_view> const& aView);
        // 3D: the camera last drawn with (its world transformation and projection)
        mat44 const& last_camera_world() const;
        mat44 const& last_projection() const;
        // 3D: the ray (world space: origin and unit direction) through a point of the canvas (client coordinates, e.g. a mouse
        // position), and where a world point is drawn on the canvas (std::nullopt if it is behind the camera); through the
        // camera_view if there is one, else the camera last drawn with
        std::optional<std::pair<vec3, vec3>> ray(point const& aPosition) const;
        std::optional<point> project(vec3 const& aPoint) const;
        // glTF animation playback (looped): the graph's node transformations are changed as it plays
        void play_animation(neogfx::scene_graph::index aAnimation);
        void stop_animation();
        std::optional<neogfx::scene_graph::index> playing_animation() const;
        bool animation_paused() const;
        void set_animation_paused(bool aPaused);
    public:
        using canvas::update;
        // (an update asked for by an Animating handler, which is called as the frame is drawn, is not made: see init)
        bool update(const rect& aUpdateRect) override;
    public:
        bool mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier) override;
        void mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier) override;
        void mouse_button_released(mouse_button aButton, const point& aPosition) override;
        void mouse_moved(const point& aPosition, key_modifier aKeyModifier) override;
    private:
        struct orbit_camera
        {
            vec3 target;
            scalar yaw;
            scalar pitch;
            scalar distance;
        };
        struct point_light
        {
            neogfx::scene_graph::index node;
            vec3 radiance;
            scalar range;
            bool castsShadows;
            scalar size;
        };
        struct collider_entity
        {
            entity_id entity;
            neogfx::scene_graph::index node;    // the collider's
            neogfx::scene_graph::index placer;  // the node placing its shape (the collider's or a descendant)
        };
        struct primitive_entity
        {
            entity_id entity;
            neogfx::scene_graph::index node;
            neogfx::color color;
            bool doubleSided;
            neogfx::scene_graph::index skin = neogfx::scene_graph::invalid_index;
        };
    private:
        void init();
        void destroy_entities();
        void build();
        void build_node(neogfx::scene_graph::index aNode, std::optional<mat44> const& aWorld);
        void build_colliders(std::vector<std::optional<mat44>> const& aWorld);
        void update_entities();
        neogfx::scene_graph::index scene_index() const;
        neogfx::scene_graph::index find_camera_node(std::vector<std::optional<mat44>> const& aWorld) const;
        std::optional<game::texture> load_texture(neogfx::scene_graph::index aImage, texture_sampling aSampling);
        void build_step();
        static mat44 orbit_camera_world(orbit_camera const& aOrbit);
        void advance_animation();
        void begin_orbit();
    private:
        std::shared_ptr<neogfx::scene_graph::i_scene_graph> iGraph;
        std::optional<std::uint64_t> iBuiltRevision;
        // (being built: see build_entities, Building)
        bool iBuilding = false;
        std::uint32_t iBuildSteps = 0u;
        std::uint32_t iBuildStepCount = 0u;
        // each node's mesh (invalid_index if none) when its entities were built
        std::vector<neogfx::scene_graph::index> iBuiltMeshes;
        std::vector<bool> iHiddenNodes;
        neogfx::scene_graph::index iScene;
        neogfx::scene_graph::index iCameraNode;
        std::optional<scalar> iViewScale;
        bool iLighting;
        scene_lighting iLightingModel;
        vec3 iLightDirection = vec3{ -0.4, 0.8, 0.45 }.normalized();
        std::vector<point_light> iPointLights;
        bool iShadows = false;
        scene_shadow_algorithm iShadowAlgorithm = scene_shadow_algorithm::Scene;
        scalar iShadowDistance = 100.0;
        scalar iShadowCascadeUniformity = 0.0;
        std::optional<pbr_background_source> iEnvironmentBackground;
        scalar iEnvironmentBackgroundBlur = 0.0;
        scalar iGlowExtent = 0.25;
        scalar iGlowIntensity = 1.0;
        // 2D: the entities drawing the glow of emissive primitives, on an ECS of their own (see init)
        std::shared_ptr<game::i_ecs> iGlowEcs;
        std::vector<primitive_entity> iGlowEntities;
        std::vector<primitive_entity> iEntities;
        std::vector<collider_entity> iColliderEntities;
        std::optional<std::pair<vec3, vec3>> iBounds;
        std::map<std::pair<neogfx::scene_graph::index, texture_sampling>, std::optional<game::texture>> iTextures;
        bool iMouseCameraControl;
        std::optional<mouse_button> iDragButton;
        bool iDragPan;
        point iLastMousePosition;
        std::optional<orbit_camera> iOrbit;
        mat44 iLastCameraWorld;
        mat44 iLastProjection = mat44::identity();
        scalar iLastYfov;
        std::optional<camera_view> iCameraView;
        vec2 iPan2D;
        scalar iZoom2D;
        scalar iLastScale2D;
        std::optional<neogfx::scene_graph::animation_player> iAnimationPlayer;
        std::optional<widget_timer> iAnimationTimer;
        std::chrono::steady_clock::time_point iAnimationClock;
        scalar iAnimationTime = 0.0;
        bool iAnimationPaused = false;
        // (Animating being triggered: see update)
        bool iAnimating = false;
        sink iSink;
    };
}

namespace neogfx
{
    using game::scene_graph_canvas;
}
