// native_rendering_context.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2015, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/game/i_ecs.hpp>
#include <neogfx/game/entity_info.hpp>
#include <neogfx/game/mesh_filter.hpp>
#include <neogfx/game/animation_filter.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/mesh_renderer.hpp>
#include <neogfx/game/mesh_render_cache.hpp>
#include <neogfx/game/model_transformation.hpp>
#include "native_vertex.hpp"
#include "native_triangle_renderer.hpp"

namespace neogfx
{
    class i_widget;

    class native_rendering_context : public i_rendering_context
    {
    public:
        template <typename Tag = void>
        class standard_batching : public i_vertex_provider
        {
        public:
            standard_batching() :
                iVertexBuffer{ service<i_rendering_engine>().allocate_vertex_buffer(*this) }
            {
            }
            ~standard_batching()
            {
                // n.b. these are function-local statics so can outlive the rendering engine's teardown (which replaces
                // the engine instance and its vertex buffer registry) hence check registration before deallocating
                if (service<i_rendering_engine>().vertex_buffer_allocated(*this))
                    service<i_rendering_engine>().deallocate_vertex_buffer(*this);
            }
        public:
            bool cacheable() const final
            {
                return false;
            }
            const game::component<game::mesh_render_cache>& cache() const final
            {
                throw not_cacheable();
            }
            game::component<game::mesh_render_cache>& cache() final
            {
                throw not_cacheable();
            }
        private:
            i_vertex_buffer& iVertexBuffer;
        };
        class scoped_anti_alias
        {
        public:
            scoped_anti_alias(native_rendering_context& aParent, neogfx::smoothing_mode aNewSmoothingMode) : iParent(aParent), iOldSmoothingMode(aParent.smoothing_mode())
            {
                iParent.set_smoothing_mode(aNewSmoothingMode);
            }
            ~scoped_anti_alias()
            {
                iParent.set_smoothing_mode(iOldSmoothingMode);
            }
        private:
            native_rendering_context& iParent;
            neogfx::smoothing_mode iOldSmoothingMode;
        };
        class disable_anti_alias : public scoped_anti_alias
        {
        public:
            disable_anti_alias(native_rendering_context& aParent) : scoped_anti_alias{ aParent, neogfx::smoothing_mode::None }
            {
            }
        };
        class scoped_multisample
        {
        public:
            scoped_multisample(native_rendering_context& aParent, bool aMultisample) : iParent(aParent), iOldMultiSample(aParent.multisample())
            {
                iParent.set_multisample(aMultisample);
            }
            ~scoped_multisample()
            {
                iParent.set_multisample(iOldMultiSample);
            }
        private:
            native_rendering_context& iParent;
            bool iOldMultiSample;
        };
        class disable_multisample : public scoped_multisample
        {
        public:
            disable_multisample(native_rendering_context& aParent) : scoped_multisample{ aParent, false }
            {
            }
        };
        class scoped_blending_mode
        {
        public:
            scoped_blending_mode(native_rendering_context& aParent, neogfx::blending_mode aBlendigMode) :
                iParent{ aParent }, iPreviousBlendingMode{ aParent.blending_mode() }
            {
                iParent.set_blending_mode(aBlendigMode);
            }
            ~scoped_blending_mode()
            {
                iParent.set_blending_mode(iPreviousBlendingMode);
            }
        private:
            native_rendering_context& iParent;
            neogfx::blending_mode iPreviousBlendingMode;
        };
        class scoped_opacity
        {
        public:
            scoped_opacity(native_rendering_context& aParent, scalar aOpacity) :
                iParent{ aParent }, iPreviousOpacity{ aParent.opacity()}
            {
                iParent.set_opacity(aOpacity);
            }
            ~scoped_opacity()
            {
                iParent.set_opacity(iPreviousOpacity);
            }
        private:
            native_rendering_context& iParent;
            scalar iPreviousOpacity;
        };
        struct draw_glyph
        {
            point origin;
            vec3f point;
            i_glyph_text* glyphText;
            glyph_char const* glyphChar;
            text_format const* appearance;
            bool showMnemonics;
        };
        struct mesh_drawable
        {
            point origin;
            game::mesh_filter const* meshFilter;
            game::animation_filter const* animationFilter;
            game::mesh_renderer const* renderer;
            optional_mat44f transformation;
            game::entity_id entity;
            bool debug = false;
            // GPU model transformation (cached, model space vertices)
            game::model_transformation const* model = nullptr;
            mesh_drawable(
                point const& origin,
                game::mesh_filter const& meshFilter,
                game::mesh_renderer const& renderer,
                optional_mat44f const& transformation = {},
                game::entity_id entity = game::null_entity
            ) :
                origin{ origin },
                meshFilter{ &meshFilter },
                animationFilter{ nullptr },
                renderer{ &renderer },
                transformation{ transformation },
                entity{ entity }
            {}
            mesh_drawable(
                point const& origin,
                game::mesh_filter const& meshFilter,
                game::animation_filter const& animationFilter,
                game::mesh_renderer const& renderer,
                optional_mat44f const& transformation = {},
                game::entity_id entity = game::null_entity
            ) :
                origin{ origin },
                meshFilter{ &meshFilter },
                animationFilter{ &animationFilter },
                renderer{ &renderer },
                transformation{ transformation },
                entity{ entity }
            {
            }
        };
        struct patch_drawable
        {
            struct no_texture : std::logic_error { no_texture() : std::logic_error{ "neogfx::native_rendering_context::patch_drawable::no_texture" } {} };
            static bool has_texture(const game::mesh_renderer& meshRenderer, const game::material& material)
            {
                if (material.texture != std::nullopt)
                    return true;
                else if (material.sharedTexture != std::nullopt)
                    return true;
                else if (meshRenderer.material.texture != std::nullopt)
                    return true;
                else if (meshRenderer.material.sharedTexture != std::nullopt)
                    return true;
                else
                    return false;
            }
            static game::texture const& texture(const game::mesh_renderer& meshRenderer, const game::material& material)
            {
                if (material.texture != std::nullopt)
                    return *material.texture;
                else if (material.sharedTexture != std::nullopt)
                    return **material.sharedTexture;
                else if (meshRenderer.material.texture != std::nullopt)
                    return *meshRenderer.material.texture;
                else if (meshRenderer.material.sharedTexture != std::nullopt)
                    return **meshRenderer.material.sharedTexture;
                else
                    throw no_texture();
            }
            i_vertex_provider* provider;
            struct item
            {
                mesh_drawable* meshDrawable;
                typedef native_vertex_buffer<>::vertex_array vertices;
                vertices::size_type vertexArrayIndexStart;
                vertices::size_type vertexArrayIndexEnd;
                game::material const* material;
                game::faces const* faces;
                item(mesh_drawable& meshDrawable, vertices::size_type vertexArrayIndexStart, vertices::size_type vertexArrayIndexEnd) :
                    meshDrawable{ &meshDrawable }, vertexArrayIndexStart{ vertexArrayIndexStart }, vertexArrayIndexEnd{ vertexArrayIndexEnd }, material{ &meshDrawable.renderer->material }, faces{ nullptr } {}
                item(mesh_drawable& meshDrawable, vertices::size_type vertexArrayIndexStart, vertices::size_type vertexArrayIndexEnd, game::faces const& faces) :
                    meshDrawable{ &meshDrawable }, vertexArrayIndexStart{ vertexArrayIndexStart }, vertexArrayIndexEnd{ vertexArrayIndexEnd }, material{ &meshDrawable.renderer->material }, faces{ &faces } {}
                item(mesh_drawable& meshDrawable, vertices::size_type vertexArrayIndexStart, vertices::size_type vertexArrayIndexEnd, game::material const& material) :
                    meshDrawable{ &meshDrawable }, vertexArrayIndexStart{ vertexArrayIndexStart }, vertexArrayIndexEnd{ vertexArrayIndexEnd }, material{ &material }, faces{ nullptr } {}
                item(mesh_drawable& meshDrawable, vertices::size_type vertexArrayIndexStart, vertices::size_type vertexArrayIndexEnd, game::material const& material, game::faces const& faces) :
                    meshDrawable{ &meshDrawable }, vertexArrayIndexStart{ vertexArrayIndexStart }, vertexArrayIndexEnd{ vertexArrayIndexEnd }, material{ &material }, faces{ &faces } {}
                bool has_texture() const
                {
                    return patch_drawable::has_texture(*meshDrawable->renderer, *material);
                }
                game::texture const& texture() const
                {
                    return patch_drawable::texture(*meshDrawable->renderer, *material);
                }
            };
            std::vector<item> items;
        };
        struct draw_glyph_arrays
        {
            std::vector<point> meshOrigins;
            std::vector<game::mesh_filter> meshFilters;
            std::vector<game::mesh_renderer> meshRenderers;
            std::vector<mesh_drawable> drawables;
        };
        typedef game::scoped_component_data_lock<game::mesh_renderer, game::mesh_render_cache, game::mesh_filter, game::animation_filter, game::rigid_body> ecs_render_lock;
        typedef std::optional<ecs_render_lock> optional_ecs_render_lock;
    public:
        native_rendering_context(const i_render_target& aTarget, blending_mode aBlendingMode = blending_mode::Default);
        native_rendering_context(const i_render_target& aTarget, const i_widget& aWidget, blending_mode aBlendingMode = blending_mode::Default);
        native_rendering_context(const native_rendering_context& aOther);
        ~native_rendering_context();
    public:
        std::unique_ptr<i_rendering_context> clone() const final;
    public:
        i_rendering_engine& rendering_engine() const final;
        const i_render_target& render_target() const final;
        rect rendering_area(bool aConsiderScissor = true) const final;
    public:
        i_rendering_queue& queue() const final;
        i_optimised_rendering_queue const& optimised_queue() const;
        void enqueue(const graphics_operation::operation& aOperation) final;
        void flush() final;
        void flush(graphics_operation::operation_type aOperationType) final;
        void add_filter(i_rendering_context_filter& aFilter) final;
        void remove_filter(i_rendering_context_filter& aFilter) final;
    public:
        bool redirecting() const final;
        point redirect_origin() const final;
        void begin_redirect(i_rendering_context& aRcBase, point const& aOrigin) final;
        void end_redirect() final;
    public:
        neogfx::logical_coordinate_system logical_coordinate_system() const final;
        void set_logical_coordinate_system(neogfx::logical_coordinate_system aSystem);
        neogfx::logical_coordinates logical_coordinates() const final;
        void set_logical_coordinates(const neogfx::logical_coordinates& aCoordinates);
        point origin() const final;
        void set_origin(const point& aOrigin) final;
        vec2 offset() const final;
        void set_offset(const optional_vec2& aOffset) final;
        optional_mat44 transform() const final;
        void set_transform(const optional_mat44& aTransform = {}) final;
        void push_transform(const mat44& aTransform) final;
        void pop_transform() final;
        void blit(const rect& aDestinationRect, const i_texture& aTexture, const rect& aSourceRect, neogfx::blending_mode aBlendingMode) final;
        bool gradient_set() const final;
        void apply_gradients(i_gradient_shader& aShader, std::optional<gradient> const& aBase = {});
        void apply_gradient(i_gradient_shader& aShader) final;
    public:
        bool snap_to_pixel() const;
        void set_snap_to_pixel(bool aSnapToPixel);
        void scissor_on();
        void scissor_off();
        std::optional<rect> const& scissor_rect() const;
        bool multisample() const;
        void set_multisample(bool aMultisample);
        void enable_sample_shading(double aSampleShadingRate);
        void disable_sample_shading();
        neogfx::front_face front_face() const;
        void set_front_face(neogfx::front_face aFrontFace);
        neogfx::face_culling face_culling() const;
        void set_face_culling(neogfx::face_culling aCullinge);
        double opacity() const;
        void set_opacity(double aOpacity);
        neogfx::blending_mode blending_mode() const;
        void set_blending_mode(neogfx::blending_mode aBlendingMode);
        neogfx::smoothing_mode smoothing_mode() const;
        void set_smoothing_mode(neogfx::smoothing_mode aSmoothingMode);
        vec4 gain() const;
        void set_gain(vec4 const& aGain);
        bool logical_operation_active() const;
        void push_logical_operation(logical_operation aLogicalOperation);
        void pop_logical_operation();
        void line_stipple_on(stipple const& aStipple);
        void line_stipple_off();
        void set_gradient(const gradient& aGradient);
        void push_filter_gradient(const gradient& aGradient);
        void pop_filter_gradient();
        void apply_filter_gradient();
        void clear_gradient();
        bool is_subpixel_rendering_on() const;
        void subpixel_rendering_on();
        void subpixel_rendering_off();
        void clear(const color& aColor);
        void clear_depth_buffer(scalar aDepth = 1.0);
        void clear_stencil_buffer();
        void fill_stencil_buffer();
        void enable_stencil_test();
        void disable_stencil_test();
        void enable_stencil_update(std::int32_t aRef);
        void disable_stencil_update();
        void apply_stencil();
        void set_pixel(const render_batch& aSetPixelOps);
        void draw_pixel(const point& aPoint, const color& aColor);
        void draw_pixels(const render_batch& aFillRectOps);
        void draw_line(const point& aFrom, const point& aTo, const pen& aPen);
        void draw_lines(const render_batch& aDrawLineOps);
        void draw_triangles(const render_batch& aDrawTriangleOps);
        void draw_rects(const render_batch& aDrawRectOps);
        void draw_rounded_rects(const render_batch& aDrawRoundedRectOps);
        void draw_ellipse_rects(const render_batch& aDrawEllipseRectOps);
        void draw_checkerboards(const render_batch& aDrawCheckerboardOps);
        void draw_circles(const render_batch& aDrawCircleOps);
        void draw_ellipses(const render_batch& aDrawEllipseOps);
        void draw_pies(const render_batch& aDrawPieOps);
        void draw_arcs(const render_batch& aDrawArcOps);
        void draw_cubic_bezier(const point& aP0, const point& aP1, const point& aP2, const point& aP3, const pen& aPen);
        void draw_path(const ssbo_range& aPath, path_shape aPathShape, const rect aBoundingRect, const pen& aPen, const brush& aFill);
        void draw_shapes(const render_batch& aDrawShapeOps);
        void draw_shape(const game::mesh& aMesh, const vec3& aPosition, const pen& aPen);
        void draw_entities(game::i_ecs& aEcs, game::scene_layer aLayer, const mat44& aTransformation, bool aReversedDepth = false);
        void fill_shape(const game::mesh& aMesh, const vec3& aPosition, const brush& aFill);
        void draw_glyphs(const render_batch& aDrawGlyphOps);
        void draw_glyphs(const draw_glyph* aBegin, const draw_glyph* aEnd);
        void draw_mesh(const game::mesh& aMesh, const game::material& aMaterial, const mat44& aTransformation, const std::optional<game::filter>& aFilter = {});
        void draw_mesh(const game::mesh_filter& aMeshFilter, const game::mesh_renderer& aMeshRenderer, const mat44& aTransformation);
        void draw_meshes(optional_ecs_render_lock& aLock, i_vertex_provider& aVertexProvider, game::scene_layer aLayer, mesh_drawable* aFirst, mesh_drawable* aLast, const mat44& aTransformation);
        void draw_patch(patch_drawable& aPatch, const mat44& aTransformation);
        void draw_scene_meshes(i_vertex_provider& aVertexProvider, game::scene_layer aLayer, mesh_drawable* aFirst, mesh_drawable* aLast, const mat44& aTransformation, std::uint32_t aModelTableBase);
        // the scene meshes' point lights (see i_standard_shader_program::scene_lights) and shadow maps (see i_pbr_shader::set_pbr_shadows);
        // aBounds: the meshes' bounds (their cached vertices', see draw_scene_meshes)
        void draw_scene_lights_and_shadows(i_standard_shader_program& aProgram, native_scene_buffer& aSceneBuffer,
            mesh_drawable const* aDrawables, std::vector<std::optional<native_scene_buffer::mesh_range>> const& aMeshes,
            std::vector<std::optional<std::pair<vec3f, vec3f>>> const& aBounds, std::uint32_t aModelTableBase);
        // the scene's background (see i_pbr_shader::set_background), drawn behind the scene meshes
        void draw_scene_background(i_standard_shader_program& aProgram, optional_mat44 const& aTransformation);
        void draw_texture(const rect& aRect, const i_texture& aTexture, const rect& aTextureRect, const optional_color& aColor = {}, shader_effect aShaderEffect = shader_effect::None);
    public:
        neogfx::subpixel_format subpixel_format() const final;
    private:
        void update_state(queue_batch_item const& aQbi);
        void apply_state();
        bool fast_state_invalid() const;
        bool slow_state_invalid() const;
        void invalidate_fast_state();
        void invalidate_slow_state();
        void validate_fast_state();
        void validate_slow_state();
        bool applying_scissor() const;
        void apply_scissor();
        void apply_scissor(std::optional<rect> const& aScissorRect);
        void apply_logical_operation();
    private:
        static std::atomic<std::uint64_t>& shared_fast_state_generation()
        {
            static std::atomic<std::uint64_t> sGeneration = {};
            return sGeneration;
        }
        static std::atomic<std::uint64_t>& shared_slow_state_generation()
        {
            static std::atomic<std::uint64_t> sGeneration = {};
            return sGeneration;
        }
        template <typename Tag = void>
        static standard_batching<Tag>& as_vertex_provider(native_rendering_context& aContext)
        {
            if (aContext.iTarget.target_type() == render_target_type::Surface)
            {
                constexpr std::size_t RingBufferSize = 3u;
                static standard_batching<Tag> sProvider[RingBufferSize];
                return sProvider[service<i_rendering_engine>().target_activation_counter(render_target_type::Surface) % RingBufferSize];
            }
            else
            {
                constexpr std::size_t RingBufferSize = 3u;
                static standard_batching<Tag> sProvider[RingBufferSize];
                return sProvider[service<i_rendering_engine>().target_activation_counter(render_target_type::Texture) % RingBufferSize];
            }
        }
    private:
        i_rendering_engine& iRenderingEngine;
        const i_render_target& iTarget;
        const i_widget* iWidget;
        bool iInFlush;
        std::vector<i_rendering_context_filter*> iFilters;
        bool iSubpixelRendering;
        std::vector<logical_operation> iLogicalOperationStack;
        std::list<use_shader_program> iShaderProgramStack;
        std::int32_t iScissorCounter = 0;
        bool iApplyingState = false;
        bool iApplyingScissor = false;
        bool iStencilEnabled = false;
        bool iUpdatingStencil = false;
        std::optional<std::int32_t> iStencilRef;
        rendering_context_fast_state iFastState;
        rendering_context_slow_state iSlowState;
        std::uint64_t iSharedFastStateGeneration = 0u;
        std::uint64_t iSharedSlowStateGeneration = 0u;
        font iLastDrawGlyphFallbackFont;
        std::optional<std::uint8_t> iLastDrawGlyphFallbackFontIndex;
        sink iSink;
        optional_vec2 iOffset;
        // each entry is the product of everything pushed up to and including it, so the current
        // transform is simply the back of the stack
        std::vector<mat44> iTransforms;
        bool iSnapToPixel;
        bool iSnapToPixelUsesOffset;
        std::optional<gradient> iGradient;
        std::vector<gradient> iFilterGradients;
        game::i_ecs* iEcs = nullptr;
        i64 iStepTime = 0;
        use_shader_program iUseDefaultShaderProgram; // must be last
    };
}
