// i_fragment_shader.hpp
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

#include <neogfx/gfx/color.hpp>
#include <neogfx/hid/i_display.hpp>
#include <neogfx/game/gradient.hpp>
#include <neogfx/gfx/primitives.hpp>
#include <neogfx/gfx/i_texture.hpp>
#include <neogfx/gfx/text/glyph_text.hpp>
#include <neogfx/gfx/i_shader.hpp>

namespace neogfx
{
    struct no_stipple_vertex : std::logic_error { no_stipple_vertex() : std::logic_error{ "neogfx::no_stipple_vertex" } {} };

    class i_rendering_context;
    class i_ssbo;

    class i_fragment_shader : public i_shader
    {
    public:
        typedef i_fragment_shader abstract_type;
    };

    class i_gradient_shader : public i_fragment_shader
    {
    public:
        typedef i_gradient_shader abstract_type;
    public:
        virtual void clear_gradient() = 0;
        virtual void set_gradient(i_rendering_context& aContext, gradient const& aGradient) = 0;
        virtual void set_gradient(i_rendering_context& aContext, game::gradient const& aGradient) = 0;
        // a gradient composited over whatever is being drawn, contributing its alpha only; it is
        // independent of the gradient above and stays in effect until cleared
        virtual void clear_filter_gradient() = 0;
        virtual void set_filter_gradient(i_rendering_context& aContext, gradient const& aGradient) = 0;
    };

    class i_texture_shader : public i_fragment_shader
    {
    public:
        typedef i_texture_shader abstract_type;
    public:
        virtual void clear_texture() = 0;
        virtual void set_texture(i_texture const& aTexture) = 0;
        virtual void set_effect(shader_effect aEffect) = 0;
        virtual void set_effect_gain(vec4 const& aGain) = 0;
        virtual void set_pass_through(bool aPassThrough) = 0;
        // texture coordinates transformed (aCoordinateTransform: scale xy, offset zw; e.g. a glTF texture transform), wrapped
        // (in 0 to 1) and then transformed (aTransform) to the texture's (e.g. by its uv_calculator); until the next
        // set_texture() or clear_texture()
        virtual void set_wrap(vec4 const& aTransform, texture_wrap aWrapS, texture_wrap aWrapT, vec4 const& aCoordinateTransform) = 0;
    };

    class i_filter_shader : public i_fragment_shader
    {
    public:
        typedef i_filter_shader abstract_type;
    public:
        virtual void clear_filter() = 0;
        virtual void set_filter(shader_filter aFilter, std::int32_t aPass = 0, scalar aArgument1 = 0.0, scalar aArgument2 = 0.0, scalar aArgument3 = 0.0, scalar aArgument4 = 0.0) = 0;
    };

    class i_glyph_shader : public i_fragment_shader
    {
    public:
        typedef i_glyph_shader abstract_type;
    public:
        virtual void clear_glyph() = 0;
        virtual void set_first_glyph(i_rendering_context const& aContext, glyph_text const& aText, glyph_char const& aGlyphChar) = 0;
    };

    class i_stipple_shader : public i_fragment_shader
    {
    public:
        typedef i_stipple_shader abstract_type;
    public:
        virtual bool stipple_active() const = 0;
        virtual void clear_stipple() = 0;
        virtual void set_stipple(stipple const& aStipple) = 0;
        virtual void start(i_rendering_context const& aContext, vec3 const& aFrom) = 0;
        virtual void next(i_rendering_context const& aContext, vec3 const& aFrom, scalar aPositionOffset) = 0;
    };

    class i_shape_shader : public i_fragment_shader
    {
    public:
        typedef i_shape_shader abstract_type;
    public:
        virtual bool shape_active() const = 0;
        virtual void clear_shape() = 0;
        virtual void set_shape(shader_shape aShape) = 0;
        virtual i_ssbo& shape_vertices() = 0;
    };

    // the uniforms of a model transformed mesh (see game::model_transformation) drawn with physically based shading
    // (glTF metallic-roughness); colour factors are linear
    struct pbr_shader_material
    {
        // texture sources
        static constexpr std::int32_t NoTexture = -1;           // 0 to 3: reserved_texture_unit::Pbr0 to Pbr3
        static constexpr std::int32_t BaseColorTexture = 4;     // the texture bound to reserved_texture_unit::Tex

        vec3 viewPosition;      // the camera's position in the same space as the transformed vertices
        scalar metallic = 1.0;
        scalar roughness = 1.0;
        scalar normalScale = 1.0;
        scalar occlusionStrength = 1.0;
        vec3 emissive;
        std::optional<scalar> alphaCutoff;
        bool doubleSided = false;
        // whether the base colour texture (reserved_texture_unit::Tex) is sampled (as sRGB) for the base colour, along with
        // the vertex colour (the sRGB base colour factor)
        bool baseColorTextured = false;
        // the vertices' texture coordinates (glTF's) are transformed by each texture's coordinate transform (scale xy, offset
        // zw; e.g. a glTF texture transform), wrapped and then transformed (scale xy, offset zw) to each texture's
        texture_wrap wrapS = texture_wrap::Repeat;
        texture_wrap wrapT = texture_wrap::Repeat;
        vec4 baseColorCoordinateTransform = vec4{ 1.0, 1.0, 0.0, 0.0 };
        vec4 baseColorTransform = vec4{ 1.0, 1.0, 0.0, 0.0 };
        // the textures (metallic-roughness, normal, occlusion and emissive) ...
        vec4i32 textureSources = vec4i32{ NoTexture, NoTexture, NoTexture, NoTexture };
        // ... and their coordinates' transforms
        std::array<vec4, 4> textureCoordinateTransforms = { vec4{ 1.0, 1.0, 0.0, 0.0 }, vec4{ 1.0, 1.0, 0.0, 0.0 }, vec4{ 1.0, 1.0, 0.0, 0.0 }, vec4{ 1.0, 1.0, 0.0, 0.0 } };
        std::array<vec4, 4> textureTransforms = { vec4{ 1.0, 1.0, 0.0, 0.0 }, vec4{ 1.0, 1.0, 0.0, 0.0 }, vec4{ 1.0, 1.0, 0.0, 0.0 }, vec4{ 1.0, 1.0, 0.0, 0.0 } };
    };

    // the environment drawn as a scene's background (behind its meshes): sampled from the prefiltered environment texture
    // (low resolution, 256 x 128) or from the background texture (see i_pbr_shader::set_background_texture; if there is none, the
    // prefiltered environment texture is used)
    enum class pbr_background_source : std::uint32_t
    {
        Prefiltered,
        Texture
    };

    struct pbr_background
    {
        pbr_background_source source = pbr_background_source::Prefiltered;
        // 0 (sharp) to 1 (as blurred as the reflections of the roughest material)
        scalar blur = 0.0;
        // the camera: clip space (NDC) to world space (inverse view projection)
        mat44 clipToWorld = mat44::identity();
    };

    // physically based shading (glTF metallic-roughness BRDF) of model transformed meshes lit by a directional light and image
    // based lighting (an environment: prefiltered specular, irradiance and the split sum BRDF); linear throughout (sRGB
    // colours and textures are decoded; the result is tone mapped and sRGB encoded). Enabled by the first set_pbr(), so
    // programs that never use it don't compile it.
    // shadows (shadow mapping): the scene's bounds (world space centre and radius: whatever in it may cast a shadow) and the
    // directional light's cascades, nearest the camera first: each a world space sphere which its shadow map covers (e.g. a
    // slice of the camera's view; a single cascade can be the scene's bounds)
    struct pbr_shadow_cascade
    {
        vec3 centre;
        scalar radius;
    };
    constexpr std::uint32_t PbrShadowCascades = 4u;
    struct pbr_shadow_bounds
    {
        vec3 sceneCentre;
        scalar sceneRadius;
        std::array<pbr_shadow_cascade, PbrShadowCascades> cascades;
        std::uint32_t cascadeCount;
    };

    class i_pbr_shader : public i_fragment_shader
    {
    public:
        typedef i_pbr_shader abstract_type;
    public:
        // the light (world space direction towards it) and camera position (world space); std::nullopt for no physically based shading
        virtual std::optional<vec3> const& pbr_light() const = 0;
        virtual vec3 const& pbr_camera() const = 0;
        virtual void set_pbr_light(std::optional<vec3> const& aDirection, vec3 const& aCameraPosition) = 0;
        // the directional light's radiance (linear RGB, colour times intensity; 2.8 by default)
        virtual vec3 const& pbr_light_radiance() const = 0;
        virtual void set_pbr_light_radiance(vec3 const& aRadiance) = 0;
        // the point lights (see i_standard_vertex_shader::scene_point_lights) as the renderer put them in
        // i_standard_shader_program::scene_lights(): the first element (two per light) and count
        virtual void set_pbr_light_buffer(std::uint32_t aBase, std::uint32_t aCount) = 0;
        // shadows (shadow mapping) cast from the directional light and the point lights that cast them (see pbr_shadow_bounds)
        // or std::nullopt for no shadows
        virtual std::optional<pbr_shadow_bounds> const& pbr_shadows() const = 0;
        virtual void set_pbr_shadows(std::optional<pbr_shadow_bounds> const& aShadows) = 0;
        // the renderer's shadow maps: the first view matrix in i_standard_shader_program::shadow_matrices(), how many of the
        // directional light's cascades (views 0 to 3) there are (0 for none) and the size of each's shadow map texels; the
        // atlas is bound to reserved_texture_unit::PbrShadow
        virtual void set_pbr_shadow_buffer(std::uint32_t aMatrixBase, std::uint32_t aDirectionalViews, vec4 const& aDirectionalTexelSizes) = 0;
        // per mesh
        virtual void clear_pbr() = 0;
        virtual void set_pbr(pbr_shader_material const& aMaterial) = 0;
        // image based lighting: an equirectangular panorama of linear RGB(A) floats (row 0 at the top, +y up; u = atan2(z, x) / 2pi + 0.5,
        // as is usual for HDR environment maps), scaled by an intensity; the default (or clear_environment()) is a plain sky above a
        // ground. N.B. prefiltering happens here (on the CPU, about a second for a large panorama).
        virtual void set_environment(size_u32 const& aExtents, float const* aRgbaPixels, scalar aIntensity = 1.0) = 0;
        virtual void clear_environment() = 0;
        // the prefiltered environment texture (to be bound to reserved_texture_unit::PbrEnvironment, linearly filtered and
        // repeating horizontally)
        virtual i_texture const& environment() const = 0;
        virtual scalar environment_intensity() const = 0;
        // the background: drawn (by the renderer, then reset to std::nullopt) before the meshes; set each frame by the scene's
        // owner (e.g. game::scene_graph_canvas)
        virtual std::optional<pbr_background> const& background() const = 0;
        virtual void set_background(std::optional<pbr_background> const& aBackground) = 0;
        // the background's own texture (optional: it costs memory; without it backgrounds use the prefiltered environment):
        // an equirectangular panorama as for set_environment (scaled by the environment's intensity), at up to 4096 x 2048
        // (larger is halved), plus versions of it halved repeatedly (for blur). The texture is a texture_sampling::Data
        // (rectangle) RGBA texture of RGBE (shared exponent) texels: the panorama at the top, the halved versions side by side
        // below it.
        virtual void set_background_texture(size_u32 const& aExtents, float const* aRgbaPixels) = 0;
        virtual void clear_background_texture() = 0;
        virtual i_texture const* background_texture() const = 0;
    };
}