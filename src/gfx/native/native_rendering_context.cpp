// native_rendering_context.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2015-2026 Leigh Johnston.  All Rights Reserved.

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

#include <map>

#include <neolib/core/thread_local.hpp>
#include <neolib/app/i_power.hpp>

#include <neogfx/app/i_basic_services.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/gfx/text/glyph_text.hpp>
#include <neogfx/gfx/text/i_emoji_atlas.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gfx/text/i_glyph.hpp>
#include <neogfx/gfx/shapes.hpp>
#include <neogfx/gui/widget/i_widget.hpp>
#include <neogfx/game/rectangle.hpp>
#include <neogfx/game/text_mesh.hpp>
#include <neogfx/game/ecs_helpers.hpp>
#include <neogfx/game/animator.hpp>
#include <neogfx/game/ecs.hpp>
#include <neogfx/hid/i_native_surface.hpp>
#include "i_native_texture.hpp"
#include "i_graphics_backend.hpp"
#include "../text/native/i_native_font_face.hpp"
#include "native_rendering_context.hpp"

namespace neogfx
{
    namespace
    {
        inline bool uv_swap_v(logical_coordinate_system lhs, logical_coordinate_system rhs)
        {
            switch (lhs)
            {
            case neogfx::logical_coordinate_system::AutomaticGame:
                if (rhs == neogfx::logical_coordinate_system::AutomaticGui)
                    return true;
                break;
            case neogfx::logical_coordinate_system::AutomaticGui:
                if (rhs == neogfx::logical_coordinate_system::AutomaticGame)
                    return true;
                break;
            }
            return false;
        }

        template <typename T>
        class skip_iterator
        {
        public:
            typedef T value_type;
        public:
            skip_iterator(const value_type* aBegin, const value_type* aEnd, std::size_t aSkipAmount = 2u, std::size_t aPasses = 1) :
                iBegin{ aBegin }, iEnd{ aEnd }, iSkipAmount{ std::max<std::size_t>(1u, std::min<std::size_t>(aEnd - aBegin, aSkipAmount)) }, iPasses{ aPasses }, iNext{ aBegin }, iSkipPass{ 1u }, iPass{ 1u }
            {}
            skip_iterator() = delete;
        public:
            std::size_t skip_amount() const
            {
                return iSkipAmount;
            }
            std::size_t pass() const
            {
                return iPass;
            }
        public:
            skip_iterator& operator++()
            {
                if (static_cast<std::size_t>(iEnd - iNext) <= iSkipAmount)
                {
                    if (iSkipPass < iSkipAmount)
                        iNext = iBegin + iSkipPass;
                    else
                    {
                        if (iPass >= iPasses)
                            iNext = iEnd;
                        else
                        {
                            ++iPass;
                            iSkipPass = 0u;
                            iNext = iBegin;
                        }
                    }
                    ++iSkipPass;
                }
                else
                    iNext += iSkipAmount;
                return *this;
            }
            value_type const& operator*() const
            {
                return *iNext;
            }
            bool operator==(const value_type* aTest) const
            {
                return iNext == aTest;
            }
            bool operator!=(const value_type* aTest) const
            {
                return !operator==(aTest);
            }
        private:
            const value_type* iBegin;
            const value_type* iEnd;
            std::size_t iSkipAmount;
            std::size_t iPasses;
            const value_type* iNext;
            std::size_t iSkipPass;
            std::size_t iPass;
        };

        inline game::vertices line_loop_to_lines(const game::vertices& aLineLoop, bool aClosed = true)
        {
            if (aLineLoop.empty())
                return {};

            game::vertices result;
            result.reserve(aLineLoop.size() * 2);
            for (auto v = aLineLoop.begin(); v != aLineLoop.end(); ++v)
            {
                result.push_back(*v);
                if (v != aLineLoop.begin() && (aClosed || v != std::prev(aLineLoop.end())))
                    result.push_back(*v);
            }

            if (aClosed)
                result.push_back(*aLineLoop.begin());

            return result;
        }

        inline game::vertices line_strip_to_lines(const game::vertices& aLineStrip)
        {
            return line_loop_to_lines(aLineStrip, false);
        }

        inline quadf line_to_quad(const vec3f& aStart, const vec3f& aEnd, float aLineWidth)
        {
            auto const vecLine = aEnd - aStart;
            auto const length = vecLine.magnitude();
            auto const halfWidth = aLineWidth / 2.0f;
            auto const v1 = vec3f{ -halfWidth, -halfWidth, 0.0f };
            auto const v2 = vec3f{ -halfWidth, halfWidth, 0.0f };
            auto const v3 = vec3f{ length + halfWidth, halfWidth, 0.0f };
            auto const v4 = vec3f{ length + halfWidth, -halfWidth, 0.0f };
            auto const r = rotation_matrix(vec3f{ 1.0f, 0.0f, 0.0f }, vecLine);
            return quadf{ aStart + r * v1, aStart + r * v2, aStart + r * v3, aStart + r * v4 };
        }

        template <typename VerticesIn, typename VerticesOut>
        inline void lines_to_quads(const VerticesIn& aLines, float aLineWidth, VerticesOut& aQuads)
        {
            for (auto v = aLines.begin(); v != aLines.end(); v += 2)
            {
                quadf const q = line_to_quad(v[0], v[1], aLineWidth);
                aQuads.insert(aQuads.end(), q.begin(), q.end());
            }
        }

        template <typename VerticesIn, typename VerticesOut>
        inline void quads_to_triangles(const VerticesIn& aQuads, VerticesOut& aTriangles)
        {
            for (auto v = aQuads.begin(); v != aQuads.end(); v += 4)
            {
                aTriangles.push_back(v[0]);
                aTriangles.push_back(v[1]);
                aTriangles.push_back(v[2]);
                aTriangles.push_back(v[0]);
                aTriangles.push_back(v[3]);
                aTriangles.push_back(v[2]);
            }
        }

        bool emit_any_stipple(i_rendering_context& aContext, native_triangle_renderer& aInstance, bool aLoop = false)
        {
            // assumes vertices are quads (as two triangles) created with quads_to_triangles above.
            auto& stippleShader = aContext.rendering_engine().default_shader_program().stipple_shader();
            if (stippleShader.stipple_active())
            {
                auto& shapeShader = aContext.rendering_engine().default_shader_program().shape_shader();
                if (!shapeShader.shape_active())
                {
                    auto start = midpoint(aInstance.begin()->xyz, std::next(aInstance.begin())->xyz);
                    auto end = midpoint(std::next(aInstance.begin(), 4)->xyz, std::next(aInstance.begin(), 2)->xyz);
                    stippleShader.start(aContext, start);
                    aInstance.draw(6u);
                    auto positionOffset = 0.0;
                    while (!aInstance.empty())
                    {
                        positionOffset += start.distance(end);
                        start = midpoint(aInstance.begin()->xyz, std::next(aInstance.begin())->xyz);
                        if (aLoop)
                            positionOffset += start.distance(end);
                        end = midpoint(std::next(aInstance.begin(), 4)->xyz, std::next(aInstance.begin(), 2)->xyz);
                        stippleShader.next(aContext, start, positionOffset);
                        aInstance.draw(6u);
                    }
                }
                else
                {
                    auto start = midpoint(aInstance.begin()->xyz, std::next(aInstance.begin())->xyz);
                    stippleShader.start(aContext, start);
                    aInstance.draw();
                }
                return true;
            }
            return false;
        }

        template <typename ColorContainer>
        inline vec4f to_function(i_rendering_context& aContext, ColorContainer const& aColor, rect const& aBoundingRect)
        {
            if (std::holds_alternative<gradient>(aColor))
            {
                auto const& value = static_variant_cast<const gradient&>(aColor).bounding_box();
                if (value != std::nullopt)
                    return (*value + aContext.origin()).template as<float>().to_vec4();
            }
            return aBoundingRect.as<float>().to_vec4();
        }
    }

    native_rendering_context::native_rendering_context(const i_render_target& aTarget, neogfx::blending_mode aBlendingMode) :
        iRenderingEngine{ service<i_rendering_engine>() },
        iTarget{ aTarget },
        iWidget{ nullptr },
        iInFlush{ false },
        iSubpixelRendering{ rendering_engine().is_subpixel_rendering_on() },
        iSnapToPixel{ false },
        iSnapToPixelUsesOffset{ true },
        iUseDefaultShaderProgram{ *this, rendering_engine().default_shader_program() }
    {
        set_front_face(front_face());
        set_face_culling(face_culling());
        set_multisample(true);
        set_blending_mode(aBlendingMode);
        set_smoothing_mode(neogfx::smoothing_mode::AntiAlias);
        set_gain(vec4{ 1.0, 1.0, 1.0, 1.0 });

        iSink += render_target().target_deactivating([&]()
            {
#ifdef NEOGFX_DEBUG
                if (service<i_debug>().item() == this)
                    service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": target_deactivating" << std::endl;
#endif
                flush();
            });
        iSink += render_target().target_activating([&]()
            {
#ifdef NEOGFX_DEBUG
                if (service<i_debug>().item() == this)
                    service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": target_activating" << std::endl;
#endif
                invalidate_fast_state();
                invalidate_slow_state();
                apply_state();
            });

        iTarget.begin_rendering();
    }

    native_rendering_context::native_rendering_context(const i_render_target& aTarget, const i_widget& aWidget, neogfx::blending_mode aBlendingMode) :
        iRenderingEngine{ service<i_rendering_engine>() },
        iTarget{ aTarget },
        iWidget{ &aWidget },
        iInFlush{ false },
        iSubpixelRendering{ rendering_engine().is_subpixel_rendering_on() },
        iSnapToPixel{ false },
        iSnapToPixelUsesOffset{ true },
        iUseDefaultShaderProgram{ *this, rendering_engine().default_shader_program() }
    {
        set_logical_coordinate_system(aWidget.logical_coordinate_system());
        set_front_face(front_face());
        set_face_culling(face_culling());
        set_multisample(true);
        set_blending_mode(aBlendingMode);
        set_smoothing_mode(neogfx::smoothing_mode::AntiAlias);
        set_gain(vec4{ 1.0, 1.0, 1.0, 1.0 });

        iSink += render_target().target_deactivating([&]()
            {
#ifdef NEOGFX_DEBUG
                if (service<i_debug>().item() == this)
                    service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": target_deactivating" << std::endl;
#endif
                flush();
            });
        iSink += render_target().target_activating([&]()
            {
#ifdef NEOGFX_DEBUG
                if (service<i_debug>().item() == this)
                    service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": target_activating" << std::endl;
#endif
                invalidate_fast_state();
                invalidate_slow_state();
                apply_state();
            });

        iTarget.begin_rendering();
    }

    native_rendering_context::native_rendering_context(const native_rendering_context& aOther) :
        iRenderingEngine{ aOther.iRenderingEngine },
        iTarget{ aOther.iTarget },
        iWidget{ aOther.iWidget },
        iInFlush{ false },
        iSubpixelRendering{ aOther.iSubpixelRendering },
        iFastState{ aOther.iFastState },
        iSlowState{ aOther.iSlowState },
        iSnapToPixel{ false },
        iSnapToPixelUsesOffset{ true },
        iUseDefaultShaderProgram{ *this, rendering_engine().default_shader_program() }
    {
        set_front_face(aOther.front_face());
        set_face_culling(aOther.face_culling());
        set_multisample(aOther.multisample());
        set_blending_mode(aOther.blending_mode());
        set_smoothing_mode(aOther.smoothing_mode());
        set_gain(aOther.gain());

        iSink += render_target().target_deactivating([&]()
            {
#ifdef NEOGFX_DEBUG
                if (service<i_debug>().item() == this)
                    service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": target_deactivating" << std::endl;
#endif
                flush();
            });
        iSink += render_target().target_activating([&]()
            {
#ifdef NEOGFX_DEBUG
                if (service<i_debug>().item() == this)
                    service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << ": target_activating" << std::endl;
#endif
                invalidate_fast_state();
                invalidate_slow_state();
                apply_state();
            });

        iTarget.begin_rendering();
    }

    native_rendering_context::~native_rendering_context()
    {
        iTarget.end_rendering();
    }

    std::unique_ptr<i_rendering_context> native_rendering_context::clone() const
    {
        return std::unique_ptr<i_rendering_context>(new native_rendering_context(*this));
    }

    i_rendering_engine& native_rendering_context::rendering_engine() const
    {
        return iRenderingEngine;
    }

    const i_render_target& native_rendering_context::render_target() const
    {
        return iTarget;
    }

    rect native_rendering_context::rendering_area(bool aConsiderScissor) const
    {
        if (scissor_rect() == std::nullopt || !aConsiderScissor)
            return rect{ render_target().target_origin(), render_target().target_extents() };
        else
            return *scissor_rect();
    }

    neogfx::logical_coordinate_system native_rendering_context::logical_coordinate_system() const
    {
        if (iSlowState.logicalCoordinateSystem != std::nullopt)
            return *iSlowState.logicalCoordinateSystem;
        return render_target().logical_coordinate_system();
    }

    void native_rendering_context::set_logical_coordinate_system(neogfx::logical_coordinate_system aSystem)
    {
        iSlowState.logicalCoordinateSystem = aSystem;
        render_target().set_logical_coordinate_system(aSystem);
    }

    logical_coordinates native_rendering_context::logical_coordinates() const
    {
        if (iSlowState.logicalCoordinates != std::nullopt)
            return *iSlowState.logicalCoordinates;
        auto result = render_target().logical_coordinates();
        if (uv_swap_v(logical_coordinate_system(), render_target().logical_coordinate_system()))
            std::swap(result.bottomLeft.y, result.topRight.y);
        return result;
    }

    void native_rendering_context::set_logical_coordinates(const neogfx::logical_coordinates& aCoordinates)
    {
        iSlowState.logicalCoordinates = aCoordinates;
        render_target().set_logical_coordinates(aCoordinates);
    }

    point native_rendering_context::origin() const
    {
        return iFastState.origin;
    }

    void native_rendering_context::set_origin(const point& aOrigin)
    {
        iFastState.origin = aOrigin;
    }

    vec2 native_rendering_context::offset() const
    {
        return iOffset.value_or(vec2{}) + (snap_to_pixel() && iSnapToPixelUsesOffset ? 0.5 : 0.0);
    }

    void native_rendering_context::set_offset(const optional_vec2& aOffset)
    {
        iOffset = aOffset;
    }

    optional_mat44 native_rendering_context::transform() const
    {
        if (iTransforms.empty())
            return {};
        return iTransforms.back();
    }

    void native_rendering_context::set_transform(const optional_mat44& aTransform)
    {
        iTransforms.clear();
        if (aTransform)
            iTransforms.push_back(*aTransform);
    }

    void native_rendering_context::push_transform(const mat44& aTransform)
    {
        iTransforms.push_back(iTransforms.empty() ? aTransform : iTransforms.back() * aTransform);
    }

    void native_rendering_context::pop_transform()
    {
        if (iTransforms.empty())
            throw std::logic_error("neogfx::native_rendering_context::pop_transform: transform stack empty");
        iTransforms.pop_back();
    }

    bool native_rendering_context::gradient_set() const
    {
        return iGradient != std::nullopt || !iFilterGradients.empty();
    }

    void native_rendering_context::blit(const rect& aDestinationRect, const i_texture& aTexture, const rect& aSourceRect, neogfx::blending_mode aBlendingMode)
    {
        scoped_blending_mode sbm{ *this, aBlendingMode };
        auto shaderEffect = shader_effect::None;
        switch (aBlendingMode)
        {
        case neogfx::blending_mode::None:
            shaderEffect = shader_effect::Blit;
            break;
        case neogfx::blending_mode::Lighten:
        case neogfx::blending_mode::FilterFinish:
            shaderEffect = shader_effect::MultiplyAlpha;
            break;
        }
        draw_texture(aDestinationRect, aTexture, aSourceRect, {}, shaderEffect);
    }

    void native_rendering_context::apply_gradients(i_gradient_shader& aShader, std::optional<gradient> const& aBase)
    {
        // a gradient set on the context, or brought by whatever is being drawn, colors it; a gradient
        // composed onto the context filters its alpha, whether anything is coloring it or not. Each
        // has geometry of its own, so the shader evaluates them separately rather than either being
        // merged into the other; only the last composed gradient is used, as a second filter would
        // need a third set of uniforms
        auto const& base = (aBase != std::nullopt ? aBase : iGradient);

        if (base != std::nullopt)
            aShader.set_gradient(*this, *base);
        else
            aShader.clear_gradient();
    }

    void native_rendering_context::apply_gradient(i_gradient_shader& aShader)
    {
        apply_gradients(aShader);
    }

    bool native_rendering_context::snap_to_pixel() const
    {
        return iSnapToPixel;
    }

    void native_rendering_context::set_snap_to_pixel(bool aSnapToPixel)
    {
        iSnapToPixel = aSnapToPixel;
    }

    i_rendering_queue& native_rendering_context::queue() const
    {
        return iTarget.rendering_queue();
    }

    i_optimised_rendering_queue const& native_rendering_context::optimised_queue() const
    {
        return iTarget.optimised_rendering_queue();
    }

    void native_rendering_context::enqueue(const graphics_operation::operation& aOperation)
    {
        queue().push_back(aOperation);
        for (auto filter : iFilters)
            if (!filter->enqueue_graphics_operation(queue().back()))
            {
                queue().pop_back();
                return;
            }
    }

    void native_rendering_context::flush(graphics_operation::operation_type aOperationType)
    {
        if (iInFlush)
            return;

        auto& q = queue();

        auto found = q.end();
        for (auto i = q.begin(); i != q.end(); ++i)
            if (static_cast<graphics_operation::operation_type>((*i).index()) == aOperationType)
                found = i;

        if (found == q.end())
            return;

        // everything after the most recent entry of that type stays queued; flush() leaves the
        // queue consumed, so the first of these enqueues is what clears it out
        auto const tailStart = std::next(found);
        thread_local std::vector<graphics_operation::operation> tail;
        tail.assign(tailStart, q.end());
        q.erase(tailStart, q.end());

        flush();

        for (auto const& op : tail)
            enqueue(op);

        tail.clear();
    }

    namespace
    {
        // a path's vertices: the shape shader draws the path (whose points are in the shape SSBO) within the rectangle they cover; 
        // the shader's shape (see draw_path) and any gradient must already be set
        void add_path(native_rendering_context& aContext, native_triangle_renderer& aRenderer, const ssbo_range& aPath, path_shape aPathShape, 
            const rect& aBoundingRect, const pen& aPen, const brush& aFill, scalar aOpacity)
        {
            switch (aPathShape)
            {
            case path_shape::Polygon:
            {
                auto boundingRect = aBoundingRect.inflated(aPen.width() * 2.0) + aContext.origin();
                auto boundingRectVertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(aContext, aPen.color(), boundingRect);

                for (auto const& v : boundingRectVertices)
                    aRenderer.push_back({ v,
                        std::holds_alternative<color>(aFill) ?
                            static_variant_cast<color>(aFill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(aFill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4u32{ aPath.first, aPath.last }.as<float>(),
                        vec4{ aContext.origin().to_vec3() }.as<float>(),
                        vec4{
                            aPen.width() ? aPen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !aContext.logical_operation_active() ?
                                aPen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            aPen.secondary_width(),
                            aPen.width() }.as<float>(),
                        std::holds_alternative<color>(aPen.color()) ?
                            static_variant_cast<color>(aPen.color()).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(aPen.color()) ? 0.0f : 1.0f },
                        aPen.secondary_color().value_or(vec4{}).with_combined_alpha(aOpacity).as<float>() });
            }
            break;
            case path_shape::LineStrip:
            {
                if (!aPen.width())
                    break;
                auto boundingRect = aBoundingRect.inflated(std::max(aPen.width(), 1.0)) + aContext.origin();
                auto boundingRectVertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(aContext, aPen.color(), boundingRect);

                for (auto const& v : boundingRectVertices)
                    aRenderer.push_back({ v,
                        std::holds_alternative<color>(aPen.color()) ?
                            static_variant_cast<color>(aPen.color()).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(aPen.color()) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4u32{ aPath.first, aPath.last }.as<float>(),
                        vec4{ aContext.origin().to_vec3() }.as<float>(),
                        vec4{
                            0.0,
                            !aContext.logical_operation_active() && aPen.anti_aliased() ? 0.5 : 0.0,
                            0.0,
                            aPen.width() }.as<float>() });
            }
            break;
            default:
                throw std::logic_error("native_rendering_context::draw_path: path shape not yet implemented");
            }
        }
    }

    void native_rendering_context::flush()
    {
        if (iInFlush)
            return;

#ifdef NEOGFX_DEBUG
        if (service<i_debug>().item() == this)
            service<debug::logger>() << neolib::logger::severity::Debug << typeid(*this).name() << "::flush()" << std::endl;
#endif

        neolib::scoped_flag sf{ iInFlush };

        auto const& optimisedQueue = optimised_queue();
        std::size_t const queueSize = optimisedQueue.size();

        if (queueSize == 0u)
            return;

        std::optional<scoped_render_target> srt;

        if (!render_target().target_active())
            srt.emplace(*this);

        bool const stencilBasedInvalidation = service<i_rendering_engine>().is_stencil_based_invalidation_on();

        apply_state();

        thread_local std::vector<std::pair<graphics_operation::operation_type, std::size_t>> batches;
        batches.clear();

        for (auto batchStart = optimisedQueue.begin(); batchStart != optimisedQueue.end();)
        {
            auto batchEnd = std::next(batchStart);
            while (batchEnd != optimisedQueue.end() && batchable(*batchStart, *batchEnd, stencilBasedInvalidation))
                ++batchEnd;
            render_batch const opBatch{ &*batchStart, &*batchStart + (batchEnd - batchStart) };
            auto const opType = static_cast<graphics_operation::operation_type>((**opBatch.cbegin()).index());
            batches.emplace_back(opType, std::distance(batchStart, batchEnd));
            batchStart = batchEnd;
            switch (opType)
            {
            case graphics_operation::SetViewport:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                {
                    auto const& setViewport = static_variant_cast<const graphics_operation::set_viewport&>(**op);
                    if (setViewport.viewport)
                        render_target().set_viewport(setViewport.viewport.value().as<std::int32_t>());
                    else
                        render_target().set_viewport(rect{ render_target().target_origin(), render_target().extents() }.as<std::int32_t>());
                }
                break;
            case graphics_operation::SetTransform:
                set_transform(static_variant_cast<const graphics_operation::set_transform&>(**(std::prev(opBatch.cend()))).transform);
                break;
            case graphics_operation::PushTransform:
                push_transform(static_variant_cast<const graphics_operation::push_transform&>(**(std::prev(opBatch.cend()))).transform);
                break;
            case graphics_operation::PopTransform:
                pop_transform();
                break;
            case graphics_operation::SnapToPixelOn:
                set_snap_to_pixel(true);
                break;
            case graphics_operation::SnapToPixelOff:
                set_snap_to_pixel(false);
                break;
            case graphics_operation::PushLogicalOperation:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                    push_logical_operation(static_variant_cast<const graphics_operation::push_logical_operation&>(**op).logicalOperation);
                break;
            case graphics_operation::PopLogicalOperation:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                {
                    (void)op;
                    pop_logical_operation();
                }
                break;
            case graphics_operation::LineStippleOn:
            {
                auto const& lso = static_variant_cast<const graphics_operation::line_stipple_on&>(**(std::prev(opBatch.cend())));
                line_stipple_on(lso.stipple);
            }
            break;
            case graphics_operation::LineStippleOff:
                line_stipple_off();
                break;
            case graphics_operation::SubpixelRenderingOn:
                subpixel_rendering_on();
                break;
            case graphics_operation::SubpixelRenderingOff:
                subpixel_rendering_off();
                break;
            // the clears: each in its own state, as the backend clears only within the scissor, which must be the clear's own (e.g. a
            // 3D canvas's), not that of whatever was drawn before it
            case graphics_operation::Clear:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                {
                    update_state(*op);
                    clear(static_variant_cast<const graphics_operation::clear&>(**op).color);
                }
                break;
            case graphics_operation::ClearDepthBuffer:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                {
                    update_state(*op);
                    clear_depth_buffer(static_variant_cast<const graphics_operation::clear_depth_buffer&>(**op).depth);
                }
                break;
            case graphics_operation::ClearStencilBuffer:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                {
                    update_state(*op);
                    clear_stencil_buffer();
                }
                break;
            case graphics_operation::EnableStencilTest:
                enable_stencil_test();
                break;
            case graphics_operation::DisableStencilTest:
                disable_stencil_test();
                break;
            case graphics_operation::EnableStencilUpdate:
                enable_stencil_update(static_variant_cast<const graphics_operation::enable_stencil_update&>(**(std::prev(opBatch.cend()))).ref);
                break;
            case graphics_operation::DisableStencilUpdate:
                disable_stencil_update();
                break;
            case graphics_operation::SetGradient:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                    set_gradient(static_variant_cast<const graphics_operation::set_gradient&>(**op).gradient);
                break;
            case graphics_operation::PushFilterGradient:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                    push_filter_gradient(static_variant_cast<const graphics_operation::push_filter_gradient&>(**op).gradient);
                break;
            case graphics_operation::PopFilterGradient:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                    pop_filter_gradient();
                break;
            case graphics_operation::ClearGradient:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                    clear_gradient();
                break;
            case graphics_operation::SetPixel:
                set_pixel(opBatch);
                break;
            case graphics_operation::Blit:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                {
                    update_state(*op);
                    auto const& args = static_variant_cast<const graphics_operation::blit&>(**op);
                    blit(args.destinationRect, *args.texture, args.sourceRect, args.blendingMode);
                }
                break;
            case graphics_operation::DrawPixel:
                draw_pixels(opBatch);
                break;
            case graphics_operation::DrawLine:
                draw_lines(opBatch);
                break;
            case graphics_operation::DrawTriangle:
                draw_triangles(opBatch);
                break;
            case graphics_operation::DrawRect:
                draw_rects(opBatch);
                break;
            case graphics_operation::DrawRoundedRect:
                draw_rounded_rects(opBatch);
                break;
            case graphics_operation::DrawEllipseRect:
                draw_ellipse_rects(opBatch);
                break;
            case graphics_operation::DrawCheckerboard:
                draw_checkerboards(opBatch);
                break;
            case graphics_operation::DrawCircle:
                draw_circles(opBatch);
                break;
            case graphics_operation::DrawEllipse:
                draw_ellipses(opBatch);
                break;
            case graphics_operation::DrawPie:
                draw_pies(opBatch);
                break;
            case graphics_operation::DrawArc:
                draw_arcs(opBatch);
                break;
            case graphics_operation::DrawCubicBezier:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                {
                    update_state(*op);
                    auto const& args = static_variant_cast<const graphics_operation::draw_cubic_bezier&>(**op);
                    draw_cubic_bezier(args.p0, args.p1, args.p2, args.p3, args.pen);
                }
                break;
            case graphics_operation::DrawPath:
                for (auto op = opBatch.cbegin(); op != opBatch.cend();)
                {
                    // consecutive paths of the same shape without gradients (a gradient is shader state) are drawn together
                    auto const together = [](graphics_operation::draw_path const& aPath)
                        {
                            return (aPath.shape == path_shape::Polygon || aPath.shape == path_shape::LineStrip) &&
                                !std::holds_alternative<gradient>(aPath.fill) && !std::holds_alternative<gradient>(aPath.pen.color());
                        };
                    auto const& first = static_variant_cast<const graphics_operation::draw_path&>(**op);
                    auto next = std::next(op);
                    if (together(first))
                        while (next != opBatch.cend() &&
                            together(static_variant_cast<const graphics_operation::draw_path&>(**next)) &&
                            static_variant_cast<const graphics_operation::draw_path&>(**next).shape == first.shape)
                            ++next;
                    if (std::next(op) == next)
                    {
                        update_state(*op);
                        draw_path(first.path, first.shape, first.boundingRect, first.pen, first.fill);
                    }
                    else
                    {
                        update_state(*op);
                        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };
                        neolib::scoped_flag snap{ iSnapToPixelUsesOffset, false };
                        rendering_engine().default_shader_program().shape_shader().set_shape(
                            first.shape == path_shape::Polygon ? shader_shape::Polygon : shader_shape::LineStrip);
                        native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (next - op)) };
                        for (auto path = op; path != next; ++path)
                        {
                            update_state(*path);
                            auto const& args = static_variant_cast<const graphics_operation::draw_path&>(**path);
                            add_path(*this, triangleRenderer, args.path, args.shape, args.boundingRect, args.pen, args.fill, iFastState.opacity);
                        }
                    }
                    op = next;
                }
                break;
            case graphics_operation::DrawShape:
                draw_shapes(opBatch);
                break;
            case graphics_operation::DrawEntities:
                for (auto op = opBatch.cbegin(); op != opBatch.cend(); ++op)
                {
                    update_state(*op);
                    auto const& args = static_variant_cast<const graphics_operation::draw_entities&>(**op);
                    draw_entities(*args.ecs, args.layer, args.transformation, args.reversedDepth);
                }
                break;
            case graphics_operation::DrawGlyph:
                draw_glyphs(opBatch);
                break;
            case graphics_operation::DrawMesh:
                for (auto op = opBatch.cbegin(); op != opBatch.cend();)
                {
                    // consecutive meshes with the same transformation and without a filter are drawn together (see draw_meshes)
                    auto const& first = static_variant_cast<const graphics_operation::draw_mesh&>(**op);
                    auto next = std::next(op);
                    if (!first.filter)
                        while (next != opBatch.cend() &&
                            !static_variant_cast<const graphics_operation::draw_mesh&>(**next).filter &&
                            static_variant_cast<const graphics_operation::draw_mesh&>(**next).transformation == first.transformation)
                            ++next;
                    if (std::next(op) == next)
                    {
                        update_state(*op);
                        draw_mesh(first.mesh, first.material, first.transformation, first.filter);
                    }
                    else
                    {
                        thread_local std::vector<game::mesh_filter> tMeshFilters;
                        thread_local std::vector<game::mesh_renderer> tMeshRenderers;
                        thread_local std::vector<mesh_drawable> tMeshDrawables;
                        tMeshFilters.clear();
                        tMeshRenderers.clear();
                        tMeshDrawables.clear();
                        for (auto mesh = op; mesh != next; ++mesh)
                        {
                            auto const& args = static_variant_cast<const graphics_operation::draw_mesh&>(**mesh);
                            tMeshFilters.push_back(game::mesh_filter{ { args.mesh }, {}, {} });
                            tMeshRenderers.push_back(game::mesh_renderer{ args.material, {}, true, 0, true, {} });
                        }
                        // (the drawables point into the filters and renderers so are made once those are complete; each has its 
                        // own origin)
                        for (auto mesh = op; mesh != next; ++mesh)
                        {
                            update_state(*mesh);
                            auto const index = static_cast<std::size_t>(mesh - op);
                            tMeshDrawables.emplace_back(origin(), tMeshFilters[index], tMeshRenderers[index]);
                        }
                        optional_ecs_render_lock ignore;
                        draw_meshes(ignore, as_vertex_provider<>(*this), tMeshRenderers.front().layer, 
                            tMeshDrawables.data(), tMeshDrawables.data() + tMeshDrawables.size(), first.transformation);
                        // (not kept until the next time: their materials' textures would be released as the thread ends, by when, if it 
                        // is the main thread, the texture manager has been destroyed)
                        tMeshDrawables.clear();
                        tMeshRenderers.clear();
                        tMeshFilters.clear();
                    }
                    op = next;
                }
                break;
            }
        }

        if (iRenderingEngine.is_rendering_queue_optimization_on())
        {
#if 0
            for (auto const& batch : batches)
                std::cerr << "[" << to_string(batch.first) << ":" << batch.second << "]";
            std::cerr << std::endl;
#endif
        }

        (void)queue();
    }

    void native_rendering_context::add_filter(i_rendering_context_filter& aFilter)
    {
        iFilters.push_back(&aFilter);
    }

    void native_rendering_context::remove_filter(i_rendering_context_filter& aFilter)
    {
        auto existing = std::find(iFilters.begin(), iFilters.end(), &aFilter);
        if (existing != iFilters.end())
            iFilters.erase(existing);
    }

    bool native_rendering_context::redirecting() const
    {
        throw std::logic_error("not yet implemented");
    }

    point native_rendering_context::redirect_origin() const
    {
        throw std::logic_error("not yet implemented");
    }

    void native_rendering_context::begin_redirect(i_rendering_context& aRcBase, point const& aOrigin)
    {
        throw std::logic_error("not yet implemented");
    }

    void native_rendering_context::end_redirect()
    {
        throw std::logic_error("not yet implemented");
    }

    void native_rendering_context::update_state(queue_batch_item const& aQbi)
    {
        if (iFastState.generation != aQbi.fastState->generation)
        {
            // the origin is not device state (it is added to the vertices) so a change of origin alone (e.g. between the items of a 
            // batch drawn by different widgets) needs nothing reapplied
            bool const originOnly = iFastState.clipRegion == aQbi.fastState->clipRegion &&
                iFastState.scissorCounter == aQbi.fastState->scissorCounter && iFastState.opacity == aQbi.fastState->opacity;
            iFastState = *aQbi.fastState;
            if (!originOnly)
                invalidate_fast_state();
        }

        if (iSlowState.generation != aQbi.slowState->generation)
        {
            iSlowState.generation = aQbi.slowState->generation;
            if (aQbi.slowState->logicalCoordinateSystem) iSlowState.logicalCoordinateSystem = aQbi.slowState->logicalCoordinateSystem;
            if (aQbi.slowState->logicalCoordinates) iSlowState.logicalCoordinates = aQbi.slowState->logicalCoordinates;
            if (aQbi.slowState->multisample) iSlowState.multisample = aQbi.slowState->multisample;
            if (aQbi.slowState->sampleShadingRate) iSlowState.sampleShadingRate = aQbi.slowState->sampleShadingRate;
            if (aQbi.slowState->frontFace) iSlowState.frontFace = aQbi.slowState->frontFace;
            if (aQbi.slowState->faceCulling) iSlowState.faceCulling = aQbi.slowState->faceCulling;
            if (aQbi.slowState->blendingMode) iSlowState.blendingMode = aQbi.slowState->blendingMode;
            if (aQbi.slowState->smoothingMode) iSlowState.smoothingMode = aQbi.slowState->smoothingMode;
            if (aQbi.slowState->gain) iSlowState.gain = aQbi.slowState->gain;
            invalidate_slow_state();
        }

        apply_state();
    }

    void native_rendering_context::apply_state()
    {
        neolib::scoped_flag sf{ iApplyingState };

        if (fast_state_invalid())
        {
            if (rendering_engine().is_shader_program_active() &&
                rendering_engine().active_shader_program().type() == shader_program_type::Standard)
            {
                rendering_engine().active_shader_program().as<i_standard_shader_program>().
                    standard_vertex_shader().set_opacity(iFastState.opacity);
            }

            apply_scissor();
            apply_stencil();

            validate_fast_state();
        }

        if (slow_state_invalid())
        {
            set_multisample(multisample());
            set_front_face(front_face());
            set_face_culling(face_culling());
            set_blending_mode(blending_mode());
            set_smoothing_mode(smoothing_mode());

            validate_slow_state();
        }
    }

    bool native_rendering_context::fast_state_invalid() const
    {
        return shared_fast_state_generation().load() != iSharedFastStateGeneration;
    }

    bool native_rendering_context::slow_state_invalid() const
    {
        return shared_slow_state_generation().load() != iSharedSlowStateGeneration;
    }

    void native_rendering_context::invalidate_fast_state()
    {
        ++shared_fast_state_generation();
    }

    void native_rendering_context::invalidate_slow_state()
    {
        ++shared_slow_state_generation();
    }

    void native_rendering_context::validate_fast_state()
    {
        // we have just (re)applied our state to GL, so any other context's cached state is now stale
        iSharedFastStateGeneration = ++shared_fast_state_generation();
    }

    void native_rendering_context::validate_slow_state()
    {
        iSharedSlowStateGeneration = ++shared_slow_state_generation();
    }

    void native_rendering_context::scissor_on()
    {
        bool const scissorOn = (applying_scissor() || iFastState.scissorCounter >= 0);
        graphics_backend().enable_scissor(scissorOn);
    }

    void native_rendering_context::scissor_off()
    {
        bool const scissorOff = (applying_scissor() || iFastState.scissorCounter < 0);
        graphics_backend().enable_scissor(!scissorOff);
    }

    std::optional<rect> const& native_rendering_context::scissor_rect() const
    {
        return iFastState.clipRegion;
    }

    bool native_rendering_context::applying_scissor() const
    {
        return iApplyingScissor;
    }

    void native_rendering_context::apply_scissor()
    {
        apply_scissor(scissor_rect());
    }

    void native_rendering_context::apply_scissor(std::optional<rect> const& aScissorRect)
    {
        neolib::scoped_flag sf{ iApplyingScissor };
        if (aScissorRect)
        {
            auto const& sr = *aScissorRect;
            // (the pixels wholly within it: its far edges rounded down (rounding its extents up as well as its position could add a 
            // pixel beyond its far edges (at a fractional scale) that is its parent's, which is not repainted when it is))
            std::int32_t x = static_cast<std::int32_t>(std::ceil(sr.x));
            std::int32_t y = static_cast<std::int32_t>(std::ceil(sr.y));
            std::int32_t cx = std::max(static_cast<std::int32_t>(std::floor(sr.x + sr.cx)) - x, 0);
            std::int32_t cy = std::max(static_cast<std::int32_t>(std::floor(sr.y + sr.cy)) - y, 0);
            graphics_backend().set_scissor(x, y, cx, cy);
            scissor_on();
        }
        else
            scissor_off();
    }

    bool native_rendering_context::multisample() const
    {
        return iSlowState.multisample.value_or(true);
    }

    void native_rendering_context::set_multisample(bool aMultisample)
    {
        if (iSlowState.multisample != aMultisample || slow_state_invalid())
        {
            iSlowState.multisample = aMultisample;
            graphics_backend().enable_multisample(multisample());
        }
    }

    void native_rendering_context::enable_sample_shading(double aSampleShadingRate)
    {
        if (iSlowState.sampleShadingRate != aSampleShadingRate)
        {
            iSlowState.sampleShadingRate = aSampleShadingRate;
            graphics_backend().set_sample_shading(iSlowState.sampleShadingRate);
        }
    }

    void native_rendering_context::disable_sample_shading()
    {
        if (iSlowState.sampleShadingRate != std::nullopt)
        {
            iSlowState.sampleShadingRate = std::nullopt;
            graphics_backend().set_sample_shading(std::nullopt);
        }
    }

    front_face native_rendering_context::front_face() const
    {
        return iSlowState.frontFace.value_or(neogfx::front_face::CounterClockwise);
    }

    void native_rendering_context::set_front_face(neogfx::front_face aFrontFace)
    {
        if (iSlowState.frontFace != aFrontFace || slow_state_invalid())
        {
            iSlowState.frontFace = aFrontFace;
            graphics_backend().set_front_face(iSlowState.frontFace.value());
        }
    }

    face_culling native_rendering_context::face_culling() const
    {
        return iSlowState.faceCulling.value_or(face_culling::None);
    }

    void native_rendering_context::set_face_culling(neogfx::face_culling aCulling)
    {
        // a flipped projection reverses the winding the rasterizer sees, so the face we
        // must ask GL to cull is the opposite of the one requested. n.b. this is not the
        // same as flipping glFrontFace: anything else keyed off facedness (gl_FrontFacing,
        // two-sided stencil, per-face glPolygonMode) still sees the unflipped sense
        auto const flipped = logical_coordinates().flipped();
        if (iSlowState.faceCulling != aCulling || iSlowState.faceCullingFlipped != flipped || slow_state_invalid())
        {
            iSlowState.faceCulling = aCulling;
            iSlowState.faceCullingFlipped = flipped;
            graphics_backend().set_face_culling(iSlowState.faceCulling.value(), flipped);
        }
    }

    double native_rendering_context::opacity() const
    {
        return iFastState.opacity;
    }

    void native_rendering_context::set_opacity(double aOpacity)
    {
        iFastState.opacity = aOpacity;
    }

    neogfx::blending_mode native_rendering_context::blending_mode() const
    {
        return *iSlowState.blendingMode;
    }

    void native_rendering_context::set_blending_mode(neogfx::blending_mode aBlendingMode)
    {
        if (iSlowState.blendingMode != aBlendingMode || slow_state_invalid())
        {
            iSlowState.blendingMode = aBlendingMode;
            graphics_backend().set_blending_mode(*iSlowState.blendingMode);
        }
    }

    smoothing_mode native_rendering_context::smoothing_mode() const
    {
        return *iSlowState.smoothingMode;
    }

    void native_rendering_context::set_smoothing_mode(neogfx::smoothing_mode aSmoothingMode)
    {
        if (iSlowState.smoothingMode != aSmoothingMode || slow_state_invalid())
        {
            iSlowState.smoothingMode = aSmoothingMode;
            graphics_backend().enable_smoothing(*iSlowState.smoothingMode == neogfx::smoothing_mode::AntiAlias);
        }
    }

    vec4 native_rendering_context::gain() const
    {
        return *iSlowState.gain;
    }

    void native_rendering_context::set_gain(vec4 const& aGain)
    {
        if (iSlowState.gain != aGain || slow_state_invalid())
            iSlowState.gain = aGain;
    }

    bool native_rendering_context::logical_operation_active() const
    {
        return !iLogicalOperationStack.empty() && iLogicalOperationStack.back() != logical_operation::None;
    }

    void native_rendering_context::push_logical_operation(logical_operation aLogicalOperation)
    {
        iLogicalOperationStack.push_back(aLogicalOperation);
        apply_logical_operation();
    }

    void native_rendering_context::pop_logical_operation()
    {
        if (!iLogicalOperationStack.empty())
            iLogicalOperationStack.pop_back();
        apply_logical_operation();
    }

    void native_rendering_context::apply_logical_operation()
    {
        auto const currentBlendingMode = iSlowState.blendingMode;

        if (!logical_operation_active())
        {
            iSlowState.blendingMode = std::nullopt;
            if (currentBlendingMode != std::nullopt)
                set_blending_mode(currentBlendingMode.value());
        }
        else
        {
            switch (iLogicalOperationStack.back())
            {
            case logical_operation::Xor:
                graphics_backend().set_xor_blending();
                break;
            default:
                iSlowState.blendingMode = std::nullopt;
                if (currentBlendingMode != std::nullopt)
                    set_blending_mode(currentBlendingMode.value());
                break;
            }
        }
    }

    void native_rendering_context::line_stipple_on(stipple const& aStipple)
    {
        rendering_engine().default_shader_program().stipple_shader().set_stipple(aStipple);
    }

    void native_rendering_context::line_stipple_off()
    {
        rendering_engine().default_shader_program().stipple_shader().clear_stipple();
    }

    void native_rendering_context::set_gradient(const gradient& aGradient)
    {
        iGradient = aGradient;
    }

    void native_rendering_context::push_filter_gradient(const gradient& aGradient)
    {
        iFilterGradients.push_back(aGradient);
        apply_filter_gradient();
    }

    void native_rendering_context::apply_filter_gradient()
    {
        // a filter gradient outlives the gradients that color what is drawn, of which there is one
        // per draw operation, so it is applied when it changes rather than with each of them
        auto& shader = rendering_engine().default_shader_program().gradient_shader();
        if (!iFilterGradients.empty())
            shader.set_filter_gradient(*this, iFilterGradients.back());
        else
            shader.clear_filter_gradient();
    }

    void native_rendering_context::pop_filter_gradient()
    {
        if (!iFilterGradients.empty())
            iFilterGradients.pop_back();
        apply_filter_gradient();
    }

    void native_rendering_context::clear_gradient()
    {
        iGradient = std::nullopt;
    }

    bool native_rendering_context::is_subpixel_rendering_on() const
    {
        return iSubpixelRendering;
    }

    void native_rendering_context::subpixel_rendering_on()
    {
        iSubpixelRendering = true;
    }

    void native_rendering_context::subpixel_rendering_off()
    {
        iSubpixelRendering = false;
    }

    void native_rendering_context::clear(const color& aColor)
    {
        graphics_backend().clear(aColor);
    }

    void native_rendering_context::clear_depth_buffer(scalar aDepth)
    {
        graphics_backend().clear_depth_buffer(static_cast<float>(aDepth));
    }

    void native_rendering_context::clear_stencil_buffer()
    {
        graphics_backend().clear_stencil_buffer(0);
    }

    void native_rendering_context::fill_stencil_buffer()
    {
        if (!iStencilRef.has_value())
            throw std::logic_error("neogfx::native_rendering_context: fill_stencil_buffer called without active stencil ref");
        graphics_backend().clear_stencil_buffer(*iStencilRef);
    }

    void native_rendering_context::enable_stencil_test()
    {
        iStencilEnabled = true;
        apply_stencil();
    }

    void native_rendering_context::disable_stencil_test()
    {
        iStencilEnabled = false;
        apply_stencil();
    }

    void native_rendering_context::enable_stencil_update(std::int32_t aRef)
    {
        if (iUpdatingStencil)
            throw std::logic_error("neogfx::native_rendering_context: enable_stencil_update called without matching disable_stencil_update");
        iUpdatingStencil = true;
        iStencilRef = aRef;
        apply_stencil();
    }

    void native_rendering_context::disable_stencil_update()
    {
        if (!iUpdatingStencil)
            throw std::logic_error("neogfx::native_rendering_context: disable_stencil_update called without matching enable_stencil_update");
        iUpdatingStencil = false;
        apply_stencil();
    }

    void native_rendering_context::apply_stencil()
    {
        graphics_backend().apply_stencil(iStencilEnabled, iUpdatingStencil, iStencilRef.value_or(1));
    }

    void native_rendering_context::set_pixel(const render_batch& aSetPixelOps)
    {
        /* todo: faster alternative to this... */
        disable_anti_alias daa{ *this };
        for (auto const& op : aSetPixelOps)
        {
            auto& drawOp = static_variant_cast<const graphics_operation::set_pixel&>(*op);
            draw_pixel(drawOp.point, drawOp.color.with_alpha(1.0));
        }
    }

    void native_rendering_context::draw_pixel(const point& aPoint, const color& aColor)
    {
        graphics_operation::operation const op{ graphics_operation::draw_pixel{ aPoint, aColor } };
        queue_batch_item const qbi{ &op, 1, &iFastState, &iSlowState };
        draw_pixels(render_batch{ &qbi, &qbi + 1 });
    }

    void native_rendering_context::draw_pixels(const render_batch& aDrawPixelOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixel, false };
        scoped_anti_alias saa{ *this, smoothing_mode::None };
        disable_multisample disableMultisample{ *this };

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawPixelOps.cend() - aDrawPixelOps.cbegin())) };

            for (auto op = aDrawPixelOps.cbegin(); op != aDrawPixelOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_pixel&>(**op);
                auto rectVertices = rect_vertices<vec3f>(rect{ drawOp.point + origin(), size{1.0, 1.0} }, mesh_type::Triangles);
                for (auto const& v : rectVertices)
                    triangleRenderer.push_back({ v,
                            vec4f{{
                                drawOp.color.red<float>(),
                                drawOp.color.green<float>(),
                                drawOp.color.blue<float>(),
                                drawOp.color.alpha<float>() }} });
            }
        }
    }

    void native_rendering_context::draw_line(const point& aFrom, const point& aTo, const pen& aPen)
    {
        graphics_operation::operation const op{ graphics_operation::draw_line{ aFrom, aTo, aPen } };
        queue_batch_item const qbi{ &op, 1, &iFastState, &iSlowState };
        draw_lines(render_batch{ &qbi, &qbi + 1 });
    }

    void native_rendering_context::draw_lines(const render_batch& aDrawLineOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Line);

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawLineOps.cend() - aDrawLineOps.cbegin())) };

            for (auto op = aDrawLineOps.cbegin(); op != aDrawLineOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_line&>(**op);
                auto const& adjust = (drawOp.pen.anti_aliased() || static_cast<std::int32_t>(drawOp.pen.width()) % 2 == 0 ? point{} : point{ 0.5, 0.5 });
                auto const& from = drawOp.from + origin() + adjust;
                auto const& to = drawOp.to + origin() + adjust;
                auto boundingRect = rect{ from.min(to), from.max(to) }.inflated(drawOp.pen.width());
                auto vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.pen.color(), boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ from.x, from.y, to.x, to.y }.as<float>(),
                        vec4{},
                        vec4{
                            0.0,
                            !logical_operation_active() && !snap_to_pixel() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            0.0,
                            drawOp.pen.width() }.as<float>() });
            }
        }
    }

    void native_rendering_context::draw_triangles(const render_batch& aDrawTriangleOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixel, false };

        auto& firstOp = static_variant_cast<const graphics_operation::draw_triangle&>(**aDrawTriangleOps.cbegin());

        if (std::holds_alternative<gradient>(firstOp.fill))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.fill));
        else if (std::holds_alternative<gradient>(firstOp.pen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.pen.color()));

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Triangle);

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawTriangleOps.cend() - aDrawTriangleOps.cbegin())) };

            for (auto op = aDrawTriangleOps.cbegin(); op != aDrawTriangleOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_triangle&>(**op);
                auto const& p0 = drawOp.p0 + origin();
                auto const& p1 = drawOp.p1 + origin();
                auto const& p2 = drawOp.p2 + origin();
                auto boundingRect = rect{ p0.min(p1.min(p2)), p0.max(p1.max(p2)) }.inflated(drawOp.pen.width());
                auto vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.pen.color(), boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.fill) ?
                            static_variant_cast<color>(drawOp.fill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.fill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ p0.x, p0.y, p1.x, p1.y }.as<float>(),
                        vec4{ p2.x, p2.y }.as<float>(),
                        vec4{
                            drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !logical_operation_active() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            drawOp.pen.secondary_width(),
                            drawOp.pen.width() }.as<float>(),
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>() });
            }
        }
    }

    void native_rendering_context::draw_rects(const render_batch& aDrawRectOps)
    {
        std::optional<use_shader_program> usp;
        std::optional<neolib::scoped_flag> snap;

        {
            std::optional<native_triangle_renderer> maybeVertexArrays;

            for (auto op = aDrawRectOps.cbegin(); op != aDrawRectOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_rect&>(**op);
                auto const& rc = drawOp.rect + origin();

                if (rc.top_left().z == 0.0 && rc.bottom_right().z == 0.0 &&
                    ((std::holds_alternative<color>(drawOp.fill) &&
                        static_variant_cast<color>(drawOp.fill).alpha() == 0xFF) ||
                        std::holds_alternative<std::monostate>(drawOp.fill)))
                {
                    // scissor_rect() is stored in device (y-up) space, so any comparison with rc
                    // must use rc transformed into that same space (see #217)
                    auto const& fixedRc = rc.with_y(
                        logical_coordinate_system() == neogfx::logical_coordinate_system::AutomaticGame ?
                        rc.y :
                        rendering_area(false).cy - rc.cy - rc.y) +
                        (render_target().target_type() == render_target_type::Texture ?
                            point{ render_target().target_texture().bleed_guard() } : point{});
                    bool optimise = false;
                    // the clear fast-path executes immediately whereas non-optimised rects in this batch are
                    // deferred to the triangle renderer, so once anything has been deferred we must not clear
                    // or it would be drawn out of order (deferred fill painted on top of later rects)
                    bool const deferredPending = (maybeVertexArrays != std::nullopt && !maybeVertexArrays->empty());
                    if (!deferredPending && !logical_operation_active() && iFastState.opacity == 1.0 && (!iStencilEnabled || iUpdatingStencil))
                    {
                        auto const penWidth = drawOp.pen.width();
                        if (penWidth == 0.0)
                            optimise = true;
                        else if (scissor_rect() != std::nullopt)
                        {
                            auto const& tl = scissor_rect().value().top_left() - fixedRc.top_left();
                            auto const& br = fixedRc.bottom_right() - scissor_rect().value().bottom_right();
                            if (tl.x > penWidth && tl.y > penWidth && br.x > penWidth && br.y > penWidth)
                                optimise = true;
                        }
                    }
                    if (optimise)
                    {
                        if (std::holds_alternative<color>(drawOp.fill))
                        {
                            apply_scissor(fixedRc.intersection(scissor_rect() ? *scissor_rect() : fixedRc));
                            clear(static_variant_cast<color>(drawOp.fill));
                            if (iUpdatingStencil)
                                fill_stencil_buffer();
                            apply_scissor();
                        }
                        continue;
                    }
                }

                if (usp == std::nullopt)
                {
                    usp.emplace(*this, rendering_engine().default_shader_program(), iFastState.opacity);
                    snap.emplace(iSnapToPixelUsesOffset, false);

                    auto& firstOp = static_variant_cast<const graphics_operation::draw_rect&>(**aDrawRectOps.cbegin());

                    if (std::holds_alternative<gradient>(firstOp.fill))
                        rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.fill));
                    else if (std::holds_alternative<gradient>(firstOp.pen.color()))
                        rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.pen.color()));

                    rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Rect);

                    maybeVertexArrays.emplace(as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawRectOps.cend() - aDrawRectOps.cbegin())));
                }

                auto& triangleRenderer = maybeVertexArrays.value();

                auto const sdfRect = snap_to_pixel() ? rc.deflated(drawOp.pen.width() / 2.0) : rc;
                auto const boundingRect = rc.inflated(drawOp.pen.width() / 2.0);
                auto const vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.fill, boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.fill) ?
                            static_variant_cast<color>(drawOp.fill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.fill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ sdfRect.center().x, sdfRect.center().y, sdfRect.width(), sdfRect.height() }.as<float>(),
                        vec4f{},
                        vec4{
                            drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !logical_operation_active() && !snap_to_pixel() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            drawOp.pen.secondary_width(),
                            drawOp.pen.width() }.as<float>(),
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>() });
            }
        }
    }

    void native_rendering_context::draw_rounded_rects(const render_batch& aDrawRoundedRectOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixelUsesOffset, false };

        auto& firstOp = static_variant_cast<const graphics_operation::draw_rounded_rect&>(**aDrawRoundedRectOps.cbegin());

        if (std::holds_alternative<gradient>(firstOp.fill))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.fill));
        else if (std::holds_alternative<gradient>(firstOp.pen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.pen.color()));

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::RoundedRect);

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawRoundedRectOps.cend() - aDrawRoundedRectOps.cbegin())) };

            for (auto op = aDrawRoundedRectOps.cbegin(); op != aDrawRoundedRectOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_rounded_rect&>(**op);
                auto const& rc = drawOp.rect + origin();
                auto const sdfRect = snap_to_pixel() ? rc.deflated(drawOp.pen.width() / 2.0) : rc;
                auto const boundingRect = rc.inflated(drawOp.pen.width() / 2.0);
                auto const vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.fill, boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.fill) ?
                            static_variant_cast<color>(drawOp.fill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.fill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ sdfRect.center().x, sdfRect.center().y, sdfRect.width(), sdfRect.height() }.as<float>(),
                        drawOp.radius.as<float>(),
                        vec4{
                            drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !logical_operation_active() && !snap_to_pixel() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            drawOp.pen.secondary_width(),
                            drawOp.pen.width() }.as<float>(),
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>() });
            }
        }
    }

    void native_rendering_context::draw_ellipse_rects(const render_batch& aDrawEllpseRectOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixelUsesOffset, false };

        auto& firstOp = static_variant_cast<const graphics_operation::draw_ellipse_rect&>(**aDrawEllpseRectOps.cbegin());

        if (std::holds_alternative<gradient>(firstOp.fill))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.fill));
        else if (std::holds_alternative<gradient>(firstOp.pen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.pen.color()));

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::EllipseRect);

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawEllpseRectOps.cend() - aDrawEllpseRectOps.cbegin())) };

            for (auto op = aDrawEllpseRectOps.cbegin(); op != aDrawEllpseRectOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_ellipse_rect&>(**op);
                auto const& rc = drawOp.rect + origin();
                auto const sdfRect = snap_to_pixel() ? rc.deflated(drawOp.pen.width() / 2.0) : rc;
                auto const boundingRect = rc.inflated(drawOp.pen.width() / 2.0);
                auto const vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.fill, boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.fill) ?
                            static_variant_cast<color>(drawOp.fill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.fill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ sdfRect.center().x, sdfRect.center().y, sdfRect.width(), sdfRect.height() }.as<float>(),
                        drawOp.radiusX.as<float>(),
                        vec4{
                            drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !logical_operation_active() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            drawOp.pen.secondary_width(),
                            drawOp.pen.width() }.as<float>(),
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>(),
                        drawOp.radiusY.as<float>() });
            }
        }
    }

    void native_rendering_context::draw_checkerboards(const render_batch& aDrawCheckerboardOps)
    {
        std::optional<use_shader_program> usp;
        std::optional<neolib::scoped_flag> snap;

        {
            std::optional<native_triangle_renderer> maybeVertexArrays;

            for (auto op = aDrawCheckerboardOps.cbegin(); op != aDrawCheckerboardOps.cend(); ++op)
            {
                update_state(*op);

                for (std::uint32_t pass = 0u; pass <= 1u; ++pass)
                {
                    usp.emplace(*this, rendering_engine().default_shader_program(), iFastState.opacity);
                    snap.emplace(iSnapToPixelUsesOffset, false);

                    auto& drawOp = static_variant_cast<const graphics_operation::draw_checkerboard&>(**op);
                    auto const& rc = drawOp.rect + origin();
                    auto& fill = (pass == 0u ? drawOp.fill1 : drawOp.fill2);

                    if (std::holds_alternative<gradient>(fill))
                        rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(fill));
                    else if (std::holds_alternative<gradient>(drawOp.pen.color()))
                        rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(drawOp.pen.color()));

                    rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Checkerboard);

                    maybeVertexArrays.emplace(as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u));

                    auto& triangleRenderer = maybeVertexArrays.value();

                    auto const sdfRect = snap_to_pixel() ? rc.deflated(drawOp.pen.width() / 2.0) : rc;
                    auto const boundingRect = rc.inflated(drawOp.pen.width() / 2.0);
                    auto const vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                    auto const function = to_function(*this, fill, boundingRect);

                    for (auto const& v : vertices)
                        triangleRenderer.push_back({ v,
                            std::holds_alternative<color>(fill) ?
                                static_variant_cast<color>(fill).as<float>() :
                                vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(fill) ? 0.0f : 1.0f },
                            {},
                            function,
                            vec4{ sdfRect.center().x, sdfRect.center().y, sdfRect.width(), sdfRect.height() }.as<float>(),
                            vec4{ drawOp.squareSize.cx, drawOp.squareSize.cy, static_cast<double>(pass) }.as<float>(),
                            vec4{
                                drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                                !logical_operation_active() && !snap_to_pixel() ?
                                    drawOp.pen.anti_aliased() ?
                                        0.5 : 0.0 :
                                    0.0,
                                drawOp.pen.secondary_width(),
                                drawOp.pen.width() }.as<float>(),
                            std::holds_alternative<color>(drawOp.pen.color()) ?
                                static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                                vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                            drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>() });

                    maybeVertexArrays = std::nullopt;
                    usp = std::nullopt;
                }
            }
        }
    }

    void native_rendering_context::draw_ellipses(const render_batch& aDrawEllipseOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixel, false };

        auto& firstOp = static_variant_cast<const graphics_operation::draw_ellipse&>(**aDrawEllipseOps.cbegin());

        if (std::holds_alternative<gradient>(firstOp.fill))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.fill));
        else if (std::holds_alternative<gradient>(firstOp.pen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.pen.color()));

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Ellipse);

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawEllipseOps.cend() - aDrawEllipseOps.cbegin())) };

            for (auto op = aDrawEllipseOps.cbegin(); op != aDrawEllipseOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_ellipse&>(**op);
                auto const& center = drawOp.center + origin();
                auto boundingRect = rect{ center - point{ std::max(drawOp.radiusA, drawOp.radiusB), std::max(drawOp.radiusA, drawOp.radiusB) }, size{ std::max(drawOp.radiusA, drawOp.radiusB) * 2.0 } }.inflated(drawOp.pen.width() / 2.0);
                auto vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.pen.color(), boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.fill) ?
                            static_variant_cast<color>(drawOp.fill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.fill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ center.x, center.y, drawOp.radiusA, drawOp.radiusB }.as<float>(),
                        {},
                        vec4{
                            drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !logical_operation_active() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            drawOp.pen.secondary_width(),
                            drawOp.pen.width() }.as<float>(),
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>() });
            }
        }
    }

    void native_rendering_context::draw_circles(const render_batch& aDrawCircleOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixel, false };

        auto& firstOp = static_variant_cast<const graphics_operation::draw_circle&>(**aDrawCircleOps.cbegin());

        if (std::holds_alternative<gradient>(firstOp.fill))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.fill));
        else if (std::holds_alternative<gradient>(firstOp.pen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.pen.color()));

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Circle);

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawCircleOps.cend() - aDrawCircleOps.cbegin())) };

            for (auto op = aDrawCircleOps.cbegin(); op != aDrawCircleOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_circle&>(**op);
                auto const& center = drawOp.center + origin();
                auto boundingRect = rect{ center - point{ drawOp.radius, drawOp.radius }, size{ drawOp.radius * 2.0 } }.inflated(drawOp.pen.width() / 2.0);
                auto vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.pen.color(), boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.fill) ?
                            static_variant_cast<color>(drawOp.fill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.fill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ center.x, center.y, drawOp.radius }.as<float>(),
                        {},
                        vec4{
                            drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !logical_operation_active() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            drawOp.pen.secondary_width(),
                            drawOp.pen.width() }.as<float>(),
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>() });
            }
        }
    }

    void native_rendering_context::draw_pies(const render_batch& aDrawPieOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixel, false };

        auto& firstOp = static_variant_cast<const graphics_operation::draw_pie&>(**aDrawPieOps.cbegin());

        if (std::holds_alternative<gradient>(firstOp.fill))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.fill));
        else if (std::holds_alternative<gradient>(firstOp.pen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.pen.color()));

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Pie);

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawPieOps.cend() - aDrawPieOps.cbegin())) };

            for (auto op = aDrawPieOps.cbegin(); op != aDrawPieOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_pie&>(**op);
                auto const& center = drawOp.center + origin();
                auto boundingRect = rect{ center - point{ drawOp.radius, drawOp.radius }, size{ drawOp.radius * 2.0 } }.inflated(drawOp.pen.width() / 2.0);
                auto vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.pen.color(), boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.fill) ?
                            static_variant_cast<color>(drawOp.fill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.fill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ center.x, center.y, drawOp.radius, drawOp.startAngle }.as<float>(),
                        vec4{ drawOp.endAngle }.as<float>(),
                        vec4{
                            drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !logical_operation_active() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            drawOp.pen.secondary_width(),
                            drawOp.pen.width() }.as<float>(),
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>() });
            }
        }
    }

    void native_rendering_context::draw_arcs(const render_batch& aDrawArcOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixel, false };

        auto& firstOp = static_variant_cast<const graphics_operation::draw_arc&>(**aDrawArcOps.cbegin());

        if (std::holds_alternative<gradient>(firstOp.fill))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.fill));
        else if (std::holds_alternative<gradient>(firstOp.pen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(firstOp.pen.color()));

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Arc);

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u * (aDrawArcOps.cend() - aDrawArcOps.cbegin())) };

            for (auto op = aDrawArcOps.cbegin(); op != aDrawArcOps.cend(); ++op)
            {
                update_state(*op);

                auto& drawOp = static_variant_cast<const graphics_operation::draw_arc&>(**op);
                auto const& center = drawOp.center + origin();
                auto boundingRect = rect{ center - point{ drawOp.radius, drawOp.radius }, size{ drawOp.radius * 2.0 } }.inflated(drawOp.pen.width() / 2.0);
                auto vertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
                auto const function = to_function(*this, drawOp.pen.color(), boundingRect);

                for (auto const& v : vertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(drawOp.fill) ?
                            static_variant_cast<color>(drawOp.fill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.fill) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ center.x, center.y, drawOp.radius, drawOp.startAngle }.as<float>(),
                        vec4{ drawOp.endAngle }.as<float>(),
                        vec4{
                            drawOp.pen.width() ? drawOp.pen.secondary_color().has_value() ? 2.0 : 1.0 : 0.0,
                            !logical_operation_active() ?
                                drawOp.pen.anti_aliased() ?
                                    0.5 : 0.0 :
                                0.0,
                            drawOp.pen.secondary_width(),
                            drawOp.pen.width() }.as<float>(),
                        std::holds_alternative<color>(drawOp.pen.color()) ?
                            static_variant_cast<color>(drawOp.pen.color()).with_combined_alpha(iFastState.opacity).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(drawOp.pen.color()) ? 0.0f : 1.0f },
                        drawOp.pen.secondary_color().value_or(vec4{}).with_combined_alpha(iFastState.opacity).as<float>() });
            }
        }
    }

    void native_rendering_context::draw_cubic_bezier(const point& aP0, const point& aP1, const point& aP2, const point& aP3, const pen& aPen)
    {
        if (!aPen.width())
            return;

        auto const p0 = aP0 + origin();
        auto const p1 = aP1 + origin();
        auto const p2 = aP2 + origin();
        auto const p3 = aP3 + origin();

        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::CubicBezier);

        if (std::holds_alternative<gradient>(aPen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(aPen.color()));

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u) };

            auto boundingRect = rect{ p0.min(p1.min(p2.min(p3))), p0.max(p1.max(p2.max(p3))) }.inflated(aPen.width());
            auto const function = to_function(*this, aPen.color(), boundingRect);
            auto rectVertices = rect_vertices<vec3f>(boundingRect, mesh_type::Triangles);
            if (aPen.width())
                for (auto const& v : rectVertices)
                    triangleRenderer.push_back({ v,
                        std::holds_alternative<color>(aPen.color()) ?
                            static_variant_cast<color>(aPen.color()).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, std::holds_alternative<std::monostate>(aPen.color()) ? 0.0f : 1.0f },
                        {},
                        function,
                        vec4{ p0.x, p0.y, p1.x, p1.y }.as<float>(),
                        vec4{ p2.x, p2.y, p3.x, p3.y }.as<float>(),
                        vec4{ 0.0, 0.0, 0.0, aPen.width() }.as<float>() });
        }
    }

    void native_rendering_context::draw_path(const ssbo_range& aPath, path_shape aPathShape, const rect aBoundingRect, const pen& aPen, const brush& aFill)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixelUsesOffset, false };

        switch (aPathShape)
        {
        case path_shape::Polygon:
            if (std::holds_alternative<gradient>(aFill))
                rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(aFill));
            else if (std::holds_alternative<gradient>(aPen.color()))
                rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(aPen.color()));
            rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::Polygon);
            break;
        case path_shape::LineStrip:
            // (stroked as one shape (see the shape shader's draw_line_strip): where its segments meet or overlap each pixel is drawn once)
            if (!aPen.width())
                return;
            if (std::holds_alternative<gradient>(aPen.color()))
                rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(aPen.color()));
            rendering_engine().default_shader_program().shape_shader().set_shape(shader_shape::LineStrip);
            break;
        default:
            throw std::logic_error("native_rendering_context::draw_path: path shape not yet implemented");
        }

        native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, static_cast<std::size_t>(2u * 3u) };
        add_path(*this, triangleRenderer, aPath, aPathShape, aBoundingRect, aPen, aFill, iFastState.opacity);
    }

    void native_rendering_context::draw_shapes(const render_batch& aDrawShapeOps)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        for (auto const& op : aDrawShapeOps)
        {
            update_state(op);

            auto const& shapeOp = static_variant_cast<const graphics_operation::draw_shape&>(*op);
            fill_shape(shapeOp.mesh, shapeOp.position, shapeOp.fill);
            draw_shape(shapeOp.mesh, shapeOp.position, shapeOp.pen);
        }
    }

    void native_rendering_context::draw_shape(const game::mesh& aMesh, const vec3& aPosition, const pen& aPen)
    {
        if (!aPen.width())
            return;

        if (std::holds_alternative<gradient>(aPen.color()))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const neogfx::gradient&>(aPen.color()));

        auto const& vertices = aMesh.vertices;

        auto lines = line_loop_to_lines(vertices);
        thread_local vec3f_list quads;
        quads.clear();
        lines_to_quads(lines, static_cast<float>(aPen.width()), quads);
        thread_local vec3f_list triangles;
        triangles.clear();
        quads_to_triangles(quads, triangles);

        native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this, triangles.size() };

        auto const function = to_function(*this, aPen.color(), bounding_rect(aMesh) + origin());

        auto const& pos = aPosition.as<float>() + origin().to_vec3().as<float>();

        for (auto const& v : triangles)
            triangleRenderer.push_back({ v + pos,
                std::holds_alternative<color>(aPen.color()) ?
                    static_variant_cast<color>(aPen.color()).as<float>() :
                    vec4f{ 0.0f, 0.0f, 0.0f, 1.0f },
                {},
                function });
    }

    void native_rendering_context::fill_shape(const game::mesh& aMesh, const vec3& aPosition, const brush& aFill)
    {
        if (std::holds_alternative<std::monostate>(aFill))
            return;

        neolib::scoped_flag snap{ iSnapToPixel, false };

        if (std::holds_alternative<gradient>(aFill))
            rendering_engine().default_shader_program().gradient_shader().set_gradient(*this, static_variant_cast<const gradient&>(aFill));

        {
            native_triangle_renderer triangleRenderer{ as_vertex_provider<>(*this), *this };

            auto const& pos = (aPosition + origin().to_vec3()).as<float>();
            auto const& vertices = aMesh.vertices;
            auto const& uv = aMesh.uv;
            vec3f min, max;
            if (std::holds_alternative<gradient>(aFill))
            {
                min = vertices[0].xyz;
                max = min;
                for (auto const& v : vertices)
                {
                    min.x = std::min(min.x, v.x + pos.x);
                    max.x = std::max(max.x, v.x + pos.x);
                    min.y = std::min(min.y, v.y + pos.y);
                    max.y = std::max(max.y, v.y + pos.y);
                }
            }
            auto const function = to_function(*this, aFill, rect{ point{ min.x, min.y }, size{ max.x - min.x, max.y - min.y } });
            if (!triangleRenderer.room_for(aMesh.faces.size() * 3u))
                triangleRenderer.draw_and_execute();
            for (auto const& f : aMesh.faces)
            {
                for (auto vi : f)
                {
                    auto const& v = vertices[vi];
                    triangleRenderer.push_back({
                        v + pos,
                        std::holds_alternative<color>(aFill) ?
                            static_variant_cast<color>(aFill).as<float>() :
                            vec4f{ 0.0f, 0.0f, 0.0f, 1.0f },
                        uv[vi],
                        function });
                }
            }
        }
    }

    void native_rendering_context::draw_entities(game::i_ecs& aEcs, game::scene_layer aLayer, const mat44& aTransformation, bool aReversedDepth)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        // reversed depth (see i_graphics_context::draw_entities): the transformation's clip space depth passed through, and the 
        // depth test passing greater (nearer) depths, while these entities are drawn
        struct reversed_depth
        {
            i_graphics_backend& backend;
            i_standard_vertex_shader& vertexShader;
            bool const reversed;
            reversed_depth(i_graphics_backend& aBackend, i_standard_vertex_shader& aVertexShader, bool aReversed) :
                backend{ aBackend }, vertexShader{ aVertexShader }, reversed{ aReversed }
            {
                if (reversed)
                {
                    backend.set_reversed_depth(true);
                    vertexShader.set_depth_pass_through(true);
                }
            }
            ~reversed_depth()
            {
                if (reversed)
                {
                    backend.set_reversed_depth(false);
                    vertexShader.set_depth_pass_through(false);
                }
            }
        } reversedDepth{ graphics_backend(), rendering_engine().default_shader_program().standard_vertex_shader(), aReversedDepth };

        neolib::scoped_flag snap{ iSnapToPixel, false };

        neolib::scoped_pointer ecs{ iEcs, &aEcs };
        thread_local game::step_time tStepTime = 0;
        if (aLayer == 0)
            tStepTime = aEcs.system<game::time>().world_time();
        neolib::scoped_object stepTime{ iStepTime, tStepTime };

        thread_local std::vector<std::vector<mesh_drawable>> tMeshDrawables;
        // entities with a model_transformation component: cached vertices, transformed on the GPU
        thread_local std::vector<std::vector<mesh_drawable>> tModelDrawables;
        thread_local std::optional<std::uint32_t> tModelTableBase;
        thread_local game::scene_layer tMaxLayer = 0;
        thread_local optional_ecs_render_lock tLock;
        thread_local std::optional<game::scoped_component_data_lock<game::model_transformation>> tModelLock;

        auto ensure_layers = [&](game::scene_layer aLayers)
        {
            if (tMeshDrawables.size() <= static_cast<std::size_t>(aLayers))
                tMeshDrawables.resize(aLayers + 1);
            if (tModelDrawables.size() <= static_cast<std::size_t>(aLayers))
                tModelDrawables.resize(aLayers + 1);
        };
        ensure_layers(aLayer);

        if (aLayer == 0)
        {
            for (auto& d : tMeshDrawables)
                d.clear();
            for (auto& d : tModelDrawables)
                d.clear();
            tModelTableBase = std::nullopt;
            tLock.emplace(aEcs);

            if (aEcs.system_instantiated<game::animator>() && aEcs.system<game::animator>().can_apply())
                aEcs.system<game::animator>().apply();

            auto const& rigidBodies = aEcs.component<game::rigid_body>();
            auto const& animatedMeshFilters = aEcs.component<game::animation_filter>();
            auto const& infos = aEcs.component<game::entity_info>();
            auto const& meshRenderers = aEcs.component<game::mesh_renderer>();
            auto const& meshFilters = aEcs.component<game::mesh_filter>();
            auto const& cache = aEcs.component<game::mesh_render_cache>();
            game::component<game::model_transformation> const* models = nullptr;
            if (aEcs.component_registered<game::model_transformation>() && game::cacheable_vertex_provider(aEcs) != nullptr)
            {
                tModelLock.emplace(aEcs);
                models = &aEcs.component<game::model_transformation>();
            }
            thread_local std::vector<std::pair<game::entity_id, std::uint32_t>> tModelEntries;
            thread_local std::vector<mat44f> tModelMatrices;
            tModelEntries.clear();
            tModelMatrices.clear();
            for (auto entity : meshRenderers.entities())
            {
#if defined(NEOGFX_DEBUG) && !defined(NDEBUG)
                if (infos.entity_record(entity).debug)
                    service<debug::logger>() << neolib::logger::severity::Debug << "Rendering service<i_debug>().layout_item() entity..." << std::endl;
#endif // NEOGFX_DEBUG
                auto const& info = infos.entity_record_no_lock(entity);
                if (info.destroyed)
                    continue;
                auto const& meshRenderer = meshRenderers.entity_record_no_lock(entity);
                // @todo use mesh_renderer::depthTest
                tMaxLayer = std::max(tMaxLayer, meshRenderer.layer);
                for (auto const& patch : meshRenderer.patches)
                    if (patch->layer.has_value())
                        tMaxLayer = std::max(tMaxLayer, patch->layer.value());
                ensure_layers(tMaxLayer);
                // n.b. the model id is passed to the GPU as a float vertex attribute
                auto const model = (models != nullptr && entity <= 0xFFFFFFu && models->has_entity_record_no_lock(entity)) ?
                    &models->entity_record_no_lock(entity) : nullptr;
                auto& drawables = (model != nullptr ? tModelDrawables : tMeshDrawables);
                auto animationFilter = animatedMeshFilters.has_entity_record_no_lock(entity) ?
                    &animatedMeshFilters.entity_record_no_lock(entity) : nullptr;
                auto const& meshFilter = meshFilters.has_entity_record_no_lock(entity) ?
                    meshFilters.entity_record_no_lock(entity) :
                    game::current_animation_frame(animatedMeshFilters.entity_record_no_lock(entity));
                if (animationFilter)
                    drawables[meshRenderer.layer].emplace_back(origin(), meshFilter, *animationFilter, meshRenderer, optional_mat44f{}, entity);
                else
                    drawables[meshRenderer.layer].emplace_back(origin(), meshFilter, meshRenderer, optional_mat44f{}, entity);
                drawables[meshRenderer.layer].back().model = model;
                for (auto const& patch : meshRenderer.patches)
                    if (patch->layer.has_value() && patch->layer.value() != meshRenderer.layer &&
                        (drawables[patch->layer.value()].empty() || drawables[patch->layer.value()].back().entity != entity))
                    {
                        if (animationFilter)
                            drawables[patch->layer.value()].emplace_back(origin(), meshFilter, *animationFilter, meshRenderer, optional_mat44f{}, entity);
                        else
                            drawables[patch->layer.value()].emplace_back(origin(), meshFilter, meshRenderer, optional_mat44f{}, entity);
                        drawables[patch->layer.value()].back().model = model;
                    }
                if (model != nullptr)
                {
                    // transformed on the GPU every frame: the cached vertices are model space (no origin)
                    auto const& rigidBodyTransformation = (rigidBodies.has_entity_record_no_lock(entity) ?
                        to_transformation_matrix(rigidBodies.entity_record_no_lock(entity)) : mat44f::identity());
                    auto const& meshFilterTransformation = (meshFilter.transformation ?
                        *meshFilter.transformation : mat44f::identity());
                    auto const& animationMeshFilterTransformation = (animatedMeshFilters.has_entity_record_no_lock(entity) ?
                        to_transformation_matrix(animatedMeshFilters.entity_record_no_lock(entity)) : mat44f::identity());
                    auto originTranslation = mat44f::identity();
                    auto const entityOrigin = origin().to_vec3().as<float>();
                    originTranslation[3][0] = entityOrigin.x;
                    originTranslation[3][1] = entityOrigin.y;
                    originTranslation[3][2] = entityOrigin.z;
                    tModelEntries.emplace_back(entity, static_cast<std::uint32_t>(tModelMatrices.size()));
                    tModelMatrices.push_back(originTranslation * rigidBodyTransformation * meshFilterTransformation * animationMeshFilterTransformation * model->matrix);
                    tModelMatrices.insert(tModelMatrices.end(), model->joints.begin(), model->joints.end());
                }
                else if (!game::is_render_cache_clean_no_lock(cache, entity))
                {
                    auto const& rigidBodyTransformation = (rigidBodies.has_entity_record_no_lock(entity) ?
                        to_transformation_matrix(rigidBodies.entity_record_no_lock(entity)) : mat44f::identity());
                    auto const& meshFilterTransformation = (meshFilter.transformation ?
                        *meshFilter.transformation : mat44f::identity());
                    auto const& animationMeshFilterTransformation = (animatedMeshFilters.has_entity_record_no_lock(entity) ?
                        to_transformation_matrix(animatedMeshFilters.entity_record_no_lock(entity)) : mat44f::identity());
                    auto const& transformation = rigidBodyTransformation * meshFilterTransformation * animationMeshFilterTransformation;
                    drawables[meshRenderer.layer].back().transformation = transformation;
                    for (auto const& patch : meshRenderer.patches)
                        if (patch->layer.has_value() && patch->layer.value() != meshRenderer.layer &&
                            !drawables[patch->layer.value()].back().transformation.has_value())
                            drawables[patch->layer.value()].back().transformation = transformation;
                }
                if (info.debug)
                    drawables[meshRenderer.layer].back().debug = true;
            }
            if (!tModelEntries.empty())
            {
                // this frame's model matrices and the table mapping entity id to first matrix
                auto& program = rendering_engine().default_shader_program();
                game::entity_id maxEntity = game::null_entity;
                for (auto const& entry : tModelEntries)
                    maxEntity = std::max(maxEntity, entry.first);
                scoped_lock_ssbo<mat4f> matrices{ program.model_matrices(), static_cast<std::uint32_t>(tModelMatrices.size()) };
                std::copy(tModelMatrices.begin(), tModelMatrices.end(), matrices.data());
                scoped_lock_ssbo<std::uint32_t> table{ program.model_table(), static_cast<std::uint32_t>(maxEntity + 1u) };
                for (auto const& entry : tModelEntries)
                    table.data()[entry.first] = matrices.range().first + entry.second;
                tModelTableBase = table.range().first;
                // (given back now: they're reused only once the GPU is done with them, frames later (see native_buffer::blocks_to_free);
                // never given back, the buffers grew every pass of every frame until they were more than the GPU could address, and
                // models were then drawn with the wrong matrices)
                program.model_matrices().free(matrices.range());
                program.model_table().free(table.range());
            }
        }
        if (!tMeshDrawables[aLayer].empty())
        {
            draw_meshes(tLock, as_vertex_provider<>(*this), aLayer,
                &*tMeshDrawables[aLayer].begin(), &*tMeshDrawables[aLayer].begin() + tMeshDrawables[aLayer].size(), aTransformation);
        }
        if (tModelTableBase && !tModelDrawables[aLayer].empty())
        {
            rendering_engine().default_shader_program().standard_vertex_shader().set_model_table_base(*tModelTableBase);
            draw_scene_meshes(*game::cacheable_vertex_provider(aEcs), aLayer,
                tModelDrawables[aLayer].data(), tModelDrawables[aLayer].data() + tModelDrawables[aLayer].size(), aTransformation, *tModelTableBase);
        }
        if (aLayer >= tMaxLayer)
        {
            tMaxLayer = 0;
            for (auto& d : tMeshDrawables)
                d.clear();
            for (auto& d : tModelDrawables)
                d.clear();
            tModelTableBase = std::nullopt;
            tModelLock.reset();
            tLock.reset();
        }
    }

    subpixel_format native_rendering_context::subpixel_format() const
    {
        if (render_target().target_type() == render_target_type::Texture)
            return neogfx::subpixel_format::None;
        // (subpixel glyphs are blended with the render target in the glyph shader, which reads it)
        if (!graphics_backend().has_texture_barrier())
            return neogfx::subpixel_format::None;
        else if (iWidget != nullptr)
            return service<i_surface_manager>().display(iWidget->surface()).subpixel_format();
        // todo: might not be monitor 0!
        return service<i_basic_services>().display(0).subpixel_format();
    }

    void native_rendering_context::draw_glyphs(const render_batch& aDrawGlyphOps)
    {
        thread_local neolib::variable_stack<std::vector<draw_glyph>> glyphCacheStack;
        neolib::variable_stack_context<std::vector<draw_glyph>> context{ glyphCacheStack };

        auto& drawGlyphCache = glyphCacheStack.current();
        drawGlyphCache.clear();

        for (auto op = aDrawGlyphOps.cbegin(); op != aDrawGlyphOps.cend(); ++op)
        {
            update_state(*op);

            auto& drawOp = static_variant_cast<const graphics_operation::draw_glyphs&>(**op);
            auto a = drawOp.attributes.begin();
            for (auto g = drawOp.begin; g != drawOp.end; ++g)
            {
                while (a != drawOp.attributes.end() && (g - drawOp.begin) >= a->end)
                    ++a;
                auto& glyphChar = *g;
                drawGlyphCache.emplace_back(origin(), drawOp.point, &drawOp.glyphText.content(),
                    &glyphChar, a != drawOp.attributes.end() && (g - drawOp.begin) >= a->start ? &a->attributes : nullptr, drawOp.showMnemonics);
            }
        }

        if (drawGlyphCache.empty())
            return;

        // the glyph effect filters (and their filter region), a gradient paper's bounding box and the adornments' lines use our
        // current origin, so a sub-batch with any of these is drawn at its own origin; other glyphs carry their own origin in
        // their meshes (see draw_meshes), so they are drawn together whatever their origins (one draw per stage, not per widget)
        auto const uses_current_origin = [](draw_glyph const& aGlyph)
            {
                if (aGlyph.appearance != nullptr)
                {
                    auto const& appearance = *aGlyph.appearance;
                    if (appearance.effect() || appearance.effect2() || appearance.being_filtered() ||
                        (appearance.paper() && std::holds_alternative<gradient>(*appearance.paper())))
                        return true;
                }
                auto const& glyphChar = *aGlyph.glyphChar;
                return underline(glyphChar) || strike(glyphChar) || (aGlyph.showMnemonics && neogfx::mnemonic(glyphChar));
            };

        auto const savedOrigin = iFastState.origin;
        auto restoreOrigin = [&]() { iFastState.origin = savedOrigin; };
        neolib::scoped_cleanup<decltype(restoreOrigin)> sco{ restoreOrigin };

        auto start = drawGlyphCache.begin();
        bool runUsesOrigin = uses_current_origin(*start);
        bool runMixesOrigins = false;
        for (auto next = std::next(start); next != drawGlyphCache.end(); ++next)
        {
            bool const nextUsesOrigin = uses_current_origin(*next);
            bool const otherOrigin = runMixesOrigins || start->origin != next->origin;
            if ((otherOrigin && (runUsesOrigin || nextUsesOrigin)) ||
                !graphics_operation::batchable(*start->glyphText, *next->glyphText, *start->glyphChar, *next->glyphChar) ||
                !graphics_operation::batchable(*start->appearance, *next->appearance))
            {
                iFastState.origin = start->origin;
                draw_glyphs(&*start, &*next);
                start = next;
                runUsesOrigin = nextUsesOrigin;
                runMixesOrigins = false;
            }
            else
            {
                runUsesOrigin = runUsesOrigin || nextUsesOrigin;
                runMixesOrigins = otherOrigin;
            }
        }
        if (start != drawGlyphCache.end())
        {
            iFastState.origin = start->origin;
            draw_glyphs(&*start, std::next(&*std::prev(drawGlyphCache.end())));
        }
    }

    namespace
    {
        enum class draw_glyphs_stage : std::int32_t
        {
            Paper,
            SpecialEffects,
            EmojiOutline,
            Emoji,
            GlyphOutline,
            Glyph,
            Adornments
        };
    }

    void native_rendering_context::draw_glyphs(const draw_glyph* aBegin, const draw_glyph* aEnd)
    {
        // Ensure texture shader enabled as glyph shader depends on it...
        rendering_engine().default_shader_program().texture_shader().clear_texture();

        disable_anti_alias daa{ *this };
        neolib::scoped_flag snap{ iSnapToPixel, false };

        thread_local std::size_t tNesting;
        neolib::scoped_counter sc{ tNesting };

        thread_local std::vector<std::unique_ptr<draw_glyph_arrays>> tDrawGlyphArraysStack;
        if (tDrawGlyphArraysStack.size() < tNesting)
            tDrawGlyphArraysStack.resize(tNesting);
        if (tDrawGlyphArraysStack[tNesting - 1u] == nullptr)
            tDrawGlyphArraysStack[tNesting - 1u] = std::make_unique<draw_glyph_arrays>();

        auto& tDrawGlyphArrays = *tDrawGlyphArraysStack[tNesting - 1u];
        auto& tMeshOrigins = tDrawGlyphArrays.meshOrigins;
        auto& tMeshFilters = tDrawGlyphArrays.meshFilters;
        auto& tMeshRenderers = tDrawGlyphArrays.meshRenderers;
        auto& tMeshDrawables = tDrawGlyphArrays.drawables;

        draw_glyph const* firstGlyph = nullptr;

        auto draw = [&](draw_glyphs_stage aStage)
            {
                auto passThroughCleanup = [&]() { rendering_engine().default_shader_program().texture_shader().set_pass_through(false); };
                std::optional<neolib::scoped_cleanup<decltype(passThroughCleanup)>> scu;
                if (aStage == draw_glyphs_stage::GlyphOutline || aStage == draw_glyphs_stage::Glyph)
                {
                    rendering_engine().default_shader_program().texture_shader().set_pass_through(true);
                    scu.emplace(passThroughCleanup);
                }

                optional_ecs_render_lock ignore;
                auto const meshCount = tMeshFilters.size();
                bool const barrier = std::any_of(tMeshRenderers.begin(), tMeshRenderers.end(), [](game::mesh_renderer const& r) { return r.barrier; });
                if (!barrier || meshCount <= 1u)
                {
                    for (std::size_t i = 0; i < meshCount; ++i)
                        tMeshDrawables.emplace_back(tMeshOrigins[i], tMeshFilters[i], tMeshRenderers[i]);
                    if (!tMeshDrawables.empty())
                        draw_meshes(ignore, as_vertex_provider<>(*this), 0, &*tMeshDrawables.begin(), &*tMeshDrawables.begin() + tMeshDrawables.size(), mat44::identity());
                }
                else
                {
                    // Subpixel glyphs read back the render target so overlapping glyph quads cannot be drawn
                    // by the same draw call. Find the smallest skip amount such that no two glyphs that are
                    // a multiple of it apart overlap, then draw each skip pass (glyphs 0, n, 2n...; 1, n+1, 2n+1...)
                    // as a single draw call bracketed by texture barriers rather than one draw call (and barrier)
                    // per triangle.
                    constexpr std::size_t MaxSkipAmount = 16u;
                    thread_local std::vector<std::pair<vec2f, vec2f>> tBoxes;
                    tBoxes.clear();
                    for (std::size_t i = 0; i < meshCount; ++i)
                    {
                        auto const& mesh = (tMeshFilters[i].mesh != std::nullopt ? *tMeshFilters[i].mesh : *tMeshFilters[i].sharedMesh);
                        auto const& origin = tMeshOrigins[i].to_vec3().as<float>();
                        std::pair<vec2f, vec2f> box{ vec2f{ std::numeric_limits<float>::max(), std::numeric_limits<float>::max() },
                            vec2f{ std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() } };
                        for (auto const& v : mesh.vertices)
                        {
                            auto const xyz = v + origin;
                            box.first.x = std::min(box.first.x, xyz.x);
                            box.first.y = std::min(box.first.y, xyz.y);
                            box.second.x = std::max(box.second.x, xyz.x);
                            box.second.y = std::max(box.second.y, xyz.y);
                        }
                        tBoxes.push_back(box);
                    }
                    auto const overlaps = [&](std::size_t a, std::size_t b)
                    {
                        auto const& lhs = tBoxes[a];
                        auto const& rhs = tBoxes[b];
                        return lhs.first.x < rhs.second.x && rhs.first.x < lhs.second.x &&
                            lhs.first.y < rhs.second.y && rhs.first.y < lhs.second.y;
                    };
                    std::size_t skipAmount = 1u;
                    for (std::size_t i = 0; i < meshCount && skipAmount < MaxSkipAmount; ++i)
                        for (std::size_t j = i + skipAmount; j < std::min(meshCount, i + MaxSkipAmount); ++j)
                            if (overlaps(i, j))
                                skipAmount = j - i + 1u;
                    if (skipAmount >= MaxSkipAmount)
                        skipAmount = meshCount; // pathological overlap: one glyph per draw call

                    auto const first = tMeshFilters.data();
                    auto const last = first + meshCount;
                    tMeshDrawables.reserve(meshCount);
                    std::size_t passStart = 0u;
                    std::size_t previous = 0u;
                    auto draw_pass = [&]()
                    {
                        // draw_patch's use_shader_program clears the glyph shader on exit so re-apply it for subsequent passes
                        if (passStart > 0u && firstGlyph != nullptr)
                            rendering_engine().default_shader_program().glyph_shader().set_first_glyph(*this, *firstGlyph->glyphText, *firstGlyph->glyphChar);
                        if (tMeshDrawables.size() > passStart)
                            draw_meshes(ignore, as_vertex_provider<>(*this), 0, tMeshDrawables.data() + passStart, tMeshDrawables.data() + tMeshDrawables.size(), mat44::identity());
                        passStart = tMeshDrawables.size();
                    };
                    for (skip_iterator<game::mesh_filter> mf{ first, last, skipAmount }; mf != last; ++mf)
                    {
                        auto const i = static_cast<std::size_t>(&*mf - first);
                        if (i < previous)
                            draw_pass();
                        tMeshDrawables.emplace_back(tMeshOrigins[i], tMeshFilters[i], tMeshRenderers[i]);
                        previous = i;
                    }
                    draw_pass();
                }

                tMeshOrigins.clear();
                tMeshFilters.clear();
                tMeshRenderers.clear();
                tMeshDrawables.clear();
            };

        optional_rect boundingRect;

        auto bounding_rect = [&]()
            {
                if (!boundingRect)
                {
                    for (auto const& drawOp : std::ranges::subrange(aBegin, aEnd))
                    {
                        auto const& glyphChar = *drawOp.glyphChar;
                        // todo: union of AABB of cell and shape quads(, and transform?)
                        auto const aabb = to_aabb_2d(glyphChar.cell.begin(), glyphChar.cell.end());
                        rect glyphRect{ aabb };
                        glyphRect.translate(point{ drawOp.point });
                        if (boundingRect == std::nullopt)
                            boundingRect = glyphRect;
                        else
                            boundingRect->combine(glyphRect);
                    }
                }
                return boundingRect;
            };

        auto shape_quad = [&](font const& glyphFont, glyph_char const& glyphChar, bool outline = false) -> quadf_2d
            {
                static optional_mat44f const italicTransformGui = mat44f{
                        { 1.0f, 0.0f, 0.0f, 0.0f },
                        { -0.25f, 1.0f, 0.0f, 0.0f },
                        { 0.0f, 0.0f, 1.0f, 0.0f },
                        { 0.0f, 0.0f, 0.0f, 1.0f } };
                static optional_mat44f const italicTransformGame = mat44f{
                        { 1.0f, 0.0f, 0.0f, 0.0f },
                        { 0.25f, 1.0f, 0.0f, 0.0f },
                        { 0.0f, 0.0f, 1.0f, 0.0f },
                        { 0.0f, 0.0f, 0.0f, 1.0f } };
                auto const& italicTransform = ((glyphFont.style() & font_style::EmulatedItalic) != font_style::EmulatedItalic) ?
                    optional_mat44f{} :
                    logical_coordinate_system() == neogfx::logical_coordinate_system::AutomaticGui ?
                    italicTransformGui : italicTransformGame;

                quadf_2d shapeQuad;

                if (!outline)
                {
                    if (!italicTransform)
                        return glyphChar.shape;
                    shapeQuad = glyphChar.shape;
                }
                else
                    shapeQuad = glyphChar.outlineShape.value_or(glyphChar.shape);

                if (!italicTransform)
                    return shapeQuad;

                vec2f centeringTranslation;
                shapeQuad = center_quad(shapeQuad, centeringTranslation);
                for (auto& v : shapeQuad)
                    v = (*italicTransform * vec3f{ v } + -vec3f{ centeringTranslation }).xy;

                return shapeQuad;
            };

        std::size_t normalGlyphCount = 0;

        optional_rect filterRegion;
        std::optional<scoped_blending_mode> blendingMode;

        std::chrono::duration<double> since = std::chrono::steady_clock::now().time_since_epoch();

        auto paper_maybe_animated = [&](draw_glyph const& aGlyph) -> std::optional<game::color>
            {
                if (!std::holds_alternative<color>(*aGlyph.appearance->paper()))
                    return std::optional<game::color>{};
                else if (!aGlyph.appearance->animation() || !std::holds_alternative<color>(aGlyph.appearance->ink()) ||
                    aGlyph.appearance->animation()->type() != text_animation_type::Flash)
                    return to_ecs_component(std::get<color>(*aGlyph.appearance->paper()));
                else
                    return to_ecs_component(
                        mix(
                            std::get<color>(*aGlyph.appearance->paper()),
                            std::get<color>(aGlyph.appearance->ink()),
                            partitioned_ease(aGlyph.appearance->animation()->easing(),
                                std::fmod(since.count() * aGlyph.appearance->animation()->frequency(), 1.0))));
            };

        auto ink_maybe_animated = [&](draw_glyph const& aGlyph, text_color const& aInk) -> std::optional<game::color>
            {
                if (!std::holds_alternative<color>(aInk))
                    return std::optional<game::color>{};
                else if (!aGlyph.appearance->animation() ||
                    aGlyph.appearance->animation()->type() == text_animation_type::None)
                    return to_ecs_component(std::get<color>(aInk));
                else if (aGlyph.appearance->animation()->type() == text_animation_type::Flash &&
                    aGlyph.appearance->paper() && std::holds_alternative<color>(*aGlyph.appearance->paper()))
                    return to_ecs_component(
                        mix(
                            std::get<color>(aInk),
                            std::get<color>(*aGlyph.appearance->paper()),
                            partitioned_ease(aGlyph.appearance->animation()->easing(),
                                std::fmod(since.count() * aGlyph.appearance->animation()->frequency(), 1.0))));
                else if (aGlyph.appearance->animation()->type() == text_animation_type::Blink)
                    return to_ecs_component(
                        mix(
                            std::get<color>(aGlyph.appearance->ink().with_alpha(1.0)),
                            std::get<color>(aGlyph.appearance->ink().with_alpha(0.0)),
                            partitioned_ease(aGlyph.appearance->animation()->easing(),
                                std::fmod(since.count() * aGlyph.appearance->animation()->frequency(), 1.0))));
                else
                    return to_ecs_component(std::get<color>(aInk));
            };

        for (auto stage : {
            draw_glyphs_stage::Paper,
            draw_glyphs_stage::SpecialEffects,
            draw_glyphs_stage::EmojiOutline,
            draw_glyphs_stage::Emoji,
            draw_glyphs_stage::GlyphOutline,
            draw_glyphs_stage::Glyph,
            draw_glyphs_stage::Adornments })
        {
            switch (stage)
            {
            case draw_glyphs_stage::Paper:
                for (auto const& drawOp : std::ranges::subrange(aBegin, aEnd))
                {
                    auto const& glyphChar = *drawOp.glyphChar;

                    if (!is_whitespace(glyphChar) && !is_emoji(glyphChar))
                        ++normalGlyphCount;

                    if (drawOp.appearance->being_filtered())
                        continue;

                    auto& textEffect = drawOp.appearance->effect();
                    auto& textEffect2 = drawOp.appearance->effect2();

                    auto consider = [&](optional_text_effect const& aEffect)
                        {
                            if (!aEffect)
                                return false;
                            switch (aEffect->type())
                            {
                            case text_effect_type::Outline:
                                return is_emoji(glyphChar);
                            case text_effect_type::Glow:
                            case text_effect_type::Shadow:
                            case text_effect_type::OutlineGlow:
                            case text_effect_type::OutlineShadow:
                                return true;
                            default:
                                return false;
                            }
                        };

                    if (consider(textEffect) || consider(textEffect2))
                    {
                        if (!filterRegion)
                            filterRegion = bounding_rect().value();
                        if (!blendingMode)
                            blendingMode.emplace(*this, drawOp.appearance->bright() ? blending_mode::Default : blending_mode::Filter);
                    }

                    if (drawOp.appearance->paper() != std::nullopt)
                    {
                        auto const& mesh = to_ecs_component(drawOp.point + quadf{ glyphChar.cell[0], glyphChar.cell[1], glyphChar.cell[2], glyphChar.cell[3] }, mesh_type::Triangles);

                        tMeshOrigins.push_back(drawOp.origin);
                        tMeshFilters.push_back(game::mesh_filter{ {}, mesh });
                        tMeshRenderers.push_back(
                            game::mesh_renderer{
                                game::material{
                                    paper_maybe_animated(drawOp),
                                    std::holds_alternative<gradient>(*drawOp.appearance->paper()) ?
                                        to_ecs_component(std::get<gradient>(*drawOp.appearance->paper()).with_bounding_box_if_none(bounding_rect().value() + drawOp.origin)) :
                                        std::optional<game::gradient>{}} });
                    }
                }
                break;
            case draw_glyphs_stage::SpecialEffects:
                if (filterRegion)
                {
                    for (auto effect : { 0, 1 })
                    {
                        std::optional<scoped_filter<blur_filter>> filter;
                        scalar opacity = 1.0;
                        for (auto const& drawOp : std::ranges::subrange(aBegin, aEnd))
                        {
                            if (drawOp.appearance->being_filtered())
                                continue;

                            auto const& textEffect = (effect == 0 ? drawOp.appearance->effect() : drawOp.appearance->effect2());
                            if (!textEffect)
                                continue;

                            if (textEffect->type() != text_effect_type::Glow &&
                                textEffect->type() != text_effect_type::Shadow &&
                                textEffect->type() != text_effect_type::OutlineGlow &&
                                textEffect->type() != text_effect_type::OutlineShadow)
                                continue;

                            auto& glyphText = *drawOp.glyphText;
                            auto const& glyphChar = *drawOp.glyphChar;

                            if (is_whitespace(glyphChar))
                                continue;

                            if (is_emoji(glyphChar) && textEffect->ignore_emoji())
                                continue;

                            bool const renderEffects = !drawOp.appearance->only_calculate_effect() && textEffect;
                            if (!renderEffects)
                                continue;

                            if (!filter)
                            {
                                auto const bright = ((textEffect->flags() & text_effect_flags::Bright) == text_effect_flags::Bright);
                                auto const blur = (
                                    (textEffect->flags() & text_effect_flags::Blur) == text_effect_flags::Blur ||
                                    (textEffect->flags() & text_effect_flags::Glow) != text_effect_flags::Glow ?
                                    textEffect->width() : 1.0);
                                auto const glow = ((textEffect->flags() & text_effect_flags::Glow) == text_effect_flags::Glow ?
                                    (bright ?
                                        neogfx::gain{ blur_filter::glow_gain(textEffect->width()) } :
                                        vec4{ 1.0, 1.0, 1.0, blur_filter::glow_gain(textEffect->width()) }) :
                                    neogfx::gain{});
                                auto const blend = (bright ? blending_mode::Lighten : blending_mode::FilterFinish);
                                filter.emplace(*this, blur_filter{
                                    *filterRegion, blur, glow,
                                    blurring_algorithm::Gaussian,
                                    textEffect->aux1(), textEffect->aux2(), blending_mode::Filter, blend });
                                opacity = textEffect->color().alpha() / 255.0;
                            }

                            filter->front_buffer().draw_glyph(
                                drawOp.point.as<scalar>() + textEffect->offset(),
                                glyphText,
                                glyphChar,
                                drawOp.appearance->as_being_filtered(*textEffect));
                        }
                        if (filter)
                        {
                            scoped_opacity so{ *this, opacity * this->opacity() };
                            filter = std::nullopt;
                        }
                    }
                }
                break;
            case draw_glyphs_stage::EmojiOutline:
                if (filterRegion)
                {
                    for (auto effect : { 0, 1 })
                    {
                        std::optional<scoped_filter<dilate_filter>> filter;
                        scalar opacity = 1.0;

                        for (auto const& drawOp : std::ranges::subrange(aBegin, aEnd))
                        {
                            if (drawOp.appearance->being_filtered())
                                continue;

                            auto& glyphText = *drawOp.glyphText;
                            auto& glyphChar = *drawOp.glyphChar;
                            auto const& glyphFont = glyphText.glyph_font(glyphChar);

                            if (!is_emoji(glyphChar))
                                continue;

                            auto const& textEffect = (effect == 0 ? drawOp.appearance->effect() : drawOp.appearance->effect2());

                            if (!textEffect || textEffect->ignore_emoji())
                                continue;

                            if (textEffect->type() != text_effect_type::Outline)
                                continue;

                            if (drawOp.appearance->only_calculate_effect())
                                continue;

                            auto const radius = glyphFont.info().outline().radius;

                            if (radius == 0.0)
                                continue;

                            if (!filter)
                            {
                                filter.emplace(*this, dilate_filter::fast_outline(*filterRegion, radius));
                                opacity = textEffect->color().alpha() / 255.0;
                            }

                            filter->front_buffer().draw_glyph(
                                drawOp.point.as<scalar>() + textEffect->offset(),
                                glyphText,
                                glyphChar,
                                drawOp.appearance->as_being_filtered(*textEffect));
                        }

                        if (filter)
                        {
                            scoped_opacity so{ *this, opacity * this->opacity() };
                            filter = std::nullopt;
                        }
                    }
                }
                break;
            case draw_glyphs_stage::Emoji:
                for (auto const& drawOp : std::ranges::subrange(aBegin, aEnd))
                {
                    auto& glyphText = *drawOp.glyphText;
                    auto& glyphChar = *drawOp.glyphChar;
                    auto const& glyphFont = glyphText.glyph_font(glyphChar);

                    if (is_whitespace(glyphChar) || !is_emoji(glyphChar))
                        continue;

                    auto const& shapeQuad = shape_quad(glyphFont, glyphChar);

                    auto const& glyphQuad = quadf_2d{
                        (glyphChar.cell[0] + shapeQuad[0]).round(),
                        (glyphChar.cell[0] + shapeQuad[1]).round(),
                        (glyphChar.cell[0] + shapeQuad[2]).round(),
                        (glyphChar.cell[0] + shapeQuad[3]).round() } + ~drawOp.point.as<float>().xy;

                    auto const& mesh = to_ecs_component(glyphQuad, mesh_type::Triangles);

                    auto const& emojiAtlas = rendering_engine().font_manager().emoji_atlas();
                    auto const& emojiTexture = emojiAtlas.emoji_texture(glyphChar.value).as_sub_texture();
                    auto const& ink = !filtered_content_ink_is_effect_color(drawOp.appearance->being_filtered()) ?
                        (drawOp.appearance->ignore_emoji() ? neolib::none : drawOp.appearance->ink()) :
                        (drawOp.appearance->being_filtered()->ignore_emoji() ? neolib::none : drawOp.appearance->being_filtered()->color());
                    tMeshOrigins.push_back(drawOp.origin);
                    tMeshFilters.push_back(game::mesh_filter{ {}, mesh });
                    tMeshRenderers.push_back(game::mesh_renderer
                        {
                            game::material
                            {
                                ink_maybe_animated(drawOp, ink),
                                std::holds_alternative<gradient>(ink) ?
                                    to_ecs_component(static_variant_cast<const gradient&>(ink).with_bounding_box_if_none(
                                        rect{ to_aabb_2d(glyphQuad.begin(), glyphQuad.end()) } + drawOp.origin)) :
                                    std::optional<game::gradient>{},
                                {},
                                to_ecs_component(emojiTexture),
                                !drawOp.appearance->being_filtered() ?
                                    drawOp.appearance->ignore_emoji() ?
                                        shader_effect::None : shader_effect::Colorize :
                                    drawOp.appearance->being_filtered()->ignore_emoji() ?
                                        shader_effect::None : to_ecs_component(drawOp.appearance->being_filtered()->type())
                            }
                        });
                }
                break;
            case draw_glyphs_stage::GlyphOutline:
            case draw_glyphs_stage::Glyph:
            {
                bool updateGlyphShader = true;

                for (auto const& drawOp : std::ranges::subrange(aBegin, aEnd))
                {
                    auto& glyphText = *drawOp.glyphText;
                    auto& glyphChar = *drawOp.glyphChar;

                    if (is_whitespace(glyphChar) || is_emoji(glyphChar))
                        continue;

                    auto const& theGlyph = glyphText.glyph(glyphChar);
                    auto const& glyphFont = glyphText.glyph_font(glyphChar);

                    if (updateGlyphShader)
                    {
                        updateGlyphShader = false;
                        firstGlyph = &drawOp;
                        rendering_engine().default_shader_program().glyph_shader().set_first_glyph(*this, glyphText, glyphChar);
                    }

                    bool const subpixelRender = subpixel(glyphChar) && theGlyph.subpixel();

                    if (stage == draw_glyphs_stage::GlyphOutline)
                    {
                        if (!theGlyph.has_outline_texture())
                            continue;

                        // (an array, not a choice of std::initializer_lists: the chosen list would be a copy whose elements die with the other)
                        auto const textEffects = drawOp.appearance->being_filtered() ?
                            std::array<text_effect const*, 2>{ drawOp.appearance->being_filtered(), nullptr } :
                            std::array<text_effect const*, 2>{
                                drawOp.appearance->effect() ? &*drawOp.appearance->effect() : nullptr,
                                drawOp.appearance->effect2() ? &*drawOp.appearance->effect2() : nullptr };
                        for (auto textEffect : textEffects)
                        {
                            if (!textEffect)
                                continue;
                            if (textEffect->type() != text_effect_type::Outline &&
                                !(drawOp.appearance->being_filtered() &&
                                    (textEffect->type() == text_effect_type::OutlineGlow ||
                                        textEffect->type() == text_effect_type::OutlineShadow)))
                                continue;

                            auto const& shapeQuad = shape_quad(glyphFont, glyphChar, true);

                            auto const& glyphQuad = quadf_2d{
                                (glyphChar.cell[0] + shapeQuad[0]).round(),
                                (glyphChar.cell[0] + shapeQuad[1]).round(),
                                (glyphChar.cell[0] + shapeQuad[2]).round(),
                                (glyphChar.cell[0] + shapeQuad[3]).round() } + ~drawOp.point.as<float>().xy;

                            auto const& mesh = to_ecs_component(glyphQuad, mesh_type::Triangles);
                            auto const& ink = textEffect->color().with_alpha(
                                textEffect->type() == text_effect_type::Outline ? textEffect->color().alpha() / 255.0 : 1.0);
                            tMeshOrigins.push_back(drawOp.origin);
                            tMeshFilters.push_back(game::mesh_filter{ {}, mesh });
                            tMeshRenderers.push_back(
                                game::mesh_renderer{
                                    game::material{
                                        ink_maybe_animated(drawOp, ink),
                                        std::holds_alternative<gradient>(ink) ?
                                            to_ecs_component(static_variant_cast<const gradient&>(ink).with_bounding_box_if_none(
                                                rect{ to_aabb_2d(glyphQuad.begin(), glyphQuad.end()) } + drawOp.origin)) :
                                            std::optional<game::gradient>{},
                                        {},
                                        to_ecs_component(theGlyph.outline_texture()),
                                        (filterRegion || drawOp.appearance->being_filtered()) && !drawOp.appearance->bright() ?
                                            shader_effect::MultiplyAlpha : shader_effect::Ignore },
                                    {},
                                    true,
                                    0,
                                    true,
                                    {}, subpixelRender });
                        }
                        continue;
                    }

                    auto const& shapeQuad = shape_quad(glyphFont, glyphChar);

                    auto const& glyphQuad = quadf_2d{
                        (glyphChar.cell[0] + shapeQuad[0]).round(),
                        (glyphChar.cell[0] + shapeQuad[1]).round(),
                        (glyphChar.cell[0] + shapeQuad[2]).round(),
                        (glyphChar.cell[0] + shapeQuad[3]).round() } + ~drawOp.point.as<float>().xy;

                    auto const& mesh = to_ecs_component(glyphQuad, mesh_type::Triangles);
                    auto const& ink = !filtered_content_ink_is_effect_color(drawOp.appearance->being_filtered()) ?
                        drawOp.appearance->ink() : drawOp.appearance->being_filtered()->color().with_alpha(1.0);
                    tMeshOrigins.push_back(drawOp.origin);
                    tMeshFilters.push_back(game::mesh_filter{ {}, mesh });
                    tMeshRenderers.push_back(
                        game::mesh_renderer{
                            game::material{
                                ink_maybe_animated(drawOp, ink),
                                std::holds_alternative<gradient>(ink) ?
                                    to_ecs_component(static_variant_cast<const gradient&>(ink).with_bounding_box_if_none(rect{ to_aabb_2d(glyphQuad.begin(), glyphQuad.end()) } + drawOp.origin)) :
                                    std::optional<game::gradient>{},
                                {},
                                to_ecs_component(theGlyph.texture()),
                                (filterRegion || drawOp.appearance->being_filtered()) && !drawOp.appearance->bright() ?
                                    shader_effect::MultiplyAlpha : shader_effect::Ignore },
                            {},
                            true,
                            0,
                            true,
                            {}, subpixelRender });
                }
            }
            break;
            case draw_glyphs_stage::Adornments:
            {
                for (auto const& drawOp : std::ranges::subrange(aBegin, aEnd))
                {
                    auto& glyphText = *drawOp.glyphText;
                    auto& glyphChar = *drawOp.glyphChar;
                    auto const baseline = static_cast<float>(glyphText.baseline());
                    auto const& pos = drawOp.point;

                    if (underline(glyphChar) || (drawOp.showMnemonics && neogfx::mnemonic(glyphChar)))
                    {
                        auto const& ink = !filtered_content_ink_is_effect_color(drawOp.appearance->being_filtered()) ?
                            drawOp.appearance->ink() : drawOp.appearance->being_filtered()->color();

                        auto const& glyphFont = glyphText.glyph_font(glyphChar);
                        auto const& shapeQuad = shape_quad(glyphFont, glyphChar);

                        auto const& majorFont = glyphText.major_font();
                        auto const yUnderline = std::floor(static_cast<float>(majorFont.native_font_face().underline_position()));
                        auto const cyUnderline = std::round(static_cast<float>(majorFont.native_font_face().underline_thickness()));

                        if (drawOp.appearance->smart_underline() &&
                            !is_whitespace(glyphChar) && !is_emoji(glyphChar) &&
                            (glyphFont.style() & font_style::EmulatedItalic) != font_style::EmulatedItalic &&
                            logical_coordinate_system() == neogfx::logical_coordinate_system::AutomaticGui)
                        {
                            auto const& theGlyph = glyphText.glyph(glyphChar);

                            auto const& testLine = texture_line_segment{
                                { -shapeQuad[0].x, shapeQuad[0].y - (baseline - yUnderline) },
                                { -shapeQuad[0].x + glyphChar.cell[1].x - glyphChar.cell[0].x, shapeQuad[0].y - (baseline - yUnderline)} };

                            thread_local vector<texture_line_segment> lineSegments;
                            lineSegments = theGlyph.texture().intersection(testLine, rect{ point{}, theGlyph.texture().extents() },
                                vec2{ std::max<scalar>(3.0_dip, drawOp.appearance->effect() ? drawOp.appearance->effect().value().width() : 0.0), 1.0 });
                            for (auto& segment : lineSegments)
                            {
                                segment.v1.x += (shapeQuad[0].x + glyphChar.cell[0].x);
                                segment.v2.x += (shapeQuad[0].x + glyphChar.cell[0].x);
                                /// @todo apply any transformation to the line segment
                            }
                            if (lineSegments.empty())
                                draw_line(
                                    pos + vec3f{ glyphChar.cell[0].x, glyphChar.cell[0].y + baseline - yUnderline },
                                    pos + vec3f{ glyphChar.cell[1].x, glyphChar.cell[1].y + baseline - yUnderline },
                                    pen{ ink, cyUnderline, false });
                            else
                            {
                                auto lineSegment = lineSegments.begin();
                                for (float x = glyphChar.cell[0].x; lineSegment != lineSegments.end() && x < glyphChar.cell[1].x;)
                                {
                                    draw_line(
                                        pos + vec3f{ x, glyphChar.cell[0].y + baseline - yUnderline },
                                        pos + vec3f{ static_cast<float>(lineSegment->v1.x), glyphChar.cell[1].y + baseline - yUnderline },
                                        pen{ ink, cyUnderline, false });
                                    x = static_cast<float>(lineSegment->v2.x);
                                    if (++lineSegment == lineSegments.end())
                                    {
                                        draw_line(
                                            pos + vec3f{ x, glyphChar.cell[0].y + baseline - yUnderline },
                                            pos + vec3f{ glyphChar.cell[1].x, glyphChar.cell[1].y + baseline - yUnderline },
                                            pen{ ink, cyUnderline, false });
                                    }
                                }
                            }
                        }
                        else
                        {
                            draw_line(
                                pos + vec3f{ glyphChar.cell[0].x, glyphChar.cell[0].y + baseline - yUnderline },
                                pos + vec3f{ glyphChar.cell[1].x, glyphChar.cell[1].y + baseline - yUnderline },
                                pen{ ink, cyUnderline, false });
                        }
                    }

                    if (strike(glyphChar))
                    {
                        auto const& ink = !filtered_content_ink_is_effect_color(drawOp.appearance->being_filtered()) ?
                            drawOp.appearance->ink() : drawOp.appearance->being_filtered()->color();

                        auto const& glyphFont = glyphText.glyph_font(glyphChar);
                        auto const& majorFont = glyphText.major_font();
                        auto const yStrike = std::round(static_cast<float>(glyphFont.ascender()) * 0.3f);
                        auto const cyStrike = std::max(1.0f, std::round(static_cast<float>(majorFont.native_font_face().underline_thickness())));

                        draw_line(
                            pos + vec3f{ glyphChar.cell[0].x, glyphChar.cell[0].y + baseline - yStrike },
                            pos + vec3f{ glyphChar.cell[1].x, glyphChar.cell[1].y + baseline - yStrike },
                            pen{ ink, cyStrike, false });
                    }
                }
            }
            break;
            }
            draw(stage);
        }
    }

    void native_rendering_context::draw_mesh(const game::mesh& aMesh, const game::material& aMaterial, const mat44& aTransformation, const std::optional<game::filter>& aFilter)
    {
        draw_mesh(game::mesh_filter{ { aMesh }, {}, {} }, game::mesh_renderer{ aMaterial, {}, true, 0, true, aFilter }, aTransformation);
    }

    void native_rendering_context::draw_mesh(const game::mesh_filter& aMeshFilter, const game::mesh_renderer& aMeshRenderer, const mat44& aTransformation)
    {
        if (!aMeshRenderer.render)
            return;

        mesh_drawable drawable
        {
            origin(),
            aMeshFilter,
            aMeshRenderer
        };
        optional_ecs_render_lock ignore;
        draw_meshes(ignore, as_vertex_provider<>(*this), aMeshRenderer.layer, &drawable, &drawable + 1, aTransformation);
    }

    void native_rendering_context::draw_meshes(optional_ecs_render_lock& aLock, i_vertex_provider& aVertexProvider, game::scene_layer aLayer, mesh_drawable* aFirst, mesh_drawable* aLast, const mat44& aTransformation)
    {
        auto const logicalCoordinates = logical_coordinates();
        auto const defaultDecalOffset = static_cast<float>(logicalCoordinates.z_far() * 1e-5);

        thread_local patch_drawable tPatchDrawable = {};
        tPatchDrawable.provider = &aVertexProvider;
        tPatchDrawable.items.clear();

        auto cache = aVertexProvider.cacheable() ? &aVertexProvider.cache() : nullptr;

        std::size_t vertexCount = 0;
        std::size_t cachedVertexCount = 0;
        for (auto md = aFirst; md != aLast; ++md)
        {
            auto& meshDrawable = *md;
            auto& meshRenderer = *meshDrawable.renderer;
            if (!meshRenderer.render)
                continue;

            auto& meshFilter = *meshDrawable.meshFilter;
            bool const cached = cache && meshDrawable.entity != null_entity &&
                game::is_render_cache_valid_no_lock(*cache, meshDrawable.entity);
            auto& mesh = (meshFilter.mesh != std::nullopt ? *meshFilter.mesh : *meshFilter.sharedMesh);
            auto const& faces = mesh.faces;

            vertexCount += faces.size() * 3;
            if (cached)
                cachedVertexCount += faces.size() * 3;
            for (auto const& meshPatch : meshRenderer.patches)
            {
                vertexCount += meshPatch->faces.size() * 3;
                if (cached)
                    cachedVertexCount += meshPatch->faces.size() * 3;
            }
        }

        auto& vertexBuffer = static_cast<native_vertex_buffer<>&>(service<i_rendering_engine>().vertex_buffer(aVertexProvider));
        auto& vertices = vertexBuffer.vertices();
        auto const extra = vertexCount - cachedVertexCount;
        if (!vertices.room_for(extra))
            vertices.need(vertices.capacity() + extra);

        std::optional<neolib::cookie> textureId;
        optional_aabb_2df materialSubtexture;
        uv_calculator const* uvCalculator = nullptr;

        for (auto md = aFirst; md != aLast; ++md)
        {
            auto& meshDrawable = *md;
            auto& meshRenderer = *meshDrawable.renderer;
            if (!meshRenderer.render)
                continue;

            auto& meshFilter = *meshDrawable.meshFilter;
            thread_local game::mesh_render_cache ignore;
            ignore = {};
            auto const& meshRenderCache = (cache && meshDrawable.entity != null_entity ? cache->entity_record_no_lock(meshDrawable.entity, true) : ignore);
            auto& mesh = (meshFilter.mesh != std::nullopt ? *meshFilter.mesh : *meshFilter.sharedMesh);
            auto const& origin = meshDrawable.origin.to_vec3().as<float>();
            auto const& transformation = meshDrawable.transformation;
            auto const& faces = mesh.faces;
            auto const& material = meshRenderer.material;
            vec4f const defaultColor{ 1.0f, 1.0f, 1.0f, 1.0f };

            auto add_item = [&](vec2u32& cacheIndices, game::scene_layer aItemLayer, auto const& mesh, auto const& patch, std::size_t aDecalRank)
                {
                    if (aItemLayer != aLayer)
                        return false;

                    auto const& itemFaces = (patch == game::mesh_filter_patch ? faces : patch->faces);
                    if (itemFaces.empty())
                        return false;

                    auto const& itemMaterial = (patch == game::mesh_filter_patch ? material : patch->material);

                    optional_mat44f itemTransformation;
                    if (meshDrawable.animationFilter)
                        itemTransformation = (*meshDrawable.animationFilter)(iStepTime, patch);
                    if (transformation)
                    {
                        if (itemTransformation)
                            itemTransformation = *transformation * *itemTransformation;
                        else
                            itemTransformation = transformation;
                    }

                    auto const function = (
                        itemMaterial.gradient && itemMaterial.gradient->boundingBox ?
                        vec4f{
                            itemMaterial.gradient->boundingBox->min.x, itemMaterial.gradient->boundingBox->min.y,
                            itemMaterial.gradient->boundingBox->max.x, itemMaterial.gradient->boundingBox->max.y } :
                            meshRenderer.filter && meshRenderer.filter->boundingBox ?
                        vec4f{
                            meshRenderer.filter->boundingBox->min.x, meshRenderer.filter->boundingBox->min.y,
                            meshRenderer.filter->boundingBox->max.x, meshRenderer.filter->boundingBox->max.y } :
                            vec4f{});

                    if (meshRenderCache.state != game::cache_state::Clean)
                    {
                        if (patch_drawable::has_texture(meshRenderer, itemMaterial))
                        {
                            auto const& materialTexture = patch_drawable::texture(meshRenderer, itemMaterial);
                            auto nextTextureId = materialTexture.id.cookie();
                            if (uvCalculator == nullptr || !textureId || *textureId != nextTextureId || materialSubtexture != materialTexture.subTexture)
                            {
                                textureId = nextTextureId;
                                materialSubtexture = materialTexture.subTexture;
                                auto const& texture = *service<i_texture_manager>().find_texture(nextTextureId);
                                uvCalculator = &texture.uv_calculator(materialTexture.subTexture);
                            }
                        }
                        else
                            uvCalculator = nullptr;

                        auto const vertexCount = itemFaces.size() * 3;
                        auto const currentCachedVertexCount = cacheIndices[1] - cacheIndices[0];
                        auto vertexStartIndex = cacheIndices[0];
                        if (vertexCount != currentCachedVertexCount || meshRenderCache.state == game::cache_state::Invalid)
                        {
                            if (meshRenderCache.state != game::cache_state::Invalid)
                                vertices.reclaim(cacheIndices[0], cacheIndices[1]);
                            vertexStartIndex = static_cast<std::uint32_t>(vertices.find_space_for(vertexCount));
                        }

                        auto nextIndex = vertexStartIndex;

                        for (auto const& face : itemFaces)
                        {
                            for (auto faceVertexIndex : face)
                            {
                                auto const& v = mesh.vertices[faceVertexIndex];

                                // the decal offset is a depth separation in projection space, so it is
                                // applied after the item transformation: applied before, it would be in
                                // mesh local space and any rotation would turn it into lateral movement
                                auto xyz = (itemTransformation ? *itemTransformation * v : v) + origin;
                                if (patch != game::mesh_filter_patch && aItemLayer == meshRenderer.layer && patch->applyDecalOffset)
                                    xyz.z += patch->decalOffset.value_or(defaultDecalOffset * static_cast<float>(aDecalRank));

                                auto const& rgba = (itemMaterial.color ? itemMaterial.color->rgba : defaultColor);
                                auto const& uv = (uvCalculator ? (*uvCalculator)(mesh.uv[faceVertexIndex]) : vec2f{});
                                auto const& xyzw = function;
                                if (nextIndex == vertices.size())
                                    vertices.emplace_back(xyz, rgba, uv, xyzw);
                                else
                                {
                                    auto& vertex = vertices[nextIndex];
                                    vertex.xyz = xyz;
                                    vertex.rgba = rgba;
                                    vertex.st = uv;
                                    vertex.xyzw = xyzw;
                                }
                                if (md->debug)
                                    vertices[nextIndex].debug.x = 1.0f;
                                ++nextIndex;
                            }
                        }

                        cacheIndices[0] = static_cast<std::uint32_t>(vertexStartIndex);
                        cacheIndices[1] = static_cast<std::uint32_t>(nextIndex);
                    }

                    tPatchDrawable.items.emplace_back(meshDrawable, cacheIndices[0], cacheIndices[1], itemMaterial, itemFaces);

                    return true;
                };

            add_item(meshRenderCache.meshVertexArrayIndices, meshRenderer.layer, mesh, game::mesh_filter_patch, 0);
            auto const patchCount = meshRenderer.patches.size();
            meshRenderCache.patchVertexArrayIndices.resize(patchCount);
            bool outstandingPatches = false;
            for (std::size_t patchIndex = 0; patchIndex < patchCount; ++patchIndex)
            {
                auto& patch = meshRenderer.patches[patchIndex];
                add_item(meshRenderCache.patchVertexArrayIndices[patchIndex], patch->layer.value_or(meshRenderer.layer), mesh, patch, patchIndex + 1);
                if (patch->layer.has_value() && patch->layer.value() > aLayer)
                    outstandingPatches = true;
            }
            if (cache && !outstandingPatches &&
                (meshDrawable.animationFilter == nullptr || !meshDrawable.animationFilter->any_active_tweens()))
                meshRenderCache.state = game::cache_state::Clean;
        }

        draw_patch(tPatchDrawable, aTransformation);
    }

    namespace scene_textures
    {
        // a texture's transformation (scale xy, offset zw) from wrapped (0 to 1) texture coordinates to its own: inset by half a
        // texel so that bilinear filtering doesn't reach outside the image where coordinates wrap
        inline vec4 wrap_transform(i_texture const& aTexture, optional_aabb_2df const& aPart)
        {
            auto const& calculator = aTexture.uv_calculator(aPart);
            auto const offset = calculator(vec2f{ 0.0f, 0.0f }).as<scalar>();
            auto const scale = calculator(vec2f{ 1.0f, 1.0f }).as<scalar>() - offset;
            auto const storage = aTexture.storage_extents();
            vec2 const halfTexel{
                scale.x != 0.0 ? 0.5 / std::abs(scale.x * storage.cx) : 0.0,
                scale.y != 0.0 ? 0.5 / std::abs(scale.y * storage.cy) : 0.0 };
            return vec4{
                scale.x * (1.0 - 2.0 * halfTexel.x), scale.y * (1.0 - 2.0 * halfTexel.y),
                offset.x + scale.x * halfTexel.x, offset.y + scale.y * halfTexel.y };
        }
    }

    namespace scene_shadows
    {
        using scene_shadow_atlas::Cascades;
        using scene_shadow_atlas::CascadeSize;
        using scene_shadow_atlas::DirectionalSize;
        using scene_shadow_atlas::MaxShadowCastingPointLights;

        // column major (m[column][row]), OpenGL clip space
        inline mat44 look_at(vec3 const& aEye, vec3 const& aTarget, vec3 const& aUp)
        {
            auto const f = (aTarget - aEye).normalized();
            auto const side = f.cross(aUp).normalized();
            auto const up = side.cross(f);
            mat44 result = mat44::identity();
            result[0][0] = side.x; result[1][0] = side.y; result[2][0] = side.z;
            result[0][1] = up.x; result[1][1] = up.y; result[2][1] = up.z;
            result[0][2] = -f.x; result[1][2] = -f.y; result[2][2] = -f.z;
            result[3][0] = -side.dot(aEye);
            result[3][1] = -up.dot(aEye);
            result[3][2] = f.dot(aEye);
            return result;
        }

        inline mat44 perspective(scalar aYfov, scalar aNear, scalar aFar)
        {
            scalar const f = 1.0 / std::tan(aYfov / 2.0);
            mat44 result{};
            result[0][0] = f;
            result[1][1] = f;
            result[2][2] = (aFar + aNear) / (aNear - aFar);
            result[2][3] = -1.0;
            result[3][2] = 2.0 * aFar * aNear / (aNear - aFar);
            return result;
        }

        inline mat44 orthographic(scalar aHalfExtent, scalar aNear, scalar aFar)
        {
            mat44 result = mat44::identity();
            result[0][0] = 1.0 / aHalfExtent;
            result[1][1] = 1.0 / aHalfExtent;
            result[2][2] = -2.0 / (aFar - aNear);
            result[3][2] = -(aFar + aNear) / (aFar - aNear);
            return result;
        }

        // clip space to [0, 1] (shadow map lookup)
        inline mat44 bias()
        {
            mat44 result = mat44::identity();
            result[0][0] = 0.5; result[1][1] = 0.5; result[2][2] = 0.5;
            result[3][0] = 0.5; result[3][1] = 0.5; result[3][2] = 0.5;
            return result;
        }
    }

    void native_rendering_context::draw_scene_meshes(i_vertex_provider& aVertexProvider, game::scene_layer aLayer, mesh_drawable* aFirst, mesh_drawable* aLast, const mat44& aTransformation, std::uint32_t aModelTableBase)
    {
        // scene meshes (entities with a model_transformation component): each mesh's vertices are cached once, in model
        // space, in a compact format (scene_vertex) with an index buffer; the model (or skin joint) matrices are
        // applied on the GPU (see draw_entities)
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixel, false };

        // the standard program's fragment shader once for each pixel, not each sample (the meshes don't use its per sample
        // paths), but for a multisample texture drawn to a multisample target (see below)
        struct per_pixel_shading
        {
            per_pixel_shading() { graphics_backend().set_per_pixel_shading(true); }
            ~per_pixel_shading() { graphics_backend().set_per_pixel_shading(false); }
        } perPixelShading;

        auto& program = rendering_engine().default_shader_program();
        auto& vertexBuffer = static_cast<native_vertex_buffer<>&>(service<i_rendering_engine>().vertex_buffer(aVertexProvider));
        auto& sceneBuffer = vertexBuffer.scene_buffer();
        auto& cache = aVertexProvider.cache();

        auto const& mesh_of = [](mesh_drawable const& aDrawable) -> game::mesh const&
            {
                return aDrawable.meshFilter->mesh != std::nullopt ? *aDrawable.meshFilter->mesh : *aDrawable.meshFilter->sharedMesh;
            };
        // reserve the space needed by meshes not yet cached so a model's first upload allocates exactly what it needs
        std::size_t newVertices = 0u;
        std::size_t newIndices = 0u;
        for (auto md = aFirst; md != aLast; ++md)
        {
            if (!md->renderer->render || md->renderer->layer != aLayer)
                continue;
            if (cache.has_entity_record_no_lock(md->entity) && cache.entity_record_no_lock(md->entity).state != game::cache_state::Invalid)
                continue;
            newVertices += mesh_of(*md).vertices.size();
            newIndices += mesh_of(*md).faces.size() * 3u;
        }
        if (newVertices != 0u)
            sceneBuffer.reserve(newVertices, newIndices);

        // the context transform is expressed relative to the context origin (cf. native_triangle_renderer::set_transformation)
        optional_mat44 transformation = aTransformation;
        if (transform())
        {
            auto const translation = [](scalar x, scalar y)
                {
                    return mat44{
                        { 1.0, 0.0, 0.0, 0.0 },
                        { 0.0, 1.0, 0.0, 0.0 },
                        { 0.0, 0.0, 1.0, 0.0 },
                        { x, y, 0.0, 1.0 } };
                };
            auto const contextOrigin = origin();
            transformation = translation(contextOrigin.x, contextOrigin.y) * *transform() * translation(-contextOrigin.x, -contextOrigin.y) * aTransformation;
        }

        bool const depthTestEnabled = graphics_backend().depth_test_enabled();
        i_texture const* previousTexture = nullptr;
        // physically based shading (see i_pbr_shader): the textures bound to reserved_texture_unit::Pbr0 to Pbr3
        auto& pbrShader = program.pbr_shader();
        std::array<i_texture const*, 4> pbrTextures = {};
        i_texture const* pbrEnvironment = nullptr;
        thread_local std::vector<scene_vertex> tVertices;
        thread_local std::vector<std::uint32_t> tIndices;

        // the meshes' vertices and indices (uploaded if not cached), then any shadow maps, then the meshes drawn; and the cached
        // vertices' bounds (for the shadow maps), found when they are cached and kept with them (by vertex provider and entity)
        thread_local std::vector<std::optional<native_scene_buffer::mesh_range>> tRanges;
        thread_local std::vector<std::optional<std::pair<vec3f, vec3f>>> tBounds;
        thread_local std::map<std::pair<i_vertex_provider const*, game::entity_id>, std::pair<vec3f, vec3f>> tCachedBounds;
        tRanges.assign(static_cast<std::size_t>(aLast - aFirst), std::nullopt);
        tBounds.assign(static_cast<std::size_t>(aLast - aFirst), std::nullopt);
        for (auto md = aFirst; md != aLast; ++md)
        {
            auto& meshDrawable = *md;
            auto& meshRenderer = *meshDrawable.renderer;
            if (!meshRenderer.render || meshRenderer.layer != aLayer)
                continue;
            auto const& mesh = mesh_of(meshDrawable);
            if (mesh.faces.empty() || mesh.vertices.empty())
                continue;
            auto const& material = meshRenderer.material;
            bool const textured = patch_drawable::has_texture(meshRenderer, material);

            auto& meshRenderCache = cache.entity_record_no_lock(meshDrawable.entity, true);
            auto const vertexCount = static_cast<std::uint32_t>(mesh.vertices.size());
            auto const indexCount = static_cast<std::uint32_t>(mesh.faces.size() * 3u);
            std::optional<native_scene_buffer::mesh_range> range;
            if (meshRenderCache.state != game::cache_state::Invalid)
                range = sceneBuffer.find(meshRenderCache.meshVertexArrayIndices[0], meshRenderCache.meshVertexArrayIndices[1]);
            if (meshRenderCache.state != game::cache_state::Clean || range == std::nullopt)
            {
                if (range && (range->vertexEnd - range->vertexStart != vertexCount || range->indexEnd - range->indexStart != indexCount))
                {
                    sceneBuffer.reclaim(range->vertexStart, range->vertexEnd);
                    range = std::nullopt;
                }
                if (range == std::nullopt)
                    range = sceneBuffer.allocate(vertexCount, indexCount);

                uv_calculator const* uvCalculator = nullptr;
                if (textured && mesh.uv.size() == mesh.vertices.size())
                {
                    auto const& materialTexture = patch_drawable::texture(meshRenderer, material);
                    uvCalculator = &service<i_texture_manager>().find_texture(materialTexture.id.cookie())->uv_calculator(materialTexture.subTexture);
                }
                optional_mat44f itemTransformation;
                if (meshDrawable.animationFilter)
                    itemTransformation = (*meshDrawable.animationFilter)(iStepTime, game::mesh_filter_patch);
                if (meshDrawable.transformation)
                    itemTransformation = itemTransformation ? *meshDrawable.transformation * *itemTransformation : *meshDrawable.transformation;
                auto const& model = meshDrawable.model;
                bool const skinned = model != nullptr && !model->joints.empty() &&
                    model->vertexJoints.size() == mesh.vertices.size() && model->vertexWeights.size() == mesh.vertices.size();
                vec4f const rgbaf = (material.color ? material.color->rgba : vec4f{ 1.0f, 1.0f, 1.0f, 1.0f });
                auto const to_u8 = [](float c) { return static_cast<std::uint8_t>(std::clamp(c, 0.0f, 1.0f) * 255.0f + 0.5f); };
                avec4u8 const rgba{ to_u8(rgbaf[0]), to_u8(rgbaf[1]), to_u8(rgbaf[2]), to_u8(rgbaf[3]) };
                auto const modelId = vec1f{ static_cast<float>(meshDrawable.entity) };
                // model space normals (for lighting): those supplied, else area weighted from the faces
                thread_local std::vector<vec3f> tNormals;
                vec3f const* normals = nullptr;
                if (model != nullptr && model->vertexNormals.size() == mesh.vertices.size())
                    normals = model->vertexNormals.data();
                else
                {
                    tNormals.assign(vertexCount, vec3f{});
                    for (auto const& face : mesh.faces)
                    {
                        auto const i0 = static_cast<std::size_t>(face[0u]);
                        auto const i1 = static_cast<std::size_t>(face[1u]);
                        auto const i2 = static_cast<std::size_t>(face[2u]);
                        auto const faceNormal = (mesh.vertices[i1] - mesh.vertices[i0]).cross(mesh.vertices[i2] - mesh.vertices[i0]);
                        tNormals[i0] += faceNormal;
                        tNormals[i1] += faceNormal;
                        tNormals[i2] += faceNormal;
                    }
                    for (auto& normal : tNormals)
                        if (normal.magnitude() > 0.0f)
                            normal = normal.normalized();
                    normals = tNormals.data();
                }

                tVertices.resize(vertexCount);
                std::pair<vec3f, vec3f> bounds;
                for (std::uint32_t vertexIndex = 0u; vertexIndex < vertexCount; ++vertexIndex)
                {
                    auto const& v = mesh.vertices[vertexIndex];
                    auto& vertex = tVertices[vertexIndex];
                    vertex.xyz = (itemTransformation ? *itemTransformation * v : v);
                    bounds = vertexIndex == 0u ? std::make_pair(vertex.xyz, vertex.xyz) : std::make_pair(bounds.first.min(vertex.xyz), bounds.second.max(vertex.xyz));
                    vertex.rgba = rgba;
                    // n.b. meshes with glTF (PBR) materials keep their own texture coordinates, which are wrapped and transformed
                    // to each texture's when drawn (see i_texture_shader::set_wrap); as do untextured meshes
                    vertex.st = (uvCalculator && !material.pbr ? (*uvCalculator)(mesh.uv[vertexIndex]) :
                        mesh.uv.size() == mesh.vertices.size() ? mesh.uv[vertexIndex] : vec2f{});
                    vertex.model = modelId;
                    vertex.normal = normals[vertexIndex];
                    if (skinned)
                    {
                        auto const& joints = model->vertexJoints[vertexIndex];
                        vertex.joints = avec4u16{ 
                            static_cast<std::uint16_t>(joints[0]), static_cast<std::uint16_t>(joints[1]),
                            static_cast<std::uint16_t>(joints[2]), static_cast<std::uint16_t>(joints[3]) };
                        vertex.weights = model->vertexWeights[vertexIndex];
                    }
                    else
                    {
                        vertex.joints = avec4u16{};
                        vertex.weights = vec4f{};
                    }
                }
                tIndices.clear();
                tIndices.reserve(indexCount);
                for (auto const& face : mesh.faces)
                    for (auto faceVertexIndex : face)
                        tIndices.push_back(range->vertexStart + static_cast<std::uint32_t>(faceVertexIndex));
                sceneBuffer.write(*range, tVertices.data(), tIndices.data());
                if (meshDrawable.entity != game::null_entity)
                    tCachedBounds[std::make_pair(&aVertexProvider, meshDrawable.entity)] = bounds;
                tBounds[static_cast<std::size_t>(md - aFirst)] = bounds;

                meshRenderCache.meshVertexArrayIndices = vec2u32{ range->vertexStart, range->vertexEnd };
                if (meshDrawable.animationFilter == nullptr || !meshDrawable.animationFilter->any_active_tweens())
                    meshRenderCache.state = game::cache_state::Clean;
                else
                    meshRenderCache.state = game::cache_state::Dirty;
            }
            tRanges[static_cast<std::size_t>(md - aFirst)] = range;
            if (!tBounds[static_cast<std::size_t>(md - aFirst)] && meshDrawable.entity != game::null_entity)
            {
                auto existing = tCachedBounds.find(std::make_pair(&aVertexProvider, meshDrawable.entity));
                if (existing != tCachedBounds.end())
                    tBounds[static_cast<std::size_t>(md - aFirst)] = existing->second;
            }
        }

        if (pbrShader.background())
            draw_scene_background(program, transformation);
        draw_scene_lights_and_shadows(program, sceneBuffer, aFirst, tRanges, tBounds, aModelTableBase);

        // meshes drawn in the same state as the mesh before them (untextured, without per-mesh shader state of their own: their colour
        // is in their vertices and their transformation in the model table) set no state up again: they are drawn by the draw call
        // alone, one draw call for those whose indices follow on from each other's
        auto const same_state = [&](mesh_drawable const& aPrevious, mesh_drawable const& aNext)
        {
            auto const& previous = *aPrevious.renderer;
            auto const& next = *aNext.renderer;
            auto const plain = [&](game::mesh_renderer const& aRenderer)
            {
                auto const& material = aRenderer.material;
                return !aRenderer.filter && !material.gradient && !patch_drawable::has_texture(aRenderer, material) && !material.shaderEffect &&
                    (!material.pbr || (!material.pbr->metallicRoughnessTexture && !material.pbr->normalTexture && !material.pbr->occlusionTexture &&
                        !material.pbr->emissiveTexture));
            };
            return !gradient_set() && plain(previous) && plain(next) && previous.depthTest == next.depthTest &&
                previous.material.pbr == next.material.pbr && previous.material.shaderEffectGain == next.material.shaderEffectGain;
        };
        mesh_drawable const* stateOf = nullptr;
        std::optional<std::pair<std::uint32_t, std::uint32_t>> pending;
        auto const draw_pending = [&]()
        {
            if (pending)
                graphics_backend().draw_elements(gpu_primitive::Triangles, pending->first, pending->second - pending->first);
            pending = std::nullopt;
        };

        for (auto md = aFirst; md != aLast; ++md)
        {
            auto const& range = tRanges[static_cast<std::size_t>(md - aFirst)];
            if (range == std::nullopt)
                continue;
            if (stateOf != nullptr && same_state(*stateOf, *md))
            {
                if (pending && pending->second == range->indexStart)
                    pending->second = range->indexEnd;
                else
                {
                    draw_pending();
                    pending = std::make_pair(range->indexStart, range->indexEnd);
                }
                continue;
            }
            draw_pending();
            stateOf = nullptr;
            auto& meshDrawable = *md;
            auto& meshRenderer = *meshDrawable.renderer;
            auto const& mesh = mesh_of(meshDrawable);
            auto const& material = meshRenderer.material;
            bool const textured = patch_drawable::has_texture(meshRenderer, material);

            if (depthTestEnabled)
                graphics_backend().enable_depth_test(meshRenderer.depthTest);

            if (material.gradient)
                apply_gradients(program.gradient_shader(), service<i_gradient_manager>().find_gradient(material.gradient->id.cookie()));
            else if (gradient_set())
                apply_gradients(program.gradient_shader());
            else
                program.gradient_shader().clear_gradient();

            if (meshRenderer.filter)
            {
                auto const& filter = *meshRenderer.filter;
                program.filter_shader().set_filter(filter.type, filter.pass, filter.arg1, filter.arg2, filter.arg3, filter.arg4);
            }
            else
                program.filter_shader().clear_filter();

            if (textured)
            {
                auto const& materialTexture = patch_drawable::texture(meshRenderer, material);
                auto const& texture = *service<i_texture_manager>().find_texture(materialTexture.id.cookie());
                auto sampling = (materialTexture.sampling != std::nullopt ? *materialTexture.sampling : texture.sampling());
                if (sampling == texture_sampling::Scaled)
                    sampling = texture_sampling::Normal;
                if (previousTexture != &texture)
                {
                    if (previousTexture != nullptr)
                        previousTexture->unbind();
                    texture.bind(sampling != texture_sampling::Multisample ? static_cast<std::uint32_t>(reserved_texture_unit::Tex) : static_cast<std::uint32_t>(reserved_texture_unit::TexMS));
                    previousTexture = &texture;
                }
                if (sampling != texture_sampling::Multisample)
                    graphics_backend().set_texture_filter(texture, sampling);
                program.texture_shader().set_texture(texture);
                if (material.pbr)
                    program.texture_shader().set_wrap(scene_textures::wrap_transform(texture, materialTexture.subTexture), material.pbr->wrapS, material.pbr->wrapT,
                        material.pbr->baseColorCoordinateTransform);
                program.texture_shader().set_effect(material.shaderEffect != std::nullopt ? *material.shaderEffect : shader_effect::None);
                program.texture_shader().set_effect_gain(material.shaderEffectGain != std::nullopt ? *material.shaderEffectGain : vec4{ 1.0, 1.0, 1.0, 1.0 });
                if (texture.sampling() == texture_sampling::Multisample && render_target().target_texture().sampling() == texture_sampling::Multisample)
                {
                    enable_sample_shading(1.0);
                    graphics_backend().set_per_pixel_shading(false);
                }
            }
            else
            {
                if (previousTexture != nullptr)
                    previousTexture->unbind();
                previousTexture = nullptr;
                program.texture_shader().clear_texture();
            }

            if (pbrShader.pbr_light())
            {
                // the textures' coordinates: glTF (PBR) materials' are the meshes' own, wrapped and transformed to each texture's;
                // otherwise the base colour texture's (and wrapping isn't needed)
                pbr_shader_material pbr;
                pbr.viewPosition = pbrShader.pbr_camera() + origin().to_vec3();
                i_texture const* baseTexture = nullptr;
                if (textured && mesh.uv.size() == mesh.vertices.size())
                {
                    auto const& materialTexture = patch_drawable::texture(meshRenderer, material);
                    baseTexture = &*service<i_texture_manager>().find_texture(materialTexture.id.cookie());
                    if (material.pbr)
                        pbr.baseColorTransform = scene_textures::wrap_transform(*baseTexture, materialTexture.subTexture);
                }
                pbr.baseColorTextured = (baseTexture != nullptr);
                if (material.pbr)
                {
                    pbr.wrapS = material.pbr->wrapS;
                    pbr.wrapT = material.pbr->wrapT;
                }
                else
                {
                    pbr.wrapS = texture_wrap::ClampToEdge;
                    pbr.wrapT = texture_wrap::ClampToEdge;
                }
                std::array<i_texture const*, 4> meshPbrTextures = {};
                if (material.pbr)
                {
                    auto const& pbrMaterial = *material.pbr;
                    pbr.baseColorCoordinateTransform = pbrMaterial.baseColorCoordinateTransform;
                    pbr.textureCoordinateTransforms = { pbrMaterial.metallicRoughnessCoordinateTransform, pbrMaterial.normalCoordinateTransform,
                        pbrMaterial.occlusionCoordinateTransform, pbrMaterial.emissiveCoordinateTransform };
                    pbr.metallic = pbrMaterial.metallic;
                    pbr.roughness = pbrMaterial.roughness;
                    pbr.normalScale = pbrMaterial.normalScale;
                    pbr.occlusionStrength = pbrMaterial.occlusionStrength;
                    pbr.emissive = pbrMaterial.emissive;
                    pbr.alphaCutoff = pbrMaterial.alphaCutoff;
                    pbr.doubleSided = pbrMaterial.doubleSided;
                    std::optional<game::texture> const* const sources[] = {
                        &pbrMaterial.metallicRoughnessTexture, &pbrMaterial.normalTexture, &pbrMaterial.occlusionTexture, &pbrMaterial.emissiveTexture };
                    for (std::size_t source = 0u; source < 4u; ++source)
                    {
                        if (!*sources[source] || mesh.uv.size() != mesh.vertices.size())
                            continue;
                        auto const& sourceTexture = **sources[source];
                        auto const& texture = *service<i_texture_manager>().find_texture(sourceTexture.id.cookie());
                        if (&texture == baseTexture)
                        {
                            pbr.textureSources[static_cast<std::uint32_t>(source)] = pbr_shader_material::BaseColorTexture;
                            pbr.textureTransforms[source] = pbr.baseColorTransform;
                            continue;
                        }
                        // n.b. a texture used more than once (e.g. occlusion packed with metallic-roughness) is bound once
                        auto unit = static_cast<std::size_t>(std::distance(meshPbrTextures.begin(),
                            std::find(meshPbrTextures.begin(), meshPbrTextures.end(), &texture)));
                        if (unit == meshPbrTextures.size())
                            unit = static_cast<std::size_t>(std::distance(meshPbrTextures.begin(),
                                std::find(meshPbrTextures.begin(), meshPbrTextures.end(), nullptr)));
                        meshPbrTextures[unit] = &texture;
                        pbr.textureSources[static_cast<std::uint32_t>(source)] = static_cast<std::int32_t>(unit);
                        pbr.textureTransforms[source] = scene_textures::wrap_transform(texture, sourceTexture.subTexture);
                    }
                }
                // n.b. a texture is only bound to one unit at a time: binding it elsewhere takes it from the unit it was bound to
                // (as the base colour texture binding above may have done)
                for (auto& bound : pbrTextures)
                    if (bound != nullptr && bound == previousTexture)
                        bound = nullptr;
                for (std::size_t unit = 0u; unit < meshPbrTextures.size(); ++unit)
                {
                    auto const* texture = meshPbrTextures[unit];
                    if (texture == nullptr)
                        continue;
                    for (auto& bound : pbrTextures)
                        if (&bound != &pbrTextures[unit] && bound == texture)
                            bound = nullptr;
                    if (pbrTextures[unit] != nullptr && pbrTextures[unit] != texture)
                        pbrTextures[unit]->unbind();
                    texture->bind(static_cast<std::uint32_t>(reserved_texture_unit::Pbr0) + static_cast<std::uint32_t>(unit));
                    pbrTextures[unit] = texture;
                    graphics_backend().set_texture_filter(*texture, texture->sampling());
                }
                if (pbrEnvironment == nullptr)
                {
                    // image based lighting: an equirectangular (texture_sampling::Data, so rectangle) texture, bilinear
                    pbrEnvironment = &pbrShader.environment();
                    pbrEnvironment->bind(static_cast<std::uint32_t>(reserved_texture_unit::PbrEnvironment));
                    graphics_backend().set_texture_linear_clamp(*pbrEnvironment);
                }
                // the base colour texture's sampling state (above) assumes its unit is active
                graphics_backend().set_active_texture_unit(static_cast<std::uint32_t>(reserved_texture_unit::Tex));
                pbrShader.set_pbr(pbr);
            }
            else
                pbrShader.clear_pbr();

            sceneBuffer.draw(*this, program, transformation, range->indexStart, range->indexEnd - range->indexStart);

            disable_sample_shading();
            graphics_backend().set_per_pixel_shading(true);
            stateOf = &meshDrawable;
        }
        draw_pending();

        pbrShader.clear_pbr();
        for (auto const* texture : pbrTextures)
            if (texture != nullptr)
                texture->unbind();
        if (pbrEnvironment != nullptr)
            pbrEnvironment->unbind();
        graphics_backend().unbind_texture_unit(static_cast<std::uint32_t>(reserved_texture_unit::PbrShadow));

        if (previousTexture != nullptr)
            previousTexture->unbind();

        if (depthTestEnabled)
            graphics_backend().enable_depth_test(true);
    }

    void native_rendering_context::draw_scene_lights_and_shadows(i_standard_shader_program& aProgram, native_scene_buffer& aSceneBuffer,
        mesh_drawable const* aDrawables, std::vector<std::optional<native_scene_buffer::mesh_range>> const& aMeshes,
        std::vector<std::optional<std::pair<vec3f, vec3f>>> const& aBounds, std::uint32_t aModelTableBase)
    {
        // the point lights and shadow views are in the space of the model transformed vertices, which includes the context
        // origin (see draw_entities)
        auto& vertexShader = aProgram.standard_vertex_shader();
        auto& pbrShader = aProgram.pbr_shader();
        auto const& pointLights = vertexShader.scene_point_lights();
        vec3 const originOffset = origin().to_vec3();
        bool const shadows = pbrShader.pbr_light().has_value() && pbrShader.pbr_shadows().has_value() && graphics_backend().scene_shadows_available(aProgram);

        // shadow views: 0 to 3 the directional light's cascades (those not used unused), then six (cube faces) for each point
        // light casting shadows; and each view's depth bias (in its lookup matrix, see below)
        thread_local std::vector<mat44> tViews;
        thread_local std::vector<scalar> tDepthBiases;
        // (a point light's views: where it is and how far it reaches)
        thread_local std::vector<std::optional<std::pair<vec3, scalar>>> tReaches;
        tViews.assign(scene_shadows::Cascades, mat44::identity());
        tDepthBiases.assign(scene_shadows::Cascades, 0.0);
        tReaches.assign(scene_shadows::Cascades, std::nullopt);
        std::uint32_t directionalViews = 0u;
        vec4 directionalTexels;
        vec3 sceneCentre;
        scalar sceneRadius = 1.0;
        if (shadows)
        {
            auto const& bounds = *pbrShader.pbr_shadows();
            sceneCentre = bounds.sceneCentre + originOffset;
            sceneRadius = std::max(bounds.sceneRadius, 1e-3);
            auto const towardsLight = *pbrShader.pbr_light();
            auto const up = std::abs(towardsLight.y) < 0.99 ? vec3{ 0.0, 1.0, 0.0 } : vec3{ 0.0, 0.0, 1.0 };
            // the light's view's axes (as scene_shadows::look_at's)
            auto const lightSide = (-towardsLight).cross(up).normalized();
            auto const lightUp = lightSide.cross(-towardsLight);
            directionalViews = std::min<std::uint32_t>(bounds.cascadeCount, scene_shadows::Cascades);
            for (std::uint32_t cascade = 0u; cascade < directionalViews; ++cascade)
            {
                auto centre = bounds.cascades[cascade].centre + originOffset;
                auto const radius = std::max(bounds.cascades[cascade].radius, 1e-3);
                // (a single cascade has a tile of its own size: see scene_shadow_atlas)
                auto const texel = 2.0 * radius / static_cast<scalar>(directionalViews == 1u ? scene_shadows::DirectionalSize : scene_shadows::CascadeSize);
                // stable (no shimmering as the camera moves): the centre moved to a whole number of the cascade's texels
                // across the light's view
                auto const acrossSide = centre.dot(lightSide);
                auto const acrossUp = centre.dot(lightUp);
                centre += lightSide * (std::round(acrossSide / texel) * texel - acrossSide) + lightUp * (std::round(acrossUp / texel) * texel - acrossUp);
                // reaching back towards the light for whatever in the scene may cast a shadow into the cascade
                auto const reach = std::max(radius, (sceneCentre - centre).dot(towardsLight) + sceneRadius) * 1.01;
                auto const eye = centre + towardsLight * reach;
                tViews[cascade] = scene_shadows::orthographic(radius, 0.0, reach + radius) * scene_shadows::look_at(eye, centre, up);
                // about one and a half texels (in the view's 0 to 1 depth)
                tDepthBiases[cascade] = 1.5 * texel / (reach + radius);
                directionalTexels[cascade] = texel;
            }
        }

        if (!pointLights.empty())
        {
            scoped_lock_ssbo<vec4f> lights{ aProgram.scene_lights(), static_cast<std::uint32_t>(pointLights.size() * 2u) };
            std::uint32_t shadowCasters = 0u;
            for (std::size_t lightIndex = 0u; lightIndex < pointLights.size(); ++lightIndex)
            {
                auto const& light = pointLights[lightIndex];
                auto const position = light.position + originOffset;
                float firstView = -1.0f;
                if (shadows && light.castsShadows && shadowCasters < scene_shadows::MaxShadowCastingPointLights)
                {
                    firstView = static_cast<float>(scene_shadows::Cascades + shadowCasters * 6u);
                    ++shadowCasters;
                    tViews.resize(scene_shadows::Cascades + shadowCasters * 6u);
                    tDepthBiases.resize(tViews.size(), 0.0005);
                    // n.b. what emits the light (inside its size) is in front of the near plane so casts no shadow
                    scalar const zNear = std::max({ light.size * 1.25, sceneRadius * 0.002, 0.01 });
                    scalar const zFar = light.range > 0.0 ? light.range : ((position - sceneCentre).magnitude() + sceneRadius) * 1.05;
                    auto const projection = scene_shadows::perspective(to_rad(90.0), zNear, std::max(zFar, zNear * 2.0));
                    static vec3 const directions[] = { { 1.0, 0.0, 0.0 }, { -1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, -1.0, 0.0 }, { 0.0, 0.0, 1.0 }, { 0.0, 0.0, -1.0 } };
                    static vec3 const ups[] = { { 0.0, 1.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 }, { 0.0, 0.0, 1.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 1.0, 0.0 } };
                    for (std::uint32_t face = 0u; face < 6u; ++face)
                        tViews[static_cast<std::size_t>(firstView) + face] = projection * scene_shadows::look_at(position, position + directions[face], ups[face]);
                    tReaches.resize(tViews.size(), std::make_pair(position, std::max(zFar, zNear * 2.0)));
                }
                lights.data()[lightIndex * 2u] = vec4{ position.x, position.y, position.z, firstView }.as<float>();
                lights.data()[lightIndex * 2u + 1u] = vec4{ light.radiance.x, light.radiance.y, light.radiance.z, light.range }.as<float>();
            }
            vertexShader.set_scene_light_buffer(lights.range().first, static_cast<std::uint32_t>(pointLights.size()));
            pbrShader.set_pbr_light_buffer(lights.range().first, static_cast<std::uint32_t>(pointLights.size()));
        }
        else
        {
            vertexShader.set_scene_light_buffer(0u, 0u);
            pbrShader.set_pbr_light_buffer(0u, 0u);
        }

        if (directionalViews == 0u && tViews.size() == scene_shadows::Cascades)
        {
            pbrShader.set_pbr_shadow_buffer(0u, 0u, vec4{});
            return;
        }

        // the meshes' alpha testing (glTF alpha mode MASK, with a base colour texture)
        thread_local std::vector<std::optional<scene_shadow_alpha_test>> tAlphaTests;
        tAlphaTests.assign(aMeshes.size(), std::nullopt);
        for (std::size_t meshIndex = 0u; meshIndex < aMeshes.size(); ++meshIndex)
        {
            if (!aMeshes[meshIndex])
                continue;
            auto const& meshRenderer = *aDrawables[meshIndex].renderer;
            auto const& material = meshRenderer.material;
            if (!material.pbr || !material.pbr->alphaCutoff || !patch_drawable::has_texture(meshRenderer, material))
                continue;
            auto const& materialTexture = patch_drawable::texture(meshRenderer, material);
            auto const& texture = *service<i_texture_manager>().find_texture(materialTexture.id.cookie());
            tAlphaTests[meshIndex].emplace(&texture,
                scene_textures::wrap_transform(texture, materialTexture.subTexture).as<float>(),
                static_cast<float>(*material.pbr->alphaCutoff), material.pbr->wrapS, material.pbr->wrapT);
        }

        // the shadow casters: the meshes each view draws, those that can cast a shadow into it (whose bounds meet the view's sides
        // and, a point light's, its reach); all of them for a mesh whose bounds aren't known (skinned, animated or a rigid body)
        thread_local std::vector<std::uint8_t> tCasters;
        tCasters.assign(tViews.size() * aMeshes.size(), 1u);
        {
            thread_local std::vector<std::array<vec4, 4>> tSides;
            tSides.resize(tViews.size());
            for (std::size_t view = 0u; view < tViews.size(); ++view)
            {
                auto const& m = tViews[view];
                auto const row = [&](std::uint32_t r) { return vec4{ m[0][r], m[1][r], m[2][r], m[3][r] }; };
                tSides[view] = { row(3) + row(0), row(3) - row(0), row(3) + row(1), row(3) - row(1) };
            }
            tReaches.resize(tViews.size());
            auto const* rigidBodies = iEcs != nullptr ? &iEcs->component<game::rigid_body>() : nullptr;
            for (std::size_t meshIndex = 0u; meshIndex < aMeshes.size(); ++meshIndex)
            {
                if (!aMeshes[meshIndex])
                    continue;
                auto const& drawable = aDrawables[meshIndex];
                if (drawable.model == nullptr || !drawable.model->joints.empty() || drawable.animationFilter != nullptr ||
                    (rigidBodies != nullptr && rigidBodies->has_entity_record_no_lock(drawable.entity)) || !aBounds[meshIndex])
                    continue;
                // its bounds (a sphere about its box), where it is drawn: its cached vertices' bounds (see draw_scene_meshes) through its
                // model matrix (see draw_entities)
                auto matrix = drawable.model->matrix;
                if (drawable.meshFilter->transformation)
                    matrix = *drawable.meshFilter->transformation * matrix;
                auto const& [boundsLow, boundsHigh] = *aBounds[meshIndex];
                vec3 low, high;
                for (std::uint32_t corner = 0u; corner < 8u; ++corner)
                {
                    vec3f const c{ (corner & 1u) ? boundsHigh.x : boundsLow.x, (corner & 2u) ? boundsHigh.y : boundsLow.y, (corner & 4u) ? boundsHigh.z : boundsLow.z };
                    auto const p = (matrix * c).as<scalar>();
                    low = corner == 0u ? p : low.min(p);
                    high = corner == 0u ? p : high.max(p);
                }
                auto const centre = (low + high) / 2.0 + originOffset;
                auto const radius = (high - low).magnitude() / 2.0;
                for (std::size_t view = 0u; view < tViews.size(); ++view)
                {
                    bool casts = true;
                    if (tReaches[view])
                        casts = (centre - tReaches[view]->first).magnitude() <= tReaches[view]->second + radius;
                    for (auto const& side : tSides[view])
                    {
                        if (!casts)
                            break;
                        vec3 const normal{ side.x, side.y, side.z };
                        auto const length = normal.magnitude();
                        casts = length <= 0.0 || (normal.dot(centre) + side.w) / length >= -radius;
                    }
                    tCasters[view * aMeshes.size() + meshIndex] = casts ? 1u : 0u;
                }
            }
        }

        // the shadow maps: depth only, drawn with their own program into the atlas
        graphics_backend().draw_scene_shadow_maps(aProgram, aSceneBuffer, tViews, directionalViews, aMeshes, tAlphaTests, tCasters, aModelTableBase);

        // the lookup matrices: clip space to [0, 1], less the view's depth bias
        scoped_lock_ssbo<mat4f> matrices{ aProgram.shadow_matrices(), static_cast<std::uint32_t>(tViews.size()) };
        auto const bias = scene_shadows::bias();
        for (std::size_t view = 0u; view < tViews.size(); ++view)
        {
            auto depthBias = mat44::identity();
            depthBias[3][2] = -tDepthBiases[view];
            matrices.data()[view] = (depthBias * bias * tViews[view]).as<float>();
        }
        pbrShader.set_pbr_shadow_buffer(matrices.range().first, directionalViews, directionalTexels);
    }

    void native_rendering_context::draw_scene_background(i_standard_shader_program& aProgram, optional_mat44 const& aTransformation)
    {
        auto& pbrShader = aProgram.pbr_shader();
        auto const background = *pbrShader.background();
        // n.b. drawn once (the first layer drawn)
        pbrShader.set_background(std::nullopt);

        // the camera's NDC square (at NDC depth 0; it maps to the canvas) to clip space: as standard.vert transforms the scene
        // meshes' vertices, which have the context origin added (see draw_entities; the transformation is conjugated by it, see
        // graphics_context::draw_entities): the transformation, then the context offset, then the projection of the logical
        // coordinates
        auto const translation = [](scalar x, scalar y, scalar z)
            {
                mat44 result = mat44::identity();
                result[3][0] = x;
                result[3][1] = y;
                result[3][2] = z;
                return result;
            };
        auto const logicalCoordinates = logical_coordinates();
        scalar const left = logicalCoordinates.bottomLeft.x;
        scalar const right = logicalCoordinates.topRight.x;
        scalar const bottom = logicalCoordinates.bottomLeft.y;
        scalar const top = logicalCoordinates.topRight.y;
        mat44 projection = mat44::identity();
        projection[0][0] = 2.0 / (right - left);
        projection[1][1] = 2.0 / (top - bottom);
        projection[3][0] = -(right + left) / (right - left);
        projection[3][1] = -(top + bottom) / (top - bottom);
        auto const contextOrigin = origin().to_vec3();
        mat44 const ndcToClip = projection * translation(offset().x, offset().y, 0.0) *
            (aTransformation ? *aTransformation : mat44::identity()) * translation(contextOrigin.x, contextOrigin.y, contextOrigin.z) *
            background.clipToWorld;

        i_texture const* backgroundTexture = (background.source == pbr_background_source::Texture ? pbrShader.background_texture() : nullptr);
        graphics_backend().draw_scene_background(aProgram, ndcToClip, background.clipToWorld, 
            backgroundTexture, backgroundTexture == nullptr ? &pbrShader.environment() : nullptr,
            background.blur, pbrShader.environment_intensity());
    }

    void native_rendering_context::draw_patch(patch_drawable& aPatch, const mat44& aTransformation)
    {
        use_shader_program usp{ *this, rendering_engine().default_shader_program(), iFastState.opacity };

        neolib::scoped_flag snap{ iSnapToPixel, false };

        std::optional<std::pair<point, mat44f>> originTranslatedTransformation;

        std::optional<native_triangle_renderer> triangleRenderer;
        bool triangleRendererBarrier = false;

        auto const logicalCoordinates = logical_coordinates();

        i_texture const* previousTexture = nullptr;

        bool const depthTestEnabled = graphics_backend().depth_test_enabled();

        for (auto item = aPatch.items.begin(); item != aPatch.items.end();)
        {
            auto& vertexBuffer = static_cast<native_vertex_buffer<>&>(service<i_rendering_engine>().vertex_buffer(*aPatch.provider));
            auto& vertices = vertexBuffer.vertices();

            auto const& batchRenderer = *item->meshDrawable->renderer;
            auto const& batchMaterial = *item->material;
            auto const& transformation = aTransformation.as<float>();

            auto calc_bounding_rect = [&vertices, &aPatch](const patch_drawable::item& aItem) -> rect
                {
                    return game::bounding_rect(vertices, *aItem.faces, mat44f::identity(), aItem.vertexArrayIndexStart);
                };

            auto calc_sampling = [&aPatch, &calc_bounding_rect](const patch_drawable::item& aItem) -> texture_sampling
                {
                    if (!aItem.has_texture())
                        return texture_sampling::Normal;
                    auto const& texture = *service<i_texture_manager>().find_texture(aItem.texture().id.cookie());
                    auto sampling = (aItem.texture().sampling != std::nullopt ? *aItem.texture().sampling : texture.sampling());
                    if (sampling == texture_sampling::Scaled)
                    {
                        auto const extents = size_u32{ texture.extents() };
                        auto const outputRect = calc_bounding_rect(aItem);
                        if (extents / 2u * 2u == extents && (outputRect.cx > extents.cx || outputRect.cy > extents.cy))
                            sampling = texture_sampling::Nearest;
                        else
                            sampling = texture_sampling::Normal;
                    }
                    return sampling;
                };

            std::size_t faceCount = item->faces->size();
            auto sampling = calc_sampling(*item);
            auto next = std::next(item);

            while (next != aPatch.items.end() &&
                std::prev(next)->vertexArrayIndexEnd == next->vertexArrayIndexStart &&
                game::batchable(*item->material, *next->material) &&
                sampling == calc_sampling(*next) &&
                item->meshDrawable->renderer->depthTest == next->meshDrawable->renderer->depthTest &&
                item->meshDrawable->renderer->barrier == next->meshDrawable->renderer->barrier)
            {
                faceCount += next->faces->size();
                ++next;
            }

            if (depthTestEnabled)
                graphics_backend().enable_depth_test(item->meshDrawable->renderer->depthTest);

            if (item->material->gradient)
                // whatever is being drawn brought a gradient of its own: ours filter it rather than
                // one replacing the other
                apply_gradients(rendering_engine().default_shader_program().gradient_shader(),
                    service<i_gradient_manager>().find_gradient(item->material->gradient->id.cookie()));
            else if (gradient_set())
                apply_gradients(rendering_engine().default_shader_program().gradient_shader());
            else
                rendering_engine().default_shader_program().gradient_shader().clear_gradient();

            if (item->meshDrawable->renderer->filter)
            {
                auto const& filter = *item->meshDrawable->renderer->filter;
                rendering_engine().default_shader_program().filter_shader().set_filter(filter.type, filter.pass, filter.arg1, filter.arg2, filter.arg3, filter.arg4);
            }
            else
                rendering_engine().default_shader_program().filter_shader().clear_filter();

            if (item->has_texture())
            {
                auto const& texture = *service<i_texture_manager>().find_texture(item->texture().id.cookie());

                if (previousTexture != &texture)
                {
                    if (previousTexture != nullptr)
                        previousTexture->unbind();
                    texture.bind(sampling != texture_sampling::Multisample ? static_cast<std::uint32_t>(reserved_texture_unit::Tex) : static_cast<std::uint32_t>(reserved_texture_unit::TexMS));
                    previousTexture = &texture;
                }

                if (sampling != texture_sampling::Multisample)
                    graphics_backend().set_texture_filter(texture, sampling);

                rendering_engine().default_shader_program().texture_shader().set_texture(texture);
                rendering_engine().default_shader_program().texture_shader().set_effect(batchMaterial.shaderEffect != std::nullopt ?
                    *batchMaterial.shaderEffect : shader_effect::None);
                rendering_engine().default_shader_program().texture_shader().set_effect_gain(batchMaterial.shaderEffectGain != std::nullopt ?
                    *batchMaterial.shaderEffectGain : vec4{ 1.0, 1.0, 1.0, 1.0 });
                if (texture.sampling() == texture_sampling::Multisample && render_target().target_texture().sampling() == texture_sampling::Multisample)
                    enable_sample_shading(1.0);

                if (triangleRenderer == std::nullopt || !triangleRenderer->with_textures() || triangleRendererBarrier != batchRenderer.barrier)
                {
                    triangleRenderer.emplace(*aPatch.provider, *this, transformation, with_textures, 0, batchRenderer.barrier);
                    triangleRendererBarrier = batchRenderer.barrier;
                }

                // barrier batches are drawn a skip pass at a time (see draw_glyphs) so contain no overlapping
                // triangles: one draw call bracketed by texture barriers suffices
                triangleRenderer->draw(item->vertexArrayIndexStart, faceCount * 3,
                    native_triangle_renderer::skip{ batchRenderer.barrier ? std::optional<std::size_t>{ faceCount } : std::nullopt });
            }
            else
            {
                previousTexture = nullptr;

                rendering_engine().default_shader_program().texture_shader().clear_texture();

                if (triangleRenderer == std::nullopt || triangleRenderer->with_textures() || triangleRendererBarrier != batchRenderer.barrier)
                {
                    triangleRenderer.emplace(*aPatch.provider, *this, transformation, 0, batchRenderer.barrier);
                    triangleRendererBarrier = batchRenderer.barrier;
                }

                triangleRenderer->draw(item->vertexArrayIndexStart, faceCount * 3);
            }

            item = next;

            disable_sample_shading();
        }

        if (previousTexture != nullptr)
            previousTexture->unbind();

        if (depthTestEnabled)
            graphics_backend().enable_depth_test(true);
    }

    void native_rendering_context::draw_texture(const rect& aRect, const i_texture& aTexture, const rect& aTextureRect, const optional_color& aColor, shader_effect aShaderEffect)
    {
        auto mesh = logical_coordinate_system() == neogfx::logical_coordinate_system::AutomaticGui ?
            to_ecs_component(aRect) : to_ecs_component(game_rect{ aRect });
        auto const& texViewport = aTexture.as_render_target().viewport();
        for (auto& uv : mesh.uv)
            uv = (aTextureRect.top_left() / texViewport.extents()).to_vec2().as<float>() +
            uv.scale((aTextureRect.extents() / texViewport.extents()).to_vec2().as<float>());
        draw_mesh(
            mesh,
            game::material
            {
                aColor != std::nullopt ? game::color{ *aColor } : std::optional<game::color>{},
                {},
                {},
                to_ecs_component(aTexture),
                aShaderEffect,
                gain()
            },
            mat44::identity());
    }
}
