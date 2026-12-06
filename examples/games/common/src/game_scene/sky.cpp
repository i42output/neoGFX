/*
neogfx C++ App/Game Engine - Examples - Games - Common - Scenes
Copyright(C) 2026 Leigh Johnston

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

#include <game_scene/sky.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include <neogfx/app/i_app.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/game/scene_components.hpp>

namespace neogames::scene
{
    std::optional<sky_image> load_radiance_hdr(void const* aData, std::size_t aSize)
    {
        // (as hover_racer loads its skies)
        auto const* next = static_cast<std::uint8_t const*>(aData);
        auto const* const end = next + aSize;
        auto read_line = [&](std::string& aLine)
        {
            aLine.clear();
            while (next != end && *next != '\n')
                aLine.push_back(static_cast<char>(*next++));
            if (next == end)
                return false;
            ++next;
            return true;
        };
        std::string line;
        if (!read_line(line) || line.rfind("#?", 0) != 0)
            return {};
        while (read_line(line) && !line.empty())
            if (line.rfind("FORMAT=", 0) == 0 && line != "FORMAT=32-bit_rle_rgbe")
                return {};
        std::string yAxis, xAxis;
        std::uint32_t height = 0u, width = 0u;
        if (!read_line(line) || !(std::istringstream{ line } >> yAxis >> height >> xAxis >> width) ||
            yAxis != "-Y" || xAxis != "+X" || width == 0u || height == 0u)
            return {};
        sky_image result;
        result.extents = neogfx::size_u32{ width, height };
        result.pixels.resize(static_cast<std::size_t>(width) * height * 4u);
        std::vector<std::uint8_t> scanline(static_cast<std::size_t>(width) * 4u);
        for (std::uint32_t y = 0u; y < height; ++y)
        {
            if (end - next < 4)
                return {};
            std::uint8_t const header[4] = { next[0], next[1], next[2], next[3] };
            next += 4;
            if (width >= 8u && width < 32768u && header[0] == 2u && header[1] == 2u && static_cast<std::uint32_t>((header[2] << 8u) | header[3]) == width)
            {
                // run length encoded: each component in turn
                for (std::uint32_t component = 0u; component < 4u; ++component)
                    for (std::uint32_t x = 0u; x < width;)
                    {
                        if (next == end)
                            return {};
                        std::uint32_t count = *next++;
                        bool const run = count > 128u;
                        if (run)
                            count -= 128u;
                        if (count == 0u || x + count > width || end - next < (run ? 1 : static_cast<std::ptrdiff_t>(count)))
                            return {};
                        if (run)
                        {
                            auto const value = *next++;
                            for (; count != 0u; --count)
                                scanline[(x++) * 4u + component] = value;
                        }
                        else
                            for (; count != 0u; --count)
                                scanline[(x++) * 4u + component] = *next++;
                    }
            }
            else
            {
                // flat
                if (end - next < static_cast<std::ptrdiff_t>(scanline.size() - 4u))
                    return {};
                std::copy(std::begin(header), std::end(header), scanline.begin());
                std::copy(next, next + (scanline.size() - 4u), scanline.begin() + 4);
                next += scanline.size() - 4u;
            }
            for (std::uint32_t x = 0u; x < width; ++x)
            {
                auto const* rgbe = &scanline[x * 4u];
                float const scale = rgbe[3] != 0u ? std::ldexp(1.0f, static_cast<int>(rgbe[3]) - (128 + 8)) : 0.0f;
                auto* pixel = &result.pixels[(static_cast<std::size_t>(y) * width + x) * 4u];
                pixel[0] = (static_cast<float>(rgbe[0]) + 0.5f) * scale;
                pixel[1] = (static_cast<float>(rgbe[1]) + 0.5f) * scale;
                pixel[2] = (static_cast<float>(rgbe[2]) + 0.5f) * scale;
                pixel[3] = 1.0f;
            }
        }
        return result;
    }

    std::optional<sky_image> load_radiance_hdr(std::string const& aFile)
    {
        std::ifstream input{ aFile, std::ios::binary };
        if (!input)
            return {};
        std::vector<char> const data{ std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{} };
        return load_radiance_hdr(data.data(), data.size());
    }

    std::optional<sky> sky_of(level const& aLevel)
    {
        auto const& model = aLevel.model();
        if (model.active_scene() == neogfx::scene_graph::invalid_index)
            return {};
        for (auto root : model.scene(model.active_scene()).nodes())
        {
            auto const component = neogfx::game::find_scene_component(model.node(root), "sky");
            if (!component || component->text("hdr").empty())
                continue;
            std::filesystem::path file{ component->text("hdr") };
            if (file.is_relative() && !aLevel.uri().empty())
                file = std::filesystem::absolute(std::filesystem::path{ aLevel.uri() }).parent_path() / file;
            return sky{ file.lexically_normal().string(), std::clamp(component->number("blur", 0.0), 0.0, 1.0), component->number("intensity", 1.0) };
        }
        return {};
    }

    sky_loader::sky_loader(level const& aLevel) :
        iSky{ sky_of(aLevel) }
    {
        if (iSky)
            iImage = std::async(std::launch::async, [file = iSky->file]() { return load_radiance_hdr(file); });
        else
            iDone = true;
    }

    bool sky_loader::has_sky() const
    {
        return iSky.has_value();
    }

    bool sky_loader::apply_when_ready(neogfx::scene_graph_canvas& aCanvas)
    {
        if (iDone)
            return true;
        if (iImage.wait_for(std::chrono::seconds{ 0 }) != std::future_status::ready)
            return false;
        iDone = true;
        auto const image = iImage.get();
        if (!image)
        {
            neogfx::service<neogfx::debug::logger>() << "neogames::scene::sky_loader: cannot read sky '" << iSky->file << "'" << std::endl;
            return true;
        }
        // n.b. the physically based shader is the default shader program's (shared by all physically based drawing)
        auto& pbr = neogfx::service<neogfx::i_rendering_engine>().default_shader_program().pbr_shader();
        pbr.set_environment(image->extents, image->pixels.data(), iSky->intensity);
        pbr.set_background_texture(image->extents, image->pixels.data());
        aCanvas.set_environment_background(neogfx::pbr_background_source::Texture, iSky->blur);
        aCanvas.update();
        return true;
    }
}
