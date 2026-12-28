// image.cpp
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

#include <libpng/png.h>
#include <openssl/sha.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>

// nanosvg (zlib licence): SVG images are parsed and rasterised with it
#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable: 4996)
#endif
#define NANOSVG_IMPLEMENTATION
#include "3rdparty/nanosvg/nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "3rdparty/nanosvg/nanosvgrast.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <neolib/core/vecarray.hpp>
#include <neolib/core/string_utils.hpp>
#include <neolib/io/uri.hpp>

#include <neogfx/gfx/image.hpp>
#include <neogfx/gfx/decode_image.hpp>
#include <neogfx/app/resource_manager.hpp>

// included last as libjpeg's headers define macros (e.g. LOCAL, GLOBAL, FAR)
#include <cstdio>
#include <csetjmp>
#include <limits>
#include <jpeglib.h>

namespace neogfx
{
    namespace
    {
        bool is_neogfx_parameter(std::string_view aParameter)
        {
            auto const name = aParameter.substr(0, aParameter.find('='));
            return name == "themable" || name == "darken";
        }

        // the resource is loaded without neoGFX's query parameters (keeping any others, and any fragment)
        string resource_uri(string const& aUri)
        {
            std::string uri = aUri.to_std_string();
            auto const fragmentStart = uri.find('#');
            auto const queryStart = uri.find('?');
            if (queryStart == std::string::npos || queryStart > fragmentStart)
                return aUri;
            auto const queryEnd = std::min(fragmentStart, uri.size());
            std::string_view parameters{ uri.data() + queryStart + 1, queryEnd - queryStart - 1 };
            std::string query;
            bool removed = false;
            for (;;)
            {
                auto const end = parameters.find('&');
                auto const parameter = parameters.substr(0, end);
                if (is_neogfx_parameter(parameter))
                    removed = true;
                else
                    query += (query.empty() ? "?" : "&") + std::string{ parameter };
                if (end == std::string_view::npos)
                    break;
                parameters.remove_prefix(end + 1);
            }
            if (!removed)
                return aUri;
            uri.replace(queryStart, queryEnd - queryStart, query);
            return string{ uri };
        }
    }

    std::optional<std::string> image_uri_parameter(i_string const& aUri, std::string_view aName)
    {
        std::string query;
        try
        {
            query = neolib::uri{ aUri.to_std_string() }.query();
        }
        catch (std::exception const&)
        {
            // not every image URI is one neolib::uri can parse (generated textures are named e.g. "neogfx:status_bar::...")
        }
        std::string_view parameters{ query };
        while (!parameters.empty())
        {
            auto const end = parameters.find('&');
            auto const parameter = parameters.substr(0, end);
            auto const separator = parameter.find('=');
            if (parameter.substr(0, separator) == aName)
                return std::string{ separator != std::string_view::npos ? parameter.substr(separator + 1) : std::string_view{} };
            if (end == std::string_view::npos)
                break;
            parameters.remove_prefix(end + 1);
        }
        string value;
        if (service<i_resource_manager>().resource_parameter(resource_uri(string{ aUri }), string{ aName }, value))
            return value.to_std_string();
        return std::nullopt;
    }

    bool is_themable_uri(i_string const& aUri)
    {
        return image_uri_parameter(aUri, "themable") == "true";
    }

    image::image(dimension aDpiScaleFactor, texture_sampling aSampling, neogfx::color_space aColorSpace) :
        iDpiScaleFactor{ aDpiScaleFactor }, 
        iColorSpace{ aColorSpace },
        iColorFormat{ neogfx::color_format::RGBA8 },
        iSampling{ aSampling }
    {
    }

    image::image(const neogfx::size& aSize, const color& aColor, dimension aDpiScaleFactor, texture_sampling aSampling, neogfx::color_space aColorSpace) :
        iDpiScaleFactor{ aDpiScaleFactor }, 
        iColorSpace{ aColorSpace },
        iColorFormat{ neogfx::color_format::RGBA8 },
        iSampling{ aSampling }
    {
        resize(aSize);
        for (coordinate y = 0.0; y < aSize.cy; ++y)
            for (coordinate x = 0.0; x < aSize.cx; ++x)
                set_pixel(point{ x, y }, aColor);
    }

    image::image(string const& aUri, dimension aDpiScaleFactor, texture_sampling aSampling, neogfx::color_space aColorSpace) :
        iResource{ service<i_resource_manager>().load_resource(resource_uri(aUri)) },
        iUri{ aUri },
        iDpiScaleFactor{ aDpiScaleFactor },
        iColorSpace{ aColorSpace },
        iColorFormat{ neogfx::color_format::RGBA8 },
        iSampling{ aSampling }
    {
        if (available())
            load();
    }

    image::image(string const& aImagePattern, const std::unordered_map<std::string, color>& aColorMap, dimension aDpiScaleFactor, texture_sampling aSampling, neogfx::color_space aColorSpace) :
        image{ string{}, aImagePattern, aColorMap, aDpiScaleFactor, aSampling, aColorSpace }
    {
    }

    image::image(string const& aUri, string const& aImagePattern, const std::unordered_map<std::string, color>& aColorMap, dimension aDpiScaleFactor, texture_sampling aSampling, neogfx::color_space aColorSpace) :
        iUri{ aUri },
        iDpiScaleFactor{ aDpiScaleFactor },
        iColorSpace{ aColorSpace },
        iColorFormat{ neogfx::color_format::RGBA8 },
        iSampling{ aSampling }
    {
        try
        {
            neolib::vecarray<std::string, 2> bits1;
            neolib::tokens(aImagePattern.to_std_string(), std::string{"[]"}, bits1, 2);
            neolib::vecarray<std::string, 2> bits2;
            neolib::tokens(bits1.at(0), std::string{ "," }, bits2, 2);
            std::vector<std::string> bits3;
            neolib::tokens(bits1.at(1), std::string{ "{}" }, bits3);
            if (bits3.size() < 2)
                throw error_parsing_image_pattern();

            basic_size<std::size_t> imageSize{ boost::lexical_cast<std::size_t>(bits2.at(0)), boost::lexical_cast<std::size_t>(bits2.at(1)) };

            std::unordered_map<char, std::string> colorKeyMap;
            for (std::size_t i = 0; i < bits3.size() - 1; ++i)
            {
                neolib::vecarray<std::string, 2> colorKeyMapEntry;
                neolib::tokens(bits3[i], std::string{ "," }, colorKeyMapEntry);
                colorKeyMap.insert(std::make_pair(colorKeyMapEntry.at(0).at(0), colorKeyMapEntry.at(1)));
            }
            
            resize(imageSize);
            const char* nextPixel = bits3.back().c_str();
            for (std::size_t y = 0; y < imageSize.cy; ++y)
                for (std::size_t x = 0; x < imageSize.cx; ++x)
                {
                    char pixelKey = *nextPixel++;
                    if (pixelKey == '\0')
                        throw error_parsing_image_pattern();
                    auto colorKey = colorKeyMap.find(pixelKey);
                    if (colorKey == colorKeyMap.end())
                        throw error_parsing_image_pattern();
                    auto colorMapKey = aColorMap.find(colorKey->second);
                    if (colorMapKey == aColorMap.end())
                        throw error_parsing_image_pattern();
                    set_pixel(basic_point<std::size_t>{ x, y }, colorMapKey->second);
                }

        }
        catch (std::out_of_range)
        {
            throw error_parsing_image_pattern();
        }
    }

    image::image(image const& aOther) :
        iResource{ aOther.iResource },
        iUri{ aOther.iUri },
        iError{ aOther.iError },
        iDpiScaleFactor{ aOther.iDpiScaleFactor },
        iColorSpace{ aOther.iColorSpace },
        iColorFormat{ aOther.iColorFormat },
        iData{ aOther.iData },
        iSampling{ aOther.iSampling },
        iSize{ aOther.iSize },
        iDiscardBackgroundMatte{ aOther.iDiscardBackgroundMatte }
    {
    }

    image::image(image&& aOther) :
        iResource{ std::move(aOther.iResource) },
        iUri{ std::move(aOther.iUri) },
        iError{ std::move(aOther.iError) },
        iDpiScaleFactor{ std::move(aOther.iDpiScaleFactor) },
        iColorSpace{ std::move(aOther.iColorSpace) },
        iColorFormat{ std::move(aOther.iColorFormat) },
        iData{ std::move(aOther.iData) },
        iSampling{ std::move(aOther.iSampling) },
        iSize{ std::move(aOther.iSize) },
        iDiscardBackgroundMatte{ aOther.iDiscardBackgroundMatte }
    {
    }

    image::image(image const& aOther, texture_sampling aSampling) :
        image{ aOther }
    {
        iSampling = aSampling;
    }

    image::image(image&& aOther, texture_sampling aSampling) :
        image{ std::move(aOther) }
    {
        iSampling = aSampling;
    }

    image::~image()
    {
    }

    bool image::available() const
    {
        if (has_resource())
            return resource().available();
        else
            return true;
    }

    bool image::downloading() const
    {
        if (has_resource())
            return resource().downloading();
        else
            return false;
    }

    double image::downloading_progress() const
    {
        if (has_resource())
            return resource().downloading_progress();
        else
            return 100.0;
    }

    bool image::error() const
    {
        if (has_resource())
            return resource().error();
        else
            return iError != std::nullopt;
    }

    i_string const& image::error_string() const
    {
        if (has_resource())
            return resource().error_string();
        else if (iError != std::nullopt)
            return *iError;
        static const string sNoError;
        return sNoError;
    }

    i_string const& image::uri() const
    {
        return iUri;
    }

    bool image::is_empty() const
    {
        return iData.empty();
    }

    const void* image::cdata() const
    {
        if (iData.empty())
            throw no_data();
        return &iData[0];
    }

    const void* image::data() const
    {
        return cdata();
    }

    void* image::data()
    {
        return const_cast<void*>(to_const(*this).data());
    }

    std::size_t image::size() const
    {
        return iData.size();
    }

    image::hash_digest_type const& image::hash() const
    {
        if (!iHash)
        {
            hash_digest_type::std_type result(SHA256_DIGEST_LENGTH);
            SHA256(static_cast<const std::uint8_t*>(cdata()), size(), &result[0]);
            iHash = result;
        }
        return iHash.value();
    }

    dimension image::dpi_scale_factor() const
    {
        return iDpiScaleFactor;
    }

    color_space image::color_space() const
    {
        return iColorSpace;
    }

    color_format image::color_format() const
    {
        return iColorFormat;
    }

    texture_sampling image::sampling() const
    {
        return iSampling;
    }

    texture_data_format image::data_format() const
    {
        // todo: add support for other data formats
        return texture_data_format::RGBA;
    }

    const size& image::extents() const
    {
        return iSize;
    }

    void image::resize(const neogfx::size& aNewSize)
    {
        iSize = aNewSize;
        iData.resize(static_cast<std::size_t>(iSize.cx * iSize.cy * 4));
    }

    const void* image::cpixels() const
    {
        return cdata();
    }

    const void* image::pixels() const
    {
        return data();
    }

    void* image::pixels()
    {
        return data();
    }

    color image::get_pixel(const point& aPoint) const
    {
        switch (iColorFormat)
        {
        case neogfx::color_format::RGBA8:
            {
                const std::uint8_t* pixel = &iData[static_cast<std::size_t>(aPoint.y * extents().cx * 4 + aPoint.x * 4)];
                return color{pixel[0], pixel[1], pixel[2], pixel[3]};
            }
        default:
            return color{};
        }
    }

    void image::set_pixel(const point& aPoint, const color& aColor)
    {
        switch (iColorFormat)
        {
        case neogfx::color_format::RGBA8:
            {
                std::uint8_t* pixel = &iData[static_cast<std::size_t>(aPoint.y * extents().cx * 4 + aPoint.x * 4)];
                pixel[0] = aColor.red();
                pixel[1] = aColor.green();
                pixel[2] = aColor.blue();
                pixel[3] = aColor.alpha();
            }
        default:
            /* do nothing */
            break;
        }
    }

    bool image::discard_background_matte() const
    {
        return iDiscardBackgroundMatte;
    }

    void image::set_discard_background_matte(bool aDiscard)
    {
        iDiscardBackgroundMatte = aDiscard;
    }

    bool image::themable() const
    {
        return is_themable_uri(iUri);
    }
    bool image::has_resource() const
    {
        return iResource != nullptr;
    }

    const i_resource& image::resource() const
    {
        if (!has_resource())
            throw no_resource();
        return *iResource;
    }

    image::image_type_e image::recognize() const
    {
        if (has_resource())
        {
            if (resource().size() > 0)
            {
                if (resource().size() >= 4)
                {
                    const std::uint8_t* magic = static_cast<const std::uint8_t*>(resource().data());
                    if (magic[0] == 0x89 && magic[1] == 'P' && magic[2] == 'N' && magic[3] == 'G')
                        return PngImage;
                    if (magic[0] == 0xFF && magic[1] == 0xD8 && magic[2] == 0xFF)
                        return JpegImage;
                }
                // SVG is text: an svg element, perhaps after an XML declaration, comments, a doctype, a byte order mark or white space
                std::string_view const text{ static_cast<const char*>(resource().data()), std::min<std::size_t>(resource().size(), 1024u) };
                auto const start = text.find_first_not_of(" \t\r\n\xEF\xBB\xBF");
                if (start != std::string_view::npos &&
                    (text.substr(start).starts_with("<svg") ||
                        ((text.substr(start).starts_with("<?xml") || text.substr(start).starts_with("<!")) && text.find("<svg") != std::string_view::npos)))
                    return SvgImage;
            }
        }
        return UnknownImage;
    }

    bool image::load()
    {
        if (!available())
            throw not_available();
        switch (recognize())
        {
        case PngImage:
            return load_png();
        case JpegImage:
            return load_jpeg();
        case SvgImage:
            return load_svg();
        default:
            throw unknown_image_format();
        }
    }

    namespace
    {
        bool decode_png(void const* aData, std::size_t aSize, std::vector<std::uint8_t>& aPixels, neogfx::size& aExtents, std::string& aError)
        {
            png_image image;
            std::memset(&image, 0, (sizeof image));
            image.version = PNG_IMAGE_VERSION;
            if (png_image_begin_read_from_memory(&image, aData, aSize) != 0)
            {
                image.format = PNG_FORMAT_RGBA;
                aPixels.resize(PNG_IMAGE_SIZE(image));
                if (png_image_finish_read(&image, NULL, aPixels.data(), 0, NULL) != 0)
                {
                    aExtents = neogfx::size(image.width, image.height);
                    png_image_free(&image);
                    return true;
                }
                else
                {
                    png_image_free(&image);
                    aError = image.message;
                    return false;
                }
            }
            else
            {
                aError = image.message;
                return false;
            }
        }

        struct jpeg_error_handler
        {
            jpeg_error_mgr base;
            std::jmp_buf jump;
            char message[JMSG_LENGTH_MAX];
        };

        void jpeg_error_exit(j_common_ptr aInfo)
        {
            auto& handler = *reinterpret_cast<jpeg_error_handler*>(aInfo->err);
            (*aInfo->err->format_message)(aInfo, handler.message);
            std::longjmp(handler.jump, 1);
        }

        void jpeg_output_message(j_common_ptr)
        {
            // warnings (e.g. a truncated file) are not written to stderr
        }

        bool decode_jpeg(void const* aData, std::size_t aSize, std::vector<std::uint8_t>& aPixels, neogfx::size& aExtents, std::string& aError)
        {
            // libjpeg reports errors by calling error_exit which must not return so it longjmps back here: no automatic
            // objects with non-trivial destructors may be alive in this function between setjmp and longjmp.
            jpeg_decompress_struct info = {};
            jpeg_error_handler error = {};
            info.err = jpeg_std_error(&error.base);
            error.base.error_exit = jpeg_error_exit;
            error.base.output_message = jpeg_output_message;
            if (setjmp(error.jump) != 0)
            {
                jpeg_destroy_decompress(&info);
                aError = error.message;
                return false;
            }
            jpeg_create_decompress(&info);
            if (aSize > std::numeric_limits<unsigned long>::max())
            {
                jpeg_destroy_decompress(&info);
                aError = "JPEG image too large";
                return false;
            }
            jpeg_mem_src(&info, static_cast<const unsigned char*>(aData), static_cast<unsigned long>(aSize));
            jpeg_read_header(&info, TRUE);
            info.out_color_space = JCS_EXT_RGBA; // libjpeg-turbo extension (grayscale and YCbCr/RGB sources; not CMYK)
            jpeg_start_decompress(&info);
            std::size_t const stride = static_cast<std::size_t>(info.output_width) * 4u;
            JSAMPLE* pixels = nullptr;
            try
            {
                aPixels.resize(stride * info.output_height);
                pixels = static_cast<JSAMPLE*>(aPixels.data());
            }
            catch (...)
            {
                jpeg_destroy_decompress(&info);
                throw;
            }
            while (info.output_scanline < info.output_height)
            {
                JSAMPROW row = pixels + stride * info.output_scanline;
                jpeg_read_scanlines(&info, &row, 1);
            }
            jpeg_finish_decompress(&info);
            aExtents = neogfx::size(info.output_width, info.output_height);
            jpeg_destroy_decompress(&info);
            return true;
        }
    }

    bool decode_image(void const* aData, std::size_t aSize, std::vector<std::uint8_t>& aPixels, neogfx::size& aExtents)
    {
        auto const* const magic = static_cast<std::uint8_t const*>(aData);
        std::string error;
        if (aSize >= 4u && magic[0] == 0x89 && magic[1] == 'P' && magic[2] == 'N' && magic[3] == 'G')
            return decode_png(aData, aSize, aPixels, aExtents, error);
        if (aSize >= 4u && magic[0] == 0xFF && magic[1] == 0xD8 && magic[2] == 0xFF)
            return decode_jpeg(aData, aSize, aPixels, aExtents, error);
        return false;
    }

    bool image::load_png()
    {
        std::string error;
        if (decode_png(resource().data(), resource().size(), iData.as_std_vector(), iSize, error))
            return true;
        iError = error;
        return false;
    }

    bool image::load_jpeg()
    {
        std::string error;
        if (decode_jpeg(resource().data(), resource().size(), iData.as_std_vector(), iSize, error))
            return true;
        iError = error;
        return false;
    }

    bool image::load_svg()
    {
        // nanosvg parses the text in place (and needs it terminated)
        std::string text{ static_cast<const char*>(resource().data()), resource().size() };
        std::unique_ptr<NSVGimage, decltype(&nsvgDelete)> const svg{ nsvgParse(text.data(), "px", 96.0f), &nsvgDelete };
        if (svg == nullptr || svg->width <= 0.0f || svg->height <= 0.0f)
        {
            iError = "SVG image not valid";
            return false;
        }
        std::unique_ptr<NSVGrasterizer, decltype(&nsvgDeleteRasterizer)> const rasterizer{ nsvgCreateRasterizer(), &nsvgDeleteRasterizer };
        if (rasterizer == nullptr)
        {
            iError = "SVG rasterizer not available";
            return false;
        }
        // rasterised at the SVG's own size (its width and height, in CSS pixels, or else its viewBox's) scaled by the DPI scale factor
        auto const scale = static_cast<float>(dpi_scale_factor());
        auto const width = std::max(1, static_cast<int>(std::ceil(svg->width * scale)));
        auto const height = std::max(1, static_cast<int>(std::ceil(svg->height * scale)));
        iData.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
        nsvgRasterize(rasterizer.get(), svg.get(), 0.0f, 0.0f, scale, static_cast<unsigned char*>(data()), width, height, width * 4);
        iSize = neogfx::size(width, height);
        return true;
    }
}