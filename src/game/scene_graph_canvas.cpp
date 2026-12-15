// scene_graph_canvas.cpp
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

#include <neogfx/neogfx.hpp>

#include <functional>

#include <neolib/core/scoped.hpp>

#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gfx/i_standard_shader_program.hpp>
#include <neogfx/gfx/image.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/game/ecs.hpp>
#include <neogfx/game/ecs_helpers.hpp>
#include <neogfx/game/renderable_entity_archetype.hpp>
#include <neogfx/game/mesh_renderer.hpp>
#include <neogfx/game/mesh_filter.hpp>
#include <neogfx/game/mesh_render_cache.hpp>
#include <neogfx/game/model_transformation.hpp>
#include <neogfx/game/box_collider.hpp>
#include <neogfx/game/entity_archetype.hpp>
#include <neogfx/game/scene_components.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>

namespace neogfx::game
{
    namespace sg = neogfx::scene_graph;

    namespace
    {
        renderable_entity_archetype const& scene_graph_primitive_archetype(i_ecs& aEcs)
        {
            static const renderable_entity_archetype sArchetype
            {
                { 0xd61bac8c, 0xed15, 0x4019, 0xbd0a, { 0x02, 0x57, 0x80, 0x7c, 0x40, 0x1b } },
                "SceneGraphPrimitive",
                { mesh_renderer::meta::id(), mesh_filter::meta::id(), model_transformation::meta::id() }
            };
            if (!aEcs.archetype_registered(sArchetype))
                aEcs.register_archetype(sArchetype);
            return sArchetype;
        }

        // 2D: pickable (see canvas::EntityClicked)
        entity_archetype const& scene_graph_collider_archetype(i_ecs& aEcs)
        {
            static const entity_archetype sArchetype
            {
                { 0x8f77253f, 0xc525, 0x469d, 0xb9bf, { 0x36, 0x3a, 0x86, 0x58, 0xef, 0x49 } },
                "SceneGraphCollider",
                { box_collider_3d::meta::id() }
            };
            if (!aEcs.archetype_registered(sArchetype))
                aEcs.register_archetype(sArchetype);
            return sArchetype;
        }

        renderable_entity_archetype const& scene_graph_primitive_2d_archetype(i_ecs& aEcs)
        {
            static const renderable_entity_archetype sArchetype
            {
                { 0xde5d5800, 0xa316, 0x4725, 0xb301, { 0x5a, 0x18, 0x65, 0xcf, 0x80, 0xae } },
                "SceneGraphPrimitive2D",
                { mesh_renderer::meta::id(), mesh_filter::meta::id(), model_transformation::meta::id(), box_collider_2d::meta::id() }
            };
            if (!aEcs.archetype_registered(sArchetype))
                aEcs.register_archetype(sArchetype);
            return sArchetype;
        }

        mat44 translation_matrix(vec3 const& aTranslation)
        {
            auto result = mat44::identity();
            result[3][0] = aTranslation.x;
            result[3][1] = aTranslation.y;
            result[3][2] = aTranslation.z;
            return result;
        }

        mat44 scaling_matrix(vec3 const& aScale)
        {
            auto result = mat44::identity();
            result[0][0] = aScale.x;
            result[1][1] = aScale.y;
            result[2][2] = aScale.z;
            return result;
        }

        // general 4x4 inverse (column-major m[column][row]); identity if singular
        mat44 inverse(mat44 const& aMatrix)
        {
            scalar a[16];
            for (std::uint32_t c = 0u; c < 4u; ++c)
                for (std::uint32_t r = 0u; r < 4u; ++r)
                    a[c * 4u + r] = aMatrix[c][r];
            scalar inv[16];
            inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
            inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
            inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
            inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
            inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
            inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
            inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
            inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
            inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
            inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
            inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
            inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
            inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
            inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
            inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
            inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
            scalar const det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
            if (std::abs(det) < 1e-12)
                return mat44::identity();
            mat44 result;
            for (std::uint32_t c = 0u; c < 4u; ++c)
                for (std::uint32_t r = 0u; r < 4u; ++r)
                    result[c][r] = inv[c * 4u + r] / det;
            return result;
        }

        // glTF projection matrices (column-major)
        mat44 perspective_matrix(scalar aAspectRatio, scalar aYfov, scalar aZnear, std::optional<scalar> const& aZfar)
        {
            scalar const f = 1.0 / std::tan(aYfov / 2.0);
            mat44 result;
            result[0][0] = f / aAspectRatio;
            result[1][1] = f;
            result[2][3] = -1.0;
            if (aZfar && *aZfar > aZnear)
            {
                result[2][2] = (*aZfar + aZnear) / (aZnear - *aZfar);
                result[3][2] = 2.0 * *aZfar * aZnear / (aZnear - *aZfar);
            }
            else
            {
                result[2][2] = -1.0;
                result[3][2] = -2.0 * aZnear;
            }
            return result;
        }

        // the scene's (first) directional light (glTF KHR_lights_punctual): the direction towards it (its node's +z,
        // as it shines along -z) and its radiance (colour times intensity)
        std::optional<std::pair<vec3, vec3>> scene_directional_light(sg::i_scene_graph const& aGraph, std::vector<std::optional<mat44>> const& aWorld)
        {
            for (sg::index n = 0u; n < aWorld.size() && n < aGraph.node_count(); ++n)
            {
                if (!aWorld[n] || !aGraph.node(n).has_light() || aGraph.node(n).light() >= aGraph.light_count())
                    continue;
                auto const& light = aGraph.light(aGraph.node(n).light());
                if (light.type() != sg::light_type::Directional)
                    continue;
                auto const& nodeWorld = *aWorld[n];
                vec3 const towards{ nodeWorld[2][0], nodeWorld[2][1], nodeWorld[2][2] };
                if (towards.magnitude() < 1e-9)
                    continue;
                return std::make_pair(towards.normalized(), light.color() * light.intensity());
            }
            return {};
        }

        mat44 orthographic_matrix(scalar aXmag, scalar aYmag, scalar aZnear, scalar aZfar)
        {
            mat44 result = mat44::identity();
            result[0][0] = 1.0 / aXmag;
            result[1][1] = 1.0 / aYmag;
            result[2][2] = 2.0 / (aZnear - aZfar);
            result[3][2] = (aZfar + aZnear) / (aZnear - aZfar);
            return result;
        }

        // the directional light's shadows (see pbr_shadow_bounds) for a scene's bounds (a sphere) seen by a camera (its world
        // transformation and projection), with a perspective projection (otherwise as Scene): Cascaded, cascades fitted to
        // slices of the camera's view (to the far plane or the far side of the scene, whichever is nearer) spaced
        // logarithmically (each about seven times as deep as the one before for the default four, the first starting at the
        // near plane), or blended with uniform spacing by aUniformity (see scene_graph_canvas::shadow_cascade_uniformity); 
        // Camera, one fitted to its view to aDistance (or the far plane or the far side of the scene); Scene, one, the scene's 
        // bounds
        pbr_shadow_bounds shadow_bounds(vec3 const& aSceneCentre, scalar aSceneRadius, mat44 const& aCameraWorld, mat44 const& aProjection,
            scene_shadow_algorithm aAlgorithm, scalar aDistance, scalar aUniformity)
        {
            pbr_shadow_bounds result{ aSceneCentre, aSceneRadius, {}, 1u };
            result.cascades[0] = pbr_shadow_cascade{ aSceneCentre, aSceneRadius };
            if (aAlgorithm == scene_shadow_algorithm::Scene || aProjection[2][3] != -1.0 || aProjection[0][0] == 0.0 || aProjection[1][1] == 0.0)
                return result;
            // the perspective projection's clipping planes (an infinite far plane if [2][2] is -1) and field of view
            auto const zNear = aProjection[2][2] != -1.0 ? aProjection[3][2] / (aProjection[2][2] - 1.0) : -aProjection[3][2] / 2.0;
            auto const zFar = aProjection[2][2] != -1.0 ? aProjection[3][2] / (aProjection[2][2] + 1.0) : std::numeric_limits<scalar>::infinity();
            auto const tanX = 1.0 / aProjection[0][0];
            auto const tanY = 1.0 / aProjection[1][1];
            // the square of the slices' corners' distance from the view axis per unit of depth
            auto const k2 = tanX * tanX + tanY * tanY;
            vec3 const eye{ aCameraWorld[3][0], aCameraWorld[3][1], aCameraWorld[3][2] };
            // (the camera looks along its -z)
            auto const forward = -vec3{ aCameraWorld[2][0], aCameraWorld[2][1], aCameraWorld[2][2] }.normalized();
            auto const nearest = std::max(zNear, 1e-6);
            auto const farthest = std::min(zFar, (aSceneCentre - eye).magnitude() + aSceneRadius);
            if (!(farthest > nearest))
                return result;
            // a slice's (of the view) bounding sphere: centred on the view axis where its near and far corners are equally far
            // (unless that is beyond its far side)
            auto slice = [&](scalar aNear, scalar aFar)
            {
                auto const centre = std::clamp((aFar + aNear) * (1.0 + k2) / 2.0, aNear, aFar);
                auto const radius = std::sqrt(std::max(
                    (aNear - centre) * (aNear - centre) + aNear * aNear * k2,
                    (aFar - centre) * (aFar - centre) + aFar * aFar * k2));
                return pbr_shadow_cascade{ eye + forward * centre, radius };
            };
            if (aAlgorithm == scene_shadow_algorithm::Camera)
            {
                result.cascades[0] = slice(nearest, std::max(std::min(aDistance, farthest), nearest * 2.0));
                return result;
            }
            // (the first cascade's far side no nearer than a 2000th of the farthest)
            auto const first = std::max(nearest, farthest / 2000.0);
            result.cascadeCount = PbrShadowCascades;
            scalar sliceNear = nearest;
            for (std::uint32_t cascade = 0u; cascade < PbrShadowCascades; ++cascade)
            {
                auto const fraction = static_cast<scalar>(cascade + 1u) / PbrShadowCascades;
                auto const logarithmic = first * std::pow(farthest / first, fraction);
                auto const uniform = nearest + (farthest - nearest) * fraction;
                auto const sliceFar = logarithmic + (uniform - logarithmic) * aUniformity;
                result.cascades[cascade] = slice(sliceNear, sliceFar);
                sliceNear = sliceFar;
            }
            return result;
        }
    }

    scene_graph_canvas::scene_graph_canvas() :
        canvas{ std::make_shared<game::ecs>(ecs_flags::Default | ecs_flags::NoThreads) },
        iScene{ sg::invalid_index },
        iCameraNode{ sg::invalid_index },
        iLighting{ true },
        iLightingModel{ scene_lighting::PerVertex },
        iMouseCameraControl{ true },
        iDragPan{ false },
        iLastCameraWorld{ mat44::identity() },
        iLastYfov{ to_rad(45.0) },
        iZoom2D{ 1.0 },
        iLastScale2D{ 1.0 }
    {
        init();
    }

    scene_graph_canvas::scene_graph_canvas(i_widget& aParent) :
        canvas{ aParent, std::make_shared<game::ecs>(ecs_flags::Default | ecs_flags::NoThreads) },
        iScene{ sg::invalid_index },
        iCameraNode{ sg::invalid_index },
        iLighting{ true },
        iLightingModel{ scene_lighting::PerVertex },
        iMouseCameraControl{ true },
        iDragPan{ false },
        iLastCameraWorld{ mat44::identity() },
        iLastYfov{ to_rad(45.0) },
        iZoom2D{ 1.0 },
        iLastScale2D{ 1.0 }
    {
        init();
    }

    scene_graph_canvas::scene_graph_canvas(i_layout& aLayout) :
        canvas{ aLayout, std::make_shared<game::ecs>(ecs_flags::Default | ecs_flags::NoThreads) },
        iScene{ sg::invalid_index },
        iCameraNode{ sg::invalid_index },
        iLighting{ true },
        iLightingModel{ scene_lighting::PerVertex },
        iMouseCameraControl{ true },
        iDragPan{ false },
        iLastCameraWorld{ mat44::identity() },
        iLastYfov{ to_rad(45.0) },
        iZoom2D{ 1.0 },
        iLastScale2D{ 1.0 }
    {
        init();
    }

    scene_graph_canvas::~scene_graph_canvas()
    {
        stop_animation();
        iSink.clear();
    }

    void scene_graph_canvas::play_animation(sg::index aAnimation)
    {
        stop_animation();
        if (!has_graph() || aAnimation >= graph().animation_count())
            return;
        iAnimationPlayer.emplace(graph(), aAnimation);
        iAnimationTime = 0.0;
        iAnimationClock = std::chrono::steady_clock::now();
        // the timer only requests frames: the animation is advanced when they are rendered
        iAnimationTimer.emplace(*this, [this](widget_timer& aTimer)
            {
                aTimer.again();
                if (!iAnimationPaused)
                    update();
            }, std::chrono::milliseconds{ 8 });
        update();
    }

    void scene_graph_canvas::stop_animation()
    {
        iAnimationTimer = std::nullopt;
        iAnimationPlayer = std::nullopt;
    }

    std::optional<sg::index> scene_graph_canvas::playing_animation() const
    {
        if (iAnimationPlayer)
            return iAnimationPlayer->animation();
        return std::nullopt;
    }

    bool scene_graph_canvas::animation_paused() const
    {
        return iAnimationPaused;
    }

    void scene_graph_canvas::set_animation_paused(bool aPaused)
    {
        iAnimationPaused = aPaused;
    }

    void scene_graph_canvas::advance_animation()
    {
        if (!iAnimationPlayer)
            return;
        auto const now = std::chrono::steady_clock::now();
        auto const elapsed = std::chrono::duration<scalar>(now - iAnimationClock).count();
        iAnimationClock = now;
        if (iAnimationPaused)
            return;
        iAnimationTime += elapsed;
        auto const duration = iAnimationPlayer->duration();
        iAnimationPlayer->apply(duration > 0.0 ? std::fmod(iAnimationTime, duration) : 0.0);
    }

    bool scene_graph_canvas::has_graph() const
    {
        return iGraph != nullptr;
    }

    sg::i_scene_graph const& scene_graph_canvas::graph() const
    {
        if (!has_graph())
            throw std::logic_error{ "neogfx::game::scene_graph_canvas::no_graph" };
        return *iGraph;
    }

    sg::i_scene_graph& scene_graph_canvas::graph()
    {
        return const_cast<sg::i_scene_graph&>(static_cast<scene_graph_canvas const&>(*this).graph());
    }

    void scene_graph_canvas::set_graph(sg::i_scene_graph& aGraph)
    {
        set_graph(std::shared_ptr<sg::i_scene_graph>{ std::shared_ptr<sg::i_scene_graph>{}, &aGraph });
    }

    void scene_graph_canvas::set_graph(std::shared_ptr<sg::i_scene_graph> aGraph)
    {
        stop_animation();
        iGraph = aGraph;
        reset_view();
        rebuild();
    }

    void scene_graph_canvas::clear_graph()
    {
        set_graph(std::shared_ptr<sg::i_scene_graph>{});
    }

    void scene_graph_canvas::rebuild()
    {
        iBuiltRevision = std::nullopt;
        iTextures.clear();
        update();
    }

    void scene_graph_canvas::build_entities()
    {
        if (has_graph() && iBuiltRevision != graph().revision() && !iBuilding)
            build();
    }

    void scene_graph_canvas::material_changed(sg::index aMaterial)
    {
        // (a build due anyway: it will read the material)
        if (!has_graph() || iBuiltRevision != graph().revision())
        {
            update();
            return;
        }
        auto const scene = scene_index();
        if (scene == sg::invalid_index)
            return;
        auto const& g = graph();
        std::optional<std::vector<std::optional<mat44>>> world;
        for (sg::index n = 0u; n < g.node_count() && n < iBuiltMeshes.size(); ++n)
        {
            auto const mesh = iBuiltMeshes[n];
            if (mesh == sg::invalid_index || mesh >= g.mesh_count())
                continue;
            bool uses = false;
            for (std::uint32_t p = 0u; !uses && p < g.mesh(mesh).primitive_count(); ++p)
                uses = g.mesh(mesh).primitive(p).has_material() && g.mesh(mesh).primitive(p).material() == aMaterial;
            if (!uses)
                continue;
            if (!world)
                world = sg::world_transformations(g, scene);
            build_node(n, (*world)[n]);
        }
        update();
    }

    void scene_graph_canvas::mesh_changed(sg::index aMesh)
    {
        // (a build due anyway: it will read the mesh)
        if (!has_graph() || iBuiltRevision != graph().revision())
        {
            update();
            return;
        }
        auto const scene = scene_index();
        if (scene == sg::invalid_index)
            return;
        auto const& g = graph();
        std::optional<std::vector<std::optional<mat44>>> world;
        for (sg::index n = 0u; n < g.node_count() && n < iBuiltMeshes.size(); ++n)
        {
            if (iBuiltMeshes[n] != aMesh)
                continue;
            if (!world)
                world = sg::world_transformations(g, scene);
            build_node(n, (*world)[n]);
        }
        update();
    }

    void scene_graph_canvas::set_hidden_nodes(std::vector<bool> aHidden)
    {
        if (iHiddenNodes == aHidden)
            return;
        iHiddenNodes = std::move(aHidden);
        update();
    }

    void scene_graph_canvas::nodes_added(std::uint64_t aRevision)
    {
        // (a build due anyway: it will make them)
        if (!has_graph() || iBuiltRevision != aRevision || graph().node_count() < iBuiltMeshes.size())
        {
            update();
            return;
        }
        auto const scene = scene_index();
        if (scene == sg::invalid_index)
        {
            update();
            return;
        }
        auto const& g = graph();
        auto const world = sg::world_transformations(g, scene);
        auto const first = static_cast<sg::index>(iBuiltMeshes.size());
        iBuiltMeshes.resize(g.node_count(), sg::invalid_index);
        for (sg::index n = first; n < g.node_count(); ++n)
            build_node(n, world[n]);
        build_colliders(world);
        iBuiltRevision = g.revision();
        update();
    }

    void scene_graph_canvas::nodes_removed(std::uint64_t aRevision, std::vector<sg::index> const& aRemoved)
    {
        // (a build due anyway: it will make them)
        if (!has_graph() || iBuiltRevision != aRevision || iAnimationPlayer || scene_index() == sg::invalid_index)
        {
            update();
            return;
        }
        // (the nodes' new indices: invalid_index if removed)
        std::vector<sg::index> renumbered(iBuiltMeshes.size(), sg::invalid_index);
        sg::index next = 0u;
        for (sg::index n = 0u; n < iBuiltMeshes.size(); ++n)
            if (!std::binary_search(aRemoved.begin(), aRemoved.end(), n))
                renumbered[n] = next++;
        if (next != graph().node_count())
        {
            update();
            return;
        }
        auto const remap = [&](sg::index aNode) { return aNode < renumbered.size() ? renumbered[aNode] : sg::invalid_index; };
        auto const remove_from = [&](std::vector<primitive_entity>& aEntities, game::i_ecs& aEcs)
        {
            std::erase_if(aEntities, [&](primitive_entity& aEntity)
            {
                auto const node = remap(aEntity.node);
                if (node == sg::invalid_index)
                {
                    aEcs.destroy_entity(aEntity.entity);
                    return true;
                }
                aEntity.node = node;
                return false;
            });
        };
        remove_from(iEntities, ecs());
        if (iGlowEcs)
            remove_from(iGlowEntities, *iGlowEcs);
        std::vector<sg::index> builtMeshes;
        for (sg::index n = 0u; n < iBuiltMeshes.size(); ++n)
            if (renumbered[n] != sg::invalid_index)
                builtMeshes.push_back(iBuiltMeshes[n]);
        iBuiltMeshes = std::move(builtMeshes);
        std::erase_if(iPointLights, [&](point_light& aLight)
        {
            aLight.node = remap(aLight.node);
            return aLight.node == sg::invalid_index;
        });
        if (iCameraNode != sg::invalid_index)
            iCameraNode = remap(iCameraNode);
        build_colliders(sg::world_transformations(graph(), scene_index()));
        iBuiltRevision = graph().revision();
        update();
    }

    sg::index scene_graph_canvas::displayed_scene() const
    {
        return iScene;
    }

    void scene_graph_canvas::set_displayed_scene(sg::index aScene)
    {
        if (iScene != aScene)
        {
            iScene = aScene;
            rebuild();
        }
    }

    sg::index scene_graph_canvas::camera_node() const
    {
        return iCameraNode;
    }

    void scene_graph_canvas::set_camera_node(sg::index aNode)
    {
        iCameraNode = aNode;
        update();
    }

    std::optional<scalar> const& scene_graph_canvas::view_scale() const
    {
        return iViewScale;
    }

    void scene_graph_canvas::set_view_scale(std::optional<scalar> const& aScale)
    {
        iViewScale = aScale;
        update();
    }

    bool scene_graph_canvas::lighting() const
    {
        return iLighting;
    }

    void scene_graph_canvas::set_lighting(bool aLighting)
    {
        iLighting = aLighting;
        update();
    }

    scene_lighting scene_graph_canvas::lighting_model() const
    {
        return iLightingModel;
    }

    void scene_graph_canvas::set_lighting_model(scene_lighting aLightingModel)
    {
        bool const texturesChanged = (iLightingModel == scene_lighting::PhysicallyBased) != (aLightingModel == scene_lighting::PhysicallyBased);
        iLightingModel = aLightingModel;
        if (texturesChanged)
            rebuild(); // physically based shading's textures are only loaded if it is used
        else
            update();
    }

    vec3 const& scene_graph_canvas::light_direction() const
    {
        return iLightDirection;
    }

    void scene_graph_canvas::set_light_direction(vec3 const& aDirection)
    {
        iLightDirection = aDirection.normalized();
        update();
    }

    void scene_graph_canvas::add_point_light(sg::index aNode, vec3 const& aRadiance, scalar aRange, bool aCastsShadows, scalar aSize)
    {
        iPointLights.push_back(point_light{ aNode, aRadiance, aRange, aCastsShadows, aSize });
        update();
    }

    void scene_graph_canvas::clear_point_lights()
    {
        iPointLights.clear();
        update();
    }

    bool scene_graph_canvas::shadows() const
    {
        return iShadows;
    }

    void scene_graph_canvas::set_shadows(bool aShadows)
    {
        iShadows = aShadows;
        update();
    }

    scene_shadow_algorithm scene_graph_canvas::shadow_algorithm() const
    {
        return iShadowAlgorithm;
    }

    void scene_graph_canvas::set_shadow_algorithm(scene_shadow_algorithm aAlgorithm)
    {
        iShadowAlgorithm = aAlgorithm;
        update();
    }

    scalar scene_graph_canvas::shadow_distance() const
    {
        return iShadowDistance;
    }

    void scene_graph_canvas::set_shadow_distance(scalar aDistance)
    {
        iShadowDistance = std::max(aDistance, 1e-6);
        update();
    }

    scalar scene_graph_canvas::shadow_cascade_uniformity() const
    {
        return iShadowCascadeUniformity;
    }

    void scene_graph_canvas::set_shadow_cascade_uniformity(scalar aUniformity)
    {
        iShadowCascadeUniformity = std::clamp(aUniformity, 0.0, 1.0);
        update();
    }

    std::optional<pbr_background_source> const& scene_graph_canvas::environment_background() const
    {
        return iEnvironmentBackground;
    }

    scalar scene_graph_canvas::environment_background_blur() const
    {
        return iEnvironmentBackgroundBlur;
    }

    void scene_graph_canvas::set_environment_background(std::optional<pbr_background_source> const& aSource, scalar aBlur)
    {
        iEnvironmentBackground = aSource;
        iEnvironmentBackgroundBlur = std::clamp(aBlur, 0.0, 1.0);
        update();
    }

    void scene_graph_canvas::init()
    {
        ecs().component<mesh_filter>();
        ecs().component<mesh_renderer>();
        ecs().component<mesh_render_cache>();
        iSink += RenderingEntities([this](i_graphics_context& aGc, std::int32_t aLayer)
        {
            if (aLayer == 0)
            {
                // the shader program's scene state (lights, shadows, camera, background), set by update_entities, is read when queued
                // drawing is done, so what is already queued (e.g. another canvas's scene, in the same window) is drawn first, in its
                // own canvas's state. Flushing processes the queue's logical coordinate system changes, setting the system on the
                // render target, which painting still under way (this canvas's and the widgets painted after it) reads as its own
                // when it hasn't set one itself: it is put back as it was, so that the flush, made mid paint, doesn't change it
                // for painting (else e.g. textures drawn after it are drawn upside down, in this canvas's game coordinate system)
                {
                    auto const& target = aGc.render_target();
                    auto const system = target.logical_coordinate_system();
                    aGc.flush();
                    target.set_logical_coordinate_system(system);
                }
                // animation is sampled now, as the frame is rendered, rather than when a timer happened to fire; what its handlers
                // change (e.g. the camera view) is drawn in this frame (it is read by update_entities, below), so the updates they
                // ask for (made while painting, which would throw update_while_painting) are not made (see update)
                {
                    neolib::scoped_flag animating{ iAnimating };
                    Animating();
                }
                advance_animation();
                update_entities();
            }
        });
        // 2D: the glow of emissive primitives: their glow entities (on the glow ECS, so drawn entirely by the filter's front buffer
        // rather than with the canvas's entities), blurred, lightening what is drawn
        iSink += EntitiesRendered([this](i_graphics_context& aGc, std::int32_t aLayer)
        {
            if (aLayer != 0 || iGlowEntities.empty() || !entity_transformation())
                return;
            // the glow's region: the bounds (on the canvas) of the emissive primitives, as the filter's cost (its buffers' clearing and
            // blitting, and the blur) is proportional to its region's area (plus the blur's extent, which the filter adds)
            std::optional<std::pair<vec3, vec3>> bounds;
            {
                scoped_component_data_lock<mesh_filter, model_transformation> lock{ *iGlowEcs };
                auto const& filters = iGlowEcs->component<mesh_filter>();
                auto const& models = iGlowEcs->component<model_transformation>();
                for (auto const& e : iGlowEntities)
                {
                    auto const& filter = filters.entity_record_no_lock(e.entity);
                    if (!filter.mesh)
                        continue;
                    auto const transformation = *entity_transformation() * models.entity_record_no_lock(e.entity).matrix.as<scalar>();
                    for (auto const& v : filter.mesh->vertices)
                    {
                        auto const cv = transformation * v.as<scalar>();
                        bounds = bounds ? std::make_pair(bounds->first.min(cv), bounds->second.max(cv)) : std::make_pair(cv, cv);
                    }
                }
            }
            if (!bounds)
                return;
            rect const region{ point{ bounds->first.x, bounds->first.y }, size{ bounds->second.x - bounds->first.x, bounds->second.y - bounds->first.y } };
            // a diffuse glow: the blurred emission at the glow's intensity (not glow_gain's, which saturates it into an opaque core),
            // so translucent around the (solid) emissive primitives themselves
            auto glow = blur_filter::glow(region, iGlowExtent * iLastScale2D, 1.0, 1u, blending_mode::Filter, blending_mode::Lighten);
            glow.gain = iGlowIntensity;
            // n.b. single sampled buffers: multisampling them would only multiply the filter's cost (it is shaded per sample) for edges
            // that are blurred anyway
            scoped_filter<blur_filter> filter{ aGc, glow, true, texture_sampling::Normal };
            filter.front_buffer().clear_depth_buffer(reversed_depth() ? 0.0 : 1.0);
            filter.front_buffer().draw_entities(*iGlowEcs, 0, *entity_transformation(), reversed_depth());
        });
    }

    sg::index scene_graph_canvas::entity_node(entity_id aEntity) const
    {
        for (auto const& e : iEntities)
            if (e.entity == aEntity)
                return e.node;
        for (auto const& e : iColliderEntities)
            if (e.entity == aEntity)
                return e.node;
        return sg::invalid_index;
    }

    scalar scene_graph_canvas::glow_extent() const
    {
        return iGlowExtent;
    }

    scalar scene_graph_canvas::glow_intensity() const
    {
        return iGlowIntensity;
    }

    void scene_graph_canvas::set_glow(scalar aExtent, scalar aIntensity)
    {
        iGlowExtent = aExtent;
        iGlowIntensity = aIntensity;
        rebuild();
    }

    void scene_graph_canvas::destroy_entities()
    {
        for (auto const& e : iEntities)
            ecs().destroy_entity(e.entity);
        iEntities.clear();
        for (auto const& e : iGlowEntities)
            iGlowEcs->destroy_entity(e.entity);
        iGlowEntities.clear();
        for (auto const& e : iColliderEntities)
            ecs().destroy_entity(e.entity);
        iColliderEntities.clear();
        iBounds = std::nullopt;
    }

    sg::index scene_graph_canvas::scene_index() const
    {
        if (!has_graph())
            return sg::invalid_index;
        if (iScene != sg::invalid_index)
            return iScene < graph().scene_count() ? iScene : sg::invalid_index;
        return graph().active_scene();
    }

    sg::index scene_graph_canvas::find_camera_node(std::vector<std::optional<mat44>> const& aWorld) const
    {
        if (iCameraNode != sg::invalid_index)
            return iCameraNode < aWorld.size() && aWorld[iCameraNode] && graph().node(iCameraNode).has_camera() &&
                graph().node(iCameraNode).camera() < graph().camera_count() ? iCameraNode : sg::invalid_index;
        for (sg::index n = 0u; n < aWorld.size(); ++n)
            if (aWorld[n] && graph().node(n).has_camera() && graph().node(n).camera() < graph().camera_count())
                return n;
        return sg::invalid_index;
    }

    void scene_graph_canvas::build()
    {
        destroy_entities();
        iBuiltRevision = has_graph() ? std::optional<std::uint64_t>{ graph().revision() } : std::nullopt;
        iBuiltMeshes.clear();
        auto const scene = scene_index();
        if (scene == sg::invalid_index)
            return;
        neolib::scoped_flag building{ iBuilding };
        iBuildSteps = 0u;
        iBuildStepCount = graph().node_count() + graph().image_count();
        auto const world = sg::world_transformations(graph(), scene);
        iBuiltMeshes.assign(graph().node_count(), sg::invalid_index);
        for (sg::index n = 0u; n < graph().node_count(); ++n)
        {
            build_node(n, world[n]);
            build_step();
        }
        build_colliders(world);
        iBuildSteps = iBuildStepCount;
        Building.trigger(iBuildSteps, iBuildStepCount);
    }

    void scene_graph_canvas::build_step()
    {
        if (!iBuilding)
            return;
        iBuildSteps = std::min(iBuildSteps + 1u, iBuildStepCount);
        Building.trigger(iBuildSteps, iBuildStepCount);
    }

    void scene_graph_canvas::build_colliders(std::vector<std::optional<mat44>> const& aWorld)
    {
        for (auto const& e : iColliderEntities)
            ecs().destroy_entity(e.entity);
        iColliderEntities.clear();
        auto const& g = graph();
        if (g.dimension() == sg::dimension::Two)
            return;
        // (an infinite plane: a box as far as the collision detector's octree reaches, see aabb_octree)
        constexpr float Far = 4096.0f;
        for (sg::index n = 0u; n < g.node_count() && n < aWorld.size(); ++n)
        {
            if (!aWorld[n])
                continue;
            for (auto const& shape : scene_colliders(g, n, aWorld))
            {
                if (shape.node >= aWorld.size() || !aWorld[shape.node] || shape.points.empty())
                    continue;
                box_collider_3d collider{ SceneColliderMask };
                for (auto const& point : shape.points)
                    collider.hull.push_back(point.as<float>());
                collider.radius = static_cast<float>(shape.radius);
                switch (shape.type)
                {
                case scene_collider::kind::Box:
                    collider.shape = collider_shape::Box;
                    break;
                case scene_collider::kind::Sphere:
                case scene_collider::kind::Capsule:
                case scene_collider::kind::Convex:
                    collider.shape = collider_shape::Hull;
                    break;
                case scene_collider::kind::Cylinder:
                    collider.shape = collider_shape::Cylinder;
                    break;
                case scene_collider::kind::Plane:
                    {
                        collider.shape = collider_shape::Box;
                        auto const point = collider.hull[0];
                        collider.hull.clear();
                        collider.hull.push_back(point + vec3f{ -Far, shape.doubleSided ? -0.0005f : -Far, -Far });
                        collider.hull.push_back(point + vec3f{ Far, shape.doubleSided ? 0.0005f : 0.0f, Far });
                    }
                    break;
                case scene_collider::kind::Triangles:
                    collider.shape = collider_shape::Triangles;
                    break;
                }
                collider.transformation = aWorld[shape.node]->as<float>();
                ecs().component<box_collider_3d>();
                auto const entity = ecs().create_entity(scene_graph_collider_archetype(ecs()), std::move(collider));
                iColliderEntities.push_back(collider_entity{ entity, n, shape.node });
            }
        }
    }

    void scene_graph_canvas::build_node(sg::index aNode, std::optional<mat44> const& aWorld)
    {
        auto const& g = graph();
        bool const twoD = (g.dimension() == sg::dimension::Two);
        auto const n = aNode;
        iBuiltMeshes[n] = g.node(n).has_mesh() ? g.node(n).mesh() : sg::invalid_index;
        // the node's existing entities (when its mesh has changed, see update_entities): reused in order, their components replaced,
        // so that entities are stable (and keep their drawing order); any not needed by the new mesh are destroyed
        std::vector<primitive_entity> existing;
        std::vector<primitive_entity> existingGlow;
        auto const take_existing = [n](std::vector<primitive_entity>& aFrom, std::vector<primitive_entity>& aTo)
        {
            auto const nodeEntities = std::stable_partition(aFrom.begin(), aFrom.end(), [n](primitive_entity const& e) { return e.node != n; });
            aTo.assign(std::make_move_iterator(nodeEntities), std::make_move_iterator(aFrom.end()));
            aFrom.erase(nodeEntities, aFrom.end());
        };
        take_existing(iEntities, existing);
        take_existing(iGlowEntities, existingGlow);
        std::size_t reused = 0u;
        std::size_t reusedGlow = 0u;
        auto const stable_entity = [](i_ecs& aEcs, renderable_entity_archetype const& aArchetype, std::vector<primitive_entity> const& aExisting,
            std::size_t& aReused, auto&&... aComponents) -> entity_id
        {
            if (aReused == aExisting.size())
                return aEcs.create_entity(aArchetype, std::forward<decltype(aComponents)>(aComponents)...);
            auto const entity = aExisting[aReused++].entity;
            {
                scoped_component_data_lock<std::decay_t<decltype(aComponents)>..., mesh_render_cache> lock{ aEcs };
                aEcs.populate(entity, std::forward<decltype(aComponents)>(aComponents)...);
                // n.b. dirty (not invalid): its cached vertices are reused (or reclaimed) when it is next drawn
                set_render_cache_dirty(aEcs, entity);
            }
            return entity;
        };
        if (aWorld && g.node(n).has_mesh() && g.node(n).mesh() < g.mesh_count())
        {
            auto const& mesh = g.mesh(g.node(n).mesh());
            for (std::uint32_t p = 0u; p < mesh.primitive_count(); ++p)
            {
                auto const& primitive = mesh.primitive(p);
                primitive_entity newEntity{};
                game::mesh localMesh;
                // base colour texture
                sg::index textureImage = sg::invalid_index;
                std::uint32_t texCoord = 0u;
                auto sampling = texture_sampling::NormalMipmap;
                if (primitive.has_material() && primitive.material() < g.material_count())
                {
                    auto const& reference = g.material(primitive.material()).pbr_metallic_roughness().base_color_texture();
                    if (reference.has_texture() && reference.texture() < g.texture_count() && g.texture(reference.texture()).has_source())
                    {
                        auto const& texture = g.texture(reference.texture());
                        textureImage = texture.source();
                        texCoord = static_cast<std::uint32_t>(reference.tex_coord());
                        if (texture.has_sampler() && texture.sampler() < g.sampler_count() &&
                            g.sampler(texture.sampler()).mag_filter() == sg::mag_filter::NEAREST)
                            sampling = texture_sampling::Nearest;
                    }
                }
                try
                {
                    if (!sg::to_ecs_mesh(g, primitive, localMesh, texCoord) || localMesh.faces.empty())
                        continue;
                }
                catch (std::exception const&)
                {
                    continue; // malformed primitive: skip it
                }
                std::optional<game::texture> texture;
                if (textureImage != sg::invalid_index && localMesh.uv.size() == localMesh.vertices.size())
                    texture = load_texture(textureImage, sampling);
                // the rest of the material, for physically based shading (its textures, which use the base colour texture's
                // coordinates, are only loaded if it is used); n.b. no material: the glTF default material
                game::pbr_material pbr;
                if (primitive.has_material() && primitive.material() < g.material_count())
                {
                    auto const& material = g.material(primitive.material());
                    pbr.metallic = material.pbr_metallic_roughness().metallic_factor();
                    pbr.roughness = material.pbr_metallic_roughness().roughness_factor();
                    pbr.normalScale = material.normal_texture().scale();
                    pbr.occlusionStrength = material.occlusion_texture().strength();
                    pbr.emissive = material.emissive_factor();
                    if (material.alpha_mode() == sg::alpha_mode::Mask)
                        pbr.alphaCutoff = material.alpha_cutoff();
                    pbr.doubleSided = material.double_sided();
                    // the textures' wrapping: that of the base colour texture's sampler (else the first other texture's)
                    auto const to_texture_wrap = [](sg::wrapping_mode aMode)
                    {
                        switch (aMode)
                        {
                        case sg::wrapping_mode::CLAMP_TO_EDGE:
                            return texture_wrap::ClampToEdge;
                        case sg::wrapping_mode::MIRRORED_REPEAT:
                            return texture_wrap::MirroredRepeat;
                        case sg::wrapping_mode::REPEAT:
                        default:
                            return texture_wrap::Repeat;
                        }
                    };
                    for (auto const* reference : std::initializer_list<sg::i_texture_reference const*>{
                        &material.pbr_metallic_roughness().base_color_texture(), &material.pbr_metallic_roughness().metallic_roughness_texture(),
                        &material.normal_texture(), &material.occlusion_texture(), &material.emissive_texture() })
                        if (reference->has_texture() && reference->texture() < g.texture_count())
                        {
                            auto const& textureInfo = g.texture(reference->texture());
                            if (textureInfo.has_sampler() && textureInfo.sampler() < g.sampler_count())
                            {
                                pbr.wrapS = to_texture_wrap(g.sampler(textureInfo.sampler()).wrap_S());
                                pbr.wrapT = to_texture_wrap(g.sampler(textureInfo.sampler()).wrap_T());
                            }
                            break;
                        }
                    auto const pbr_texture = [&](sg::i_texture_reference const& aReference) -> std::optional<game::texture>
                    {
                        if (iLightingModel != scene_lighting::PhysicallyBased || !aReference.has_texture() || aReference.texture() >= g.texture_count() ||
                            !g.texture(aReference.texture()).has_source() || localMesh.uv.size() != localMesh.vertices.size())
                            return std::nullopt;
                        auto const& textureInfo = g.texture(aReference.texture());
                        auto textureSampling = texture_sampling::NormalMipmap;
                        if (textureInfo.has_sampler() && textureInfo.sampler() < g.sampler_count() &&
                            g.sampler(textureInfo.sampler()).mag_filter() == sg::mag_filter::NEAREST)
                            textureSampling = texture_sampling::Nearest;
                        return load_texture(textureInfo.source(), textureSampling);
                    };
                    pbr.metallicRoughnessTexture = pbr_texture(material.pbr_metallic_roughness().metallic_roughness_texture());
                    pbr.normalTexture = pbr_texture(material.normal_texture());
                    pbr.occlusionTexture = pbr_texture(material.occlusion_texture());
                    pbr.emissiveTexture = pbr_texture(material.emissive_texture());
                    pbr.baseColorCoordinateTransform = material.pbr_metallic_roughness().base_color_texture().transform();
                    pbr.metallicRoughnessCoordinateTransform = material.pbr_metallic_roughness().metallic_roughness_texture().transform();
                    pbr.normalCoordinateTransform = material.normal_texture().transform();
                    pbr.occlusionCoordinateTransform = material.occlusion_texture().transform();
                    pbr.emissiveCoordinateTransform = material.emissive_texture().transform();
                }
                newEntity.node = n;
                newEntity.color = sg::base_color(g, primitive);
                newEntity.doubleSided = twoD || (primitive.has_material() && primitive.material() < g.material_count() &&
                    g.material(primitive.material()).double_sided());
                for (auto const& v : localMesh.vertices)
                {
                    auto const wv = *aWorld * v.as<scalar>();
                    if (!iBounds)
                        iBounds.emplace(wv, wv);
                    else
                        iBounds = std::make_pair(iBounds->first.min(wv), iBounds->second.max(wv));
                }
                // vertices are cached in model space and transformed (and skinned) on the GPU
                model_transformation modelTransformation{ aWorld->as<float>() };
                // the primitive's own normals for lighting (if it has none they are calculated from its faces when drawn)
                if (primitive.attributes().has_attribute(sg::vertex_attribute::NORMAL))
                {
                    try
                    {
                        std::uint32_t components = 0u;
                        auto const normals = sg::read_accessor(g, primitive.attributes().attribute(sg::vertex_attribute::NORMAL), components);
                        if (components == 3u && normals.size() == localMesh.vertices.size() * 3u)
                        {
                            modelTransformation.vertexNormals.reserve(localMesh.vertices.size());
                            for (std::size_t v = 0u; v < localMesh.vertices.size(); ++v)
                                modelTransformation.vertexNormals.push_back(vec3f{ 
                                    static_cast<float>(normals[v * 3u]), static_cast<float>(normals[v * 3u + 1u]), static_cast<float>(normals[v * 3u + 2u]) });
                        }
                    }
                    catch (std::exception const&)
                    {
                        modelTransformation.vertexNormals.clear();
                    }
                }
                // emissive primitives lit per vertex: unlit (zero normals) with the emission added to the base colour (physically
                // based shading adds the emission itself)
                if (iLightingModel != scene_lighting::PhysicallyBased && pbr.emissive != vec3{})
                {
                    auto const base = newEntity.color.to_linear();
                    newEntity.color = neogfx::color::from_linear(linear_color{ vec4{
                        std::min(base.red<scalar>() + pbr.emissive.x, 1.0),
                        std::min(base.green<scalar>() + pbr.emissive.y, 1.0),
                        std::min(base.blue<scalar>() + pbr.emissive.z, 1.0), 1.0 } }).with_alpha(newEntity.color.alpha());
                    modelTransformation.vertexNormals.assign(localMesh.vertices.size(), vec3f{});
                }
                if (g.node(n).has_skin() && g.node(n).skin() < g.skin_count())
                {
                    try
                    {
                        if (sg::skin_weights(g, primitive, modelTransformation.vertexJoints, modelTransformation.vertexWeights) &&
                            modelTransformation.vertexJoints.size() == localMesh.vertices.size())
                        {
                            newEntity.skin = g.node(n).skin();
                        }
                        else
                        {
                            modelTransformation.vertexJoints.clear();
                            modelTransformation.vertexWeights.clear();
                        }
                    }
                    catch (std::exception const&)
                    {
                        modelTransformation.vertexJoints.clear();
                        modelTransformation.vertexWeights.clear();
                    }
                }
                if (twoD)
                {
                    // an emissive primitive glows: drawn again, in its emissive colour, on the glow ECS (see init)
                    if (iGlowExtent > 0.0 && pbr.emissive != vec3{})
                    {
                        if (!iGlowEcs)
                        {
                            iGlowEcs = std::make_shared<game::ecs>(ecs_flags::Default | ecs_flags::NoThreads);
                            iGlowEcs->component<mesh_filter>();
                            iGlowEcs->component<mesh_renderer>();
                            iGlowEcs->component<mesh_render_cache>();
                        }
                        primitive_entity glowEntity = newEntity;
                        glowEntity.color = neogfx::color::from_linear(linear_color{ vec4{
                            std::min(pbr.emissive.x, 1.0), std::min(pbr.emissive.y, 1.0), std::min(pbr.emissive.z, 1.0), 1.0 } });
                        glowEntity.entity = stable_entity(*iGlowEcs, scene_graph_primitive_archetype(*iGlowEcs), existingGlow, reusedGlow,
                            mesh_filter{ {}, localMesh, {} },
                            mesh_renderer{ material{ to_ecs_component(glowEntity.color) } },
                            model_transformation{ modelTransformation.matrix });
                        iGlowEntities.push_back(std::move(glowEntity));
                    }
                    // pickable (see canvas::EntityClicked and entity_node): its collider's transformation (to canvas coordinates) is
                    // set by update_entities
                    box_collider_2d collider{ 0x1ull, { localMesh.vertices.begin(), localMesh.vertices.end() } };
                    newEntity.entity = stable_entity(ecs(), scene_graph_primitive_2d_archetype(ecs()), existing, reused,
                        mesh_filter{ {}, std::move(localMesh), {} },
                        mesh_renderer{ material{ to_ecs_component(newEntity.color), {}, {}, texture, {}, {}, false, pbr } },
                        std::move(modelTransformation),
                        std::move(collider));
                }
                else
                    newEntity.entity = stable_entity(ecs(), scene_graph_primitive_archetype(ecs()), existing, reused,
                        mesh_filter{ {}, std::move(localMesh), {} },
                        mesh_renderer{ material{ to_ecs_component(newEntity.color), {}, {}, texture, {}, {}, false, pbr } },
                        std::move(modelTransformation));
                iEntities.push_back(std::move(newEntity));
            }
        }
        for (; reused < existing.size(); ++reused)
            ecs().destroy_entity(existing[reused].entity);
        for (; reusedGlow < existingGlow.size(); ++reusedGlow)
            iGlowEcs->destroy_entity(existingGlow[reusedGlow].entity);
    }

    void scene_graph_canvas::update_entities()
    {
        // (drawn while being built (see build_entities): with the entities made so far)
        if (iBuilding)
            return;
        if (!has_graph())
        {
            if (!iEntities.empty())
                destroy_entities();
            set_entity_transformation({});
            return;
        }
        if (iBuiltRevision != graph().revision())
            build();
        else if (scene_index() != sg::invalid_index)
        {
            // the nodes whose meshes have changed (n.b. that doesn't change the graph's revision): their entities updated
            std::optional<std::vector<std::optional<mat44>>> world;
            for (sg::index n = 0u; n < graph().node_count() && n < iBuiltMeshes.size(); ++n)
                if (iBuiltMeshes[n] != (graph().node(n).has_mesh() ? graph().node(n).mesh() : sg::invalid_index))
                {
                    if (!world)
                        world = sg::world_transformations(graph(), scene_index());
                    build_node(n, (*world)[n]);
                }
            // (and the colliders, whose shapes may be the meshes')
            if (world)
                build_colliders(*world);
        }
        auto const scene = scene_index();
        if (scene == sg::invalid_index || iEntities.empty())
        {
            set_entity_transformation({});
            return;
        }

        auto const& g = graph();
        bool const twoD = (g.dimension() == sg::dimension::Two);
        auto const world = sg::world_transformations(g, scene);
        // the colliders: where their nodes are
        if (!iColliderEntities.empty())
        {
            scoped_component_data_lock<box_collider_3d> lock{ ecs() };
            auto& colliders = ecs().component<box_collider_3d>();
            for (auto const& e : iColliderEntities)
                if (e.placer < world.size() && world[e.placer])
                    colliders.entity_record_no_lock(e.entity).transformation = world[e.placer]->as<float>();
        }
        auto const extents = client_rect().extents();
        scalar const width = std::max(extents.cx, 1.0);
        scalar const height = std::max(extents.cy, 1.0);
        auto const cameraNode = find_camera_node(world);
        // a directional light in the scene (glTF KHR_lights_punctual) is used in place of light_direction()
        auto const sceneSun = scene_directional_light(g, world);
        vec3 const lightDirection = sceneSun ? sceneSun->first : iLightDirection;

        // entity vertices are cached in model space: the model (or skin joint) matrices, view, projection and
        // lighting are applied on the GPU so the vertices don't change as the scene animates or the camera moves
        {
            scoped_component_data_lock<mesh_renderer, mesh_render_cache, model_transformation> lock{ ecs() };
            auto& renderers = ecs().component<mesh_renderer>();
            auto& cache = ecs().component<mesh_render_cache>();
            auto& models = ecs().component<model_transformation>();
            vec3 const light = lightDirection;
            bool const lit = iLighting && !twoD && iLightingModel != scene_lighting::None;
            if (lit && sceneSun && iLightingModel == scene_lighting::PhysicallyBased)
                service<i_rendering_engine>().default_shader_program().pbr_shader().set_pbr_light_radiance(sceneSun->second);
            service<i_rendering_engine>().default_shader_program().standard_vertex_shader().set_scene_light(
                lit ? std::optional<vec3>{ light } : std::nullopt, lit ? iLightingModel : scene_lighting::None);
            // n.b. the camera position is set when the camera is known (below)
            if (!lit || iLightingModel != scene_lighting::PhysicallyBased)
                service<i_rendering_engine>().default_shader_program().pbr_shader().set_pbr_light(std::nullopt, vec3{});
            // the point lights: at their nodes' (world) positions
            thread_local std::vector<scene_point_light> tPointLights;
            tPointLights.clear();
            if (lit)
                for (auto const& pointLight : iPointLights)
                    if (pointLight.node < world.size() && world[pointLight.node])
                    {
                        auto const& nodeWorld = *world[pointLight.node];
                        tPointLights.push_back(scene_point_light{ vec3{ nodeWorld[3][0], nodeWorld[3][1], nodeWorld[3][2] },
                            pointLight.radiance, pointLight.range, pointLight.castsShadows, pointLight.size });
                    }
            // and the scene's point and spot lights (glTF KHR_lights_punctual; spot lights lit as point lights, without
            // their cones)
            if (lit)
                for (sg::index n = 0u; n < world.size() && n < g.node_count(); ++n)
                    if (world[n] && g.node(n).has_light() && g.node(n).light() < g.light_count())
                    {
                        auto const& sceneLight = g.light(g.node(n).light());
                        if (sceneLight.type() == sg::light_type::Directional)
                            continue;
                        auto const& nodeWorld = *world[n];
                        tPointLights.push_back(scene_point_light{ vec3{ nodeWorld[3][0], nodeWorld[3][1], nodeWorld[3][2] },
                            sceneLight.color() * sceneLight.intensity(), sceneLight.range().has_value() ? sceneLight.range().value() : 0.0, true, 0.0 });
                    }
            service<i_rendering_engine>().default_shader_program().standard_vertex_shader().set_scene_point_lights(tPointLights);
            // n.b. shadows are set when the camera is known (below)
            service<i_rendering_engine>().default_shader_program().pbr_shader().set_pbr_shadows(std::nullopt);
            // n.b. the camera is set when known (below)
            service<i_rendering_engine>().default_shader_program().pbr_shader().set_background(std::nullopt);
            thread_local std::map<sg::index, std::vector<mat44f>> tJointMatrices;
            tJointMatrices.clear();
            for (auto& e : iEntities)
            {
                auto& renderer = renderers.entity_record_no_lock(e.entity);
                bool const visible = world[e.node].has_value() && !(e.node < iHiddenNodes.size() && iHiddenNodes[e.node]);
                if (renderer.render != visible)
                {
                    renderer.render = visible;
                    set_render_cache_dirty_no_lock(cache, e.entity);
                }
                if (!visible)
                    continue;
                auto& model = models.entity_record_no_lock(e.entity);
                auto const transformation = world[e.node]->as<float>();
                if (e.skin != sg::invalid_index)
                {
                    // glTF: a skinned mesh's own node transformation is ignored
                    auto existing = tJointMatrices.find(e.skin);
                    if (existing == tJointMatrices.end())
                    {
                        existing = tJointMatrices.emplace(e.skin, std::vector<mat44f>{}).first;
                        sg::joint_matrices(g, e.skin, world, existing->second);
                    }
                    model.matrix = mat44f::identity();
                    model.joints = existing->second;
                }
                else
                    model.matrix = transformation;
            }
        }
        // the glow entities (2D)
        if (!iGlowEntities.empty())
        {
            scoped_component_data_lock<mesh_renderer, mesh_render_cache, model_transformation> lock{ *iGlowEcs };
            auto& renderers = iGlowEcs->component<mesh_renderer>();
            auto& cache = iGlowEcs->component<mesh_render_cache>();
            auto& models = iGlowEcs->component<model_transformation>();
            for (auto const& e : iGlowEntities)
            {
                auto& renderer = renderers.entity_record_no_lock(e.entity);
                bool const visible = world[e.node].has_value() && !(e.node < iHiddenNodes.size() && iHiddenNodes[e.node]);
                if (renderer.render != visible)
                {
                    renderer.render = visible;
                    set_render_cache_dirty_no_lock(cache, e.entity);
                }
                if (visible)
                    models.entity_record_no_lock(e.entity).matrix = world[e.node]->as<float>();
            }
        }

        if (twoD)
        {
            // view: scene origin (or the fitted bounds centre) at the canvas centre, y up
            mat44 view = mat44::identity();
            scalar scale = iViewScale.value_or(1.0);
            if (cameraNode != sg::invalid_index && g.camera(g.node(cameraNode).camera()).type() == sg::camera_type::Orthographic)
            {
                auto const& camera = g.camera(g.node(cameraNode).camera()).orthographic();
                if (!iViewScale && camera.ymag() > 0.0)
                    scale = (height / 2.0) / camera.ymag();
                view = inverse(*world[cameraNode]);
            }
            else if (!iViewScale && iBounds)
            {
                auto const sceneExtents = iBounds->second - iBounds->first;
                scale = 0.9 * std::min(width / std::max(sceneExtents.x, 1e-9), height / std::max(sceneExtents.y, 1e-9));
                view = translation_matrix(-vec3{ (iBounds->first.x + iBounds->second.x) / 2.0, (iBounds->first.y + iBounds->second.y) / 2.0, 0.0 });
            }
            iLastScale2D = scale * iZoom2D;
            // entity colliders (for picking, see canvas::EntityClicked) are in canvas coordinates as mouse positions are (y down)
            {
                auto const pickView = translation_matrix(vec3{ width / 2.0, height / 2.0, 0.0 }) * scaling_matrix(vec3{ iLastScale2D, -iLastScale2D, 1.0 }) *
                    translation_matrix(vec3{ iPan2D.x, iPan2D.y, 0.0 }) * view;
                scoped_component_data_lock<box_collider_2d> lock{ ecs() };
                auto& colliders = ecs().component<box_collider_2d>();
                for (auto const& e : iEntities)
                    if (world[e.node] && colliders.has_entity_record_no_lock(e.entity))
                        colliders.entity_record_no_lock(e.entity).transformation = (pickView * *world[e.node]).as<float>();
            }
            view = translation_matrix(vec3{ width / 2.0, height / 2.0, 0.0 }) * scaling_matrix(vec3{ iLastScale2D, iLastScale2D, 1.0 }) * 
                translation_matrix(vec3{ iPan2D.x, iPan2D.y, 0.0 }) * view;
            // n.b. only x and y are viewed: z (drawing order) passes through unchanged
            view[0][2] = 0.0;
            view[1][2] = 0.0;
            view[2][2] = 1.0;
            view[3][2] = 0.0;
            cull_faces(face_culling::None);
            set_entity_transformation(view);
            set_reversed_depth(false);
            return;
        }

        // 3D
        mat44 cameraWorld;
        mat44 projection;
        scalar const aspectRatio = width / height;
        vec3 centre;
        scalar radius = 1.0;
        if (iBounds)
        {
            centre = (iBounds->first + iBounds->second) / 2.0;
            radius = std::max((iBounds->second - iBounds->first).magnitude() / 2.0, 1e-3);
        }
        if (cameraNode != sg::invalid_index)
        {
            cameraWorld = *world[cameraNode];
            auto const& camera = g.camera(g.node(cameraNode).camera());
            if (camera.type() == sg::camera_type::Perspective)
            {
                iLastYfov = camera.perspective().yfov();
                projection = perspective_matrix(aspectRatio, camera.perspective().yfov(), camera.perspective().znear(), 
                    camera.perspective().zfar().has_value() ? std::optional<scalar>{ camera.perspective().zfar().value() } : std::nullopt);
            }
            else
            {
                iLastYfov = to_rad(45.0);
                projection = orthographic_matrix(camera.orthographic().ymag() * aspectRatio, camera.orthographic().ymag(), 
                    camera.orthographic().znear(), camera.orthographic().zfar());
            }
        }
        else
        {
            // default camera framing the scene's bounds (as built)
            iLastYfov = to_rad(45.0);
            auto const eye = centre + vec3{ 0.5, 0.6, 1.0 }.normalized() * (radius / std::sin(iLastYfov / 2.0));
            cameraWorld = sg::i_node::to_matrix(sg::i_node::trs_transform{ eye, sg::scene_graph_3d::look_at(eye, centre) });
            projection = perspective_matrix(aspectRatio, iLastYfov, radius * 0.05, radius * 10.0);
        }
        if (iCameraView)
        {
            // the owner's camera
            cameraWorld = iCameraView->world;
            iLastYfov = iCameraView->yfov;
            projection = camera_view_projection(*iCameraView, aspectRatio);
        }
        else if (iOrbit)
        {
            // mouse controlled camera: the projection is kept (but for the default camera's clipping planes)
            cameraWorld = orbit_camera_world(*iOrbit);
            if (cameraNode == sg::invalid_index)
                projection = perspective_matrix(aspectRatio, iLastYfov, std::max(iOrbit->distance * 0.01, 1e-6), 
                    iOrbit->distance + (iOrbit->target - centre).magnitude() + radius * 4.0);
        }
        iLastCameraWorld = cameraWorld;
        iLastProjection = projection;
        // the point lights that can light what is in view: those whose reach (range) meets the view (a light beyond it lights
        // nothing that can be seen, and its shadows (six shadow maps) are the costliest thing drawn)
        {
            auto& vertexShader = service<i_rendering_engine>().default_shader_program().standard_vertex_shader();
            thread_local std::vector<scene_point_light> tInView;
            tInView.clear();
            mat44 const clip = projection * inverse(cameraWorld);
            vec3 const eye{ cameraWorld[3][0], cameraWorld[3][1], cameraWorld[3][2] };
            vec3 const forward = -vec3{ cameraWorld[2][0], cameraWorld[2][1], cameraWorld[2][2] }.normalized();
            auto const row = [&](std::uint32_t r) { return vec4{ clip[0][r], clip[1][r], clip[2][r], clip[3][r] }; };
            vec4 const sides[] = { row(3) + row(0), row(3) - row(0), row(3) + row(1), row(3) - row(1) };
            for (auto const& light : vertexShader.scene_point_lights())
            {
                bool inView = light.range <= 0.0 || (light.position - eye).dot(forward) >= -light.range;
                for (auto const& side : sides)
                {
                    if (!inView)
                        break;
                    vec3 const normal{ side.x, side.y, side.z };
                    auto const length = normal.magnitude();
                    inView = length <= 0.0 || light.range <= 0.0 || (normal.dot(light.position) + side.w) / length >= -light.range;
                }
                if (inView)
                    tInView.push_back(light);
            }
            if (tInView.size() != vertexShader.scene_point_lights().size())
                vertexShader.set_scene_point_lights(tInView);
        }
        if (iLighting && iLightingModel == scene_lighting::PhysicallyBased && iShadows && iBounds)
            service<i_rendering_engine>().default_shader_program().pbr_shader().set_pbr_shadows(
                shadow_bounds(centre, radius * 1.1 /* (room for animation) */, cameraWorld, projection, iShadowAlgorithm, iShadowDistance, 
                    iShadowCascadeUniformity));
        if (iEnvironmentBackground)
            service<i_rendering_engine>().default_shader_program().pbr_shader().set_background(
                pbr_background{ *iEnvironmentBackground, iEnvironmentBackgroundBlur, inverse(projection * inverse(cameraWorld)) });
        if (iLighting && iLightingModel == scene_lighting::PhysicallyBased)
            service<i_rendering_engine>().default_shader_program().pbr_shader().set_pbr_light(
                lightDirection, vec3{ cameraWorld[3][0], cameraWorld[3][1], cameraWorld[3][2] });
        // NDC to canvas coordinates (y up): affine, so it composes with the projection ahead of the GPU's perspective divide.
        // The depth (the rendering engine's scene depth):
        // - Standard: nearer is greater z (on the canvas, mapped by the logical coordinates' projection);
        // - Reversed: reversed depth (see i_graphics_context::draw_entities), passed through: the projection's depth row made 
        //   (w - z) / 2, so OpenGL's -w (the near plane) to w (the far plane) becomes w (the near plane) to 0 (the far plane)
        bool const reversedDepth = service<i_rendering_engine>().scene_depth() == scene_depth::Reversed;
        mat44 depthProjection = projection;
        if (reversedDepth)
            for (std::uint32_t column = 0u; column < 4u; ++column)
                depthProjection[column][2] = (projection[column][3] - projection[column][2]) / 2.0;
        mat44 viewport = mat44::identity();
        viewport[0][0] = width / 2.0;
        viewport[1][1] = height / 2.0;
        if (!reversedDepth)
            viewport[2][2] = -0.45 * std::max(width, height);
        viewport[3][0] = width / 2.0;
        viewport[3][1] = height / 2.0;
        bool doubleSided = false;
        for (auto const& e : iEntities)
            doubleSided = doubleSided || e.doubleSided;
        cull_faces(doubleSided ? face_culling::None : face_culling::Back);
        set_entity_transformation(viewport * depthProjection * inverse(cameraWorld));
        set_reversed_depth(reversedDepth);
    }

    bool scene_graph_canvas::mouse_camera_control() const
    {
        return iMouseCameraControl;
    }

    void scene_graph_canvas::set_mouse_camera_control(bool aEnable)
    {
        iMouseCameraControl = aEnable;
        iDragButton = std::nullopt;
    }

    std::optional<scene_graph_canvas::camera_view> const& scene_graph_canvas::camera_view_override() const
    {
        return iCameraView;
    }

    void scene_graph_canvas::set_camera_view(std::optional<camera_view> const& aView)
    {
        iCameraView = aView;
        update();
    }

    bool scene_graph_canvas::update(const rect& aUpdateRect)
    {
        if (iAnimating)
            return false;
        return canvas::update(aUpdateRect);
    }

    mat44 const& scene_graph_canvas::last_camera_world() const
    {
        return iLastCameraWorld;
    }

    mat44 const& scene_graph_canvas::last_projection() const
    {
        return iLastProjection;
    }

    mat44 scene_graph_canvas::camera_view_projection(camera_view const& aView, scalar aAspectRatio)
    {
        if (aView.ymag)
            return orthographic_matrix(*aView.ymag * aAspectRatio, *aView.ymag, aView.znear, aView.zfar);
        return perspective_matrix(aAspectRatio, aView.yfov, aView.znear, aView.zfar);
    }

    std::optional<std::pair<vec3, vec3>> scene_graph_canvas::ray(point const& aPosition) const
    {
        auto const extents = client_rect().extents();
        scalar const width = std::max(extents.cx, 1.0);
        scalar const height = std::max(extents.cy, 1.0);
        auto const& world = iCameraView ? iCameraView->world : iLastCameraWorld;
        auto const projection = iCameraView ? camera_view_projection(*iCameraView, width / height) : iLastProjection;
        if (projection[0][0] == 0.0 || projection[1][1] == 0.0)
            return {};
        // normalized device coordinates (y up)
        scalar const x = aPosition.x / width * 2.0 - 1.0;
        scalar const y = 1.0 - aPosition.y / height * 2.0;
        vec3 origin;
        vec3 direction;
        if (projection[2][3] == -1.0)
        {
            // perspective: from the eye
            direction = vec3{ x / projection[0][0], y / projection[1][1], -1.0 };
        }
        else
        {
            // orthographic: parallel to the camera's -z
            origin = vec3{ (x - projection[3][0]) / projection[0][0], (y - projection[3][1]) / projection[1][1], 0.0 };
            direction = vec3{ 0.0, 0.0, -1.0 };
        }
        auto const transform_point = [&](vec3 const& p)
        {
            return vec3{
                world[0][0] * p.x + world[1][0] * p.y + world[2][0] * p.z + world[3][0],
                world[0][1] * p.x + world[1][1] * p.y + world[2][1] * p.z + world[3][1],
                world[0][2] * p.x + world[1][2] * p.y + world[2][2] * p.z + world[3][2] };
        };
        auto const worldOrigin = transform_point(origin);
        auto const worldDirection = transform_point(origin + direction) - worldOrigin;
        if (worldDirection.magnitude() == 0.0)
            return {};
        return std::make_pair(worldOrigin, worldDirection.normalized());
    }

    std::optional<point> scene_graph_canvas::project(vec3 const& aPoint) const
    {
        auto const extents = client_rect().extents();
        scalar const width = std::max(extents.cx, 1.0);
        scalar const height = std::max(extents.cy, 1.0);
        auto const& world = iCameraView ? iCameraView->world : iLastCameraWorld;
        auto const projection = iCameraView ? camera_view_projection(*iCameraView, width / height) : iLastProjection;
        auto const view = inverse(world);
        vec4 const p{ aPoint.x, aPoint.y, aPoint.z, 1.0 };
        auto const multiply = [](mat44 const& m, vec4 const& v)
        {
            return vec4{
                m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z + m[3][0] * v.w,
                m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z + m[3][1] * v.w,
                m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z + m[3][2] * v.w,
                m[0][3] * v.x + m[1][3] * v.y + m[2][3] * v.z + m[3][3] * v.w };
        };
        auto const clip = multiply(projection, multiply(view, p));
        if (clip.w <= 1e-9)
            return {};
        return point{ (clip.x / clip.w + 1.0) / 2.0 * width, (1.0 - clip.y / clip.w) / 2.0 * height };
    }

    void scene_graph_canvas::reset_view()
    {
        iOrbit = std::nullopt;
        iPan2D = vec2{};
        iZoom2D = 1.0;
        update();
    }

    std::optional<game::texture> scene_graph_canvas::load_texture(sg::index aImage, texture_sampling aSampling)
    {
        auto const key = std::make_pair(aImage, aSampling);
        auto existing = iTextures.find(key);
        if (existing != iTextures.end())
            return existing->second;
        auto& result = iTextures[key];
        try
        {
            std::vector<std::byte> data;
            if (!sg::image_data(graph(), aImage, data))
                return result;
            // the encoded image is registered as a resource keyed by its content so that neogfx::image can decode it
            auto const hash = std::hash<std::string_view>{}(std::string_view{ reinterpret_cast<char const*>(data.data()), data.size() });
            std::string const uri = ":/neogfx/scene_graph/image/" + std::to_string(hash) + "_" + std::to_string(data.size());
            service<i_resource_manager>().add_resource(uri, data.data(), data.size());
            neogfx::image image{ string{ uri }, 1.0, aSampling };
            if (!image.error() && !image.is_empty() && image.extents().cx > 0.0 && image.extents().cy > 0.0)
                result = to_ecs_component(image);
        }
        catch (std::exception const&)
        {
            // unsupported image format (only PNG and JPEG are decoded): untextured
        }
        build_step();
        return result;
    }

    mat44 scene_graph_canvas::orbit_camera_world(orbit_camera const& aOrbit)
    {
        auto const eye = aOrbit.target + vec3{ 
            std::cos(aOrbit.pitch) * std::sin(aOrbit.yaw), 
            std::sin(aOrbit.pitch), 
            std::cos(aOrbit.pitch) * std::cos(aOrbit.yaw) } * aOrbit.distance;
        return sg::i_node::to_matrix(sg::i_node::trs_transform{ eye, sg::scene_graph_3d::look_at(eye, aOrbit.target) });
    }

    void scene_graph_canvas::begin_orbit()
    {
        if (iOrbit)
            return;
        // seed from the camera last drawn with: orbit about the point it looks at nearest the scene's centre
        vec3 const eye{ iLastCameraWorld[3][0], iLastCameraWorld[3][1], iLastCameraWorld[3][2] };
        vec3 forward{ -iLastCameraWorld[2][0], -iLastCameraWorld[2][1], -iLastCameraWorld[2][2] };
        forward = forward.magnitude() > 0.0 ? forward.normalized() : vec3{ 0.0, 0.0, -1.0 };
        vec3 centre;
        scalar radius = 1.0;
        if (iBounds)
        {
            centre = (iBounds->first + iBounds->second) / 2.0;
            radius = std::max((iBounds->second - iBounds->first).magnitude() / 2.0, 1e-3);
        }
        auto distance = (centre - eye).dot(forward);
        if (distance <= radius * 0.1)
            distance = radius * 2.0;
        orbit_camera orbit;
        orbit.distance = distance;
        orbit.target = eye + forward * distance;
        auto const offset = (eye - orbit.target) / distance;
        orbit.pitch = std::asin(std::clamp(offset.y, -1.0, 1.0));
        orbit.yaw = std::atan2(offset.x, offset.z);
        iOrbit = orbit;
    }

    bool scene_graph_canvas::mouse_wheel_scrolled(mouse_wheel aWheel, const point& aPosition, delta aDelta, key_modifier aKeyModifier)
    {
        if (!iMouseCameraControl || !has_graph() || aWheel != mouse_wheel::Vertical || aDelta.dy == 0.0)
            return canvas::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
        if (graph().dimension() == sg::dimension::Two)
            iZoom2D = std::clamp(iZoom2D * std::pow(1.15, aDelta.dy), 1e-4, 1e4);
        else
        {
            begin_orbit();
            iOrbit->distance = std::clamp(iOrbit->distance * std::pow(0.85, aDelta.dy), 1e-6, 1e9);
        }
        update();
        return true;
    }

    void scene_graph_canvas::mouse_button_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        if (aButton != mouse_button::Middle)
            canvas::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        if (!iMouseCameraControl || !has_graph() || iDragButton)
            return;
        if (aButton == mouse_button::Left || aButton == mouse_button::Right || aButton == mouse_button::Middle)
        {
            iDragButton = aButton;
            iDragPan = aButton != mouse_button::Left || (aKeyModifier & key_modifier::SHIFT) != key_modifier::None;
            iLastMousePosition = aPosition;
            if (!capturing())
                set_capture(capture_reason::MouseEvent, aPosition);
        }
    }

    void scene_graph_canvas::mouse_button_double_clicked(mouse_button aButton, const point& aPosition, key_modifier aKeyModifier)
    {
        canvas::mouse_button_double_clicked(aButton, aPosition, aKeyModifier);
        if (iMouseCameraControl && aButton == mouse_button::Left)
            reset_view();
    }

    void scene_graph_canvas::mouse_button_released(mouse_button aButton, const point& aPosition)
    {
        if (iDragButton == aButton)
        {
            iDragButton = std::nullopt;
            if (capturing())
                release_capture(capture_reason::MouseEvent);
        }
        if (aButton != mouse_button::Middle)
            canvas::mouse_button_released(aButton, aPosition);
    }

    void scene_graph_canvas::mouse_moved(const point& aPosition, key_modifier aKeyModifier)
    {
        canvas::mouse_moved(aPosition, aKeyModifier);
        if (!iDragButton || !iMouseCameraControl || !has_graph())
            return;
        // n.b. mouse positions are y down
        auto const dx = aPosition.x - iLastMousePosition.x;
        auto const dy = aPosition.y - iLastMousePosition.y;
        iLastMousePosition = aPosition;
        if (dx == 0.0 && dy == 0.0)
            return;
        if (graph().dimension() == sg::dimension::Two)
        {
            iPan2D.x += dx / iLastScale2D;
            iPan2D.y -= dy / iLastScale2D;
        }
        else
        {
            begin_orbit();
            if (iDragPan)
            {
                auto const world = orbit_camera_world(*iOrbit);
                vec3 const right{ world[0][0], world[0][1], world[0][2] };
                vec3 const up{ world[1][0], world[1][1], world[1][2] };
                auto const unitsPerPixel = 2.0 * iOrbit->distance * std::tan(iLastYfov / 2.0) / std::max(client_rect().extents().cy, 1.0);
                iOrbit->target = iOrbit->target - right * (dx * unitsPerPixel) + up * (dy * unitsPerPixel);
            }
            else
            {
                iOrbit->yaw -= dx * 0.01;
                iOrbit->pitch = std::clamp(iOrbit->pitch + dy * 0.01, -1.55, 1.55);
            }
        }
        update();
    }
}
