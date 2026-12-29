// render_target.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2020-2026 Leigh Johnston.  All Rights Reserved.
  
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

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include <neogfx/gfx/text/glyph_text.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gfx/i_rendering_context.hpp>
#include <neogfx/gfx/render_target.hpp>

namespace neogfx
{
    bool batchable(queue_batch_item const& aLeft, queue_batch_item const& aRight, bool aStencilBasedInvalidation)
    {
        if (aLeft.fastState->clipRegion != aRight.fastState->clipRegion)
        {
            if (aLeft.fastState->clipRegion && aRight.fastState->clipRegion)
            {
                if (aLeft.fastState->clipRegion->intersects(*aRight.fastState->clipRegion))
                    return false;
                else if (!aStencilBasedInvalidation)
                    return false;
            }
            else
                return false;
        }
        // a batch is drawn with the device state of its last item (each item's state is applied as its vertices are added and they
        // are drawn together at the end) so whatever of that state applies to the draw as a whole must be the same for every item;
        // the origin is not device state (it is added to the vertices) so can differ
        if (aLeft.fastState->opacity != aRight.fastState->opacity || aLeft.fastState->scissorCounter != aRight.fastState->scissorCounter)
            return false;
        if (aLeft.slowState != aRight.slowState)
            return false;
        return graphics_operation::batchable(*aLeft, *aRight);
    }

    namespace
    {
        // the draw operations drawn with the state of their own queue item and nothing else, so can be drawn elsewhere in the queue
        // provided they do not overlap what they are moved past
        bool reorderable(graphics_operation::operation const& aOp)
        {
            switch (static_cast<graphics_operation::operation_type>(aOp.index()))
            {
            case graphics_operation::DrawPixel:
            case graphics_operation::DrawLine:
            case graphics_operation::DrawTriangle:
            case graphics_operation::DrawRect:
            case graphics_operation::DrawRoundedRect:
            case graphics_operation::DrawEllipseRect:
            case graphics_operation::DrawCheckerboard:
            case graphics_operation::DrawCircle:
            case graphics_operation::DrawEllipse:
            case graphics_operation::DrawPie:
            case graphics_operation::DrawArc:
            case graphics_operation::DrawCubicBezier:
            case graphics_operation::DrawPath:
            case graphics_operation::DrawShape:
                return true;
            case graphics_operation::DrawMesh:
                // (a filter is drawn through filter buffers)
                return !static_variant_cast<const graphics_operation::draw_mesh&>(aOp).filter;
            case graphics_operation::DrawGlyph:
                // text effects are drawn through filter buffers
                for (auto const& span : static_variant_cast<const graphics_operation::draw_glyphs&>(aOp).attributes)
                    if (span.attributes.effect() || span.attributes.effect2() || span.attributes.being_filtered())
                        return false;
                return true;
            default:
                return false;
            }
        }

        // where an operation draws (before its origin is added), if that is known from its arguments
        std::optional<rect> draw_extents(graphics_operation::operation const& aOp)
        {
            switch (static_cast<graphics_operation::operation_type>(aOp.index()))
            {
            case graphics_operation::DrawRect:
                {
                    auto const& op = static_variant_cast<const graphics_operation::draw_rect&>(aOp);
                    return op.rect.inflated(op.pen.width() / 2.0);
                }
            case graphics_operation::DrawRoundedRect:
                {
                    auto const& op = static_variant_cast<const graphics_operation::draw_rounded_rect&>(aOp);
                    return op.rect.inflated(op.pen.width() / 2.0);
                }
            case graphics_operation::DrawEllipseRect:
                {
                    auto const& op = static_variant_cast<const graphics_operation::draw_ellipse_rect&>(aOp);
                    return op.rect.inflated(op.pen.width() / 2.0);
                }
            case graphics_operation::DrawPath:
                {
                    // the rectangle the shape shader draws the path within (see native_rendering_context::draw_path)
                    auto const& op = static_variant_cast<const graphics_operation::draw_path&>(aOp);
                    switch (op.shape)
                    {
                    case path_shape::Polygon:
                        return op.boundingRect.inflated(op.pen.width() * 2.0);
                    case path_shape::LineStrip:
                        return op.boundingRect.inflated(std::max(op.pen.width(), 1.0));
                    default:
                        return {};
                    }
                }
            case graphics_operation::DrawMesh:
                {
                    // (with a transformation the vertices are drawn elsewhere)
                    auto const& op = static_variant_cast<const graphics_operation::draw_mesh&>(aOp);
                    if (!op.transformation.is_identity() || op.mesh.vertices.empty())
                        return {};
                    float left = std::numeric_limits<float>::max();
                    float top = std::numeric_limits<float>::max();
                    float right = std::numeric_limits<float>::lowest();
                    float bottom = std::numeric_limits<float>::lowest();
                    for (auto const& v : op.mesh.vertices)
                    {
                        left = std::min(left, static_cast<float>(v.x));
                        top = std::min(top, static_cast<float>(v.y));
                        right = std::max(right, static_cast<float>(v.x));
                        bottom = std::max(bottom, static_cast<float>(v.y));
                    }
                    return rect{ point{ left, top }, point{ right, bottom } };
                }
            case graphics_operation::DrawGlyph:
                {
                    auto const& op = static_variant_cast<const graphics_operation::draw_glyphs&>(aOp);
                    float left = std::numeric_limits<float>::max();
                    float top = std::numeric_limits<float>::max();
                    float right = std::numeric_limits<float>::lowest();
                    float bottom = std::numeric_limits<float>::lowest();
                    // aShape: a glyph's shape, which is rounded to whole pixels when drawn, and sheared if its font is an emulated italic 
                    // (see native_rendering_context::draw_glyphs)
                    auto include = [&](auto const& aQuad, auto const& aOffset, bool aShape, bool aEmulatedItalic)
                        {
                            float quadLeft = std::numeric_limits<float>::max();
                            float quadTop = std::numeric_limits<float>::max();
                            float quadRight = std::numeric_limits<float>::lowest();
                            float quadBottom = std::numeric_limits<float>::lowest();
                            for (auto const& v : aQuad)
                            {
                                quadLeft = std::min(quadLeft, static_cast<float>(v.x));
                                quadTop = std::min(quadTop, static_cast<float>(v.y));
                                quadRight = std::max(quadRight, static_cast<float>(v.x));
                                quadBottom = std::max(quadBottom, static_cast<float>(v.y));
                            }
                            if (aShape)
                            {
                                auto const slack = 0.5f + (aEmulatedItalic ? 0.125f * (quadBottom - quadTop) : 0.0f);
                                quadLeft -= slack;
                                quadRight += slack;
                                quadTop -= 0.5f;
                                quadBottom += 0.5f;
                            }
                            left = std::min(left, static_cast<float>(aOffset.x) + quadLeft);
                            top = std::min(top, static_cast<float>(aOffset.y) + quadTop);
                            right = std::max(right, static_cast<float>(aOffset.x) + quadRight);
                            bottom = std::max(bottom, static_cast<float>(aOffset.y) + quadBottom);
                        };
                    auto span = op.attributes.begin();
                    for (auto g = op.begin; g != op.end; ++g)
                    {
                        auto const& glyphChar = *g;
                        // underlines and strikethroughs are drawn from font metrics rather than from the glyph's quads
                        if (underline(glyphChar) || strike(glyphChar) || (op.showMnemonics && neogfx::mnemonic(glyphChar)))
                            return {};
                        // the glyph's cell is drawn only as paper (see the Paper stage of native_rendering_context::draw_glyphs)
                        while (span != op.attributes.end() && (g - op.begin) >= span->end)
                            ++span;
                        if (span != op.attributes.end() && (g - op.begin) >= span->start && span->attributes.paper() != std::nullopt)
                            include(glyphChar.cell, vec2f{}, false, false);
                        if (!is_whitespace(glyphChar))
                        {
                            bool const emulatedItalic = 
                                (op.glyphText.glyph_font(glyphChar).style() & font_style::EmulatedItalic) == font_style::EmulatedItalic;
                            // other than for an emulated italic, the quad drawn is the shape at the cell rounded to whole pixels, so is 
                            // known exactly
                            auto const as_drawn = [&](auto const& aShape)
                                {
                                    return quadf_2d{
                                        (glyphChar.cell[0] + aShape[0]).round(),
                                        (glyphChar.cell[0] + aShape[1]).round(),
                                        (glyphChar.cell[0] + aShape[2]).round(),
                                        (glyphChar.cell[0] + aShape[3]).round() };
                                };
                            if (!emulatedItalic)
                                include(as_drawn(glyphChar.shape), vec2f{}, false, false);
                            else
                                include(glyphChar.shape, glyphChar.cell[0], true, true);
                            auto const outlineRadius = op.glyphText.glyph_font(glyphChar).info().outline().radius;
                            if (outlineRadius != 0.0 && !is_emoji(glyphChar) && op.glyphText.glyph(glyphChar).has_outline_texture())
                            {
                                auto const outlineShape = outline_shape(glyphChar, op.glyphText.glyph(glyphChar), outlineRadius);
                                if (!emulatedItalic)
                                    include(as_drawn(outlineShape), vec2f{}, false, false);
                                else
                                    include(outlineShape, glyphChar.cell[0], true, true);
                            }
                        }
                    }
                    if (left > right)
                        return {};
                    return rect{ point{ left, top }, point{ right, bottom } } + point{ op.point };
                }
            default:
                return {};
            }
        }

        // whether two areas share any pixels (touching is not overlapping)
        bool overlaps(rect const& aLeft, rect const& aRight)
        {
            return aLeft.x < aRight.x + aRight.cx && aRight.x < aLeft.x + aLeft.cx &&
                aLeft.y < aRight.y + aRight.cy && aRight.y < aLeft.y + aLeft.cy;
        }

        // whether what is drawn within the given extents is drawn the same without the clip region's scissor, which is the pixels
        // wholly within it (see native_rendering_context::apply_scissor)
        bool within_scissor(rect const& aExtents, rect const& aClipRegion)
        {
            auto const left = std::ceil(aClipRegion.x);
            auto const top = std::ceil(aClipRegion.y);
            auto const right = std::floor(aClipRegion.x + aClipRegion.cx);
            auto const bottom = std::floor(aClipRegion.y + aClipRegion.cy);
            return aExtents.x >= left && aExtents.y >= top && aExtents.x + aExtents.cx <= right && aExtents.y + aExtents.cy <= bottom;
        }
    }


    void optimise_rendering_queue(rendering_queue_context& aContext, rendering_queue const& aInput, optimised_rendering_queue& aOutput)
    {
        // how far back (in queue items) an operation can be moved
        std::size_t constexpr ReorderWindow = 64u;

        bool const stencilBasedInvalidation = service<i_rendering_engine>().is_stencil_based_invalidation_on();
        bool const surfaceTarget = aContext.renderTarget.target_type() == render_target_type::Surface;
        auto const targetHeight = aContext.renderTarget.extents().cy;

        auto& output = aOutput.as_std_vector();
        // where each output item draws (in the same (device) space as clip regions); none: not known (or not reorderable) so nothing
        // is moved past it
        thread_local std::vector<std::optional<rect>> tAreas;
        tAreas.assign(output.size(), std::nullopt);

        // the fast state (without its clip region) of the last operation drawn without a scissor, and the fast state it is that of
        rendering_context_fast_state const* lastClipped = nullptr;
        rendering_context_fast_state const* lastUnclipped = nullptr;

        // fast states are not interned (looked up in a sorted index and inserted in it): nearly every widget's is new (its own origin 
        // and clip region) so that cost bought little; a state is often returned to (e.g. a parent widget's after a child's) so the 
        // most recent ones are reused, and otherwise the state is added with a generation of its own (an equal state with another 
        // generation only costs native_rendering_context::update_state a comparison)
        std::array<rendering_context_fast_state const*, 8u> recentFastStates = {};
        std::size_t nextRecentFastState = 0u;
        auto const intern_fast_state = [&](rendering_context_fast_state const& aState) -> rendering_context_fast_state const*
            {
                for (auto const recent : recentFastStates)
                    if (recent != nullptr && *recent == aState)
                        return recent;
                // (reserved, so queue items' pointers into it stay valid: see render_target::optimised_rendering_queue)
                auto& stored = aContext.fastState.emplace_back(aState);
                stored.generation = ++aContext.fastStateGeneration;
                recentFastStates[nextRecentFastState] = &stored;
                nextRecentFastState = (nextRecentFastState + 1u) % recentFastStates.size();
                return &stored;
            };

        auto fastState = intern_fast_state(aContext.lastFastState.value_or(rendering_context_fast_state{}));
        auto slowState = aContext.intern_state(aContext.lastSlowState.value_or(rendering_context_slow_state{}));

        std::int32_t ordinal = 1;

        std::optional<point> origin;
        std::optional<std::int32_t> scissorCounterAdjust;
        std::optional<double> opacity;

        std::optional<logical_coordinate_system> logicalCoordinateSystem;
        std::optional<logical_coordinates> logicalCoordinates;
        std::optional<front_face> frontFace;
        std::optional<face_culling> faceCulling;
        std::optional<blending_mode> blendingMode;
        std::optional<smoothing_mode> smoothingMode;
        std::optional<vec4> gain;

        for (auto const& queueEntry : aInput)
        {
            auto const opType = static_cast<graphics_operation::operation_type>(queueEntry.index());
            bool keepOp = true;
            switch (opType)
            {
            case graphics_operation::SetLogicalCoordinateSystem:
                logicalCoordinateSystem = static_variant_cast<const graphics_operation::set_logical_coordinate_system&>(queueEntry).system;
                aContext.renderTarget.set_logical_coordinate_system(logicalCoordinateSystem.value());
                keepOp = false;
                break;
            case graphics_operation::SetLogicalCoordinates:
                logicalCoordinates = static_variant_cast<const graphics_operation::set_logical_coordinates&>(queueEntry).coordinates;
                aContext.renderTarget.set_logical_coordinates(logicalCoordinates.value());
                keepOp = false;
                break;
            case graphics_operation::SetFrontFace:
                frontFace = static_variant_cast<const graphics_operation::set_front_face&>(queueEntry).frontFace;
                keepOp = false;
                break;
            case graphics_operation::SetCullFaces:
                faceCulling = static_variant_cast<const graphics_operation::set_face_culling&>(queueEntry).culling;
                keepOp = false;
                break;
            case graphics_operation::SetBlendingMode:
                blendingMode = static_variant_cast<const graphics_operation::set_blending_mode&>(queueEntry).blendingMode;
                keepOp = false;
                break;
            case graphics_operation::SetSmoothingMode:
                smoothingMode = static_variant_cast<const graphics_operation::set_smoothing_mode&>(queueEntry).smoothingMode;
                keepOp = false;
                break;
            case graphics_operation::SetGain:
                gain = static_variant_cast<const graphics_operation::set_gain&>(queueEntry).gain;
                keepOp = false;
                break;
            case graphics_operation::ScissorOn:
                scissorCounterAdjust = scissorCounterAdjust.value_or(0) + 1;
                keepOp = false;
                break;
            case graphics_operation::ScissorOff:
                scissorCounterAdjust = scissorCounterAdjust.value_or(0) - 1;
                keepOp = false;
                break;
            case graphics_operation::PushScissor:
                {
                    auto normalisedScissorRect = static_variant_cast<const graphics_operation::push_scissor&>(queueEntry).rect + fastState->origin;
                    if (slowState->logicalCoordinateSystem.value_or(logical_coordinate_system::AutomaticGui) == logical_coordinate_system::AutomaticGui)
                        normalisedScissorRect.y = aContext.renderTarget.extents().cy - (normalisedScissorRect.cy + normalisedScissorRect.y);
                    if (aContext.clipRegionStack.empty())
                        aContext.clipRegionStack.push_back(normalisedScissorRect);
                    else
                        aContext.clipRegionStack.push_back(aContext.clipRegionStack.back().intersection(normalisedScissorRect));
                }
                keepOp = false;
                break;
            case graphics_operation::PopScissor:
                if (aContext.clipRegionStack.empty())
                    throw std::logic_error("neogfx::native_rendering_context::flush: unmatched PopScissor");
                aContext.clipRegionStack.pop_back();
                keepOp = false;
                break;
            case graphics_operation::SetOrigin:
                origin = static_variant_cast<const graphics_operation::set_origin&>(queueEntry).origin;
                keepOp = false;
                break;
            case graphics_operation::SetOpacity:
                opacity = static_variant_cast<const graphics_operation::set_opacity&>(queueEntry).opacity;
                keepOp = false;
                break;
            case graphics_operation::SetViewport:
                aContext.viewportSet = static_variant_cast<const graphics_operation::set_viewport&>(queueEntry).viewport.has_value();
                break;
            case graphics_operation::SetViewTransformation:
                aContext.viewTransformationSet = static_variant_cast<const graphics_operation::set_view_transformation&>(queueEntry).viewTransformation.has_value();
                break;
            case graphics_operation::SetTransform:
                aContext.transformSet = static_variant_cast<const graphics_operation::set_transform&>(queueEntry).transform.has_value();
                aContext.transformDepth = 0u;
                break;
            case graphics_operation::PushTransform:
                ++aContext.transformDepth;
                break;
            case graphics_operation::PopTransform:
                if (aContext.transformDepth > 0u)
                    --aContext.transformDepth;
                break;
            }

            auto const clipRegion = !aContext.clipRegionStack.empty() ? aContext.clipRegionStack.back() : std::optional<rect>{};
            
            if (fastState->clipRegion != clipRegion || 
                scissorCounterAdjust ||
                (origin && fastState->origin != *origin) ||
                (opacity && fastState->opacity != *opacity))
            {
                auto state = *fastState;
                if (origin)
                    state.origin = *origin;
                state.clipRegion = clipRegion;
                if (scissorCounterAdjust)
                    state.scissorCounter += *scissorCounterAdjust;
                if (opacity)
                    state.opacity = *opacity;
                origin.reset();
                scissorCounterAdjust.reset();
                opacity.reset();
                fastState = intern_fast_state(state);
            }
            
            if ((logicalCoordinateSystem && slowState->logicalCoordinateSystem != logicalCoordinateSystem) ||
                (logicalCoordinates && slowState->logicalCoordinates != logicalCoordinates) ||
                (frontFace && slowState->frontFace != frontFace) ||
                (faceCulling && slowState->faceCulling != faceCulling) ||
                (blendingMode && slowState->blendingMode != blendingMode) ||
                (smoothingMode && slowState->smoothingMode != smoothingMode) ||
                (gain && slowState->gain != gain))
            {
                auto state = *slowState;
                if (logicalCoordinateSystem)
                    state.logicalCoordinateSystem = *logicalCoordinateSystem;
                if (logicalCoordinates)
                    state.logicalCoordinates = *logicalCoordinates;
                if (frontFace)
                    state.frontFace = *frontFace;
                if (faceCulling)
                    state.faceCulling = *faceCulling;
                if (blendingMode)
                    state.blendingMode = *blendingMode;
                if (smoothingMode)
                    state.smoothingMode = *smoothingMode;
                if (gain)
                    state.gain = *gain;
                logicalCoordinateSystem.reset();
                logicalCoordinates.reset();
                frontFace.reset();
                faceCulling.reset();
                blendingMode.reset();
                smoothingMode.reset();
                gain.reset();
                slowState = aContext.intern_state(state);
            }
            
            if (!keepOp)
                continue;

            auto itemFastState = fastState;
            std::optional<rect> area;
            if (reorderable(queueEntry) && fastState->scissorCounter == 0)
            {
                std::optional<rect> extents;
                if (surfaceTarget && !aContext.transformSet && aContext.transformDepth == 0u && !aContext.viewportSet && !aContext.viewTransformationSet &&
                    slowState->logicalCoordinateSystem.value_or(logical_coordinate_system::AutomaticGui) == logical_coordinate_system::AutomaticGui)
                {
                    extents = draw_extents(queueEntry);
                    if (extents)
                    {
                        // into the same space as clip regions (see PushScissor above)
                        extents = *extents + fastState->origin;
                        extents->y = targetHeight - (extents->cy + extents->y);
                    }
                }
                if (fastState->clipRegion)
                {
                    if (extents && within_scissor(*extents, *fastState->clipRegion))
                    {
                        // the scissor would clip nothing so the operation is drawn without one, which lets it be batched with
                        // operations of other clip regions (e.g. other widgets' text)
                        if (lastClipped != fastState)
                        {
                            auto unclipped = *fastState;
                            unclipped.clipRegion = std::nullopt;
                            lastUnclipped = intern_fast_state(unclipped);
                            lastClipped = fastState;
                        }
                        itemFastState = lastUnclipped;
                        area = extents;
                    }
                    else
                        area = extents ? extents->intersection(*fastState->clipRegion) : *fastState->clipRegion;
                }
                else
                    area = extents;
            }

            queue_batch_item const item{ &queueEntry, ordinal++, itemFastState, slowState };

            // the operation is moved back past items that it does not overlap (so what is drawn is unchanged): to just after the nearest 
            // item it can be batched with or, if there is none, as early as it can go (just after the nearest item it overlaps) so that 
            // what follows it can then be batched with what it was moved past (e.g. a button's face is moved back past the previous 
            // button's text so that the two buttons' texts end up together)
            auto insertAt = output.size();
            if (area)
            {
                std::size_t i = output.size();
                bool partner = false;
                for (std::size_t scanned = 0u; i > 0u && scanned < ReorderWindow; --i, ++scanned)
                {
                    if (output[i - 1u]->index() == queueEntry.index() && batchable(output[i - 1u], item, stencilBasedInvalidation))
                    {
                        partner = true;
                        break;
                    }
                    if (!tAreas[i - 1u] || overlaps(*tAreas[i - 1u], *area))
                        break;
                }
                // not between two items that are batched together (the operation does not overlap anything after i so it can go later)
                if (!partner)
                    while (i > 0u && i < output.size() && batchable(output[i - 1u], output[i], stencilBasedInvalidation))
                        ++i;
                insertAt = i;
            }
            output.insert(output.begin() + insertAt, item);
            tAreas.insert(tAreas.begin() + insertAt, area);
        }

        aContext.lastFastState = *fastState;
        aContext.lastSlowState = *slowState;
    }

    scoped_render_target::scoped_render_target(const i_render_target& aRenderTarget) : iRenderTarget{ &aRenderTarget }
    {
        service<i_rendering_engine>().push_target(aRenderTarget);
    }

    scoped_render_target::scoped_render_target(const i_rendering_context& aRenderingContext) :
        scoped_render_target{ aRenderingContext.render_target() }
    {
        iContext = &aRenderingContext;
    }

    scoped_render_target::scoped_render_target(i_rendering_context& aRenderingContext) :
        scoped_render_target{ aRenderingContext.render_target() }
    {
        iContext = &aRenderingContext;
    }

    scoped_render_target::~scoped_render_target()
    {
        if (std::holds_alternative<i_rendering_context*>(iContext))
            std::get<i_rendering_context*>(iContext)->flush();
        service<i_rendering_engine>().pop_target();
    }
}