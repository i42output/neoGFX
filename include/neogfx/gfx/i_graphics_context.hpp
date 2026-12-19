// i_graphics_context.hpp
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

#include <cmath>
#include <memory>
#include <numbers>
#ifdef _WIN32
#pragma warning( push )
#pragma warning( disable: 4459 ) // declaration of 'name' hides global declaration
#endif
#include <boost/multi_array.hpp>
#ifdef _WIN32
#pragma warning( pop )
#endif
#include <optional>

#include <neogfx/core/primitives.hpp>
#include <neogfx/gfx/texture.hpp>
#include <neogfx/gfx/sub_texture.hpp>
#include <neogfx/gfx/path.hpp>
#include <neogfx/gfx/pen.hpp>
#include <neogfx/gfx/text/font.hpp>
#include <neogfx/gfx/primitives.hpp>
#include <neogfx/gfx/i_render_target.hpp>
#include <neogfx/gfx/i_rendering_context.hpp>
#include <neogfx/gfx/i_ping_pong_buffer.hpp>
#include <neogfx/gfx/view.hpp>
#include <neogfx/game/mesh.hpp>
#include <neogfx/game/material.hpp>

#include <neogfx/hid/i_keyboard.hpp>

namespace neogfx
{
    class i_surface;
    class i_texture;
    class i_widget;
    class i_render_target;

    class i_graphics_context;

    using layer_t = std::int32_t;
    layer_t constexpr LayerWidget       = 0x00000000u;
    layer_t constexpr LayerNestedWindow = 0x10000000u;

    struct ping_pong_buffers
    {
        class attachment
        {
        public:
            // (defined below i_graphics_context: they need it to be a complete type (std::unique_ptr's destructor))
            attachment(i_ping_pong_buffer& aPingPongBuffer, std::unique_ptr<i_graphics_context>&& aGc);
            ~attachment();
        public:
            i_graphics_context& gc()
            {
                return *iGc;
            }
        private:
            i_ping_pong_buffer& iPingPongBuffer;
            std::unique_ptr<i_graphics_context> iGc;
        };

        std::unique_ptr<attachment> buffer1;
        std::unique_ptr<attachment> buffer2;
    };
        
    ping_pong_buffers create_ping_pong_buffers(i_rendering_context& aContext, const size& aExtents, texture_sampling aSampling = texture_sampling::Multisample, const optional_color& aClearColor = color{}, scalar aClearance = 1.0);

    struct tab_stop
    {
        typedef tab_stop abstract_type;

        scalar pos = 0.0;
        neogfx::alignment alignment = neogfx::alignment::Left;

        std::partial_ordering operator<=>(tab_stop const&) const noexcept = default;
    };

    class i_tab_stops
    {
    public:
        virtual tab_stop const& default_stop() const = 0;
        virtual neolib::i_vector<tab_stop> const& stops() const = 0;
    };

    class tab_stops : public i_tab_stops
    {
    public:
        tab_stops(tab_stop const& aDefaultStop) :
            iDefaultStop{ aDefaultStop }
        {
        }
        template <typename TabStopIter>
        tab_stops(tab_stop const& aDefaultStop, TabStopIter aStopsBegin, TabStopIter aStopsEnd) :
            iDefaultStop{ aDefaultStop },
            iStops{ aStopsBegin, aStopsEnd }
        {
        }
        tab_stops(i_tab_stops const& aOther) :
            tab_stops(aOther.default_stop(), aOther.stops().begin(), aOther.stops().end())
        {
        }
    public:
        bool operator==(tab_stops const& aOther) const noexcept
        {
            return std::forward_as_tuple(iDefaultStop, iStops) == std::forward_as_tuple(aOther.iDefaultStop, aOther.iStops);
        }
        std::partial_ordering operator<=>(tab_stops const& aOther) const noexcept
        {
            return std::forward_as_tuple(iDefaultStop, iStops) <=> std::forward_as_tuple(aOther.iDefaultStop, aOther.iStops);
        }
    public:
        tab_stop const& default_stop() const override 
        {
            return iDefaultStop;
        }
        neolib::i_vector<tab_stop> const& stops() const override
        {
            return iStops;
        }
    private:
        tab_stop iDefaultStop;
        neolib::vector<tab_stop> iStops;
    };

    class i_graphics_context : public i_rendering_context, public i_device_metrics, public i_units_context
    {
        // types
    public:
        enum class type
        {
            Attached,
            Unattached
        };
        // exceptions
    public:
        struct unattached : std::logic_error { unattached() : std::logic_error("neogfx::i_graphics_context::unattached") {} };
        struct no_tab_stops : std::logic_error { no_tab_stops() : std::logic_error("neogfx::i_graphics_context::no_tab_stops") {} };
        struct password_not_set : std::logic_error { password_not_set() : std::logic_error("neogfx::i_graphics_context::password_not_set") {} };
        // construction
    public:
        virtual ~i_graphics_context() = default;
    public:
        virtual i_rendering_context& rendering_context() const = 0;
        // units
    public:
        virtual delta to_device_units(delta const& aValue) const = 0;
        virtual size to_device_units(size const& aValue) const = 0;
        virtual point to_device_units(point const& aValue) const = 0;
        virtual vec2 to_device_units(vec2 const& aValue) const = 0;
        virtual rect to_device_units(rect const& aValue) const = 0;
        virtual path to_device_units(path const& aValue) const = 0;
        virtual delta from_device_units(delta const& aValue) const = 0;
        virtual size from_device_units(size const& aValue) const = 0;
        virtual point from_device_units(point const& aValue) const = 0;
        virtual rect from_device_units(rect const& aValue) const = 0;
        virtual path from_device_units(path const& aValue) const = 0;
        // layers
    public:
        virtual layer_t layer() const = 0;
        virtual void set_layer(layer_t aLayer) = 0;
        // viewport
    public:
        virtual void set_extents(size const& aExtents) = 0;
        virtual void set_viewport(optional_rect const& aViewport = {}) = 0;
        virtual void set_view_transforamtion(optional_mat33 const& aViewTransforamtion = {}) = 0;
        // widget
    public:
        virtual bool has_render_widget() const = 0;
        virtual i_widget const& render_widget() const = 0;
        virtual void set_render_widget(i_widget const& aWidget) = 0;
        virtual void unset_render_widget() = 0;
        // clipping
    public:
        virtual void scissor_on() = 0;
        virtual void scissor_off() = 0;
        virtual void push_scissor(rect const& aRect) = 0;
        virtual void pop_scissor() = 0;
        // rendering
    public:
        virtual neogfx::front_face front_face() const = 0;
        virtual void set_front_face(neogfx::front_face aFrontFace) = 0;
        virtual neogfx::face_culling face_culling() const = 0;
        virtual void set_face_culling(neogfx::face_culling aCulling) = 0;
        // anti-aliasing
    public:
        virtual neogfx::smoothing_mode smoothing_mode() const = 0;
        virtual void set_smoothing_mode(neogfx::smoothing_mode aSmoothingMode) = 0;
        virtual bool snap_to_pixel() const = 0;
        virtual void set_snap_to_pixel(bool aSnap) = 0;
        // blending
    public:
        virtual double opacity() const = 0;
        virtual void set_opacity(double aOpacity) = 0;
        virtual neogfx::blending_mode blending_mode() const = 0;
        virtual void set_blending_mode(neogfx::blending_mode aBlendingMode) = 0;
        // gain
    public:
        virtual vec4 gain() const = 0;
        virtual void set_gain(vec4 const& aGain) = 0;
        // drawing mode
    public:
        virtual void push_logical_operation(logical_operation aLogicalOperation) = 0;
        virtual void pop_logical_operation() = 0;
        virtual std::optional<stipple> const& line_stipple() const = 0;
        virtual void line_stipple_on(stipple const& aStipple) = 0;
        virtual void line_stipple_off() = 0;
        virtual bool is_subpixel_rendering_on() const = 0;
        virtual void subpixel_rendering_on() = 0;
        virtual void subpixel_rendering_off() = 0;
        // canvas
    public:
        virtual void clear(color const& aColor, std::optional<scalar> const& aZpos = std::optional<scalar>{}) = 0;
        virtual void clear_depth_buffer() = 0;
        // (aDepth: what it is cleared to: 1 (the far plane; as clear_depth_buffer()), or 0 for reversed depth (see draw_entities))
        virtual void clear_depth_buffer(scalar aDepth) = 0;
        virtual void clear_stencil_buffer() = 0;
        virtual void enable_stencil_test() = 0;
        virtual void disable_stencil_test() = 0;
        virtual void enable_stencil_update(std::int32_t aRef = 1) = 0;
        virtual void disable_stencil_update() = 0;
        virtual void blit(rect const& aDestinationRect, i_graphics_context& aSource, rect const& aSourceRect, neogfx::blending_mode aBlendingMode = neogfx::blending_mode::Blit) = 0;
        virtual i_graphics_context& blur(rect const& aDestinationRect, i_graphics_context& aSource, rect const& aSourceRect, blurring_algorithm aAlgorithm = blurring_algorithm::Gaussian, scalar aParameter1 = 5, scalar aParameter2 = 1.0, neogfx::blending_mode aBlendingMode = neogfx::blending_mode::None) = 0;
        virtual i_graphics_context& dilate_octagon(rect const& aDestinationRect, i_graphics_context& aSource, rect const& aSourceRect, std::uint32_t aTaps, vec2 const& aDirection, neogfx::blending_mode aBlendingMode = neogfx::blending_mode::None) = 0;
        virtual i_graphics_context& dilate_disk(rect const& aDestinationRect, i_graphics_context& aSource, rect const& aSourceRect, scalar aRadius, neogfx::blending_mode aBlendingMode = neogfx::blending_mode::None) = 0;
        // gradient
    public:
        virtual void clear_gradient() = 0;
        virtual void set_gradient(gradient const& aGradient, rect const& aBoundingBox) = 0;
        // adds a gradient that filters the alpha of what is drawn, leaving its color, and whatever
        // gradient of its own it may have, as they are (see scoped_gradient_filter)
        virtual void push_filter_gradient(gradient const& aGradient, rect const& aBoundingBox) = 0;
        virtual void pop_filter_gradient() = 0;
        // shape
    public:
        virtual void set_pixel(point const& aPoint, color const& aColor) = 0;
        virtual void draw_pixel(point const& aPoint, color const& aColor) = 0;
        virtual void draw_line(point const& aFrom, point const& aTo, pen const& aPen) = 0;
        virtual void draw_triangle(point const& aP0, point const& aP1, point const& aP2, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_rect(rect const& aRect, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_rounded_rect(rect const& aRect, vec4 const& aRadius, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_ellipse_rect(rect const& aRect, vec4 const& aRadiusX, vec4 const& aRadiusY, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_checkerboard(rect const& aRect, size const& aSquareSize, pen const& aPen, brush const& aFill1, brush const& aFill2) = 0;
        virtual void draw_circle(point const& aCenter, dimension aRadius, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_ellipse(point const& aCenter, dimension aRadiusA, dimension aRadiusB, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_pie(point const& aCenter, dimension aRadius, angle aStartAngle, angle aEndAngle, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_arc(point const& aCenter, dimension aRadius, angle aStartAngle, angle aEndAngle, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_cubic_bezier(point const& aP0, point const& aP1, point const& aP2, point const& aP3, pen const& aPen) = 0;
        virtual void draw_path(path const& aPath, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_path(ssbo_range const& aPathVertices, path_shape aPathShape, rect const& aBoundingRect, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_shape(game::mesh const& aShape, vec3 const& aPosition, pen const& aPen, brush const& aFill = brush{}) = 0;
        virtual void draw_entities(game::i_ecs& aEcs, game::scene_layer aLayer = 0) = 0;
        // aTransformation is applied on the GPU to entity vertices relative to the origin; it may be projective
        virtual void draw_entities(game::i_ecs& aEcs, game::scene_layer aLayer, mat44 const& aTransformation) = 0;
        // aReversedDepth: aTransformation gives the clip space depth itself, in [0, w] and reversed (the near plane at w, the far 
        // plane at 0), so that a float depth buffer's precision is (nearly) independent of distance: it isn't mapped by the logical 
        // coordinates' projection, and the depth test passes greater (nearer) depths, over a depth buffer cleared to 0 
        // (clear_depth_buffer(0.0))
        virtual void draw_entities(game::i_ecs& aEcs, game::scene_layer aLayer, mat44 const& aTransformation, bool aReversedDepth) = 0;
        virtual void draw_focus_rect(rect const& aRect) = 0;
        // text
    public:
        virtual font const& default_font() const = 0;
        virtual void set_default_font(font const& aDefaultFont) = 0;
        virtual bool has_tab_stops() const = 0;
        virtual i_tab_stops const& tab_stops() const = 0;
        virtual void set_tab_stops(i_tab_stops const& aTabStops) = 0;
        virtual void clear_tab_stops() = 0;
        virtual size text_extent(string const& aText) const = 0;
        virtual size text_extent(string const& aText, font const& aFont) const = 0;
        virtual size text_extent(string const& aText, std::function<font(string::size_type)> aFontSelector) const = 0;
        virtual size multiline_text_extent(string const& aText) const = 0;
        virtual size multiline_text_extent(string const& aText, font const& aFont) const = 0;
        virtual size multiline_text_extent(string const& aText, std::function<font(string::size_type)> aFontSelector) const = 0;
        virtual size multiline_text_extent(string const& aText, dimension aMaxWidth) const = 0;
        virtual size multiline_text_extent(string const& aText, font const& aFont, dimension aMaxWidth) const = 0;
        virtual size multiline_text_extent(string const& aText, std::function<font(string::size_type)> aFontSelector, dimension aMaxWidth) const = 0;
        virtual size glyph_text_extent(glyph_text const& aText) const = 0;
        virtual size glyph_text_extent(glyph_text const& aText, glyph_text::const_iterator aTextBegin, glyph_text::const_iterator aTextEnd) const = 0;
        virtual size multiline_glyph_text_extent(glyph_text const& aText, dimension aMaxWidth) const = 0;
        virtual glyph_text to_glyph_text(string const& aText) const = 0;
        virtual glyph_text to_glyph_text(string const& aText, std::function<font(string::size_type)> aFontSelector) const = 0;
        virtual glyph_text to_glyph_text(string const& aText, font const& aFont) const = 0;
        virtual glyph_text to_glyph_text(std::u32string const& aText) const = 0;
        virtual glyph_text to_glyph_text(std::u32string const& aText, font const& aFont) const = 0;
        virtual glyph_text to_glyph_text(std::u32string const& aText, std::function<font(std::u32string::size_type)> aFontSelector) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(string const& aText, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(string const& aText, font const& aFont, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(std::u32string const& aText, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(std::u32string const& aText, font const& aFont, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(glyph_text const& aText, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual size text_extent(char const* aTextBegin, char const* aTextEnd) const = 0;
        virtual size text_extent(char const* aTextBegin, char const* aTextEnd, font const& aFont) const = 0;
        virtual size text_extent(char const* aTextBegin, char const* aTextEnd, std::function<font(string::size_type)> aFontSelector) const = 0;
        virtual size text_extent(char32_t const* aTextBegin, char32_t const* aTextEnd) const = 0;
        virtual size text_extent(char32_t const* aTextBegin, char32_t const* aTextEnd, font const& aFont) const = 0;
        virtual size text_extent(char32_t const* aTextBegin, char32_t const* aTextEnd, std::function<font(string::size_type)> aFontSelector) const = 0;
        virtual glyph_text to_glyph_text(char const* aTextBegin, char const* aTextEnd) const = 0;
        virtual glyph_text to_glyph_text(char const* aTextBegin, char const* aTextEnd, font const& aFont) const = 0;
        virtual glyph_text to_glyph_text(char const* aTextBegin, char const* aTextEnd, std::function<font(string::size_type)> aFontSelector) const = 0;
        virtual glyph_text to_glyph_text(char32_t const* aTextBegin, char32_t const* aTextEnd) const = 0;
        virtual glyph_text to_glyph_text(char32_t const* aTextBegin, char32_t const* aTextEnd, font const& aFont) const = 0;
        virtual glyph_text to_glyph_text(char32_t const* aTextBegin, char32_t const* aTextEnd, std::function<font(std::u32string::size_type)> aFontSelector) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(char const* aTextBegin, char const* aTextEnd, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(char const* aTextBegin, char const* aTextEnd, font const& aFont, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(char const* aTextBegin, char const* aTextEnd, std::function<font(string::size_type)> aFontSelector, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(char32_t const* aTextBegin, char32_t const* aTextEnd, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(char32_t const* aTextBegin, char32_t const* aTextEnd, font const& aFont, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual multiline_glyph_text to_multiline_glyph_text(char32_t const* aTextBegin, char32_t const* aTextEnd, std::function<font(std::u32string::size_type)> aFontSelector, dimension aMaxWidth, alignment aAlignment = alignment::Left) const = 0;
        virtual bool is_text_left_to_right(string const& aText) const = 0;
        virtual bool is_text_left_to_right(string const& aText, font const& aFont) const = 0;
        virtual bool is_text_right_to_left(string const& aText) const = 0;
        virtual bool is_text_right_to_left(string const& aText, font const& aFont) const = 0;
        virtual void draw_text(point const& aPoint, string const& aText, text_format const& aTextFormat) = 0;
        virtual void draw_text(point const& aPoint, string const& aText, font const& aFont, text_format const& aTextFormat) = 0;
        virtual void draw_text(point const& aPoint, char const* aTextBegin, char const* aTextEnd, text_format const& aTextFormat) = 0;
        virtual void draw_text(point const& aPoint, char const* aTextBegin, char const* aTextEnd, font const& aFont, text_format const& aTextFormat) = 0;
        virtual void draw_text(vec3 const& aPoint, string const& aText, text_format const& aTextFormat) = 0;
        virtual void draw_text(vec3 const& aPoint, string const& aText, font const& aFont, text_format const& aTextFormat) = 0;
        virtual void draw_text(vec3 const& aPoint, char const* aTextBegin, char const* aTextEnd, text_format const& aTextFormat) = 0;
        virtual void draw_text(vec3 const& aPoint, char const* aTextBegin, char const* aTextEnd, font const& aFont, text_format const& aTextFormat) = 0;
        virtual void draw_multiline_text(point const& aPoint, string const& aText, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_text(point const& aPoint, string const& aText, font const& aFont, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_text(point const& aPoint, string const& aText, dimension aMaxWidth, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_text(point const& aPoint, string const& aText, font const& aFont, dimension aMaxWidth, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_text(vec3 const& aPoint, string const& aText, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_text(vec3 const& aPoint, string const& aText, font const& aFont, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_text(vec3 const& aPoint, string const& aText, dimension aMaxWidth, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_text(vec3 const& aPoint, string const& aText, font const& aFont, dimension aMaxWidth, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_glyph_text(point const& aPoint, glyph_text const& aText, text_format const& aTextFormat) = 0;
        virtual void draw_glyph_text(point const& aPoint, glyph_text const& aText, glyph_text::const_iterator aTextBegin, glyph_text::const_iterator aTextEnd, text_format const& aTextFormat) = 0;
        virtual void draw_glyph_text(vec3 const& aPoint, glyph_text const& aText, text_format const& aTextFormat) = 0;
        virtual void draw_glyph_text(vec3 const& aPoint, glyph_text const& aText, glyph_text::const_iterator aTextBegin, glyph_text::const_iterator aTextEnd, text_format const& aTextFormat) = 0;
        virtual void draw_multiline_glyph_text(point const& aPoint, glyph_text const& aText, dimension aMaxWidth, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_glyph_text(vec3 const& aPoint, glyph_text const& aText, dimension aMaxWidth, text_format const& aTextFormat, alignment aAlignment = alignment::Left) = 0;
        virtual void draw_multiline_glyph_text(point const& aPoint, multiline_glyph_text const& aText, text_format const& aTextFormat) = 0;
        virtual void draw_multiline_glyph_text(vec3 const& aPoint, multiline_glyph_text const& aText, text_format const& aTextFormat) = 0;
        virtual void draw_glyph(point const& aPoint, glyph_text const& aText, glyph_char const& aGlyphChar, text_format const& aTextFormat) = 0;
        virtual void draw_glyph(vec3 const& aPoint, glyph_text const& aText, glyph_char const& aGlyphChar, text_format const& aTextFormat) = 0;
        virtual void draw_glyphs(point const& aPoint, glyph_text const& aText, text_format_spans const& aSpans) = 0;
        virtual void draw_glyphs(vec3 const& aPoint, glyph_text const& aText, text_format_spans const& aSpans) = 0;
        virtual char mnemonic() const = 0;
        virtual bool mnemonic_set() const = 0;
        virtual void set_mnemonic(bool aShowMnemonics, char aMnemonicPrefix = '&') = 0;
        virtual void unset_mnemonic() = 0;
        virtual bool mnemonics_shown() const = 0;
        virtual bool password() const = 0;
        virtual string const& password_mask() const = 0;
        virtual void set_password(bool aPassword, string const& aMask = "\xE2\x97\x8F") = 0;
        // texture
    public:
        virtual void draw_texture(point const& aPoint, i_texture const& aTexture, color_or_gradient const& aColor = {}, shader_effect aShaderEffect = shader_effect::None) = 0;
        virtual void draw_texture(rect const& aRect, i_texture const& aTexture, color_or_gradient const& aColor = {}, shader_effect aShaderEffect = shader_effect::None) = 0;
        virtual void draw_texture(point const& aPoint, i_texture const& aTexture, rect const& aTextureRect, color_or_gradient const& aColor = {}, shader_effect aShaderEffect = shader_effect::None) = 0;
        virtual void draw_texture(rect const& aRect, i_texture const& aTexture, rect const& aTextureRect, color_or_gradient const& aColor = {}, shader_effect aShaderEffect = shader_effect::None) = 0;
        virtual void draw_texture(game::mesh const& aMesh, i_texture const& aTexture, color_or_gradient const& aColor = {}, shader_effect aShaderEffect = shader_effect::None) = 0;
        virtual void draw_texture(game::mesh const& aMesh, i_texture const& aTexture, rect const& aTextureRect, color_or_gradient const& aColor = {}, shader_effect aShaderEffect = shader_effect::None) = 0;
        // 3D
    public:
        virtual void draw_mesh(game::mesh const& aMesh, game::material const& aMaterial, optional_mat44 const& aTransformation = optional_mat44{}, std::optional<game::filter> const& aFilter = {}) = 0;
        // helpers
    public:
        void rotate_2d(scalar aAngle_deg)
        {
            /// @todo
        }
        size text_extent(string::const_iterator aTextBegin, string::const_iterator aTextEnd) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd));
        }
        size text_extent(string::const_iterator aTextBegin, string::const_iterator aTextEnd, font const& aFont) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont);
        }
        size text_extent(string::const_iterator aTextBegin, string::const_iterator aTextEnd, std::function<font(string::size_type)> aFontSelector) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector);
        }
        glyph_text to_glyph_text(string::const_iterator aTextBegin, string::const_iterator aTextEnd) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd));
        }
        glyph_text to_glyph_text(string::const_iterator aTextBegin, string::const_iterator aTextEnd, font const& aFont) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont);
        }
        glyph_text to_glyph_text(string::const_iterator aTextBegin, string::const_iterator aTextEnd, std::function<font(string::size_type)> aFontSelector) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector);
        }
        size text_extent(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd));
        }
        size text_extent(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd, font const& aFont) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont);
        }
        size text_extent(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd, std::function<font(string::size_type)> aFontSelector) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector);
        }
        glyph_text to_glyph_text(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd));
        }
        glyph_text to_glyph_text(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd, font const& aFont) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont);
        }
        glyph_text to_glyph_text(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd, std::function<font(string::size_type)> aFontSelector) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector);
        }
        size text_extent(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd));
        }
        size text_extent(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd, font const& aFont) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont);
        }
        size text_extent(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd, std::function<font(string::size_type)> aFontSelector) const
        {
            return text_extent(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector);
        }
        glyph_text to_glyph_text(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd));
        }
        glyph_text to_glyph_text(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd, font const& aFont) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont);
        }
        glyph_text to_glyph_text(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd, std::function<font(std::u32string::size_type)> aFontSelector) const
        {
            return to_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector);
        }
        multiline_glyph_text to_multiline_glyph_text(string::const_iterator aTextBegin, string::const_iterator aTextEnd, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aMaxWidth, aAlignment);
        }
        multiline_glyph_text to_multiline_glyph_text(string::const_iterator aTextBegin, string::const_iterator aTextEnd, font const& aFont, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont, aMaxWidth, aAlignment);
        }
        multiline_glyph_text to_multiline_glyph_text(string::const_iterator aTextBegin, string::const_iterator aTextEnd, std::function<font(string::size_type)> aFontSelector, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector, aMaxWidth, aAlignment);
        }
        multiline_glyph_text to_multiline_glyph_text(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aMaxWidth, aAlignment);
        }
        multiline_glyph_text to_multiline_glyph_text(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd, font const& aFont, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont, aMaxWidth, aAlignment);
        }
        multiline_glyph_text to_multiline_glyph_text(std::string::const_iterator aTextBegin, std::string::const_iterator aTextEnd, std::function<font(string::size_type)> aFontSelector, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector, aMaxWidth, aAlignment);
        }
        multiline_glyph_text to_multiline_glyph_text(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aMaxWidth, aAlignment);
        }
        multiline_glyph_text to_multiline_glyph_text(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd, font const& aFont, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFont, aMaxWidth, aAlignment);
        }
        multiline_glyph_text to_multiline_glyph_text(std::u32string::const_iterator aTextBegin, std::u32string::const_iterator aTextEnd, std::function<font(std::u32string::size_type)> aFontSelector, dimension aMaxWidth, alignment aAlignment = alignment::Left) const
        {
            return to_multiline_glyph_text(std::to_address(aTextBegin), std::to_address(aTextEnd), aFontSelector, aMaxWidth, aAlignment);
        }
        void draw_rounded_rect(rect const& aRect, dimension aRadius, pen const& aPen, brush const& aFill = brush{})
        {
            draw_rounded_rect(aRect, vec4{ aRadius, aRadius, aRadius, aRadius }, aPen, aFill);
        }
        void draw_ellipse_rect(rect const& aRect, dimension aRadius, pen const& aPen, brush const& aFill = brush{})
        {
            draw_ellipse_rect(aRect, vec4{ aRadius, aRadius, aRadius, aRadius }, vec4{ aRadius, aRadius, aRadius, aRadius }, aPen, aFill);
        }
        void fill_triangle(point const& aP0, point const& aP1, point const& aP2, brush const& aFill)
        {
            draw_triangle(aP0, aP1, aP2, pen{}, aFill);
        }
        void fill_rect(rect const& aRect, brush const& aFill)
        {
            draw_rect(aRect, pen{}, aFill);
        }
        void fill_rounded_rect(rect const& aRect, const vec4& aRadius, brush const& aFill)
        {
            draw_rounded_rect(aRect, aRadius, pen{}, aFill);
        }
        void fill_ellipse_rect(rect const& aRect, const vec4& aRadiusX, const vec4& aRadiusY, brush const& aFill)
        {
            draw_ellipse_rect(aRect, aRadiusX, aRadiusY, pen{}, aFill);
        }
        void fill_checkerboard(rect const& aRect, const size& aSquareSize, brush const& aFill1, brush const& aFill2)
        {
            draw_checkerboard(aRect, aSquareSize, pen{}, aFill1, aFill2);
        }
        void fill_circle(point const& aCenter, dimension aRadius, brush const& aFill)
        {
            draw_circle(aCenter, aRadius, pen{}, aFill);
        }
        void fill_ellipse(point const& aCenter, dimension aRadiusA, dimension aRadiusB, brush const& aFill)
        {
            draw_ellipse(aCenter, aRadiusA, aRadiusB, pen{}, aFill);
        }
        void fill_pie(point const& aCenter, dimension aRadius, angle aStartAngle, angle aEndAngle, brush const& aFill)
        {
            draw_pie(aCenter, aRadius, aStartAngle, aEndAngle, pen{}, aFill);
        }
        void fill_arc(point const& aCenter, dimension aRadius, angle aStartAngle, angle aEndAngle, brush const& aFill)
        {
            draw_arc(aCenter, aRadius, aStartAngle, aEndAngle, pen{}, aFill);
        }
        void fill_path(const path& aPath, brush const& aFill)
        {
            draw_path(aPath, pen{}, aFill);
        }
        void fill_shape(game::mesh const& aShape, vec3 const& aPosition, brush const& aFill)
        {
            draw_shape(aShape, aPosition, pen{}, aFill);
        }
        void fill_rounded_rect(rect const& aRect, dimension aRadius, brush const& aFill)
        {
            fill_rounded_rect(aRect, vec4{ aRadius, aRadius, aRadius, aRadius }, aFill);
        }
    };

    inline ping_pong_buffers::attachment::attachment(i_ping_pong_buffer& aPingPongBuffer, std::unique_ptr<i_graphics_context>&& aGc) :
        iPingPongBuffer{ aPingPongBuffer },
        iGc{ std::move(aGc) }
    {
    }

    inline ping_pong_buffers::attachment::~attachment()
    {
        iPingPongBuffer.release();
    }

    ssbo_range path_to_vertices(path const& aPath, path::sub_path_type const& aSubPath);
    
    template <typename Iter>
    inline void draw_glyph_text(i_graphics_context& aGc, vec3 const& aPoint, glyph_text const& aGlyphText, Iter aGlyphTextBegin, Iter aGlyphTextEnd, text_format const& aTextFormat)
    {
        vec3 pos = aPoint;
        for (auto iterGlyph = aGlyphTextBegin; iterGlyph != aGlyphTextEnd; ++iterGlyph)
        {
            aGc.draw_glyph(pos, aGlyphText, *iterGlyph, aTextFormat);
            pos.x += advance(*iterGlyph).cx;
        }
    }

    class scoped_mnemonics
    {
    public:
        scoped_mnemonics(i_graphics_context& aGc, bool aShowMnemonics, char aMnemonicPrefix = '&') :
            iGc(aGc)
        {
            iGc.set_mnemonic(aShowMnemonics, aMnemonicPrefix);
        }
        ~scoped_mnemonics()
        {
            iGc.unset_mnemonic();
        }
    private:
        i_graphics_context& iGc;
    };

    class scoped_coordinate_system
    {
    public:
        scoped_coordinate_system(i_rendering_context& aRc, logical_coordinate_system aCoordinateSystem) :
            iContext(&aRc), iPreviousCoordinateSystem(aRc.logical_coordinate_system())
        {
            aRc.set_logical_coordinate_system(aCoordinateSystem);
        }
        scoped_coordinate_system(i_render_target& aRt, logical_coordinate_system aCoordinateSystem) :
            iContext(&aRt), iPreviousCoordinateSystem(aRt.logical_coordinate_system())
        {
            aRt.set_logical_coordinate_system(aCoordinateSystem);
        }
        ~scoped_coordinate_system()
        {
            std::visit([&](auto& aContext)
                {
                    if (aContext->logical_coordinate_system() != iPreviousCoordinateSystem)
                        aContext->set_logical_coordinate_system(iPreviousCoordinateSystem);
                }, iContext);
        }
    private:
        std::variant<i_rendering_context*, i_render_target*> iContext;
        logical_coordinate_system iPreviousCoordinateSystem;
    };
    
    class scoped_coordinate_system_ex
    {
    public:
        scoped_coordinate_system_ex(i_rendering_context& aRc, point const& aOrigin, logical_coordinate_system aCoordinateSystem) :
            iRc(aRc), iPreviousOrigin{ aRc.origin() }, iPreviousCoordinateSystem(aRc.logical_coordinate_system()), iPreviousCoordinates(aRc.logical_coordinates())
        {
            iRc.set_logical_coordinate_system(aCoordinateSystem);
            iRc.set_origin(aOrigin);
        }
        scoped_coordinate_system_ex(i_rendering_context& aRc, point const& aOrigin, logical_coordinate_system aCoordinateSystem, const neogfx::logical_coordinates& aCoordinates) :
            iRc(aRc), iPreviousOrigin{ aRc.origin() }, iPreviousCoordinateSystem(aRc.logical_coordinate_system()), iPreviousCoordinates(aRc.logical_coordinates())
        {
            iRc.set_logical_coordinate_system(aCoordinateSystem);
            iRc.set_logical_coordinates(aCoordinates);
            iRc.set_origin(aOrigin);
        }
        scoped_coordinate_system_ex(i_rendering_context& aRc, i_rendering_context const& aSource) :
            iRc(aRc), iPreviousOrigin{ aRc.origin() }, iPreviousCoordinateSystem(aRc.logical_coordinate_system()), iPreviousCoordinates(aRc.logical_coordinates())
        {
            iRc.set_logical_coordinate_system(aSource.logical_coordinate_system());
            iRc.set_logical_coordinates(aSource.logical_coordinates());
            iRc.set_origin(aSource.origin());
        }
        ~scoped_coordinate_system_ex()
        {
            if (iRc.logical_coordinate_system() != iPreviousCoordinateSystem)
                iRc.set_logical_coordinate_system(iPreviousCoordinateSystem);
            if (iRc.logical_coordinates() != iPreviousCoordinates)
                iRc.set_logical_coordinates(iPreviousCoordinates);
            if (iRc.origin() != iPreviousOrigin)
                iRc.set_origin(iPreviousOrigin);
        }
    private:
        i_rendering_context& iRc;
        point iPreviousOrigin;
        logical_coordinate_system iPreviousCoordinateSystem;
        logical_coordinates iPreviousCoordinates;
    };

    class scoped_origin
    {
    public:
        scoped_origin(i_graphics_context& aGc, point const& aOrigin) :
            iGc{ aGc }, iPreviousOrigin{ aGc.origin() }
        {
            iGc.set_origin(aOrigin);
        }
        ~scoped_origin()
        {
            iGc.set_origin(iPreviousOrigin);
        }
    private:
        i_graphics_context& iGc;
        point iPreviousOrigin;
    };

    class scoped_transform
    {
    public:
        // the transform is expressed in the coordinate space of the graphics context, i.e. relative
        // to its origin; it composes with (rather than replaces) any transform already in effect
        scoped_transform(i_graphics_context& aGc, mat44 const& aTransform) :
            iGc{ aGc }
        {
            iGc.push_transform(aTransform);
        }
        // rotation about aPivot; a positive angle is clockwise in the GUI coordinate system
        scoped_transform(i_graphics_context& aGc, angle aAngle, point const& aPivot) :
            scoped_transform{ aGc, rotation(aAngle, aPivot) }
        {
        }
        ~scoped_transform()
        {
            iGc.pop_transform();
        }
    public:
        // std::cos(pi/2) is 6e-17 rather than zero, and that residue survives into extents that
        // are later rounded up, turning into a whole spurious pixel; snap it away
        static scalar snapped(scalar aValue)
        {
            return (std::abs(aValue) < 1.0e-12 ? 0.0 : aValue);
        }
        // the extents of the axis-aligned box bounding aExtents once rotated by aAngle
        static size rotated_extents(size const& aExtents, angle aAngle)
        {
            auto const c = std::abs(snapped(std::cos(aAngle)));
            auto const s = std::abs(snapped(std::sin(aAngle)));
            return size{ aExtents.cx * c + aExtents.cy * s, aExtents.cx * s + aExtents.cy * c };
        }
        static mat44 rotation(angle aAngle, point const& aPivot = {})
        {
            auto const c = snapped(std::cos(aAngle));
            auto const s = snapped(std::sin(aAngle));
            return mat44{
                { c, s, 0.0, 0.0 },
                { -s, c, 0.0, 0.0 },
                { 0.0, 0.0, 1.0, 0.0 },
                { aPivot.x - c * aPivot.x + s * aPivot.y, aPivot.y - s * aPivot.x - c * aPivot.y, 0.0, 1.0 } };
        }
    private:
        i_graphics_context& iGc;
    };

    class scoped_render_widget
    {
    public:
        scoped_render_widget(i_graphics_context& aGc, i_widget const& aWidget) :
            iGc{ aGc }, iPreviousWidget{ aGc.has_render_widget() ? &aGc.render_widget() : nullptr }
        {
            iGc.set_render_widget(aWidget);

        }
        ~scoped_render_widget()
        {
            if (iPreviousWidget)
                iGc.set_render_widget(*iPreviousWidget);
            else
                iGc.unset_render_widget();
        }
    private:
        i_graphics_context& iGc;
        i_widget const* iPreviousWidget;
    };

    class scoped_snap_to_pixel
    {
    public:
        scoped_snap_to_pixel(i_graphics_context& aGc, bool aSnapToPixel = true) :
            iGc{ aGc }, iPreviousSnapped{ aGc.snap_to_pixel() }
        {
            iGc.set_snap_to_pixel(aSnapToPixel);
        }
        ~scoped_snap_to_pixel()
        {
            iGc.set_snap_to_pixel(iPreviousSnapped);
        }
    private:
        i_graphics_context& iGc;
        bool iPreviousSnapped;
    };

    class scoped_face_culling
    {
    public:
        scoped_face_culling(i_graphics_context& aGc, face_culling aCulling) :
            iGc{ aGc }, iPreviousCulling{ aGc.face_culling() }
        {
            iGc.set_face_culling(aCulling);
        }
        ~scoped_face_culling()
        {
            iGc.set_face_culling(iPreviousCulling);
        }
    private:
        i_graphics_context& iGc;
        face_culling iPreviousCulling;
    };

    class scoped_opacity
    {
    public:
        scoped_opacity(i_graphics_context& aGc, double aOpacity) :
            iGc{ aGc }, iPreviousOpacity { aGc.opacity() }
        {
            iGc.set_opacity(iGc.opacity() * aOpacity);
        }
        ~scoped_opacity()
        {
            iGc.set_opacity(iPreviousOpacity);
        }
    private:
        i_graphics_context& iGc;
        double iPreviousOpacity;
    };

    class scoped_gain
    {
    public:
        scoped_gain(i_rendering_context& aRc, double aGain) :
            iRc{ aRc }, iPreviousGain{ aRc.gain() }
        {
            iRc.set_gain(iRc.gain().hadamard_product(vec4{ aGain, aGain, aGain, aGain }));
        }
        scoped_gain(i_rendering_context& aRc, vec4 const& aGain) :
            iRc{ aRc }, iPreviousGain{ aRc.gain() }
        {
            iRc.set_gain(iRc.gain().hadamard_product(aGain));
        }
        ~scoped_gain()
        {
            iRc.set_gain(iPreviousGain);
        }
    private:
        i_rendering_context& iRc;
        vec4 iPreviousGain;
    };

    class scoped_blending_mode
    {
    public:
        scoped_blending_mode(i_graphics_context& aGc, neogfx::blending_mode aBlendigMode) :
            iGc{ aGc }, iPreviousBlendingMode{ aGc.blending_mode() }
        {
            iGc.set_blending_mode(aBlendigMode);
        }
        ~scoped_blending_mode()
        {
            iGc.set_blending_mode(iPreviousBlendingMode);
        }
    private:
        i_graphics_context& iGc;
        neogfx::blending_mode iPreviousBlendingMode;
    };

    class scoped_scissor_suppression
    {
    public:
        scoped_scissor_suppression(i_graphics_context& aGc) :
            iGc{ aGc }
        {
            iGc.scissor_off();
        }
        ~scoped_scissor_suppression()
        {
            iGc.scissor_on();
        }
    private:
        i_graphics_context& iGc;
    };

    // filters the alpha of everything drawn while it is in scope; whatever is drawn keeps its own
    // color and its own gradient, which the filter is evaluated independently of
    class scoped_gradient_filter
    {
    public:
        scoped_gradient_filter(i_graphics_context& aGc, gradient const& aGradient, rect const& aBoundingBox) :
            iGc{ aGc }
        {
            iGc.push_filter_gradient(aGradient, aBoundingBox);
        }
        ~scoped_gradient_filter()
        {
            iGc.pop_filter_gradient();
        }
    private:
        i_graphics_context& iGc;
    };

    class scoped_scissor
    {
    public:
        scoped_scissor(i_graphics_context& aGc, rect const& aScissorRect) :
            iGc{ aGc }
        {
            iGc.push_scissor(aScissorRect);
        }
        ~scoped_scissor()
        {
            iGc.pop_scissor();
        }
    private:
        i_graphics_context& iGc;
    };

    class scoped_stencil_update
    {
    public:
        scoped_stencil_update(i_graphics_context& aGc, bool aClearStencilBuffer = true) :
            iGc{ aGc }
        {
            if (aClearStencilBuffer)
                iGc.clear_stencil_buffer();
            iGc.enable_stencil_test();
            iGc.enable_stencil_update();
        }
        ~scoped_stencil_update()
        {
            iGc.disable_stencil_update();
        }
    private:
        i_graphics_context& iGc;
    };

    class scoped_stipple
    {
    public:
        scoped_stipple(i_graphics_context& aGc, std::optional<stipple> const& aStipple) :
            iGc{ aGc }, iPreviousStipple{ aGc.line_stipple() }
        {
            if (aStipple.has_value())
                iGc.line_stipple_on(aStipple.value());
            else
                iGc.line_stipple_off();
        }
        ~scoped_stipple()
        {
            if (iPreviousStipple.has_value())
                iGc.line_stipple_on(iPreviousStipple.value());
            else
                iGc.line_stipple_off();
        }
    private:
        i_graphics_context& iGc;
        std::optional<stipple> iPreviousStipple;
    };

    inline void draw_alpha_background(i_graphics_context& aGc, rect const& aRect, dimension aAlphaPatternSize = 4.0_dip)
    {
        scoped_scissor scissor(aGc, aRect);
        aGc.fill_checkerboard(aRect, size{ aAlphaPatternSize }, color{ 160, 160, 160 }, color{ 255, 255, 255 });
    }

    class scoped_render_redirect
    {
    public:
        scoped_render_redirect(i_rendering_context& aRcRedirect, i_rendering_context& aRcBase, point const& aOrigin) :
            iRcRedirect{ aRcRedirect },
            iRcBase{ aRcBase }
        {
            iRcRedirect.begin_redirect(aRcBase, aOrigin);
        }
        scoped_render_redirect(i_rendering_context& aRcRedirect, i_rendering_context& aRcBase) :
            iRcRedirect{ aRcRedirect },
            iRcBase{ aRcBase }
        {
            iRcRedirect.begin_redirect(aRcBase, aRcBase.origin());
        }
        ~scoped_render_redirect()
        {
            iRcRedirect.end_redirect();
        }
    private:
        i_rendering_context& iRcRedirect;
        i_rendering_context& iRcBase;
    };

    struct gain : vec4
    {
        using vec4::vec4;

        gain() : vec4{ 1.0, 1.0, 1.0, 1.0 } {}
        gain(scalar s) : vec4{ s, s, s, s } {}
        gain(vec4 const& v) : vec4{ v } {}
        // n.b. hides vec4's: a single value is every component's (as gain(scalar)), not { x, 0, 0, 0 }
        gain(std::initializer_list<scalar> aValues) :
            vec4{ aValues.size() == 1u ? vec4{ *aValues.begin(), *aValues.begin(), *aValues.begin(), *aValues.begin() } : vec4(aValues) } {}
    };

    struct blur_filter
    {
        rect region;
        dimension radius = 0.0;
        gain gain = {};
        blurring_algorithm algorithm = blurring_algorithm::Gaussian;
        scalar taps = 5.0;
        scalar sigma = 1.0;
        blending_mode accumulatorBlend = blending_mode::Filter;
        blending_mode finalBlend = blending_mode::FilterFinish;

        scalar outset() const
        {
            return std::max(radius, taps / 2.0);
        }

        static std::uint32_t taps_for(scalar aSigma)
        {
            auto t = static_cast<std::uint32_t>(std::ceil(6.0 * aSigma)) + 1u;
            return t | 1u;
        }

        static scalar glow_gain(dimension aRadius)
        {
            scalar const c = 0.5;
            return std::max<scalar>(1.0, c * aRadius);
        }

        static blur_filter smoothing(rect const& aRegion, dimension aExtent,
            blurring_algorithm aAlgorithm = blurring_algorithm::Gaussian,
            blending_mode aAccumulatorBlend = blending_mode::Filter,
            blending_mode aFinalBlend = blending_mode::FilterFinish)
        {
            scalar const sigma = aExtent / 3.0;
            return blur_filter{
                .region = aRegion,
                .radius = 1.0,
                .gain = {},
                .algorithm = aAlgorithm,
                .taps = static_cast<scalar>(taps_for(sigma)),
                .sigma = sigma,
                .accumulatorBlend = aAccumulatorBlend,
                .finalBlend = aFinalBlend };
        }

        static blur_filter glow(rect const& aRegion, dimension aExtent,
            scalar aIntensity = 1.0, std::uint32_t aPasses = 1u,
            blending_mode aAccumulatorBlend = blending_mode::Filter,
            blending_mode aFinalBlend = blending_mode::FilterFinish)
        {
            scalar const sigma = aExtent / 3.0 / std::sqrt(static_cast<scalar>(std::max(aPasses, 1u)));
            return blur_filter{
                .region = aRegion,
                .radius = static_cast<dimension>(std::max(aPasses, 1u)),
                .gain = glow_gain(aExtent) * aIntensity, // gain law keys off apparent extent, not per-pass sigma
                .algorithm = blurring_algorithm::Gaussian,
                .taps = static_cast<scalar>(taps_for(sigma)),
                .sigma = sigma,
                .accumulatorBlend = aAccumulatorBlend,
                .finalBlend = aFinalBlend };
        }
    };

    struct dilate_filter
    {
        rect region;
        dimension radius = 0.0;
        neogfx::gain gain = {};
        dilation_algorithm algorithm = dilation_algorithm::Octagon;
        scalar extent = 1.0;
        blending_mode accumulatorBlend = blending_mode::None;
        blending_mode finalBlend = blending_mode::FilterFinish;

        scalar pass_extent() const
        {
            switch (algorithm)
            {
            case dilation_algorithm::Octagon:
                return passes() > 2u ? extent / (1.0 + std::numbers::sqrt2) : extent;
            case dilation_algorithm::Disk:
                return extent;
            default:
                return 0.0;
            }
        }

        std::uint32_t passes() const
        {
            switch (algorithm)
            {
            case dilation_algorithm::Octagon:
                return static_cast<std::uint32_t>(std::max<dimension>(radius, 1.0));
            case dilation_algorithm::Disk:
                return 1u;
            default:
                return 0u;
            }
        }

        scalar outset() const
        {
            switch (algorithm)
            {
            case dilation_algorithm::Octagon:
                return passes() > 2u ?
                    pass_taps(0u) + 2.0 * pass_taps(2u) :
                    pass_taps(0u);
            case dilation_algorithm::Disk:
                return extent;
            default:
                return 0.0;
            }
        }

        vec2 pass_direction(std::uint32_t aPass) const
        {
            switch (algorithm)
            {
            case dilation_algorithm::Octagon:
                switch (aPass % 4u)
                {
                case 0u: return vec2{ 1.0, 0.0 };
                case 1u: return vec2{ 0.0, 1.0 };
                case 2u: return vec2{ 1.0, 1.0 };
                case 3u: default: return vec2{ 1.0, -1.0 };
                }
            case dilation_algorithm::Disk:
                return {};
            default:
                return {};
            }
        }

        std::uint32_t pass_taps(std::uint32_t aPass) const
        {
            switch (algorithm)
            {
            case dilation_algorithm::Octagon:
                {
                    auto const e = pass_extent();
                    return static_cast<std::uint32_t>(std::ceil(
                        (aPass % 4u) < 2u ? e : e / std::numbers::sqrt2));
                }
            case dilation_algorithm::Disk:
                return 0u;
            default:
                return 0u;
            }
        }

        static dilate_filter fast_outline(rect const& aRegion, dimension aExtent,
            neogfx::gain aGain = {},
            blending_mode aFinalBlend = blending_mode::FilterFinish)
        {
            return dilate_filter{
                .region = aRegion,
                .radius = (aExtent < 1.5 ? 2.0 : 4.0),
                .gain = aGain,
                .algorithm = dilation_algorithm::Octagon,
                .extent = aExtent,
                .accumulatorBlend = blending_mode::None,
                .finalBlend = aFinalBlend };
        }

        static dilate_filter smooth_outline(rect const& aRegion, dimension aExtent,
            neogfx::gain aGain = {},
            blending_mode aFinalBlend = blending_mode::FilterFinish)
        {
            return dilate_filter{
                .region = aRegion,
                .radius = 1.0,
                .gain = aGain,
                .algorithm = dilation_algorithm::Disk,
                .extent = aExtent,
                .accumulatorBlend = blending_mode::None,
                .finalBlend = aFinalBlend };
        }
    };

    template <typename Filter>
    class scoped_filter
    {
    public:
        // n.b. aSampling: the filter's buffers'; multisampled (the default) buffers are shaded per sample (so cost the sample count times
        // more), which a filter whose result is blurred anyway (e.g. a glow) doesn't need: texture_sampling::Normal
        scoped_filter(i_rendering_context& aRc, Filter const& aFilter, bool aSubtractRadius = true, texture_sampling aSampling = texture_sampling::Multisample);
        ~scoped_filter();
    public:
        i_graphics_context& front_buffer() const;
        i_graphics_context& back_buffer() const;
        void execute();
    private:
        i_rendering_context& iRc;
        Filter iFilter;
        scalar iOutset;
        rect iBufferRect;
        ping_pong_buffers iBuffers;
        std::optional<scoped_render_target> iRenderTarget;
        bool iSubtractRadius;
        bool iExecuted = false;
    };

    template <typename ValueType = double, std::uint32_t W = 5u>
    inline std::array<ValueType, W> static_gaussian_filter(ValueType aSigma = 1.0)
    {
        static_assert(W % 2u == 1u);

        constexpr std::int32_t mean = static_cast<std::int32_t>(W / 2);
        std::array<ValueType, W> kernel = {};

        if (aSigma != 0)
        {
            ValueType sum = 0.0;
            for (std::int32_t x = -mean; x <= mean; ++x)
            {
                kernel[x + mean] = static_cast<ValueType>(
                    std::exp(-(x * x) / (2.0 * aSigma * aSigma)));
                sum += kernel[x + mean];
            }
            for (std::uint32_t x = 0; x < W; ++x)
                kernel[x] /= sum;
        }
        else
            kernel[mean] = static_cast<ValueType>(1.0);

        return kernel;
    }

    template <typename ValueType = double>
    inline std::vector<ValueType> dynamic_gaussian_filter(std::uint32_t aKernelSize = 5u, ValueType aSigma = 1.0)
    {
        aKernelSize |= 1;

        const std::int32_t mean = static_cast<std::int32_t>(aKernelSize / 2);
        std::vector<ValueType> kernel(aKernelSize);
        if (aSigma != 0)
        {
            ValueType sum = 0.0;
            for (std::int32_t x = -mean; x <= mean; ++x)
            {
                kernel[x + mean] = static_cast<ValueType>(
                    std::exp(-(x * x) / (2.0 * aSigma * aSigma)));
                sum += kernel[x + mean];
            }
            for (std::uint32_t x = 0; x < aKernelSize; ++x)
                kernel[x] /= sum;
        }
        else
            kernel[mean] = static_cast<ValueType>(1.0);

        return kernel;
    }

    template <typename ValueType = double, std::uint32_t W = 5u>
    inline std::array<std::array<ValueType, W>, W> static_gaussian_filter_2d(ValueType aSigma = 1.0)
    {
        static_assert(W % 2u == 1u);

        auto const kernel1d = static_gaussian_filter<ValueType, W>(aSigma);

        std::array<std::array<ValueType, W>, W> kernel = {};
        for (std::uint32_t y = 0u; y < W; ++y)
            for (std::uint32_t x = 0u; x < W; ++x)
                kernel[y][x] = kernel1d[y] * kernel1d[x];

        return kernel;
    }

    template <typename ValueType = double>
    inline boost::multi_array<ValueType, 2> dynamic_gaussian_filter_2d(std::uint32_t aKernelSize = 5u, ValueType aSigma = 1.0)
    {
        aKernelSize |= 1u;

        auto const kernel1d = dynamic_gaussian_filter<ValueType>(aKernelSize, aSigma);

        boost::multi_array<ValueType, 2> kernel{ boost::extents[aKernelSize][aKernelSize] };
        for (std::uint32_t y = 0u; y < aKernelSize; ++y)
            for (std::uint32_t x = 0u; x < aKernelSize; ++x)
                kernel[y][x] = kernel1d[y] * kernel1d[x];

        return kernel;
    }

    class scoped_tab_stops
    {
    public:
        scoped_tab_stops(i_graphics_context& aGc, std::optional<tab_stops> const& aTabStops) :
            iGc{ aGc }
        {
            if (iGc.has_tab_stops())
                iPrevious.emplace(iGc.tab_stops());
            if (aTabStops.has_value())
                iGc.set_tab_stops(aTabStops.value());
            else
                iGc.clear_tab_stops();
        }
        ~scoped_tab_stops()
        {
            if (iPrevious.has_value())
                iGc.set_tab_stops(iPrevious.value());
            else
                iGc.clear_tab_stops();
        }
    private:
        i_graphics_context& iGc;
        std::optional<tab_stops> iPrevious;
    };
}