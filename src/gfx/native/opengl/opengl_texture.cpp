// opengl_texture.cpp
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

#include <neogfx/neogfx.hpp>

#include <algorithm>

#include <neogfx/gfx/i_texture_manager.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include "opengl_error.hpp"
#include "../native_vertex.hpp"
#include "../native_rendering_context.hpp"
#include "../i_graphics_backend.hpp"
#include "opengl_texture.hpp"

namespace neogfx
{
    namespace
    {
        inline std::tuple<GLenum, GLenum, GLenum> to_gl_enums(texture_data_format aDataFormat, texture_data_type aDataType)
        {
            switch (aDataFormat)
            {
            case texture_data_format::RGBA:
            case texture_data_format::BGRA:
            case texture_data_format::SubPixel:
                switch (aDataType)
                {
                case texture_data_type::UnsignedByte:
                    return std::make_tuple(GL_RGBA8, aDataFormat != texture_data_format::BGRA ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE);
                case texture_data_type::Float:
                    return std::make_tuple(GL_RGBA32F, aDataFormat != texture_data_format::BGRA ? GL_RGBA : GL_BGRA, GL_FLOAT);
                default:
                    throw std::logic_error("neogfx::to_gl_enums: bad data type");
                }
            case texture_data_format::Red:
                switch (aDataType)
                {
                case texture_data_type::UnsignedByte:
                    return std::make_tuple(GL_R8, GL_RED, GL_UNSIGNED_BYTE);
                case texture_data_type::Float:
                    return std::make_tuple(GL_R32F, GL_RED, GL_FLOAT);
                default:
                    throw std::logic_error("neogfx::to_gl_enums: bad data type");
                }
            default:
                throw std::logic_error("neogfx::to_gl_enums: bad data format");
            }
        }

        inline GLenum to_gl_enum(texture_sampling aSampling)
        {
            switch (aSampling)
            {
            case texture_sampling::Multisample:
            case texture_sampling::Multisample4x:
            case texture_sampling::Multisample8x:
            case texture_sampling::Multisample16x:
            case texture_sampling::Multisample32x:
                return GL_TEXTURE_2D_MULTISAMPLE;
            case texture_sampling::Data:
                return GL_TEXTURE_RECTANGLE;
            default:
                return GL_TEXTURE_2D;
            }
        }

        inline GLenum to_gl_binding_enum(texture_sampling aSampling)
        {
            switch (aSampling)
            {
            case texture_sampling::Multisample:
            case texture_sampling::Multisample4x:
            case texture_sampling::Multisample8x:
            case texture_sampling::Multisample16x:
            case texture_sampling::Multisample32x:
                return GL_TEXTURE_BINDING_2D_MULTISAMPLE;
            case texture_sampling::Data:
                return GL_TEXTURE_BINDING_RECTANGLE;
            default:
                return GL_TEXTURE_BINDING_2D;
            }
        }
    }

    namespace
    {
        constexpr std::int32_t MaxBleedGuardWidth_i32 = static_cast<std::int32_t>(MaxBleedGuardWidth);

        inline std::int32_t align_up(std::int32_t aValue, std::int32_t aAlignment)
        {
            return (aValue + aAlignment - 1) / aAlignment * aAlignment;
        }

        inline std::int32_t next_power_of_two(std::int32_t aValue, std::int32_t aMinimum)
        {
            auto result = aMinimum;
            while (result < aValue)
                result *= 2;
            return result;
        }

        // a mipmapped texture's padding (its storage around the image: the bleed guard and up to the power of two) filled with
        // the image's edge texels (as clamp to edge sampling would give): left transparent, the mipmaps (built over the whole
        // storage) would average the image's texels with it, so that the image would be partly transparent when drawn small
        // (e.g. at a distance)
        template <typename Texel>
        void pad_with_edges(std::vector<Texel>& aData, size_u32 const& aStorage, std::uint32_t aInset, size_u32 const& aExtents)
        {
            if (aExtents.cx == 0u || aExtents.cy == 0u)
                return;
            auto const x0 = aInset;
            auto const y0 = aInset;
            auto const x1 = aInset + aExtents.cx - 1u;
            auto const y1 = aInset + aExtents.cy - 1u;
            for (std::uint32_t y = 0u; y < aStorage.cy; ++y)
            {
                auto const sy = std::clamp(y, y0, y1);
                for (std::uint32_t x = 0u; x < aStorage.cx; ++x)
                    if (x < x0 || x > x1 || y < y0 || y > y1)
                        aData[static_cast<std::size_t>(y) * aStorage.cx + x] = aData[static_cast<std::size_t>(sy) * aStorage.cx + std::clamp(x, x0, x1)];
            }
        }
    }

    template <typename T>
    opengl_texture<T>::opengl_texture(i_texture_manager& aManager, texture_id aId, const neogfx::size& aExtents, dimension aDpiScaleFactor, texture_sampling aSampling, texture_data_format aDataFormat, neogfx::color_space aColorSpace, const optional_color& aColor) :
        iManager{ aManager },
        iId{ aId },
        iUri{ "neogfx::opengl_texture::internal" },
        iPart{ aExtents },
        iDpiScaleFactor{ aDpiScaleFactor },
        iColorSpace{ aColorSpace },
        iSampling{ aSampling },
        iDataFormat{ aDataFormat },
        iSize{ aExtents },
        iStorageSize{ aSampling == texture_sampling::Data ?
            iSize :
            aSampling == texture_sampling::NormalMipmap ?
                size_i32{
                    next_power_of_two(static_cast<std::int32_t>(iSize.cx) + MaxBleedGuardWidth_i32 * 2, 16),
                    next_power_of_two(static_cast<std::int32_t>(iSize.cy) + MaxBleedGuardWidth_i32 * 2, 16) }.as<u32>() :
                size_i32{
                    align_up(static_cast<std::int32_t>(iSize.cx) + MaxBleedGuardWidth_i32 * 2, 16),
                    align_up(static_cast<std::int32_t>(iSize.cy) + MaxBleedGuardWidth_i32 * 2, 16) }.as<u32>() },
        iHandle{ 0 },
        iLogicalCoordinateSystem{ neogfx::logical_coordinate_system::AutomaticGame },
        iFrameBuffer{ 0 },
        iDepthStencilBuffer{ 0 }
    {
        bool bound = false;
        try
        {
            auto const target = to_gl_enum(sampling());
            bool const multisample = (target == GL_TEXTURE_2D_MULTISAMPLE);

            glCheck(glGenTextures(1, &iHandle));
            bind();
            bound = true;

            if (!multisample)
            {
                // n.b. clamped to a transparent border, but mipmapped textures to their edges (a smaller mip's texels at the
                // image's edges would otherwise be averaged with the border, so that the image would be partly transparent when
                // drawn small; cf. pad_with_edges)
                auto const wrap = (sampling() == texture_sampling::NormalMipmap ? GL_CLAMP_TO_EDGE : GL_CLAMP_TO_BORDER);
                glCheck(glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap));
                glCheck(glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap));

                switch (sampling())
                {
                case texture_sampling::Normal:
                    glCheck(glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
                    glCheck(glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR));
                    break;
                case texture_sampling::NormalMipmap:
                    glCheck(glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
                    glCheck(glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR));
                    break;
                case texture_sampling::Nearest:
                case texture_sampling::Scaled:
                case texture_sampling::Data:
                    glCheck(glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
                    glCheck(glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
                    break;
                case texture_sampling::Multisample:
                    break;
                default:
                    throw std::logic_error("neogfx::opengl_texture: unhandled texture_sampling");
                }
            }

            auto const [internalformat, format, type] = to_gl_enums(iDataFormat, kDataType);

            if (!multisample)
            {
                glCheck(glTexImage2D(target, 0, internalformat,
                    static_cast<GLsizei>(iStorageSize.cx), static_cast<GLsizei>(iStorageSize.cy),
                    0, format, type, nullptr));
            }
            else
            {
                glCheck(glTexImage2DMultisample(target, samples(), internalformat,
                    static_cast<GLsizei>(iStorageSize.cx), static_cast<GLsizei>(iStorageSize.cy), true));
            }

            unbind();
            bound = false;

            if (aColor)
            {
                if (multisample)
                    throw std::logic_error("neogfx::opengl_texture: clear colour unsupported for multisample sampling");

                switch (format)
                {
                case GL_RED:
                case GL_RG:
                case GL_RGB:
                case GL_BGR:
                case GL_RGBA:
                case GL_BGRA:
                    break;
                default:
                    throw std::logic_error("neogfx::opengl_texture: clear colour unsupported for this data format");
                }
                std::uint8_t const clearColour[4] = { aColor->red(), aColor->green(), aColor->blue(), aColor->alpha() };
                glCheck(glClearTexImage(iHandle, 0, GL_RGBA, GL_UNSIGNED_BYTE, clearColour));
            }

            if (sampling() == texture_sampling::NormalMipmap)
            {
                bind();
                bound = true;
                glCheck(glGenerateMipmap(target));
                unbind();
                bound = false;
            }
        }
        catch (...)
        {
            if (bound)
            {
                try { unbind(); }
                catch (...) {}
            }
            if (iHandle != 0)
            {
                glDeleteTextures(1, &iHandle);   // deliberately not glCheck'd: must not throw here
                iHandle = 0;
            }
            throw;
        }
    }

    template <typename T>
    opengl_texture<T>::opengl_texture(i_texture_manager& aManager, texture_id aId, const i_image& aImage, const rect& aImagePart, texture_data_format aDataFormat) :
        iManager{ aManager },
        iId{ aId },
        iUri{ aImage.uri() },
        iPart{ aImagePart },
        iDpiScaleFactor{ aImage.dpi_scale_factor() },
        iColorSpace{ aImage.color_space() },
        iSampling{ aImage.sampling() },
        iDataFormat{ aDataFormat },
        iSize{ aImagePart.extents() },
        iStorageSize{ aImage.sampling() == texture_sampling::Data ?
            iSize :
            aImage.sampling() == texture_sampling::NormalMipmap ?
                size_i32{
                    next_power_of_two(static_cast<std::int32_t>(iSize.cx) + MaxBleedGuardWidth_i32 * 2, 16),
                    next_power_of_two(static_cast<std::int32_t>(iSize.cy) + MaxBleedGuardWidth_i32 * 2, 16) }.as<u32>() :
                size_i32{
                    align_up(static_cast<std::int32_t>(iSize.cx) + MaxBleedGuardWidth_i32 * 2, 16),
                    align_up(static_cast<std::int32_t>(iSize.cy) + MaxBleedGuardWidth_i32 * 2, 16) }.as<u32>() },
        iHandle{ 0 },
        iLogicalCoordinateSystem{ neogfx::logical_coordinate_system::AutomaticGame },
        iFrameBuffer{ 0 },
        iDepthStencilBuffer{ 0 }
    {
        if constexpr (!std::is_same_v<value_type, avec4u8> && !std::is_same_v<value_type, std::array<float, 4>>)
            throw unsupported_color_format();
        else
        {
            constexpr bool normalize = std::is_same_v<value_type, std::array<float, 4>>;

            // validate before creating any GL object, so failure needs no cleanup
            if (sampling() == texture_sampling::Multisample)
                throw multisample_texture_initialization_unsupported();
            if (aImage.color_format() != color_format::RGBA8)
                throw unsupported_color_format();

            size_u32 const imageExtents = aImage.extents();
            point_u32 const partOrigin = aImagePart.position();
            size_u32 const partExtents{ iSize };
            auto const bleedGuard = static_cast<std::uint32_t>(bleed_guard());

            if (partOrigin.x + partExtents.cx > imageExtents.cx || partOrigin.y + partExtents.cy > imageExtents.cy)
                throw std::logic_error("neogfx::opengl_texture: image part out of range");
            if (bleedGuard * 2 + partExtents.cx > iStorageSize.cx || bleedGuard * 2 + partExtents.cy > iStorageSize.cy)
                throw std::logic_error("neogfx::opengl_texture: bleed guard exceeds storage size");

            bool bound = false;
            try
            {
                auto const target = to_gl_enum(sampling());

                glCheck(glGenTextures(1, &iHandle));
                bind();
                bound = true;

                // n.b. clamped to a transparent border, but mipmapped textures to their edges (a smaller mip's texels at the
                // image's edges would otherwise be averaged with the border, so that the image would be partly transparent when
                // drawn small; cf. pad_with_edges)
                auto const wrap = (sampling() == texture_sampling::NormalMipmap ? GL_CLAMP_TO_EDGE : GL_CLAMP_TO_BORDER);
                glCheck(glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap));
                glCheck(glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap));

                switch (sampling())
                {
                case texture_sampling::Normal:
                    glCheck(glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
                    glCheck(glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR));
                    break;
                case texture_sampling::NormalMipmap:
                    glCheck(glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
                    glCheck(glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR));
                    break;
                case texture_sampling::Nearest:
                case texture_sampling::Scaled:
                case texture_sampling::Data:
                    glCheck(glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
                    glCheck(glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
                    break;
                case texture_sampling::Multisample:
                    throw multisample_texture_initialization_unsupported();
                default:
                    throw std::logic_error("neogfx::opengl_texture: unhandled texture_sampling");
                }

                auto const [internalformat, format, type] = to_gl_enums(iDataFormat, kDataType);

                thread_local std::vector<value_type> data;
                // one element per texel; value_type already holds all four components
                data.assign(static_cast<std::size_t>(iStorageSize.cx) * iStorageSize.cy, value_type{});

                auto const* const imageData = static_cast<std::uint8_t const*>(aImage.cpixels());
                for (std::uint32_t y = 0; y < partExtents.cy; ++y)
                {
                    auto const* const srcRow = imageData +
                        (static_cast<std::size_t>(partOrigin.y + y) * imageExtents.cx + partOrigin.x) * 4;
                    // vertical flip, inset by the bleed guard on both axes
                    auto* const dstRow = data.data() +
                        static_cast<std::size_t>(bleedGuard + partExtents.cy - 1 - y) * iStorageSize.cx + bleedGuard;
                    bool const discardBackgroundMatte = aImage.discard_background_matte();
                    for (std::uint32_t x = 0; x < partExtents.cx; ++x)
                    {
                        auto const alpha = srcRow[x * 4 + 3];
                        for (std::size_t c = 0; c < 4; ++c)
                        {
                            if (alpha != 0u || !discardBackgroundMatte)
                            {
                                auto const component = srcRow[x * 4 + c];
                                if constexpr (normalize)
                                    dstRow[x][c] = component / 255.0f;
                                else
                                    dstRow[x][c] = component;
                            }
                            else
                                dstRow[x][c] = 0;
                        }
                    }
                }

                if (sampling() == texture_sampling::NormalMipmap)
                    pad_with_edges(data, iStorageSize, bleedGuard, partExtents);

                glCheck(glTexImage2D(target, 0, internalformat,
                    static_cast<GLsizei>(iStorageSize.cx), static_cast<GLsizei>(iStorageSize.cy),
                    0, format, type, data.data()));

                if (sampling() == texture_sampling::NormalMipmap)
                {
                    glCheck(glGenerateMipmap(target));
                }

                unbind();
                bound = false;
            }
            catch (...)
            {
                if (bound)
                {
                    try { unbind(); }
                    catch (...) {}
                }
                if (iHandle != 0)
                {
                    glDeleteTextures(1, &iHandle);   // deliberately not glCheck'd: must not throw here
                    iHandle = 0;
                }
                throw;
            }
        }
    }

    template <typename T>
    opengl_texture<T>::~opengl_texture()
    {
        unbind();

        if (iFrameBuffer != 0)
        {
            glCheck(glDeleteRenderbuffers(1, &iDepthStencilBuffer));
            glCheck(glDeleteFramebuffers(1, &iFrameBuffer));
        }
        glCheck(glDeleteTextures(1, &iHandle));

        TargetDestroying.trigger();

        service<i_rendering_engine>().remove_target(*this);
    }

    template <typename T>
    texture_id opengl_texture<T>::id() const
    {
        return iId;
    }

    template <typename T>
    string const& opengl_texture<T>::uri() const
    {
        return iUri;
    }

    template <typename T>
    rect const& opengl_texture<T>::part() const
    {
        return iPart;
    }

    template <typename T>
    texture_type opengl_texture<T>::type() const
    {
        return texture_type::Texture;
    }

    template <typename T>
    bool opengl_texture<T>::is_render_target() const
    {
        return iFrameBuffer != 0;
    }

    template <typename T>
    const i_render_target& opengl_texture<T>::as_render_target() const
    {
        return *this;
    }

    template <typename T>
    i_render_target& opengl_texture<T>::as_render_target()
    {
        return *this;
    }

    template <typename T>
    const i_sub_texture& opengl_texture<T>::as_sub_texture() const
    {
        throw not_sub_texture();
    }

    template <typename T>
    dimension opengl_texture<T>::dpi_scale_factor() const
    {
        return iDpiScaleFactor;
    }

    template <typename T>
    texture_sampling opengl_texture<T>::sampling() const
    {
        switch (iSampling)
        {
        case texture_sampling::Multisample4x:
        case texture_sampling::Multisample8x:
        case texture_sampling::Multisample16x:
        case texture_sampling::Multisample32x:
            return texture_sampling::Multisample;
        default:
            return iSampling;
        }
    }

    template <typename T>
    std::uint32_t opengl_texture<T>::samples() const
    {
        switch (iSampling)
        {
        case texture_sampling::Multisample:
        case texture_sampling::Multisample4x:
            return 4u;
        case texture_sampling::Multisample8x:
            return 8u;
        case texture_sampling::Multisample16x:
            return 16u;
        case texture_sampling::Multisample32x:
            return 32u;
        default:
            return 1u;
        }
    }

    template <typename T>
    texture_data_format opengl_texture<T>::data_format() const
    {
        return iDataFormat;
    }

    template <typename T>
    texture_data_type opengl_texture<T>::data_type() const
    {
        return kDataType;
    }

    template <typename T>
    bool opengl_texture<T>::is_empty() const
    {
        return false;
    }

    template <typename T>
    size opengl_texture<T>::extents() const
    {
        return iSize;
    }

    template <typename T>
    size opengl_texture<T>::storage_extents() const
    {
        return iStorageSize;
    }

    template <typename T>
    dimension opengl_texture<T>::bleed_guard() const
    {
        return iBleedGuard.value_or(0.0);
    }

    template <typename T>
    void opengl_texture<T>::set_bleed_guard(i_optional<dimension> const& aWidth)
    {
        if (aWidth.has_value())
        {
            if (aWidth.value() <= MaxBleedGuardWidth)
                iBleedGuard = aWidth.value();
            else
                throw std::logic_error("neogfx::opengl_texture::set_bleed_guard: Unsupported bleed guard width");
        }
        else
            iBleedGuard.reset();

        iUvCalculator.reset();
    }

    template <typename T>
    uv_calculator const& opengl_texture<T>::uv_calculator(optional_aabb_2df const& aPart) const
    {
        if (iUvCalculator)
        {
            if (aPart)
                iUvCalculator->offsetOrPart = *aPart;
            else if (std::holds_alternative<aabb_2df>(iUvCalculator->offsetOrPart))
                iUvCalculator->offsetOrPart = to_game_rect(viewport(), extents().cy).bottom_left().to_vec2().template as<float>();
            return *iUvCalculator;
        }

        auto const& logicalRect = to_game_rect(viewport(), extents().cy);

        std::variant<vec2f, aabb_2df> offsetOrPart;
        if (aPart)
            offsetOrPart = *aPart;
        else
            offsetOrPart = logicalRect.bottom_left().to_vec2().template as<float>();

        std::optional<float> yFlip;
        #if 0
        if (logical_coordinate_system() == neogfx::logical_coordinate_system::AutomaticGui)
            yFlip = static_cast<float>((extents().cy * 2.0 - logicalRect.cy) / storage_extents().cy);
        #endif

        iUvCalculator.emplace(
            logicalRect.extents().to_vec2().template as<float>(),
            offsetOrPart,
            1.0f / storage_extents().to_vec2().template as<float>(),
            yFlip);

        return *iUvCalculator;
    }

    template <typename T>
    void opengl_texture<T>::set_pixels(const rect& aRect, void const* aPixelData, std::uint32_t aStride, std::uint32_t aPackAlignment)
    {
        set_pixels(aRect, aPixelData, iDataFormat, aStride, aPackAlignment);
    }

    template <typename T>
    void opengl_texture<T>::set_pixels(const rect& aRect, void const* aPixelData, texture_data_format aDataFormat, std::uint32_t aStride, std::uint32_t aPackAlignment)
    {
        auto const adjustedRect = aRect + (sampling() != texture_sampling::Data ? point{ bleed_guard(), bleed_guard() } : point{ 0.0, 0.0 });
        if (sampling() != texture_sampling::Multisample)
        {
            GLint previousPackAlignment;
            GLint previousPackRowLength;
            glCheck(glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousPackAlignment));
            glCheck(glGetIntegerv(GL_UNPACK_ROW_LENGTH, &previousPackRowLength));
            glCheck(glPixelStorei(GL_UNPACK_ALIGNMENT, aPackAlignment));
            glCheck(glPixelStorei(GL_UNPACK_ROW_LENGTH, aStride));
            auto const [internalformat, format, type] = to_gl_enums(aDataFormat, kDataType);
            glCheck(glTextureSubImage2D(iHandle, 0,
                static_cast<GLint>(adjustedRect.x), static_cast<GLint>(adjustedRect.y),
                static_cast<GLsizei>(adjustedRect.cx), static_cast<GLsizei>(adjustedRect.cy),
                format, type, aPixelData));
            if (sampling() == texture_sampling::NormalMipmap)
                glCheck(glGenerateTextureMipmap(iHandle));
            glCheck(glPixelStorei(GL_UNPACK_ALIGNMENT, previousPackAlignment));
            glCheck(glPixelStorei(GL_UNPACK_ROW_LENGTH, previousPackRowLength));
            iPixelData.clear();
        }
        else
            throw unsupported_sampling_type_for_function();
    }

    template <typename T>
    void opengl_texture<T>::set_pixels(const i_image& aImage)
    {
        set_pixels(aImage, rect{ point{}, aImage.extents() });
    }

    template <typename T>
    void opengl_texture<T>::set_pixels(const i_image& aImage, const rect& aImagePart)
    {
        size_u32 const imageExtents = aImage.extents();
        point_u32 const imagePartOrigin = aImagePart.position();
        size_u32 const imagePartExtents = aImagePart.extents();
        bool const discardBackgroundMatte = aImage.discard_background_matte();
        switch (aImage.color_format())
        {
        case color_format::RGBA8:
            {
                if (imagePartOrigin.x + imagePartExtents.cx > imageExtents.cx ||
                    imagePartOrigin.y + imagePartExtents.cy > imageExtents.cy)
                    throw std::logic_error("neogfx::opengl_texture::set_pixels: image part out of range");

                auto const* const imageData = static_cast<std::uint8_t const*>(aImage.cpixels());
                thread_local std::vector<std::uint8_t> data;
                data.assign(static_cast<std::size_t>(imagePartExtents.cx) * imagePartExtents.cy * 4, 0u);

                for (std::size_t y = 0; y < imagePartExtents.cy; ++y)
                {
                    auto const* const srcRow = imageData +
                        ((y + imagePartOrigin.y) * static_cast<std::size_t>(imageExtents.cx) + imagePartOrigin.x) * 4;
                    auto* const dstRow = data.data() +
                        (imagePartExtents.cy - 1 - y) * static_cast<std::size_t>(imagePartExtents.cx) * 4;
                    for (std::size_t x = 0; x < imagePartExtents.cx; ++x)
                    {
                        if (srcRow[x * 4 + 3] != 0u || !discardBackgroundMatte)
                            std::copy_n(&srcRow[x * 4], 4, &dstRow[x * 4]);
                    }
                }
                set_pixels(rect{ point{}, imagePartExtents }, &data[0]);
            }
            break;
        default:
            throw std::logic_error("neogfx::opengl_texture::set_pixels: unsupported color format");
        }
    }

    template <typename T>
    void opengl_texture<T>::set_pixels(const color& aColor)
    {
        GLfloat color[] = { aColor.red<float>(), aColor.green<float>(), aColor.blue<float>(), aColor.alpha<float>() };
        glCheck(glClearTexImage(iHandle, 0, GL_RGBA, GL_FLOAT, color))
    }

    template <typename T>
    void opengl_texture<T>::set_pixel(const point& aPosition, const color& aColor)
    {
        avec4u8 pixel{ aColor.red(), aColor.green(), aColor.blue(), aColor.alpha() };
        set_pixels(rect{ aPosition, size{1.0, 1.0} }, &pixel);
    }

    template <typename T>
    color opengl_texture<T>::get_pixel(const point& aPosition) const
    {
        switch (sampling())
        {
        case texture_sampling::Normal:
        case texture_sampling::Nearest:
        case texture_sampling::Data:
            return read_pixel(aPosition);
        default:
            throw unsupported_sampling_type_for_function();
        }
    }

    template <typename T>
    void* opengl_texture<T>::handle() const
    {
        return reinterpret_cast<void*>(static_cast<intptr_t>(iHandle));
    }

    template <typename T>
    bool opengl_texture<T>::is_resident() const
    {
        GLboolean resident;
        glCheck(glAreTexturesResident(1, &iHandle, &resident));
        return resident == GL_TRUE;
    }

    template <typename T>
    dimension opengl_texture<T>::horizontal_dpi() const
    {
        return dpi_scale_factor() * STANDARD_DPI_PPI;
    }

    template <typename T>
    dimension opengl_texture<T>::vertical_dpi() const
    {
        return dpi_scale_factor() * STANDARD_DPI_PPI;
    }

    template <typename T>
    dimension opengl_texture<T>::ppi() const
    {
        return size{ horizontal_dpi(), vertical_dpi() }.magnitude() / std::sqrt(2.0);
    }

    template <typename T>
    bool opengl_texture<T>::metrics_available() const
    {
        return true;
    }

    template <typename T>
    dimension opengl_texture<T>::em_size() const
    {
        return 0.0;
    }

    template <typename T>
    std::unique_ptr<i_rendering_context> opengl_texture<T>::create_rendering_context(blending_mode aBlendingMode) const
    {
        return std::unique_ptr<i_rendering_context>(new native_rendering_context{ *this, aBlendingMode });
    }

    template <typename T>
    void opengl_texture<T>::bind() const
    {
        if (iBoundTextureUnit.has_value())
        {
            bind(iBoundTextureUnit.value());
            return;
        }
        for (auto const& binding : texture_bindings().unbound)
            if (static_cast<reserved_texture_unit>(binding.first()) > reserved_texture_unit::RESERVED_LAST)
            {
                bind(binding.first());
                return;
            }
        throw std::logic_error("neogfx::opengl_texture::bind: texture bindings pool exhausted");
    }

    template <typename T>
    void opengl_texture<T>::bind(std::uint32_t aTextureUnit) const
    {
        if (iBoundTextureUnit.has_value())
        {
            if (iBoundTextureUnit.value() == aTextureUnit)
            {
                auto existingPoolEntry = texture_bindings().bound.find(iBoundTextureUnit.value());
                if (existingPoolEntry != texture_bindings().bound.end())
                {
                    if (existingPoolEntry->second() == this)
                    {
                        do_bind(aTextureUnit);
                        return;
                    }
                    existingPoolEntry->second()->unbind();
                }
            }
            else
                unbind();
        }
        GLint previousTexture = do_bind(aTextureUnit);
        iBoundTextureUnit = aTextureUnit;
        iPreviouslyBoundTexture = previousTexture;
        auto existingPoolEntry = texture_bindings().unbound.find(iBoundTextureUnit.value());
        if (existingPoolEntry != texture_bindings().unbound.end())
            texture_bindings().unbound.erase(existingPoolEntry);
        texture_bindings().bound.emplace(iBoundTextureUnit.value(), this);
    }

    template <typename T>
    GLint opengl_texture<T>::do_bind(std::uint32_t aTextureUnit) const
    {
        glCheck(glActiveTexture(GL_TEXTURE0 + aTextureUnit));
        GLint previousTexture = 0;
        glCheck(glGetIntegerv(to_gl_binding_enum(sampling()), &previousTexture));
        glCheck(glBindTexture(to_gl_enum(sampling()), static_cast<GLuint>(reinterpret_cast<std::intptr_t>(handle()))));
        return previousTexture;
    }

    template <typename T>
    void opengl_texture<T>::unbind() const
    {
        if (!iBoundTextureUnit.has_value())
            return;
        do_unbind();
    }

    template <typename T>
    void opengl_texture<T>::do_unbind() const
    {
        glCheck(glActiveTexture(GL_TEXTURE0 + iBoundTextureUnit.value()));
        glCheck(glBindTexture(to_gl_enum(sampling()), static_cast<GLuint>(iPreviouslyBoundTexture.value())));
        auto existingPoolEntry = texture_bindings().bound.find(iBoundTextureUnit.value());
        if (existingPoolEntry != texture_bindings().bound.end() && existingPoolEntry->second() == this)
            texture_bindings().bound.erase(existingPoolEntry);
        texture_bindings().unbound.emplace(iBoundTextureUnit.value(), nullptr);
        iBoundTextureUnit = std::nullopt;
        iPreviouslyBoundTexture = std::nullopt;
    }

    template <typename T>
    intptr_t opengl_texture<T>::native_handle() const
    {
        return reinterpret_cast<intptr_t>(handle());
    }

    template <typename T>
    i_texture& opengl_texture<T>::native_texture() const
    {
        return const_cast<opengl_texture<T>&>(*this); // todo: not happy with this cast
    }

    template <typename T>
    render_target_type opengl_texture<T>::target_type() const
    {
        return render_target_type::Texture;
    }

    template <typename T>
    void* opengl_texture<T>::target_handle() const
    {
        return handle();
    }

    template <typename T>
    void* opengl_texture<T>::target_device_handle() const
    {
        return nullptr;
    }

    template <typename T>
    pixel_format_t opengl_texture<T>::pixel_format() const
    {
        return 0;
    }

    template <typename T>
    const i_texture& opengl_texture<T>::target_texture() const
    {
        return *this;
    }

    template <typename T>
    point opengl_texture<T>::target_origin() const
    {
        return point{ bleed_guard() };
    }

    template <typename T>
    size opengl_texture<T>::target_extents() const
    {
        return extents();
    }

    template <typename T>
    neogfx::logical_coordinate_system opengl_texture<T>::logical_coordinate_system() const
    {
        return iLogicalCoordinateSystem;
    }

    template <typename T>
    void opengl_texture<T>::set_logical_coordinate_system(neogfx::logical_coordinate_system aSystem) const
    {
        iLogicalCoordinateSystem = aSystem;
        if (aSystem != neogfx::logical_coordinate_system::Specified)
            iLogicalCoordinates.reset();

        iUvCalculator.reset();
    }

    template <typename T>
    logical_coordinates opengl_texture<T>::logical_coordinates() const
    {
        if (iLogicalCoordinates.has_value())
            return iLogicalCoordinates.value();

        switch (iLogicalCoordinateSystem)
        {
        case neogfx::logical_coordinate_system::AutomaticGui:
            return neogfx::logical_coordinates{
                viewport().bottom_left().as<scalar>().to_vec2(),
                viewport().top_right().as<scalar>().to_vec2() };
        case neogfx::logical_coordinate_system::AutomaticGame:
            return neogfx::logical_coordinates{ 
                to_game_rect(viewport(), target_extents().cy).bottom_left().template as<scalar>().to_vec2(),
                to_game_rect(viewport(), target_extents().cy).top_right().template as<scalar>().to_vec2() };
        }
        throw logical_coordinates_not_specified();
    }

    template <typename T>
    void opengl_texture<T>::set_logical_coordinates(const neogfx::logical_coordinates& aCoordinates) const
    {
        iLogicalCoordinates = aCoordinates;

        iUvCalculator.reset();
    }

    template <typename T>
    void opengl_texture<T>::set_default_viewport() const
    {
        native_texture::set_default_viewport();

        iUvCalculator.reset();
    }

    template <typename T>
    void opengl_texture<T>::set_viewport(const neogfx::viewport& aViewport) const
    {
        native_texture::set_viewport(aViewport);

        iUvCalculator.reset();
    }

    extern int nViewport;

    template <typename T>
    viewport opengl_texture<T>::apply_viewport() const
    {
        GLint currentViewport[4];
        glCheck(glGetIntegerv(GL_VIEWPORT, currentViewport));
        auto previousViewport = to_gui_rect(game_rect{ point_i32{ currentViewport[0], currentViewport[1] }.as<scalar>(), size_i32{ currentViewport[2], currentViewport[3] }.as<scalar>() }, extents().cy);

        auto const ourViewport = to_game_rect(viewport(), extents().cy).template as<std::int32_t>();
        glCheck(glViewport(ourViewport.x, ourViewport.y, static_cast<GLsizei>(ourViewport.cx), static_cast<GLsizei>(ourViewport.cy)));

        return neogfx::viewport{ previousViewport };
    }

    template <typename T>
    void opengl_texture<T>::activate_target() const
    {
        bool alreadyActive = target_active();
        if (!alreadyActive)
        {
            TargetActivating();
            service<i_rendering_engine>().activate_context(*this);
        }

        graphics_backend().texture_barrier();

        bind();

        // (the depth/stencil buffer's storage, in the rendering engine's depth precision's format: see i_rendering_engine::depth_precision)
        auto const depth_stencil_storage = [&]()
        {
            iDepthStencilFormat = opengl_depth_stencil_format();
            if (sampling() != texture_sampling::Multisample)
            {
                glCheck(glRenderbufferStorage(GL_RENDERBUFFER, iDepthStencilFormat, static_cast<GLsizei>(storage_extents().cx), static_cast<GLsizei>(storage_extents().cy)));
            }
            else
            {
                glCheck(glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples(), iDepthStencilFormat, static_cast<GLsizei>(storage_extents().cx), static_cast<GLsizei>(storage_extents().cy)));
            }
        };

        if (iFrameBuffer == 0)
        {
            glCheck(glEnable(GL_MULTISAMPLE));
            glCheck(glEnable(GL_BLEND));
            glCheck(glDisable(GL_DEPTH_TEST));
            glCheck(glDepthFunc(GL_LEQUAL));
            glCheck(glGenFramebuffers(1, &iFrameBuffer));
            glCheck(glBindFramebuffer(GL_FRAMEBUFFER, iFrameBuffer));
            glCheck(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, to_gl_enum(sampling()), static_cast<GLuint>(reinterpret_cast<std::intptr_t>(handle())), 0));
            glCheck(glGenRenderbuffers(1, &iDepthStencilBuffer));
            glCheck(glBindRenderbuffer(GL_RENDERBUFFER, iDepthStencilBuffer));
            depth_stencil_storage();
            glCheck(glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, iDepthStencilBuffer));
            glCheck(glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, iDepthStencilBuffer));
            glCheck(glClearDepth(1.0));
            glCheck(glClear(GL_DEPTH_BUFFER_BIT));
        }
        else
        {
            GLint currentFramebuffer;
            glCheck(glGetIntegerv(GL_FRAMEBUFFER_BINDING, &currentFramebuffer));
            if (static_cast<decltype(iFrameBuffer)>(currentFramebuffer) != iFrameBuffer)
            {
                glCheck(glBindFramebuffer(GL_FRAMEBUFFER, iFrameBuffer));
            }
            GLint queryResult = 0;
            glCheck(glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &queryResult));
            if (queryResult == GL_TEXTURE)
            {
                glCheck(glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &queryResult));
            }
            else
                queryResult = 0;
            if (queryResult != static_cast<GLint>(reinterpret_cast<std::intptr_t>(handle())))
            {
                glCheck(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, to_gl_enum(sampling()), static_cast<GLuint>(reinterpret_cast<std::intptr_t>(handle())), 0));
            }
            glCheck(glBindRenderbuffer(GL_RENDERBUFFER, iDepthStencilBuffer));
            if (iDepthStencilFormat != opengl_depth_stencil_format())
                depth_stencil_storage();
        }
        
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE)
            throw failed_to_create_framebuffer(glErrorString(status));

        apply_viewport();

        GLenum drawBuffers[] = { GL_COLOR_ATTACHMENT0 };
        glCheck(glDrawBuffers(sizeof(drawBuffers) / sizeof(drawBuffers[0]), drawBuffers));

        iPixelData.clear();

        unbind();
        
        if (!alreadyActive)
            TargetActivated();
    }

    template <typename T>
    bool opengl_texture<T>::target_active() const
    {
        return service<i_rendering_engine>().active_target() == this;
    }

    template <typename T>
    void opengl_texture<T>::deactivate_target() const
    {
        if (target_active())
        {
            TargetDeactivating();

            glCheck(glBindFramebuffer(GL_FRAMEBUFFER, iFrameBuffer));
            glCheck(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0));

            service<i_rendering_engine>().deactivate_context();

            if (!target_in_use())
                unbind();
            
            TargetDeactivated();

            return;
        }
        throw not_active();
    }

    template <typename T>
    bool opengl_texture<T>::target_in_use() const
    {
        return iTargetUseCount != 0u;
    }

    template <typename T>
    void opengl_texture<T>::target_add_ref() const
    {
        ++iTargetUseCount;
    }

    template <typename T>
    void opengl_texture<T>::target_release() const
    {
        --iTargetUseCount;
    }

    template <typename T>
    color_space opengl_texture<T>::color_space() const
    {
        return iColorSpace;
    }

    template <typename T>
    color opengl_texture<T>::read_pixel(const point& aPosition, bool aCreateCache) const
    {
        if (sampling() != neogfx::texture_sampling::Multisample)
        {
            if (aPosition.x < 0.0 || aPosition.y < 0.0 || aPosition.x >= extents().cx || aPosition.y >= extents().cy)
                return color{};
            value_type pixel;
            basic_point<GLint> pos{ aPosition };
            pos += basic_point<GLint>{ static_cast<GLint>(bleed_guard()) };
            auto const [internalformat, format, type] = to_gl_enums(iDataFormat, kDataType);
            if (type != GL_UNSIGNED_BYTE)
                throw std::logic_error("neogfx::opengl_texture::read_pixel: data type not yet implemented");
            if (target_type() == render_target_type::Surface)
            {
                scoped_render_target srt{ *this };
                glCheck(glReadPixels(pos.x, pos.y, 1, 1, format, type, &pixel));
            }
            else
            {
                if (aCreateCache)
                {
                    if (iPixelData.empty())
                    {
                        iPixelData.resize(static_cast<std::size_t>(storage_extents().cx) * static_cast<std::size_t>(storage_extents().cy));
                        bind();
                        glCheck(glGetTexImage(to_gl_enum(sampling()), 0, format, type, iPixelData.data()));
                    }
                    pixel = iPixelData[static_cast<std::size_t>(pos.y * storage_extents().cx + pos.x)];
                }
                else
                {
                    glCheck(glGetTextureSubImage(
                        iHandle, 0,
                        static_cast<GLint>(aPosition.x), static_cast<GLint>(aPosition.y), 0,
                        static_cast<GLsizei>(1.0), static_cast<GLsizei>(1.0), 1,
                        format, type,
                        sizeof(pixel), &pixel));
                }
            }
            if constexpr (std::is_same_v<value_type, avec4u8> || std::is_same_v<value_type, std::array<float, 4>>)
            {
                switch (data_format())
                {
                case texture_data_format::RGBA:
                default:
                    return color{ pixel[2], pixel[1], pixel[0], pixel[3] };
                case texture_data_format::BGRA:
                    return color{ pixel[0], pixel[1], pixel[2], pixel[3] };
                }
            }
            else
                return color{ pixel, pixel, pixel, pixel };
        }
        else
            throw std::logic_error("neogfx::opengl_texture::read_pixel: not yet implemented for multisample render targets");
    }

    template class opengl_texture<std::uint8_t>;
    template class opengl_texture<float>;
    template class opengl_texture<avec4u8>;
    template class opengl_texture<std::array<float, 4>>;
}