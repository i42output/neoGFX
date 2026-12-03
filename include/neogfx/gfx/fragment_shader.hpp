// fragment_shader.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2019, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neogfx/gfx/primitives.hpp>
#include <neogfx/gfx/i_rendering_context.hpp>
#include <neogfx/gfx/i_gradient_manager.hpp>
#include <neogfx/gfx/i_texture.hpp>
#include <neogfx/gfx/shader_array.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/gfx/i_shader_program.hpp>
#include <neogfx/gfx/shader.hpp>
#include <neogfx/gfx/i_fragment_shader.hpp>
#include "standard.frag.hpp"

namespace neogfx
{
    template <typename Base = i_fragment_shader>
    class fragment_shader : public shader<Base>
    {
        typedef shader<Base> base_type;
    public:
        fragment_shader(std::string const& aName) :
            base_type{ shader_type::Fragment, aName }
        {
        }
    };

    template <typename Base = i_fragment_shader>
    class standard_fragment_shader : public fragment_shader<Base>
    {
        typedef fragment_shader<Base> base_type;
    public:
        using base_type::add_in_variable;
        using base_type::add_out_variable;
    public:
        standard_fragment_shader(std::string const& aName = "standard_fragment_shader") :
            fragment_shader<Base>{ aName }
        {
            this->template add_in_variable<vec3f>("Coord"_s, 0u);
            auto& fragColor = this->template add_in_variable<vec4f>("Color"_s, 1u);
            this->template add_in_variable<vec2f>("TexCoord"_s, 2u);
            auto& fragFunction0 = this->template add_in_variable<vec4f>("Function0"_s, 3u, true);
            auto& fragFunction1 = this->template add_in_variable<vec4f>("Function1"_s, 4u, true);
            auto& fragFunction2 = this->template add_in_variable<vec4f>("Function2"_s, 5u, true);
            auto& fragFunction3 = this->template add_in_variable<vec4f>("Function3"_s, 6u, true);
            auto& fragFunction4 = this->template add_in_variable<vec4f>("Function4"_s, 7u, true);
            auto& fragFunction5 = this->template add_in_variable<vec4f>("Function5"_s, 8u, true);
            auto& fragFunction6 = this->template add_in_variable<vec4f>("Function6"_s, 9u, true);
            this->template add_out_variable<vec4f>("FragColor"_s, 0u).link(fragColor);
            this->template add_out_variable<vec4f>("FragFunction0"_s, 1u).link(fragFunction0);
            this->template add_out_variable<vec4f>("FragFunction1"_s, 2u).link(fragFunction1);
            this->template add_out_variable<vec4f>("FragFunction2"_s, 3u).link(fragFunction2);
            this->template add_out_variable<vec4f>("FragFunction3"_s, 4u).link(fragFunction3);
            this->template add_out_variable<vec4f>("FragFunction4"_s, 5u).link(fragFunction4);
            this->template add_out_variable<vec4f>("FragFunction5"_s, 6u).link(fragFunction5);
            this->template add_out_variable<vec4f>("FragFunction6"_s, 7u).link(fragFunction6);
        }
    public:
        bool supports(vertex_buffer_type aBufferType) const override
        {
            return (aBufferType & (
                vertex_buffer_type::Vertices | 
                vertex_buffer_type::UV |
                vertex_buffer_type::Color |
                vertex_buffer_type::Function0 | 
                vertex_buffer_type::Function1 | 
                vertex_buffer_type::Function2 | 
                vertex_buffer_type::Function3 | 
                vertex_buffer_type::Function4 |
                vertex_buffer_type::Function5 |
                vertex_buffer_type::Function6 )) != vertex_buffer_type::Invalid;
        }
        void generate_code(i_shader_program const& aProgram, shader_language aLanguage, i_string& aOutput) const override
        {
            fragment_shader<Base>::generate_code(aProgram, aLanguage, aOutput);
            if (aProgram.is_first_in_stage(*this))
            {
                if (aLanguage == shader_language::Glsl)
                    aOutput += string{ glsl::StandardFragmentShader };
                else
                    throw unsupported_shader_language();
            }
        }
    };

    class standard_gradient_shader : public standard_fragment_shader<i_gradient_shader>
    {
    public:
        standard_gradient_shader(std::string const& aName = "standard_gradient_shader");
    public:
        void generate_code(i_shader_program const& aProgram, shader_language aLanguage, i_string& aOutput) const override;
    public:
        void clear_gradient() final;
        void set_gradient(i_rendering_context& aContext, gradient const& aGradient) final;
        void set_gradient(i_rendering_context& aContext, game::gradient const& aGradient) final;
        void clear_filter_gradient() final;
        void set_filter_gradient(i_rendering_context& aContext, gradient const& aGradient) final;
    private:
        cache_uniform(uGradientGuiCoordinates)
        cache_uniform(uGradientDirection)
        cache_uniform(uGradientAngle)
        cache_uniform(uGradientStartFrom)
        cache_uniform(uGradientSize)
        cache_uniform(uGradientShape)
        cache_uniform(uGradientExponents)
        cache_uniform(uGradientCenter)
        cache_uniform(uGradientTile)
        cache_uniform(uGradientTileParams)
        cache_uniform(uGradientColorCount)
        cache_uniform(uGradientColorRow)
        cache_uniform(uGradientColors)
        cache_uniform(uGradientFilterSize)
        cache_uniform(uGradientFilter)
        cache_uniform(uGradientEnabled)
        cache_uniform(uFilterGradientGuiCoordinates)
        cache_uniform(uFilterGradientDirection)
        cache_uniform(uFilterGradientAngle)
        cache_uniform(uFilterGradientStartFrom)
        cache_uniform(uFilterGradientSize)
        cache_uniform(uFilterGradientShape)
        cache_uniform(uFilterGradientExponents)
        cache_uniform(uFilterGradientCenter)
        cache_uniform(uFilterGradientTile)
        cache_uniform(uFilterGradientTileParams)
        cache_uniform(uFilterGradientColorCount)
        cache_uniform(uFilterGradientColorRow)
        cache_uniform(uFilterGradientBoundingBox)
        cache_uniform(uFilterGradientEnabled)
    };

    class standard_texture_shader : public standard_fragment_shader<i_texture_shader>
    {
    public:
        standard_texture_shader(std::string const& aName = "standard_texture_shader");
    public:
        bool supports(vertex_buffer_type aBufferType) const override;
    public:
        void generate_code(i_shader_program const& aProgram, shader_language aLanguage, i_string& aOutput) const override;
    public:
        void clear_texture() final;
        void set_texture(i_texture const& aTexture) final;
        void set_effect(shader_effect aEffect) final;
        void set_effect_gain(vec4 const& aGain) final;
        void set_pass_through(bool aPassThrough) final;
        void set_wrap(vec4 const& aTransform, texture_wrap aWrapS, texture_wrap aWrapT, vec4 const& aCoordinateTransform) final;
    private:
        cache_uniform(uTextureEnabled)
        cache_uniform(uTextureDataFormat)
        cache_uniform(uTextureMultisample)
        cache_uniform(uTextureExtents)
        cache_uniform(uTextureEffect)
        cache_uniform(uTexturePassThrough)
        cache_uniform(uTextureWrap)
        cache_uniform(uTextureWrapTransform)
        cache_uniform(uTextureCoordinateTransform)
        cache_uniform(uEffectGain)
        texture iDummyTexture;
        texture iDummyTextureMS;
    };

    class standard_pbr_shader : public standard_fragment_shader<i_pbr_shader>
    {
    public:
        standard_pbr_shader(std::string const& aName = "standard_pbr_shader");
    public:
        void generate_code(i_shader_program const& aProgram, shader_language aLanguage, i_string& aOutput) const override;
    public:
        std::optional<vec3> const& pbr_light() const final;
        vec3 const& pbr_camera() const final;
        void set_pbr_light(std::optional<vec3> const& aDirection, vec3 const& aCameraPosition) final;
        vec3 const& pbr_light_radiance() const final;
        void set_pbr_light_radiance(vec3 const& aRadiance) final;
        void set_pbr_light_buffer(std::uint32_t aBase, std::uint32_t aCount) final;
        std::optional<std::pair<vec3, scalar>> const& pbr_shadows() const final;
        void set_pbr_shadows(std::optional<std::pair<vec3, scalar>> const& aSceneBounds) final;
        void set_pbr_shadow_buffer(std::uint32_t aMatrixBase, std::int32_t aDirectionalView, scalar aDirectionalTexelSize) final;
        void clear_pbr() final;
        void set_pbr(pbr_shader_material const& aMaterial) final;
        void set_environment(size_u32 const& aExtents, float const* aRgbaPixels, scalar aIntensity = 1.0) final;
        void clear_environment() final;
        i_texture const& environment() const final;
        scalar environment_intensity() const final;
        std::optional<pbr_background> const& background() const final;
        void set_background(std::optional<pbr_background> const& aBackground) final;
        void set_background_texture(size_u32 const& aExtents, float const* aRgbaPixels) final;
        void clear_background_texture() final;
        i_texture const* background_texture() const final;
    private:
        std::optional<vec3> iLight;
        vec3 iLightRadiance = vec3{ 2.8, 2.8, 2.8 };
        vec3 iCamera;
        std::optional<std::pair<vec3, scalar>> iShadows;
        mutable std::optional<texture> iEnvironment;
        scalar iEnvironmentIntensity = 1.0;
        std::optional<pbr_background> iBackground;
        std::optional<texture> iBackgroundTexture;
    private:
        cache_uniform(uPbrEnabled)
        cache_uniform(uPbrLightDirection)
        cache_uniform(uPbrLightRadiance)
        cache_uniform(uPbrViewPosition)
        cache_uniform(uPbrLightBase)
        cache_uniform(uPbrLightCount)
        cache_uniform(uPbrShadowMatrixBase)
        cache_uniform(uPbrDirectionalShadow)
        cache_uniform(uPbrDirectionalShadowTexel)
        cache_uniform(uPbrFactors)
        cache_uniform(uPbrEmissive)
        cache_uniform(uPbrAlphaCutoff)
        cache_uniform(uPbrDoubleSided)
        cache_uniform(uPbrBaseColorTextured)
        cache_uniform(uPbrBaseTextureTransform)
        cache_uniform(uPbrBaseCoordinateTransform)
        cache_uniform(uPbrTextureWrap)
        cache_uniform(uPbrEnvironmentIntensity)
        cache_uniform(uPbrTextureSources)
        cache_uniform(uPbrTextureTransform0)
        cache_uniform(uPbrTextureTransform1)
        cache_uniform(uPbrTextureTransform2)
        cache_uniform(uPbrTextureTransform3)
        cache_uniform(uPbrCoordinateTransform0)
        cache_uniform(uPbrCoordinateTransform1)
        cache_uniform(uPbrCoordinateTransform2)
        cache_uniform(uPbrCoordinateTransform3)
    };

    class standard_filter_shader : public standard_fragment_shader<i_filter_shader>
    {
    public:
        standard_filter_shader(std::string const& aName = "standard_filter_shader");
    public:
        bool supports(vertex_buffer_type aBufferType) const override;
    public:
        void generate_code(i_shader_program const& aProgram, shader_language aLanguage, i_string& aOutput) const override;
    public:
        void clear_filter() final;
        void set_filter(shader_filter aFilter, std::int32_t aPass = 0, scalar aArgument1 = 0.0, scalar aArgument2 = 0.0, scalar aArgument3 = 0.0, scalar aArgument4 = 0.0) final;
    private:
        cache_uniform(uFilterEnabled)
        cache_uniform(uFilterType)
        cache_uniform(uFilterArguments)
        cache_uniform(uFilterKernelSize)
        cache_uniform(uFilterKernel)
        cache_uniform(uFilterPass)
        using kernels = std::map<std::pair<shader_filter, vec4>, std::optional<shader_array<float>>>;
        kernels iFilterKernels;
        i_texture* iActiveKernel = nullptr;
    };

    class standard_glyph_shader : public standard_fragment_shader<i_glyph_shader>
    {
    public:
        standard_glyph_shader(std::string const& aName = "standard_glyph_shader");
    public:
        void generate_code(i_shader_program const& aProgram, shader_language aLanguage, i_string& aOutput) const override;
    public:
        void clear_glyph() final;
        void set_first_glyph(i_rendering_context const& aContext, glyph_text const& aText, glyph_char const& aGlyphChar) final;
    private:
        cache_uniform(uGlyphRenderOutput)
        cache_uniform(uGlyphSubpixel)
        cache_uniform(uGlyphSubpixelFormat)
        cache_uniform(uGlyphEnabled)
    };

    class standard_stipple_shader : public standard_fragment_shader<i_stipple_shader>
    {
    public:
        standard_stipple_shader(std::string const& aName = "standard_stipple_shader");
    public:
        void generate_code(i_shader_program const& aProgram, shader_language aLanguage, i_string& aOutput) const override;
    public:
        bool stipple_active() const final;
        void clear_stipple() final;
        void set_stipple(stipple const& aStipple) final;
        void start(i_rendering_context const& aContext, const vec3& aFrom) final;
        void next(i_rendering_context const& aContext, const vec3& aFrom, scalar aPositionOffset) final;
    private:
        scalar iPosition;
    private:
        cache_uniform(uStipplePattern)
        cache_uniform(uStipplePatternSize)
        cache_uniform(uStipplePatternLength)
        cache_uniform(uStipplePosition)
        cache_uniform(uStippleVertex)
        cache_uniform(uStippleEnabled)
    };

    class standard_shape_shader : public standard_fragment_shader<i_shape_shader>
    {
    public:
        standard_shape_shader(i_shader_program& aShaderProgram, std::string const& aName = "standard_shape_shader");
    public:
        void generate_code(i_shader_program const& aProgram, shader_language aLanguage, i_string& aOutput) const override;
    public:
        bool shape_active() const final;
        void clear_shape() final;
        void set_shape(shader_shape aShape) final;
        i_ssbo& shape_vertices() final;
    private:
        ref_ptr<i_ssbo> iShapeVertices;
        cache_shared_uniform(uShapeEnabled)
        cache_shared_uniform(uShape)
    };
}