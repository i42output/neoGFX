/*
neogfx C++ App/Game Engine - Examples - Games - Hover Racer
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

#include <hover_racer/race_view.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <sstream>
#include <iomanip>
#include <array>

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/hid/i_game_controllers.hpp>

#include <hover_racer/animal_print.hpp>

namespace hover_racer
{
    namespace sg = ng::scene_graph;

    namespace
    {
        // flat shaded triangles (each with its own vertices and face normal) in world (or model) space
        struct mesh_builder
        {
            std::vector<ng::vec3f> positions;
            std::vector<ng::vec3f> normals;
            std::vector<ng::vec2f> texCoords;
            std::vector<std::uint32_t> indices;
            // texture coordinates (box mapped: projected along each face's dominant axis) repeating every so many metres
            // from an origin
            std::optional<scalar> textureRepeat;
            vec3 textureOrigin;

            // wound counter-clockwise seen from aOutward (so it survives back face culling)
            void triangle(vec3 a, vec3 b, vec3 c, vec3 const& aOutward)
            {
                auto normal = (b - a).cross(c - a);
                if (normal.magnitude() < 1e-12)
                    return;
                if (normal.dot(aOutward) < 0.0)
                {
                    std::swap(b, c);
                    normal = -normal;
                }
                normal = normal.normalized();
                auto const base = static_cast<std::uint32_t>(positions.size());
                for (auto const& v : { a, b, c })
                {
                    positions.push_back(v.as<float>());
                    normals.push_back(normal.as<float>());
                    if (textureRepeat)
                    {
                        auto const nx = std::abs(normal.x);
                        auto const ny = std::abs(normal.y);
                        auto const nz = std::abs(normal.z);
                        auto const o = v - textureOrigin;
                        auto const uv = (ny >= nx && ny >= nz) ? ng::vec2{ o.x, o.z } : (nx >= nz) ? ng::vec2{ o.z, o.y } : ng::vec2{ o.x, o.y };
                        texCoords.push_back((uv / *textureRepeat).as<float>());
                    }
                }
                indices.insert(indices.end(), { base, base + 1u, base + 2u });
            }
            // a, b, c, d in order around the quad
            void quad(vec3 const& a, vec3 const& b, vec3 const& c, vec3 const& d, vec3 const& aOutward)
            {
                triangle(a, b, c, aOutward);
                triangle(a, c, d, aOutward);
            }
            // a box from its centre and three (orthogonal) half extent vectors
            void box(vec3 const& aCentre, vec3 const& aX, vec3 const& aY, vec3 const& aZ)
            {
                auto face = [&](vec3 const& n, vec3 const& u, vec3 const& v)
                {
                    auto const c = aCentre + n;
                    quad(c - u - v, c + u - v, c + u + v, c - u + v, n);
                };
                face(aX, aY, aZ);
                face(-aX, aY, aZ);
                face(aY, aX, aZ);
                face(-aY, aX, aZ);
                face(aZ, aX, aY);
                face(-aZ, aX, aY);
            }
            // an axis aligned box standing on aBase
            void column(vec3 const& aBase, scalar aHalfX, scalar aHalfZ, scalar aHeight)
            {
                box(aBase + vec3{ 0.0, aHeight / 2.0, 0.0 }, vec3{ aHalfX, 0.0, 0.0 }, vec3{ 0.0, aHeight / 2.0, 0.0 }, vec3{ 0.0, 0.0, aHalfZ });
            }
        };

        sg::index add_material(ng::scene_graph_3d& aGraph, ng::color const& aColor, std::string const& aName, std::optional<vec3> const& aEmissive = {})
        {
            auto const material = aGraph.add_material(aColor, false, aName);
            aGraph.material(material).pbr_metallic_roughness().set_metallic_factor(0.4);
            aGraph.material(material).pbr_metallic_roughness().set_roughness_factor(0.45);
            if (aEmissive)
                aGraph.material(material).set_emissive_factor(*aEmissive);
            return material;
        }

        sg::index add_mesh(ng::scene_graph_3d& aGraph, std::string const& aName)
        {
            sg::mesh newMesh;
            newMesh.set_name(aName);
            return aGraph.add(newMesh);
        }

        // as scene_graph_3d::add_box does for each face: positions, normals and indices
        void add_primitive(ng::scene_graph_3d& aGraph, sg::index aMesh, mesh_builder const& aBuilder, sg::index aMaterial)
        {
            if (aBuilder.indices.empty())
                return;
            sg::mesh_primitive primitive;
            primitive.attributes().set_attribute(sg::vertex_attribute::POSITION, aGraph.add_positions(aBuilder.positions));
            primitive.attributes().set_attribute(sg::vertex_attribute::NORMAL, aGraph.add_normals(aBuilder.normals));
            if (!aBuilder.texCoords.empty())
                primitive.attributes().set_attribute(sg::vertex_attribute::TEXCOORD_0, aGraph.add_tex_coords(aBuilder.texCoords));
            primitive.set_indices(aGraph.add_indices(aBuilder.indices));
            primitive.set_material(aMaterial);
            aGraph.mesh(aMesh).primitives().push_back(primitive);
        }

        // neon: lit by itself
        vec3 glow(ng::color const& aColor, scalar aIntensity = 0.85)
        {
            return vec3{ aColor.red<scalar>(), aColor.green<scalar>(), aColor.blue<scalar>() } * aIntensity;
        }

        // building facades, in window modules (each FacadeModule metres square: a window's width and a storey's height): a
        // module's base colour and metallic (blue) and roughness (green), and a map of LitModules x LitModules modules' lit
        // windows at night (emissive; its own scale: see i_texture_reference::transform), at least as wide and tall as any
        // tower, so that no pattern of lit windows repeats on a tower. RGBA, the first module at the bottom left (as box
        // mapped from a tower's corner, see mesh_builder).
        constexpr scalar FacadeModule = 3.0;
        constexpr std::uint32_t LitModules = 192u;

        enum class facade_style
        {
            CurtainWall,    // glass between slim mullions and the floor slabs
            Ribbon,         // bands of glass above concrete spandrels
            Punched         // windows set in stone
        };

        struct facade_rgb
        {
            scalar r;
            scalar g;
            scalar b;
        };

        // a point (aU, aV: 0 to 1 across the module) of a module: its base colour (grained by aGrain) and material ((unused),
        // roughness, metallic); whether it is glass
        bool facade_at(facade_style aStyle, scalar aU, scalar aV, scalar aGrain, facade_rgb& aColor, facade_rgb& aMaterial)
        {
            switch (aStyle)
            {
            case facade_style::CurtainWall:
            default:
            {
                bool const glass = aU > 0.05 && aU < 0.95 && aV > 0.14 && aV < 0.97;
                aColor = glass ? facade_rgb{ 0x6A, 0x88, 0xA2 } : facade_rgb{ 0x3A + aGrain, 0x3F + aGrain, 0x46 + aGrain };
                aMaterial = glass ? facade_rgb{ 0.0, 0.05, 0.95 } : facade_rgb{ 0.0, 0.45, 0.7 };
                return glass;
            }
            case facade_style::Ribbon:
            {
                bool const band = aV > 0.42 && aV < 0.96;
                bool const mullion = aU < 0.03 || aU > 0.97;
                bool const glass = band && !mullion;
                aColor = glass ? facade_rgb{ 0x5A, 0x6E, 0x70 } : band ? facade_rgb{ 0x50, 0x55, 0x5A } : facade_rgb{ 0xB4 + aGrain, 0xB2 + aGrain, 0xAC + aGrain };
                aMaterial = glass ? facade_rgb{ 0.0, 0.07, 0.85 } : band ? facade_rgb{ 0.0, 0.4, 0.8 } : facade_rgb{ 0.0, 0.85, 0.0 };
                return glass;
            }
            case facade_style::Punched:
            {
                bool const opening = aU > 0.24 && aU < 0.76 && aV > 0.28 && aV < 0.86;
                bool const frame = opening && (aU < 0.28 || aU > 0.72 || aV < 0.32 || aV > 0.82 || std::abs(aU - 0.5) < 0.015);
                bool const glass = opening && !frame;
                aColor = glass ? facade_rgb{ 0x40, 0x4C, 0x56 } : frame ? facade_rgb{ 0x3C, 0x3C, 0x3E } : facade_rgb{ 0xC2 + aGrain, 0xB6 + aGrain, 0xA4 + aGrain };
                aMaterial = glass ? facade_rgb{ 0.0, 0.08, 0.7 } : frame ? facade_rgb{ 0.0, 0.5, 0.5 } : facade_rgb{ 0.0, 0.9, 0.0 };
                return glass;
            }
            }
        }

        void put_texel(std::vector<std::uint8_t>& aImage, std::uint32_t aSize, std::uint32_t x, std::uint32_t y, facade_rgb const& aColor)
        {
            // (y up: row 0 of the image is at the top)
            auto* pixel = &aImage[(static_cast<std::size_t>(aSize - 1u - y) * aSize + x) * 4u];
            pixel[0] = static_cast<std::uint8_t>(std::clamp(aColor.r, 0.0, 255.0));
            pixel[1] = static_cast<std::uint8_t>(std::clamp(aColor.g, 0.0, 255.0));
            pixel[2] = static_cast<std::uint8_t>(std::clamp(aColor.b, 0.0, 255.0));
            pixel[3] = 0xFFu;
        }

        // one module (aSize x aSize): its base colour and metallic-roughness
        std::pair<std::vector<std::uint8_t>, std::vector<std::uint8_t>> generate_facade(facade_style aStyle, std::uint32_t aSize, std::uint32_t aSeed)
        {
            std::mt19937 random{ aSeed };
            std::uniform_real_distribution<scalar> grain{ -5.0, 5.0 };
            std::pair<std::vector<std::uint8_t>, std::vector<std::uint8_t>> result;
            result.first.assign(static_cast<std::size_t>(aSize) * aSize * 4u, 0u);
            result.second.assign(static_cast<std::size_t>(aSize) * aSize * 4u, 0u);
            for (std::uint32_t y = 0u; y < aSize; ++y)
                for (std::uint32_t x = 0u; x < aSize; ++x)
                {
                    facade_rgb color{};
                    facade_rgb material{};
                    facade_at(aStyle, (x + 0.5) / aSize, (y + 0.5) / aSize, grain(random), color, material);
                    put_texel(result.first, aSize, x, y, color);
                    put_texel(result.second, aSize, x, y, facade_rgb{ 0.0, material.g * 255.0, material.b * 255.0 });
                }
            return result;
        }

        // LitModules x LitModules modules (each aCell x aCell): the lit windows' glass (emissive)
        std::vector<std::uint8_t> generate_lit_windows(facade_style aStyle, std::uint32_t aCell, std::uint32_t aSeed)
        {
            std::mt19937 random{ aSeed };
            std::uniform_real_distribution<scalar> uniform{ 0.0, 1.0 };
            auto const size = aCell * LitModules;
            // the window's light (if lit): offices are lit by the floor, homes by the window
            std::vector<std::optional<facade_rgb>> lights(static_cast<std::size_t>(LitModules) * LitModules);
            for (std::uint32_t floor = 0u; floor < LitModules; ++floor)
            {
                bool const floorLit = uniform(random) < 0.45;
                for (std::uint32_t column = 0u; column < LitModules; ++column)
                {
                    bool const lit = aStyle == facade_style::Punched ? uniform(random) < 0.35 : floorLit && uniform(random) < 0.85;
                    if (!lit)
                        continue;
                    auto const kind = uniform(random);
                    auto const brightness = 160.0 + 95.0 * uniform(random);
                    facade_rgb const warm{ 1.0, 0.82, 0.55 };
                    facade_rgb const cool{ 0.82, 0.92, 1.0 };
                    facade_rgb const white{ 1.0, 0.97, 0.9 };
                    auto const& light = kind < 0.45 ? warm : kind < 0.75 ? white : cool;
                    lights[floor * LitModules + column] = facade_rgb{ light.r * brightness, light.g * brightness, light.b * brightness };
                }
            }
            // where in a module is glass
            std::vector<bool> glass(static_cast<std::size_t>(aCell) * aCell);
            for (std::uint32_t y = 0u; y < aCell; ++y)
                for (std::uint32_t x = 0u; x < aCell; ++x)
                {
                    facade_rgb color{};
                    facade_rgb material{};
                    glass[y * aCell + x] = facade_at(aStyle, (x + 0.5) / aCell, (y + 0.5) / aCell, 0.0, color, material);
                }
            std::vector<std::uint8_t> result(static_cast<std::size_t>(size) * size * 4u, 0u);
            for (std::uint32_t y = 0u; y < size; ++y)
                for (std::uint32_t x = 0u; x < size; ++x)
                {
                    auto const& light = lights[(y / aCell) * LitModules + x / aCell];
                    put_texel(result, size, x, y, light && glass[(y % aCell) * aCell + x % aCell] ? *light : facade_rgb{ 0.0, 0.0, 0.0 });
                }
            return result;
        }

        struct livery
        {
            ng::color hull;
            ng::color trim;
            ng::color engine;
            // the hull's (colourised) animal print
            animal_print print;
            print_colors printColors;
        };

        std::array<livery, 8> const sLiveries =
        { {
            { ng::color{ 0x20, 0x9C, 0xFF }, ng::color{ 0x0C, 0x2A, 0x55 }, ng::color{ 0x7F, 0xF6, 0xFF },   // YOU
                animal_print::Tiger, { { 0x20, 0x9C, 0xFF }, { 0x06, 0x0B, 0x24 }, { 0x9F, 0xF6, 0xFF } } },
            { ng::color{ 0xFF, 0x2E, 0x88 }, ng::color{ 0x4A, 0x0B, 0x2A }, ng::color{ 0xFF, 0x9C, 0xD0 },   // NOVA
                animal_print::Leopard, { { 0xFF, 0x2E, 0x88 }, { 0x2A, 0x06, 0x30 }, { 0xFF, 0xA8, 0xD8 } } },
            { ng::color{ 0xFF, 0x8A, 0x1F }, ng::color{ 0x50, 0x25, 0x06 }, ng::color{ 0xFF, 0xD0, 0x60 },   // VEGA
                animal_print::Giraffe, { { 0xFF, 0xE6, 0xB0 }, { 0xFF, 0x7A, 0x10 }, { 0xC0, 0x3A, 0x00 } } },
            { ng::color{ 0x3C, 0xF0, 0x7A }, ng::color{ 0x0D, 0x45, 0x22 }, ng::color{ 0xA8, 0xFF, 0xC8 },   // KESTREL
                animal_print::Snake, { { 0x1F, 0xA0, 0x50 }, { 0x04, 0x20, 0x10 }, { 0xB8, 0xFF, 0x4A } } },
            { ng::color{ 0x9A, 0x5C, 0xFF }, ng::color{ 0x2A, 0x14, 0x52 }, ng::color{ 0xD0, 0xB0, 0xFF },   // ONYX
                animal_print::Zebra, { { 0xF2, 0xEC, 0xFF }, { 0x5A, 0x1E, 0xC8 }, { 0xC8, 0xB0, 0xFF } } },
            { ng::color{ 0xFF, 0xE0, 0x3A }, ng::color{ 0x4D, 0x42, 0x08 }, ng::color{ 0xFF, 0xF6, 0xB0 },   // RAZOR
                animal_print::Cheetah, { { 0xFF, 0xD8, 0x2A }, { 0x1A, 0x10, 0x02 }, { 0xFF, 0x9A, 0x20 } } },
            { ng::color{ 0xE8, 0xEC, 0xF4 }, ng::color{ 0x3A, 0x3E, 0x4A }, ng::color{ 0xC8, 0xE8, 0xFF },   // HALO
                animal_print::Cow, { { 0xF4, 0xF8, 0xFF }, { 0x10, 0x18, 0x30 }, { 0x60, 0xD8, 0xFF } } },
            { ng::color{ 0xFF, 0x3B, 0x30 }, ng::color{ 0x4A, 0x0E, 0x0B }, ng::color{ 0xFF, 0xB0, 0x80 },   // ZENITH
                animal_print::Tiger, { { 0xFF, 0x3B, 0x30 }, { 0x14, 0x02, 0x02 }, { 0xFF, 0xB0, 0x80 } } }
        } };

        // a Radiance RGBE (.hdr) panorama ("-Y height +X width", flat or run length encoded scanlines) as linear RGBA
        // floats, row 0 at the top (as gui_test_app loads them, but from memory)
        bool load_radiance_hdr(void const* aData, std::size_t aSize, ng::size_u32& aExtents, std::vector<float>& aPixels)
        {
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
                return false;
            while (read_line(line) && !line.empty())
                if (line.rfind("FORMAT=", 0) == 0 && line != "FORMAT=32-bit_rle_rgbe")
                    return false;
            std::string yAxis, xAxis;
            std::uint32_t height = 0u, width = 0u;
            if (!read_line(line) || !(std::istringstream{ line } >> yAxis >> height >> xAxis >> width) ||
                yAxis != "-Y" || xAxis != "+X" || width == 0u || height == 0u)
                return false;
            aExtents = ng::size_u32{ width, height };
            aPixels.resize(static_cast<std::size_t>(width) * height * 4u);
            std::vector<std::uint8_t> scanline(static_cast<std::size_t>(width) * 4u);
            for (std::uint32_t y = 0u; y < height; ++y)
            {
                if (end - next < 4)
                    return false;
                std::uint8_t const header[4] = { next[0], next[1], next[2], next[3] };
                next += 4;
                if (width >= 8u && width < 32768u && header[0] == 2u && header[1] == 2u && static_cast<std::uint32_t>((header[2] << 8u) | header[3]) == width)
                {
                    // run length encoded: each component in turn
                    for (std::uint32_t component = 0u; component < 4u; ++component)
                        for (std::uint32_t x = 0u; x < width;)
                        {
                            if (next == end)
                                return false;
                            std::uint32_t count = *next++;
                            bool const run = count > 128u;
                            if (run)
                                count -= 128u;
                            if (count == 0u || x + count > width || end - next < (run ? 1 : static_cast<std::ptrdiff_t>(count)))
                                return false;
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
                        return false;
                    std::copy(std::begin(header), std::end(header), scanline.begin());
                    std::copy(next, next + (scanline.size() - 4u), scanline.begin() + 4);
                    next += scanline.size() - 4u;
                }
                for (std::uint32_t x = 0u; x < width; ++x)
                {
                    auto const* rgbe = &scanline[x * 4u];
                    float const scale = rgbe[3] != 0u ? std::ldexp(1.0f, static_cast<int>(rgbe[3]) - (128 + 8)) : 0.0f;
                    auto* pixel = &aPixels[(static_cast<std::size_t>(y) * width + x) * 4u];
                    pixel[0] = (static_cast<float>(rgbe[0]) + 0.5f) * scale;
                    pixel[1] = (static_cast<float>(rgbe[1]) + 0.5f) * scale;
                    pixel[2] = (static_cast<float>(rgbe[2]) + 0.5f) * scale;
                    pixel[3] = 1.0f;
                }
            }
            return true;
        }

        // for reflections (the PBR shader's environment, not the background): below the horizon, a hazy lit city (the colour
        // just above the horizon, from 85% of it at the horizon to 40% at 30 degrees below it); otherwise mirror like glass
        // shows (at its viewer's height) an abrupt horizon: the sky above it, and the panorama's far darker ground below
        std::vector<float> with_city_below_horizon(ng::size_u32 const& aExtents, std::vector<float> aPixels)
        {
            auto const width = aExtents.cx;
            auto const height = aExtents.cy;
            auto elevation = [&](std::uint32_t aRow) { return 90.0 - (aRow + 0.5) * 180.0 / height; };
            // the horizon's colour, per column (the rows to 3 degrees above it)
            std::vector<std::array<double, 3>> horizon(width, std::array<double, 3>{});
            std::uint32_t horizonRows = 0u;
            for (std::uint32_t row = 0u; row < height; ++row)
            {
                if (elevation(row) <= 0.0 || elevation(row) > 3.0)
                    continue;
                ++horizonRows;
                for (std::uint32_t column = 0u; column < width; ++column)
                    for (std::size_t channel = 0u; channel < 3u; ++channel)
                        horizon[column][channel] += aPixels[(static_cast<std::size_t>(row) * width + column) * 4u + channel];
            }
            if (horizonRows == 0u)
                return aPixels;
            for (std::uint32_t row = 0u; row < height; ++row)
            {
                if (elevation(row) >= 0.0)
                    continue;
                auto const fraction = 0.85 - 0.45 * std::min(-elevation(row) / 30.0, 1.0);
                for (std::uint32_t column = 0u; column < width; ++column)
                    for (std::size_t channel = 0u; channel < 3u; ++channel)
                        aPixels[(static_cast<std::size_t>(row) * width + column) * 4u + channel] =
                            static_cast<float>(horizon[column][channel] / horizonRows * fraction);
            }
            return aPixels;
        }

        // the scenery's colours by the time of day (see race_view::time_of_day)
        struct palette
        {
            ng::color background;   // (behind the sky, if it isn't drawn)
            ng::color deck;
            ng::color deckPanel;
            ng::color underside;
            ng::color wall;
            ng::color gantry;
            ng::color pillar;
            ng::color ground;
            ng::color grid;
            scalar gridGlow;
            // the facades' tints (see facade_style)
            std::array<ng::color, 3> towers;
            // how brightly the lit windows glow
            scalar windowGlow;
            // how brightly the neon (rails, lines, arches, pads, tower tops) glows
            scalar neon;
            // the directional light's (the sun's or the moon's) radiance and direction (towards it; as in the sky)
            vec3 light;
            vec3 sun;
            std::string sky;
            // (and any water's: see track::water)
            ng::color water;
        };

        palette const sNight
        {
            ng::color{ 0x05, 0x06, 0x14 },
            ng::color{ 0x1B, 0x1F, 0x30 }, ng::color{ 0x22, 0x27, 0x3C }, ng::color{ 0x14, 0x16, 0x22 }, ng::color{ 0x34, 0x3A, 0x55 },
            ng::color{ 0x2A, 0x2E, 0x40 }, ng::color{ 0x24, 0x28, 0x38 }, ng::color{ 0x07, 0x08, 0x16 },
            ng::color{ 0x18, 0x3A, 0x80 }, 0.6,
            { ng::color{ 0x70, 0x78, 0x90 }, ng::color{ 0x74, 0x78, 0x88 }, ng::color{ 0x7C, 0x76, 0x74 } },
            1.0,
            1.0,
            vec3{ 1.0, 1.1, 1.3 },
            vec3{ -0.4, 0.8, 0.45 },
            ":/hover_racer/resources/neogfx_night.hdr",
            ng::color{ 0x03, 0x08, 0x10 }
        };

        palette const sDay
        {
            ng::color{ 0x8F, 0xB0, 0xD8 },
            ng::color{ 0x3C, 0x40, 0x48 }, ng::color{ 0x45, 0x4A, 0x54 }, ng::color{ 0x2E, 0x31, 0x38 }, ng::color{ 0xB8, 0xBE, 0xC8 },
            ng::color{ 0x6A, 0x70, 0x80 }, ng::color{ 0x9A, 0xA0, 0xAA }, ng::color{ 0x5A, 0x5C, 0x50 },
            ng::color{ 0x74, 0x78, 0x6C }, 0.0,
            { ng::color{ 0xF0, 0xF4, 0xFF }, ng::color{ 0xFF, 0xFF, 0xFF }, ng::color{ 0xF8, 0xF4, 0xF0 } },
            0.0,
            0.35,
            vec3{ 2.8, 2.8, 2.8 },
            vec3{ -0.4, 0.8, 0.45 },
            ":/hover_racer/resources/neogfx_outdoor.hdr",
            ng::color{ 0x14, 0x30, 0x3C }
        };

        // the sun low (15 and 12 degrees up): its light (as by day) through more air, so dimmer and warmer; low enough to be
        // reflected, from the track, by glass facing it
        palette const sMorning
        {
            ng::color{ 0x9C, 0xB4, 0xCC },
            ng::color{ 0x3C, 0x40, 0x48 }, ng::color{ 0x45, 0x4A, 0x54 }, ng::color{ 0x2E, 0x31, 0x38 }, ng::color{ 0xB8, 0xBE, 0xC8 },
            ng::color{ 0x6A, 0x70, 0x80 }, ng::color{ 0x9A, 0xA0, 0xAA }, ng::color{ 0x5A, 0x5C, 0x50 },
            ng::color{ 0x74, 0x78, 0x6C }, 0.0,
            { ng::color{ 0xF0, 0xF4, 0xFF }, ng::color{ 0xFF, 0xFF, 0xFF }, ng::color{ 0xF8, 0xF4, 0xF0 } },
            0.0,
            0.35,
            vec3{ 2.25, 1.92, 1.29 },
            vec3{ 0.823, 0.259, 0.506 },
            ":/hover_racer/resources/neogfx_morning.hdr",
            ng::color{ 0x14, 0x30, 0x3C }
        };

        palette const sEvening
        {
            ng::color{ 0xA8, 0xA8, 0xB0 },
            ng::color{ 0x3C, 0x40, 0x48 }, ng::color{ 0x45, 0x4A, 0x54 }, ng::color{ 0x2E, 0x31, 0x38 }, ng::color{ 0xB8, 0xBE, 0xC8 },
            ng::color{ 0x6A, 0x70, 0x80 }, ng::color{ 0x9A, 0xA0, 0xAA }, ng::color{ 0x5A, 0x5C, 0x50 },
            ng::color{ 0x74, 0x78, 0x6C }, 0.0,
            { ng::color{ 0xF0, 0xF4, 0xFF }, ng::color{ 0xFF, 0xFF, 0xFF }, ng::color{ 0xF8, 0xF4, 0xF0 } },
            0.35,
            0.6,
            vec3{ 1.86, 1.50, 0.88 },
            vec3{ -0.608, 0.208, -0.767 },
            ":/hover_racer/resources/neogfx_evening.hdr",
            ng::color{ 0x14, 0x30, 0x3C }
        };

        // by race_view::time_of_day
        std::array<palette const*, 4> const sPalettes{ &sMorning, &sDay, &sEvening, &sNight };
        std::array<char const*, 4> const sTimeNames{ "MORNING", "NOON", "EVENING", "NIGHT" };
        // by race_view::physics_model
        std::array<char const*, 6> const sPhysicsNames{ "HOVER RACER", "NEOGFX", "JOLT", "BULLET", "PHYSX", "BOX3D" };
        std::array<char const*, 6> const sPhysicsDescriptions
        {
            "the race's own track relative integration",
            "crafts are neoGFX rigid bodies: simple_physics_3d, collision_detector_3d",
            "crafts are Jolt Physics rigid bodies (jolt_physics_3d): it moves them and resolves their collisions",
            "crafts are Bullet rigid bodies (bullet_physics_3d): it moves them and resolves their collisions",
            "crafts are NVIDIA PhysX rigid bodies (physx_physics_3d): it moves them and resolves their collisions",
            "crafts are Box3D rigid bodies (box3d_physics_3d): it moves them and resolves their collisions"
        };

        std::string format_time(scalar aSeconds)
        {
            auto const totalMs = static_cast<std::int64_t>(std::round(std::max(aSeconds, 0.0) * 1000.0));
            std::ostringstream text;
            text << totalMs / 60000 << ':' << std::setfill('0') << std::setw(2) << (totalMs / 1000) % 60 << '.' << std::setw(3) << totalMs % 1000;
            return text.str();
        }

        std::string ordinal(std::size_t aPosition)
        {
            switch (aPosition)
            {
            case 1: return "1st";
            case 2: return "2nd";
            case 3: return "3rd";
            default: return std::to_string(aPosition) + "th";
            }
        }
    }

    race_view::race_view(ng::i_layout& aLayout) :
        ng::scene_graph_canvas{ aLayout },
        iRace{ iTrack }
    {
        set_size_policy(ng::size_constraint::Expanding);
        set_mouse_camera_control(false);
        set_lighting_model(ng::scene_lighting::PhysicallyBased);
        // shadows from the sun or moon (a setting; physically based shading only)
        set_shadow_mode(iShadowMode);
        apply_time_of_day();

        // (Audiowide is loaded from the example's resources by main)
        iSmallFont.emplace("Audiowide", "Regular", 11.0);
        iFont.emplace("Audiowide", "Regular", 16.0);
        iLargeFont.emplace("Audiowide", "Regular", 28.0);
        iHugeFont.emplace("Audiowide", "Regular", 72.0);

        build_scene();

        // the menu, over a demo race
        start_demo();

        // the scene is posed as each frame is rendered; the timer just requests frames
        Animating([this]() { animate(); });
        Painted([this](ng::i_graphics_context& aGc)
        {
            paint_hud(aGc);
            if (iStatistics)
                paint_statistics(aGc);
        });
        iFrameTimer.emplace(*this, [this](ng::widget_timer& aTimer)
        {
            if (iQuitRequested)
            {
                // (not while painting)
                iQuitRequested = false;
                ng::service<ng::i_app>().quit(0);
                return;
            }
            aTimer.again();
            update();
        }, std::chrono::milliseconds{ 1 });
    }

    race_view::~race_view()
    {
        iFrameTimer.reset();
    }

    void race_view::apply_time_of_day()
    {
        auto const& p = *sPalettes[static_cast<std::size_t>(iTimeOfDay)];
        set_background_color(p.background);
        // the sun or moon and the sky: the PBR shader's directional light and environment (image based lighting), the
        // sky also drawn as the background
        // n.b. the PBR shader is the default shader program's (shared by all PBR drawing)
        auto& pbr = ng::service<ng::i_rendering_engine>().default_shader_program().pbr_shader();
        pbr.set_pbr_light_radiance(p.light);
        set_light_direction(p.sun);
        auto const sky = ng::service<ng::i_resource_manager>().load_resource(p.sky);
        ng::size_u32 skyExtents;
        std::vector<float> skyPixels;
        if (sky->available() && load_radiance_hdr(sky->cdata(), sky->size(), skyExtents, skyPixels))
        {
            pbr.set_environment(skyExtents, with_city_below_horizon(skyExtents, skyPixels).data());
            pbr.set_background_texture(skyExtents, skyPixels.data());
            set_environment_background(ng::pbr_background_source::Texture);
        }
    }

    void race_view::set_time_of_day(time_of_day aTime)
    {
        iTimeOfDay = aTime;
        apply_time_of_day();
        // (the race, or the demo, carries on)
        build_scene();
    }

    void race_view::set_track(hover_racer::track::layout aLayout)
    {
        // n.b. in place: the race refers to it
        iTrack = hover_racer::track{ aLayout };
        build_scene();
        // (a race paused in the menus can't carry on on another track)
        iSuspended = false;
        start_demo();
    }

    void race_view::build_scene()
    {
        iGraph = std::make_shared<ng::scene_graph_3d>();
        iCraftNodes.clear();
        iCameraEye = std::nullopt;
        build_track();
        build_scenery();
        build_crafts();
        auto& g = *iGraph;
        vec3 const eye{ 0.0, 30.0, 60.0 };
        iCameraNode = g.add_node("camera", eye, ng::scene_graph_3d::look_at(eye, vec3{}));
        g.node(iCameraNode).set_camera(g.add_perspective_camera(ng::to_rad(62.0), 1.0, 14000.0, "camera"));
        std::vector<sg::index> roots;
        for (sg::index n = 0u; n < g.node_count(); ++n)
        {
            // root nodes are those that are nobody's child
            bool child = false;
            for (sg::index p = 0u; p < g.node_count() && !child; ++p)
                for (auto c : g.node(p).children())
                    child = child || (c == n);
            if (!child)
                roots.push_back(n);
        }
        g.add_scene("race", roots);
        g.touch();
        set_graph(iGraph);
        set_camera_node(iCameraNode);
    }

    void race_view::build_track()
    {
        auto& g = *iGraph;
        auto const& p = *sPalettes[static_cast<std::size_t>(iTimeOfDay)];
        auto neon = [&](ng::color const& aColor, scalar aIntensity = 0.85) { return glow(aColor, aIntensity * p.neon); };
        auto const& samples = iTrack.samples();
        auto const n = samples.size();
        scalar const hw = iTrack.half_width();
        scalar const wallHeight = 1.3;
        scalar const wallThickness = 0.6;
        scalar const deckThickness = 1.2;

        auto const trackMesh = add_mesh(g, "circuit");
        ng::color const cyan{ 0x00, 0xE5, 0xFF };
        ng::color const magenta{ 0xFF, 0x2B, 0xD6 };
        ng::color const amber{ 0xFF, 0xB0, 0x20 };
        ng::color const line{ 0x40, 0x90, 0xC0 };
        ng::color const dash{ 0x70, 0x78, 0x90 };
        auto const deckMaterialA = add_material(g, p.deck, "deck");
        auto const deckMaterialB = add_material(g, p.deckPanel, "deck panel");
        auto const undersideMaterial = add_material(g, p.underside, "deck underside");
        auto const wallMaterial = add_material(g, p.wall, "wall");
        auto const railMaterialA = add_material(g, cyan, "rail (cyan)", neon(cyan));
        auto const railMaterialB = add_material(g, magenta, "rail (magenta)", neon(magenta));
        auto const edgeLineMaterial = add_material(g, line, "edge line", neon(line, 0.5));
        auto const centreLineMaterial = add_material(g, dash, "centre line", neon(dash, 0.3));

        auto edge = [](hover_racer::track::frame const& f, scalar aX, scalar aHeight) { return f.position + f.right * aX + f.up * aHeight; };
        // the circuit is built in sections so that no one primitive (entity) is too large
        std::size_t const sectionLength = 200;
        for (std::size_t section = 0; section < n; section += sectionLength)
        {
            mesh_builder deckA, deckB, underside, walls, railA, railB, edgeLines, centreDashes;
            for (std::size_t i = section; i < std::min(section + sectionLength, n); ++i)
            {
                auto const& a = samples[i];
                auto const& b = samples[(i + 1) % n];
                // deck, in 10m panels, with its edge lines and centre dashes as strips of it (rather than laid over it: coincident
                // surfaces fight in the depth buffer at a distance)
                auto& panel = ((i / 5) % 2 == 0 ? deckA : deckB);
                std::array<scalar, 8> const strips{ -hw, -(hw - 0.6), -(hw - 1.0), -0.15, 0.15, hw - 1.0, hw - 0.6, hw };
                for (std::size_t strip = 0; strip + 1 < strips.size(); ++strip)
                {
                    auto& surface = (strip == 1 || strip == 5) ? edgeLines : (strip == 3 && i % 7 < 3) ? centreDashes : panel;
                    surface.quad(edge(a, strips[strip], 0.0), edge(a, strips[strip + 1], 0.0), edge(b, strips[strip + 1], 0.0), edge(b, strips[strip], 0.0), a.up);
                }
                // underside (seen from the underpass and below the elevated sections)
                scalar const outer = hw + wallThickness;
                underside.quad(edge(a, -outer, -deckThickness), edge(a, outer, -deckThickness), edge(b, outer, -deckThickness), edge(b, -outer, -deckThickness), -a.up);
                for (scalar side : { -1.0, 1.0 })
                {
                    auto const inward = a.right * -side;
                    // inner face (with a neon rail along it, alternating colour every 40m), top and outer face of the wall
                    auto& rail = ((i / 20) % 2 == 0 ? railA : railB);
                    std::array<scalar, 4> const bands{ 0.0, 0.8, 1.15, wallHeight };
                    for (std::size_t band = 0; band + 1 < bands.size(); ++band)
                        (band == 1 ? rail : walls).quad(edge(a, side * hw, bands[band]), edge(a, side * hw, bands[band + 1]), edge(b, side * hw, bands[band + 1]), edge(b, side * hw, bands[band]), inward);
                    walls.quad(edge(a, side * hw, wallHeight), edge(a, side * outer, wallHeight), edge(b, side * outer, wallHeight), edge(b, side * hw, wallHeight), a.up);
                    walls.quad(edge(a, side * outer, -deckThickness), edge(a, side * outer, wallHeight), edge(b, side * outer, wallHeight), edge(b, side * outer, -deckThickness), -inward);
                }
            }
            add_primitive(g, trackMesh, deckA, deckMaterialA);
            add_primitive(g, trackMesh, deckB, deckMaterialB);
            add_primitive(g, trackMesh, underside, undersideMaterial);
            add_primitive(g, trackMesh, walls, wallMaterial);
            add_primitive(g, trackMesh, railA, railMaterialA);
            add_primitive(g, trackMesh, railB, railMaterialB);
            add_primitive(g, trackMesh, edgeLines, edgeLineMaterial);
            add_primitive(g, trackMesh, centreDashes, centreLineMaterial);
        }

        // start/finish: chequered line and gantry
        mesh_builder chequers, gantry, gantryNeon;
        std::size_t const columns = 12;
        for (std::size_t row = 0; row < 2; ++row)
            for (std::size_t column = 0; column < columns; ++column)
            {
                if ((row + column) % 2 != 0)
                    continue;
                scalar const s0 = static_cast<scalar>(row) * 1.5;
                scalar const s1 = s0 + 1.5;
                scalar const x0 = -hw + 2.0 * hw * static_cast<scalar>(column) / static_cast<scalar>(columns);
                scalar const x1 = x0 + 2.0 * hw / static_cast<scalar>(columns);
                chequers.quad(iTrack.point(s0, x0, 0.06), iTrack.point(s0, x1, 0.06), iTrack.point(s1, x1, 0.06), iTrack.point(s1, x0, 0.06), iTrack.at(s0).up);
            }
        {
            auto const f = iTrack.at(1.5);
            for (scalar side : { -1.0, 1.0 })
                gantry.box(edge(f, side * (hw + 1.6), 5.5), f.right * 0.6, f.up * 5.5, f.tangent * 0.6);
            gantry.box(edge(f, 0.0, 11.0), f.right * (hw + 2.2), f.up * 0.7, f.tangent * 0.7);
            gantryNeon.box(edge(f, 0.0, 10.15), f.right * (hw + 0.4), f.up * 0.15, f.tangent * 0.75);
            for (scalar side : { -1.0, 1.0 })
                gantryNeon.box(edge(f, side * (hw + 0.95), 5.0), f.right * 0.06, f.up * 5.0, f.tangent * 0.4);
        }

        // neon arches over the circuit
        std::array<mesh_builder, 3> arches;
        {
            std::size_t archIndex = 0;
            for (scalar s = 135.0; s < iTrack.length() - 60.0; s += 270.0, ++archIndex)
            {
                auto const f = iTrack.at(s);
                auto& arch = arches[archIndex % arches.size()];
                for (scalar side : { -1.0, 1.0 })
                    arch.box(edge(f, side * (hw + 1.3), 4.3), f.right * 0.3, f.up * 4.3, f.tangent * 0.3);
                arch.box(edge(f, 0.0, 8.6), f.right * (hw + 1.6), f.up * 0.3, f.tangent * 0.3);
            }
        }

        // boost pads: a glowing plate with chevrons
        mesh_builder padPlates, padChevrons;
        for (auto const& pad : iTrack.boost_pads())
        {
            for (scalar s = 0.0; s < pad.length; s += 2.0)
            {
                auto const s0 = pad.s + s;
                auto const s1 = pad.s + std::min(s + 2.0, pad.length);
                padPlates.quad(iTrack.point(s0, pad.x - pad.halfWidth, 0.08), iTrack.point(s0, pad.x + pad.halfWidth, 0.08),
                    iTrack.point(s1, pad.x + pad.halfWidth, 0.08), iTrack.point(s1, pad.x - pad.halfWidth, 0.08), iTrack.at(s0).up);
            }
            for (scalar c = 1.0; c < pad.length - 2.0; c += 3.0)
            {
                auto const s0 = pad.s + c;
                padChevrons.triangle(iTrack.point(s0 + 2.2, pad.x, 0.14), iTrack.point(s0, pad.x - pad.halfWidth * 0.8, 0.14),
                    iTrack.point(s0, pad.x + pad.halfWidth * 0.8, 0.14), iTrack.at(s0).up);
            }
        }

        // pillars under the elevated sections
        mesh_builder pillars;
        scalar const ground = iTrack.ground_level();
        for (std::size_t i = 0; i < n; i += 24)
        {
            auto const& f = samples[i];
            auto const top = f.position.y - deckThickness;
            if (top - ground < 1.5)
                continue;
            // (down into any water below the plain)
            pillars.column(vec3{ f.position.x, ground - 4.0, f.position.z }, 1.6, 1.6, top - ground + 4.2);
        }

        ng::color const white{ 0xF0, 0xF4, 0xFF };
        add_primitive(g, trackMesh, chequers, add_material(g, white, "start line", neon(white, 0.6)));
        add_primitive(g, trackMesh, gantry, add_material(g, p.gantry, "gantry"));
        add_primitive(g, trackMesh, gantryNeon, add_material(g, white, "gantry neon", neon(white)));
        std::array<ng::color, 3> const archColors{ cyan, magenta, amber };
        for (std::size_t a = 0; a < arches.size(); ++a)
            add_primitive(g, trackMesh, arches[a], add_material(g, archColors[a], "arch " + std::to_string(a), neon(archColors[a])));
        ng::color const padColor{ 0xFF, 0x7A, 0x10 };
        add_primitive(g, trackMesh, padPlates, add_material(g, padColor, "boost pad", neon(padColor, 0.45)));
        ng::color const chevronColor{ 0xFF, 0xF0, 0x60 };
        add_primitive(g, trackMesh, padChevrons, add_material(g, chevronColor, "boost chevron", neon(chevronColor)));
        add_primitive(g, trackMesh, pillars, add_material(g, p.pillar, "pillar"));
        g.add_node("circuit", vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, sg::invalid_index, trackMesh);

        // minimap extents
        iMapMin = samples[0].position;
        iMapMax = samples[0].position;
        for (auto const& sample : samples)
        {
            iMapMin = vec3{ std::min(iMapMin.x, sample.position.x), 0.0, std::min(iMapMin.z, sample.position.z) };
            iMapMax = vec3{ std::max(iMapMax.x, sample.position.x), 0.0, std::max(iMapMax.z, sample.position.z) };
        }
    }

    void race_view::build_scenery()
    {
        auto& g = *iGraph;
        auto const& p = *sPalettes[static_cast<std::size_t>(iTimeOfDay)];
        auto neon = [&](ng::color const& aColor, scalar aIntensity = 0.85) { return glow(aColor, aIntensity * p.neon); };
        auto maybe_glow = [&](ng::color const& aColor, scalar aIntensity) { return aIntensity > 0.0 ? std::optional<vec3>{ glow(aColor, aIntensity) } : std::nullopt; };
        scalar const ground = iTrack.ground_level();
        std::mt19937 random{ 7u };

        // the ground, with a glowing grid
        mesh_builder plain, grid;
        scalar const extent = 7000.0;
        vec3 const up{ 0.0, 1.0, 0.0 };
        // the plain is well below the grid lines (rather than just under them) so they don't fight in the depth buffer at
        // a distance
        scalar const plainLevel = ground - 2.0;
        // with holes for any water (see track::water: sunk below the plain)
        auto const& waterAreas = iTrack.water();
        // [aFrom, aTo] less the intervals aCovered
        auto uncovered = [](scalar aFrom, scalar aTo, std::vector<std::pair<scalar, scalar>> aCovered)
        {
            std::sort(aCovered.begin(), aCovered.end());
            std::vector<std::pair<scalar, scalar>> result;
            for (auto const& [from, to] : aCovered)
            {
                if (from > aFrom)
                    result.emplace_back(aFrom, std::min(from, aTo));
                aFrom = std::max(aFrom, to);
                if (aFrom >= aTo)
                    break;
            }
            if (aFrom < aTo)
                result.emplace_back(aFrom, aTo);
            return result;
        };
        {
            // in slabs between the water's edges (in x), each less the water spanning it (in z)
            std::vector<scalar> slabs{ -extent, extent };
            for (auto const& area : waterAreas)
                for (auto const x : { area.minX, area.maxX })
                    slabs.push_back(std::clamp(x, -extent, extent));
            std::sort(slabs.begin(), slabs.end());
            slabs.erase(std::unique(slabs.begin(), slabs.end()), slabs.end());
            for (std::size_t i = 0; i + 1 < slabs.size(); ++i)
            {
                auto const x0 = slabs[i];
                auto const x1 = slabs[i + 1];
                std::vector<std::pair<scalar, scalar>> covered;
                for (auto const& area : waterAreas)
                    if (area.minX <= x0 && area.maxX >= x1)
                        covered.emplace_back(area.minZ, area.maxZ);
                for (auto const& [z0, z1] : uncovered(-extent, extent, covered))
                    plain.quad(vec3{ x0, plainLevel, z0 }, vec3{ x1, plainLevel, z0 }, vec3{ x1, plainLevel, z1 }, vec3{ x0, plainLevel, z1 }, up);
            }
        }
        scalar const gridExtent = 3000.0;
        for (scalar v = -gridExtent; v <= gridExtent; v += 100.0)
        {
            // (stopping at the water)
            std::vector<std::pair<scalar, scalar>> acrossX;
            std::vector<std::pair<scalar, scalar>> acrossZ;
            for (auto const& area : waterAreas)
            {
                if (area.minZ < v + 0.4 && area.maxZ > v - 0.4)
                    acrossX.emplace_back(area.minX, area.maxX);
                if (area.minX < v + 0.4 && area.maxX > v - 0.4)
                    acrossZ.emplace_back(area.minZ, area.maxZ);
            }
            for (auto const& [x0, x1] : uncovered(-gridExtent, gridExtent, acrossX))
                grid.quad(vec3{ x0, ground, v - 0.4 }, vec3{ x1, ground, v - 0.4 }, vec3{ x1, ground, v + 0.4 }, vec3{ x0, ground, v + 0.4 }, up);
            for (auto const& [z0, z1] : uncovered(-gridExtent, gridExtent, acrossZ))
                grid.quad(vec3{ v - 0.4, ground, z0 }, vec3{ v + 0.4, ground, z0 }, vec3{ v + 0.4, ground, z1 }, vec3{ v - 0.4, ground, z1 }, up);
        }

        // a city of towers around the circuit (clear of it)
        // (one per facade_style)
        std::array<mesh_builder, 3> towers;
        for (auto& body : towers)
            body.textureRepeat = FacadeModule;
        std::array<mesh_builder, 3> towerTops;
        {
            auto const& samples = iTrack.samples();
            std::uniform_real_distribution<scalar> px{ -1700.0, 1700.0 };
            std::uniform_real_distribution<scalar> pz{ -1300.0, 1300.0 };
            std::uniform_real_distribution<scalar> footprint{ 8.0, 22.0 };
            std::uniform_real_distribution<scalar> height{ 25.0, 150.0 };
            std::uniform_int_distribution<std::size_t> pick{ 0u, 2u };
            std::uniform_int_distribution<int> litOffset{ 0, static_cast<int>(LitModules) - 1 };
            // the towers placed (their footprints: centre x, z and half extents): towers mustn't overlap (one tower's faces
            // would show through another's)
            std::vector<std::array<scalar, 4>> placed;
            for (std::size_t attempt = 0; attempt < 2000 && placed.size() < 190; ++attempt)
            {
                vec3 const base{ px(random), plainLevel, pz(random) };
                // whole numbers of windows across
                auto const halfX = std::max(std::round(footprint(random) * 2.0 / FacadeModule), 2.0) * FacadeModule / 2.0;
                auto const halfZ = std::max(std::round(footprint(random) * 2.0 / FacadeModule), 2.0) * FacadeModule / 2.0;
                bool clear = true;
                for (auto const& water : iTrack.water())
                    clear = clear && !(base.x + halfX + 8.0 > water.minX && base.x - halfX - 8.0 < water.maxX &&
                        base.z + halfZ + 8.0 > water.minZ && base.z - halfZ - 8.0 < water.maxZ);
                for (std::size_t i = 0; i < samples.size() && clear; i += 3)
                {
                    auto const d = samples[i].position - base;
                    clear = std::sqrt(d.x * d.x + d.z * d.z) > 45.0 + std::max(halfX, halfZ) * 1.5;
                }
                for (auto const& other : placed)
                    clear = clear && (std::abs(base.x - other[0]) > halfX + other[2] + 6.0 || std::abs(base.z - other[1]) > halfZ + other[3] + 6.0);
                if (!clear)
                    continue;
                placed.push_back(std::array<scalar, 4>{ base.x, base.z, halfX, halfZ });
                auto const distance = std::sqrt(base.x * base.x + base.z * base.z);
                auto const h = height(random) + distance * 0.06 + 2.0;
                auto& body = towers[pick(random)];
                auto& top = towerTops[pick(random)];
                // the body (whole storeys, its facade's windows from its corner, which is somewhere (at random, on each axis) in
                // the lit windows' map), then the glowing top on it (not overlapping: coincident faces fight in the depth buffer
                // at a distance)
                auto const bodyHeight = std::max(std::round((h - 2.5) / FacadeModule), 4.0) * FacadeModule;
                body.textureOrigin = base - vec3{ halfX + litOffset(random) * FacadeModule, litOffset(random) * FacadeModule, halfZ + litOffset(random) * FacadeModule };
                body.column(base, halfX, halfZ, bodyHeight);
                top.column(base + vec3{ 0.0, bodyHeight, 0.0 }, halfX + 0.25, halfZ + 0.25, 2.5);
            }
        }

        // water (if the circuit has any): sunk below the plain, in quays (their walls the holes' sides) with a neon strip along
        // their edges
        mesh_builder water, quays, quayNeon;
        {
            scalar const waterLevel = plainLevel - 1.2;
            auto in_water = [&](scalar aX, scalar aZ)
            {
                for (auto const& area : waterAreas)
                    if (aX > area.minX && aX < area.maxX && aZ > area.minZ && aZ < area.maxZ)
                        return true;
                return false;
            };
            for (auto const& area : waterAreas)
            {
                water.quad(vec3{ area.minX, waterLevel, area.minZ }, vec3{ area.maxX, waterLevel, area.minZ },
                    vec3{ area.maxX, waterLevel, area.maxZ }, vec3{ area.minX, waterLevel, area.maxZ }, up);
                // a quay along each edge, except where there is water beyond it (where areas join)
                std::array<std::array<vec3, 3>, 4> const edges
                { {
                    { vec3{ area.minX, 0.0, area.minZ }, vec3{ area.maxX, 0.0, area.minZ }, vec3{ 0.0, 0.0, -1.0 } },
                    { vec3{ area.maxX, 0.0, area.minZ }, vec3{ area.maxX, 0.0, area.maxZ }, vec3{ 1.0, 0.0, 0.0 } },
                    { vec3{ area.maxX, 0.0, area.maxZ }, vec3{ area.minX, 0.0, area.maxZ }, vec3{ 0.0, 0.0, 1.0 } },
                    { vec3{ area.minX, 0.0, area.maxZ }, vec3{ area.minX, 0.0, area.minZ }, vec3{ -1.0, 0.0, 0.0 } }
                } };
                for (auto const& edge : edges)
                {
                    auto const& from = edge[0];
                    auto const& to = edge[1];
                    auto const& outward = edge[2];
                    auto const length = (to - from).magnitude();
                    auto const along = (to - from) / length;
                    auto add_quay = [&](scalar aStart, scalar aEnd)
                    {
                        auto const a = from + along * aStart;
                        auto const b = from + along * aEnd;
                        // the wall (from under the water up to the plain), facing the water
                        quays.quad(a + up * (waterLevel - 0.5), b + up * (waterLevel - 0.5), b + up * plainLevel, a + up * plainLevel, -outward);
                        quayNeon.box((a + b) / 2.0 + outward * 0.35 + up * (plainLevel + 0.075), along * ((aEnd - aStart) / 2.0), outward * 0.15, up * 0.075);
                    };
                    std::optional<scalar> start;
                    scalar const step = 2.0;
                    for (scalar d = 0.0; d < length; d += step)
                    {
                        auto const middle = from + along * std::min(d + step / 2.0, length);
                        bool const quay = !in_water(middle.x + outward.x, middle.z + outward.z);
                        if (quay && !start)
                            start = d;
                        else if (!quay && start)
                        {
                            add_quay(*start, d);
                            start = std::nullopt;
                        }
                    }
                    if (start)
                        add_quay(*start, length);
                }
            }
        }

        auto const sceneryMesh = add_mesh(g, "scenery");
        add_primitive(g, sceneryMesh, plain, add_material(g, p.ground, "ground"));
        add_primitive(g, sceneryMesh, grid, add_material(g, p.grid, "grid", maybe_glow(p.grid, p.gridGlow)));
        for (std::size_t i = 0; i < towers.size(); ++i)
        {
            // textured facades: glass (smooth and metallic, its colour how much of the sky it reflects) in a frame or a wall; by
            // night, some windows lit
            auto const style = static_cast<facade_style>(i);
            auto texture = [&](std::vector<std::uint8_t> const& aPixels, std::uint32_t aSize, std::string const& aName)
            {
                auto const png = encode_png(aPixels, aSize, aSize);
                return g.add_texture(g.add_image(png.data(), png.size(), "image/png", aName));
            };
            auto const name = "tower " + std::to_string(i);
            auto const towerMaterial = add_material(g, p.towers[i], name);
            auto& material = g.material(towerMaterial);
            material.pbr_metallic_roughness().set_metallic_factor(1.0);
            material.pbr_metallic_roughness().set_roughness_factor(1.0);
            auto const moduleSize = 64u;
            auto const [baseColor, metallicRoughness] = generate_facade(style, moduleSize, 23u + static_cast<std::uint32_t>(i));
            material.pbr_metallic_roughness().base_color_texture().set_texture(texture(baseColor, moduleSize, name + " facade"));
            material.pbr_metallic_roughness().metallic_roughness_texture().set_texture(texture(metallicRoughness, moduleSize, name + " facade (metallic, roughness)"));
            if (p.windowGlow > 0.0)
            {
                // the lit windows' map spans LitModules modules
                auto const litCell = 8u;
                material.emissive_texture().set_texture(texture(generate_lit_windows(style, litCell, 31u + static_cast<std::uint32_t>(i)), litCell * LitModules, name + " facade (lit windows)"));
                material.emissive_texture().set_transform(vec4{ 1.0 / LitModules, 1.0 / LitModules, 0.0, 0.0 });
                material.set_emissive_factor(vec3{ 1.0, 1.0, 1.0 } * p.windowGlow);
            }
            add_primitive(g, sceneryMesh, towers[i], towerMaterial);
        }
        std::array<ng::color, 3> const topColors{ ng::color{ 0x00, 0xE5, 0xFF }, ng::color{ 0xFF, 0x2B, 0xD6 }, ng::color{ 0xFF, 0xB0, 0x20 } };
        for (std::size_t i = 0; i < towerTops.size(); ++i)
            add_primitive(g, sceneryMesh, towerTops[i], add_material(g, topColors[i], "tower top " + std::to_string(i), neon(topColors[i])));
        if (!water.indices.empty())
        {
            // calm (flat: ripples, seen at a low angle, reflect the dark ground below the horizon) and smooth, reflecting the sky
            auto const waterMaterial = add_material(g, p.water, "water");
            g.material(waterMaterial).pbr_metallic_roughness().set_metallic_factor(0.0);
            g.material(waterMaterial).pbr_metallic_roughness().set_roughness_factor(0.08);
            add_primitive(g, sceneryMesh, water, waterMaterial);
            add_primitive(g, sceneryMesh, quays, add_material(g, p.pillar, "quay"));
            ng::color const quayLight{ 0x00, 0xE5, 0xFF };
            add_primitive(g, sceneryMesh, quayNeon, add_material(g, quayLight, "quay neon", neon(quayLight, 0.6)));
        }
        g.add_node("scenery", vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, sg::invalid_index, sceneryMesh);
    }

    void race_view::build_crafts()
    {
        auto& g = *iGraph;
        // a wedge shaped craft, nose towards -z, +y up (as scene_graph_3d::look_at poses it)
        vec3 const nose{ 0.0, 0.25, -2.7 };
        vec3 const shoulderL{ -0.55, 0.22, -1.0 }, shoulderR{ 0.55, 0.22, -1.0 };
        vec3 const wingL{ -1.45, 0.05, 1.3 }, wingR{ 1.45, 0.05, 1.3 };
        vec3 const ridge{ 0.0, 0.75, 0.6 }, ridgeRear{ 0.0, 0.55, 2.0 };
        vec3 const rearL{ -0.75, 0.1, 2.0 }, rearR{ 0.75, 0.1, 2.0 };
        vec3 const belly{ 0.0, -0.25, 0.3 };
        vec3 const centre{ 0.0, 0.2, 0.3 };
        auto hullTriangle = [&](mesh_builder& b, vec3 const& p0, vec3 const& p1, vec3 const& p2)
        {
            b.triangle(p0, p1, p2, (p0 + p1 + p2) / 3.0 - centre);
        };

        for (std::size_t i = 0; i < iRace.crafts().size(); ++i)
        {
            auto const& colours = sLiveries[i % sLiveries.size()];
            mesh_builder hull, canopy, trim, nozzles, flames;
            hull.textureRepeat = 3.0;
            // upper hull
            hullTriangle(hull, nose, ridge, shoulderL);
            hullTriangle(hull, shoulderL, ridge, wingL);
            hullTriangle(hull, ridge, ridgeRear, wingL);
            hullTriangle(hull, wingL, ridgeRear, rearL);
            hullTriangle(hull, nose, shoulderR, ridge);
            hullTriangle(hull, shoulderR, wingR, ridge);
            hullTriangle(hull, ridge, wingR, ridgeRear);
            hullTriangle(hull, wingR, rearR, ridgeRear);
            // rear and lower hull
            hullTriangle(trim, rearL, ridgeRear, rearR);
            hullTriangle(trim, rearL, rearR, belly);
            hullTriangle(trim, wingL, rearL, belly);
            hullTriangle(trim, wingR, belly, rearR);
            hullTriangle(trim, nose, shoulderL, belly);
            hullTriangle(trim, shoulderL, wingL, belly);
            hullTriangle(trim, nose, belly, shoulderR);
            hullTriangle(trim, shoulderR, belly, wingR);
            // canopy
            {
                vec3 const apex{ 0.0, 0.98, 0.15 }, front{ 0.0, 0.5, -1.15 }, left{ -0.38, 0.6, 0.45 }, right{ 0.38, 0.6, 0.45 };
                vec3 const canopyCentre{ 0.0, 0.62, -0.1 };
                canopy.triangle(apex, front, left, (apex + front + left) / 3.0 - canopyCentre);
                canopy.triangle(apex, right, front, (apex + right + front) / 3.0 - canopyCentre);
                canopy.triangle(apex, left, right, (apex + left + right) / 3.0 - canopyCentre);
            }
            // fins and engine pods
            for (scalar side : { -1.0, 1.0 })
            {
                trim.box(vec3{ side * 1.05, 0.55, 1.55 }, vec3{ 0.05, 0.0, 0.0 }, vec3{ 0.0, 0.45, 0.0 }, vec3{ 0.0, 0.0, 0.45 });
                trim.box(vec3{ side * 0.55, 0.15, 1.7 }, vec3{ 0.28, 0.0, 0.0 }, vec3{ 0.0, 0.2, 0.0 }, vec3{ 0.0, 0.0, 0.55 });
                vec3 const nozzle{ side * 0.55, 0.15, 2.26 };
                nozzles.quad(nozzle + vec3{ -0.22, -0.14, 0.0 }, nozzle + vec3{ 0.22, -0.14, 0.0 }, nozzle + vec3{ 0.22, 0.14, 0.0 }, nozzle + vec3{ -0.22, 0.14, 0.0 }, vec3{ 0.0, 0.0, 1.0 });
                // exhaust flame (unit length along +z; scaled by the flame node)
                vec3 const base{ side * 0.55, 0.0, 0.0 };
                vec3 const tip{ side * 0.55, 0.0, 1.0 };
                std::array<vec3, 4> const corners{ base + vec3{ -0.2, -0.12, 0.0 }, base + vec3{ 0.2, -0.12, 0.0 }, base + vec3{ 0.2, 0.12, 0.0 }, base + vec3{ -0.2, 0.12, 0.0 } };
                for (std::size_t c = 0; c < corners.size(); ++c)
                {
                    auto const& c0 = corners[c];
                    auto const& c1 = corners[(c + 1) % corners.size()];
                    flames.triangle(c0, c1, tip, (c0 + c1) / 2.0 - base);
                }
            }
            auto const craftMesh = add_mesh(g, iRace.crafts()[i].name);
            // the hull wears its livery's animal print (as a PNG: the canvas decodes images from the graph's buffer)
            auto const printSize = 256u;
            auto const print = encode_png(generate_print(colours.print, colours.printColors, printSize, static_cast<std::uint32_t>(i) + 7u), printSize, printSize);
            auto const printTexture = g.add_texture(g.add_image(print.data(), print.size(), "image/png", iRace.crafts()[i].name + " print"));
            auto const hullMaterial = add_material(g, ng::color::White, iRace.crafts()[i].name + " hull");
            g.material(hullMaterial).pbr_metallic_roughness().base_color_texture().set_texture(printTexture);
            add_primitive(g, craftMesh, hull, hullMaterial);
            // the same craft without the print (the livery's display is toggled by switching the body node's mesh)
            auto const plainMesh = add_mesh(g, iRace.crafts()[i].name + " (plain)");
            add_primitive(g, plainMesh, hull, add_material(g, colours.hull, iRace.crafts()[i].name + " hull (plain)"));
            auto const trimMaterial = add_material(g, colours.trim, iRace.crafts()[i].name + " trim");
            ng::color const glass{ 0x10, 0x30, 0x40 };
            auto const canopyMaterial = add_material(g, glass, iRace.crafts()[i].name + " canopy", vec3{ 0.05, 0.22, 0.32 });
            auto const nozzleMaterial = add_material(g, colours.engine, iRace.crafts()[i].name + " nozzle", glow(colours.engine, 1.0));
            for (auto const mesh : { craftMesh, plainMesh })
            {
                add_primitive(g, mesh, trim, trimMaterial);
                add_primitive(g, mesh, canopy, canopyMaterial);
                add_primitive(g, mesh, nozzles, nozzleMaterial);
            }
            auto const flameMesh = add_mesh(g, iRace.crafts()[i].name + " flame");
            add_primitive(g, flameMesh, flames, add_material(g, colours.engine, iRace.crafts()[i].name + " flame", glow(colours.engine, 1.0)));

            craft_nodes nodes;
            nodes.root = g.add_node(iRace.crafts()[i].name, vec3{});
            nodes.body = g.add_node(iRace.crafts()[i].name + " body", vec3{}, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 1.0 }, nodes.root, iShowLivery ? craftMesh : plainMesh);
            nodes.flame = g.add_node(iRace.crafts()[i].name + " flame", vec3{ 0.0, 0.15, 2.27 }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, 0.5 }, nodes.body, flameMesh);
            nodes.printed = craftMesh;
            nodes.plain = plainMesh;
            iCraftNodes.push_back(nodes);
        }
    }

    void race_view::animate()
    {
        auto const now = std::chrono::steady_clock::now();
        scalar dt = iLastFrame ? std::chrono::duration<scalar>(now - *iLastFrame).count() : 0.0;
        iLastFrame = now;
        if (dt > 0.0)
            iFrameMs = (iFrameMs == 0.0 ? dt * 1000.0 : iFrameMs * 0.95 + dt * 1000.0 * 0.05);
        dt = std::clamp(dt, 0.0, 0.1);
        auto const input = read_controls();
        if (iPaused || iSuspended)
            dt = 0.0;
        iClock += dt;
        iRace.update(dt, input);
        // the demo race behind the menu starts again when it's over
        if (iScreen != screen::Race && !iSuspended && iRace.current_phase() == race::phase::Results)
            start_demo();
        // shake when the craft being followed hits something
        iShake = std::max(iShake, iRace.take_impact(camera_subject()));
        auto const lap = iRace.player().lap;
        if (lap == iRace.laps() && iLastPlayerLap != lap && iRace.laps() > 1)
            iFinalLapBanner = 2.5;
        iLastPlayerLap = lap;
        iFinalLapBanner = std::max(iFinalLapBanner - dt, 0.0);
        pose_scene(dt);
    }

    controls race_view::read_controls()
    {
        auto const& keyboard = ng::service<ng::i_keyboard>();
        // (the keyboard's state is the system's: keys count only while the race's window is the active one)
        bool const active = has_root() && root().is_active();
        auto key = [&](ng::scan_code_e aScanCode) { return active && keyboard.is_key_pressed(aScanCode); };

        controls result;
        result.throttle = (key(ng::ScanCode_UP) || key(ng::ScanCode_W)) ? 1.0 : 0.0;
        result.brake = (key(ng::ScanCode_DOWN) || key(ng::ScanCode_S)) ? 1.0 : 0.0;
        result.steer = ((key(ng::ScanCode_RIGHT) || key(ng::ScanCode_D)) ? 1.0 : 0.0) - ((key(ng::ScanCode_LEFT) || key(ng::ScanCode_A)) ? 1.0 : 0.0);
        result.airbrakeLeft = key(ng::ScanCode_Z) || key(ng::ScanCode_Q);
        result.airbrakeRight = key(ng::ScanCode_X) || key(ng::ScanCode_E);
        result.turbo = key(ng::ScanCode_SPACE) || key(ng::ScanCode_LSHIFT) || key(ng::ScanCode_RSHIFT);

        auto& controllers = ng::service<ng::i_game_controllers>();
        if (controllers.have_controller_for(ng::game_player::One))
        {
            auto const& controller = controllers.controller_for(ng::game_player::One);
            auto const stick = controller.left_thumb_position().x;
            if (std::abs(stick) > 0.15)
                result.steer = std::clamp(result.steer + stick, -1.0, 1.0);
            result.throttle = std::max(result.throttle, controller.right_trigger_position());
            result.brake = std::max(result.brake, controller.left_trigger_position());
            result.airbrakeLeft = result.airbrakeLeft || controller.is_button_pressed(ng::game_controller_button::LeftShoulder);
            result.airbrakeRight = result.airbrakeRight || controller.is_button_pressed(ng::game_controller_button::RightShoulder);
            result.turbo = result.turbo || controller.is_button_pressed(ng::game_controller_button::A);
            if (controller.is_button_pressed(ng::game_controller_button::DirectionalPadUp))
                result.throttle = 1.0;
        }

        // keys (and buttons) acted on when pressed
        bool up = key(ng::ScanCode_UP) || key(ng::ScanCode_W);
        bool down = key(ng::ScanCode_DOWN) || key(ng::ScanCode_S);
        bool left = key(ng::ScanCode_LEFT) || key(ng::ScanCode_A);
        bool right = key(ng::ScanCode_RIGHT) || key(ng::ScanCode_D);
        bool select = key(ng::ScanCode_RETURN) || key(ng::ScanCode_SPACE);
        bool back = key(ng::ScanCode_ESCAPE);
        if (controllers.have_controller_for(ng::game_player::One))
        {
            auto const& controller = controllers.controller_for(ng::game_player::One);
            up = up || controller.is_button_pressed(ng::game_controller_button::DirectionalPadUp);
            down = down || controller.is_button_pressed(ng::game_controller_button::DirectionalPadDown);
            left = left || controller.is_button_pressed(ng::game_controller_button::DirectionalPadLeft);
            right = right || controller.is_button_pressed(ng::game_controller_button::DirectionalPadRight);
            select = select || controller.is_button_pressed(ng::game_controller_button::A) || controller.is_button_pressed(ng::game_controller_button::Start);
            back = back || controller.is_button_pressed(ng::game_controller_button::B) || controller.is_button_pressed(ng::game_controller_button::Back);
        }
        bool const upPressed = iUpKey(up);
        bool const downPressed = iDownKey(down);
        bool const leftPressed = iLeftKey(left);
        bool const rightPressed = iRightKey(right);
        bool const selectPressed = iSelectKey(select);
        bool const backPressed = iBackKey(back);
        bool const restartPressed = iRestartKey(key(ng::ScanCode_R));
        bool const pausePressed = iPauseKey(key(ng::ScanCode_P));
        bool const cameraPressed = iCameraKey(key(ng::ScanCode_C));
        if (iLightingKey(key(ng::ScanCode_L)))
        {
            iPhysicallyBased = !iPhysicallyBased;
            set_lighting_model(iPhysicallyBased ? ng::scene_lighting::PhysicallyBased : ng::scene_lighting::PerVertex);
        }
        if (iStatisticsKey(key(ng::ScanCode_F3)))
            iStatistics = !iStatistics;
        if (iLiveryKey(key(ng::ScanCode_V)))
        {
            // n.b. changing a node's mesh doesn't change the graph's revision: the canvas rebuilds just that node's entities
            iShowLivery = !iShowLivery;
            for (auto const& nodes : iCraftNodes)
                iGraph->node(nodes.body).set_mesh(iShowLivery ? nodes.printed : nodes.plain);
        }
        if (iScreen != screen::Race)
        {
            menu_input(upPressed, downPressed, leftPressed, rightPressed, selectPressed, backPressed);
            return controls{};
        }
        if (backPressed)
        {
            iScreen = screen::MainMenu;
            iMenuSelection = 0;
            iPaused = false;
            if (iRace.current_phase() != race::phase::Results)
                // paused while in the menus (until resumed)
                iSuspended = true;
            else
                // over: it carries on as the demo
                iRace.set_autopilot(true);
            return controls{};
        }
        if (restartPressed)
            start_race();
        if (pausePressed)
            iPaused = !iPaused;
        if (cameraPressed)
            iCameraMode = static_cast<camera_mode>((static_cast<int>(iCameraMode) + 1) % static_cast<int>(camera_mode::COUNT));
        return result;
    }

    void race_view::menu_input(bool aUp, bool aDown, bool aLeft, bool aRight, bool aSelect, bool aBack)
    {
        // (the main menu with a race paused: resume, new race, settings, quit; otherwise: race, settings, quit)
        std::size_t const items = iScreen == screen::Settings ? 7 : iSuspended ? 4 : 3;
        if (aUp)
            iMenuSelection = (iMenuSelection + items - 1) % items;
        if (aDown)
            iMenuSelection = (iMenuSelection + 1) % items;
        if (iScreen == screen::MainMenu)
        {
            auto resume = [&]()
            {
                iScreen = screen::Race;
                iSuspended = false;
            };
            if (aBack && iSuspended)
            {
                resume();
                return;
            }
            if (!aSelect)
                return;
            switch (iMenuSelection + (iSuspended ? 0u : 1u))
            {
            case 0:
                resume();
                break;
            case 1:
                start_race();
                break;
            case 2:
                iScreen = screen::Settings;
                iMenuSelection = 0;
                break;
            case 3:
                iQuitRequested = true;
                break;
            }
            return;
        }
        // settings: track, time of day, shadows, physics, laps, depth, back
        if (aBack || (aSelect && iMenuSelection == 6))
        {
            iScreen = screen::MainMenu;
            iMenuSelection = iSuspended ? 2 : 1;
            return;
        }
        if (iMenuSelection == 0 && (aLeft || aRight || aSelect))
        {
            auto const count = static_cast<std::size_t>(hover_racer::track::layout::COUNT);
            auto const current = static_cast<std::size_t>(iTrack.which());
            set_track(static_cast<hover_racer::track::layout>(aLeft ? (current + count - 1) % count : (current + 1) % count));
        }
        else if (iMenuSelection == 1 && (aLeft || aRight || aSelect))
        {
            auto const count = static_cast<std::size_t>(time_of_day::COUNT);
            auto const current = static_cast<std::size_t>(iTimeOfDay);
            set_time_of_day(static_cast<time_of_day>(aLeft ? (current + count - 1) % count : (current + 1) % count));
        }
        else if (iMenuSelection == 2 && (aLeft || aRight || aSelect))
        {
            auto const count = static_cast<std::size_t>(shadow_mode::COUNT);
            auto const current = static_cast<std::size_t>(iShadowMode);
            set_shadow_mode(static_cast<shadow_mode>(aLeft ? (current + count - 1) % count : (current + 1) % count));
        }
        else if (iMenuSelection == 3 && (aLeft || aRight || aSelect))
        {
            auto const models = physics_models();
            auto const count = models.size();
            auto const current = static_cast<std::size_t>(std::distance(models.begin(), std::find(models.begin(), models.end(), iPhysicsModel)) % count);
            set_physics_model(models[aLeft ? (current + count - 1) % count : (current + 1) % count]);
        }
        else if (iMenuSelection == 4)
        {
            if (aLeft)
                iRace.set_laps(std::max(iRace.laps() - 1, 1));
            else if (aRight)
                iRace.set_laps(std::min(iRace.laps() + 1, 9));
            else if (aSelect)
                iRace.set_laps(iRace.laps() % 9 + 1);
        }
        else if (iMenuSelection == 5 && (aLeft || aRight || aSelect))
        {
            // the rendering engine's depth ordering and precision (see ng::i_rendering_engine::scene_depth and depth_precision), as 
            // one of four: standard 24-bit, standard float, reversed 24-bit, reversed float
            auto& renderer = ng::service<ng::i_rendering_engine>();
            std::size_t const current = (renderer.scene_depth() == ng::scene_depth::Reversed ? 2u : 0u) +
                (renderer.depth_precision() == ng::depth_precision::Float32 ? 1u : 0u);
            std::size_t const next = aLeft ? (current + 3u) % 4u : (current + 1u) % 4u;
            renderer.set_scene_depth(next >= 2u ? ng::scene_depth::Reversed : ng::scene_depth::Standard);
            renderer.set_depth_precision(next % 2u == 1u ? ng::depth_precision::Float32 : ng::depth_precision::Fixed24);
        }
    }

    void race_view::start_race()
    {
        iScreen = screen::Race;
        iSuspended = false;
        iRace.restart();
        iRace.set_autopilot(false);
        iCameraEye = std::nullopt;
        iLastPlayerLap = 0;
        iFinalLapBanner = 0.0;
        iShake = 0.0;
        iPaused = false;
    }

    void race_view::start_demo()
    {
        iRace.restart();
        iRace.set_autopilot(true);
        iLastPlayerLap = 0;
        iFinalLapBanner = 0.0;
        iShake = 0.0;
        iPaused = false;
    }

    std::vector<race_view::physics_model> race_view::physics_models()
    {
        std::vector<physics_model> result{ physics_model::HoverRacer };
        for (auto engine : neogfx_physics::available())
            result.push_back(static_cast<physics_model>(static_cast<std::size_t>(engine) + 1u));
        return result;
    }

    void race_view::set_physics_model(physics_model aModel)
    {
        if (aModel == iPhysicsModel)
            return;
        iPhysicsModel = aModel;
        // (the race, or the demo, carries on with the new physics)
        iRace.set_integrator(nullptr);
        iPhysics.reset();
        if (aModel == physics_model::HoverRacer)
            return;
        iPhysics = std::make_unique<neogfx_physics>(static_cast<neogfx_physics::engine>(static_cast<std::size_t>(aModel) - 1u));
        iRace.set_integrator(iPhysics.get());
    }

    void race_view::set_shadow_mode(shadow_mode aMode)
    {
        // (the Camera shadow map covering the camera's view to this far)
        scalar const ShadowDistance = 120.0;
        iShadowMode = aMode;
        set_shadows(aMode != shadow_mode::Off);
        set_shadow_algorithm(aMode == shadow_mode::Cascaded ? ng::game::scene_shadow_algorithm::Cascaded :
            aMode == shadow_mode::Camera ? ng::game::scene_shadow_algorithm::Camera : ng::game::scene_shadow_algorithm::Scene);
        set_shadow_distance(ShadowDistance);
    }

    std::size_t race_view::camera_subject() const
    {
        return iScreen == screen::Race || iSuspended ? race::PlayerIndex : iRace.standings().front();
    }

    void race_view::pose_scene(scalar aDelta_s)
    {
        auto& g = *iGraph;
        vec3 const zAxis{ 0.0, 0.0, 1.0 };
        vec3 const xAxis{ 1.0, 0.0, 0.0 };
        for (std::size_t i = 0; i < iCraftNodes.size(); ++i)
        {
            auto const pose = iRace.pose(i);
            auto const& c = iRace.crafts()[i];
            auto const& nodes = iCraftNodes[i];
            g.set_transform(nodes.root, pose.position, ng::scene_graph_3d::look_at(pose.position, pose.position + pose.forward, pose.up));
            // lean into turns (right wing down for a right turn), nose up when accelerating
            g.set_transform(nodes.body, vec3{}, ng::scene_graph_3d::multiply(
                ng::scene_graph_3d::axis_angle(zAxis, -pose.roll), ng::scene_graph_3d::axis_angle(xAxis, pose.pitch)));
            scalar flame = 0.25 + 1.3 * c.input.throttle + ((c.boost > 0.0 || c.turboActive) ? 1.6 : 0.0);
            if (iRace.current_phase() == race::phase::Countdown)
                flame = 0.35;
            flame *= 1.0 + 0.15 * std::sin(iClock * 57.0 + static_cast<scalar>(i) * 1.7);
            g.set_transform(nodes.flame, vec3{ 0.0, 0.15, 2.27 }, vec4{ 0.0, 0.0, 0.0, 1.0 }, vec3{ 1.0, 1.0, flame });
        }

        // camera: following the player (in the menus, the leader of the demo race)
        auto const subject = camera_subject();
        auto const player = iRace.pose(subject);
        auto const& p = player.position;
        auto const& f = player.forward;
        auto const& u = player.up;
        auto const& r = player.right;
        scalar const boost = (iRace.crafts()[subject].boost > 0.0 || iRace.crafts()[subject].turboActive) ? 1.0 : 0.0;
        vec3 eye, target;
        scalar responsiveness = 9.0;
        if (iScreen != screen::Race && !iSuspended)
        {
            // a slow orbit
            auto const theta = iClock * 0.2;
            eye = p + (f * std::cos(theta) + r * std::sin(theta)) * 16.0 + u * 5.5;
            target = p + u * 1.0;
            responsiveness = 4.0;
        }
        else if (iRace.current_phase() == race::phase::Countdown)
        {
            // swing round from in front of the craft to behind it as the countdown ends
            auto const theta = std::numbers::pi * std::clamp(iRace.countdown() / race::CountdownDuration, 0.0, 1.0);
            eye = p + (f * -std::cos(theta) + r * std::sin(theta)) * 11.0 + u * 3.5;
            target = p + u * 0.8;
            responsiveness = 20.0;
        }
        else if (iRace.current_phase() == race::phase::Results)
        {
            auto const theta = iClock * 0.35;
            eye = p + (f * std::cos(theta) + r * std::sin(theta)) * 14.0 + u * 5.0;
            target = p + u * 1.0;
            responsiveness = 3.0;
        }
        else
        {
            switch (iCameraMode)
            {
            case camera_mode::Chase:
            default:
                eye = p - f * (9.5 + boost * 1.5) + u * 3.4;
                target = p + f * 12.0 + u * 1.0;
                break;
            case camera_mode::FarChase:
                eye = p - f * (18.0 + boost * 2.0) + u * 7.0;
                target = p + f * 10.0 + u * 1.0;
                break;
            case camera_mode::Nose:
                eye = p + f * 0.6 + u * 1.25;
                target = p + f * 30.0 + u * 0.9;
                responsiveness = 60.0;
                break;
            }
        }
        if (!iCameraEye)
        {
            iCameraEye = eye;
            iCameraTarget = target;
            iCameraUp = u;
        }
        auto const blend = 1.0 - std::exp(-responsiveness * aDelta_s);
        *iCameraEye = *iCameraEye + (eye - *iCameraEye) * blend;
        iCameraTarget = iCameraTarget + (target - iCameraTarget) * std::min(blend * 1.5, 1.0);
        iCameraUp = (iCameraUp + (u - iCameraUp) * blend).normalized();
        // shake after impacts
        iShake = std::max(iShake - aDelta_s * 1.8, 0.0);
        auto const shake = (r * std::sin(iClock * 53.0) + u * std::sin(iClock * 61.0 + 1.0)) * (iShake * 0.35);
        auto const cameraEye = *iCameraEye + shake;
        g.set_transform(iCameraNode, cameraEye, ng::scene_graph_3d::look_at(cameraEye, iCameraTarget + shake, iCameraUp));
    }

    // the frame rate and times (plain text: no outline, as it shouldn't cost much itself), at the top centre (clear of the HUD's
    // position, lap and times)
    void race_view::paint_statistics(ng::i_graphics_context& aGc) const
    {
        auto const area = client_rect();
        ng::font const font{ ng::font{}, ng::font_style::Bold, 12.0 };
        auto const number = [](scalar aValue, int aDecimals)
        {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(aDecimals) << aValue;
            return oss.str();
        };
        auto const& window = root();
        std::vector<std::string> const lines = {
            "FPS " + number(window.fps(), 1) + " (rendering alone: " + number(window.potential_fps(), 1) + ")",
            "frame " + number(iFrameMs, 2) + " ms   view " +
                std::to_string(static_cast<int>(window.device_metrics().horizontal_dpi() / 96.0 * area.width())) + " x " +
                std::to_string(static_cast<int>(window.device_metrics().vertical_dpi() / 96.0 * area.height())) + " px",
            std::string{ "shadows " } + (iShadowMode == shadow_mode::Off ? "off" : iShadowMode == shadow_mode::Scene ? "scene" :
                iShadowMode == shadow_mode::Cascaded ? "cascaded" : "camera") + "   lighting " + (iPhysicallyBased ? "PBR" : "per vertex") };
        scalar width = 0.0;
        for (auto const& line : lines)
            width = std::max(width, aGc.text_extent(ng::string{ line }, font).cx);
        scalar const lineHeight = aGc.text_extent(ng::string{ "0" }, font).cy;
        // (y up)
        scalar const margin = 8.0;
        ng::rect const box{ ng::point{ (area.width() - width) / 2.0 - margin, area.height() - lineHeight * lines.size() - margin * 3.0 },
            ng::size{ width + margin * 2.0, lineHeight * lines.size() + margin * 2.0 } };
        aGc.fill_rect(box, ng::color{ 0x00, 0x00, 0x00, 0xB0 });
        scalar y = box.bottom() - margin - lineHeight;
        for (auto const& line : lines)
        {
            aGc.draw_text(ng::point{ box.x + margin, y }, ng::string{ line }, font, ng::text_format{ ng::color::White });
            y -= lineHeight;
        }
    }

    void race_view::paint_hud(ng::i_graphics_context& aGc) const
    {
        if (iScreen != screen::Race)
        {
            paint_menu(aGc);
            return;
        }
        // n.b. a canvas's logical coordinates are game coordinates: y up, origin at the bottom left
        auto const area = client_rect();
        scalar const w = area.width();
        scalar const h = area.height();
        scalar const margin = 20.0;
        auto const& craft = iRace.player();

        enum class align { Left, Centre, Right };
        auto text = [&](std::string const& aText, ng::font const& aFont, ng::color const& aColor, scalar aX, scalar aY, align aAlign = align::Left)
        {
            ng::string const label{ aText };
            auto const extents = aGc.text_extent(label, aFont);
            auto x = aX;
            if (aAlign == align::Centre)
                x -= extents.cx / 2.0;
            else if (aAlign == align::Right)
                x -= extents.cx;
            aGc.draw_text(ng::point{ x, aY }, label, aFont, ng::text_format{ aColor, ng::text_effect{ ng::text_effect_type::Outline, ng::color::Black, 2.0 } });
            return extents;
        };
        auto bar = [&](scalar aX, scalar aY, scalar aWidth, scalar aHeight, scalar aFraction, ng::color const& aColor)
        {
            aGc.fill_rect(ng::rect{ ng::point{ aX, aY }, ng::size{ aWidth, aHeight } }, ng::color{ 0x00, 0x00, 0x00, 0x90 });
            aGc.fill_rect(ng::rect{ ng::point{ aX + 2.0, aY + 2.0 }, ng::size{ std::max((aWidth - 4.0) * std::clamp(aFraction, 0.0, 1.0), 0.0), aHeight - 4.0 } }, aColor);
        };

        ng::color const hudColor = ng::color::White;
        ng::color const accent{ 0x00, 0xE5, 0xFF };
        ng::color const warning{ 0xFF, 0x3B, 0x6B };
        auto const fontHeight = aGc.text_extent(ng::string{ "0" }, *iLargeFont).cy;
        auto const smallHeight = aGc.text_extent(ng::string{ "0" }, *iSmallFont).cy;

        // top left: position and lap
        auto const position = iRace.position_of(race::PlayerIndex);
        scalar y = h - margin - fontHeight;
        text("POS " + std::to_string(position) + "/" + std::to_string(iRace.crafts().size()), *iLargeFont, position == 1 ? accent : hudColor, margin, y);
        y -= fontHeight;
        text("LAP " + std::to_string(std::clamp(craft.lap, 1, iRace.laps())) + "/" + std::to_string(iRace.laps()), *iLargeFont, hudColor, margin, y);

        // top right: times
        y = h - margin - fontHeight;
        text(format_time(craft.finishTime.value_or(iRace.race_time())), *iLargeFont, hudColor, w - margin, y, align::Right);
        y -= smallHeight * 1.6;
        if (!craft.lapTimes.empty())
            text("LAST " + format_time(craft.lapTimes.back()), *iSmallFont, hudColor, w - margin, y, align::Right);
        y -= smallHeight * 1.4;
        if (craft.bestLap)
            text("BEST " + format_time(*craft.bestLap), *iSmallFont, accent, w - margin, y, align::Right);

        // bottom right: speed and energy
        {
            scalar const panelWidth = 240.0;
            scalar const x = w - margin - panelWidth;
            scalar const speed = std::abs(craft.forwardSpeed) * 3.6;
            bar(x, margin, panelWidth, 14.0, craft.energy / 100.0, craft.turboActive ? ng::color{ 0xFF, 0xF0, 0x60 } : accent);
            text("ENERGY", *iSmallFont, hudColor, x, margin + 18.0);
            if (craft.boost > 0.0 || craft.turboActive)
                text("BOOST", *iSmallFont, ng::color{ 0xFF, 0xD0, 0x40 }, x + panelWidth, margin + 18.0, align::Right);
            bar(x, margin + 22.0 + smallHeight, panelWidth, 10.0, speed / 420.0, speed > 340.0 ? ng::color{ 0xFF, 0x7A, 0x10 } : hudColor);
            auto const unitsExtents = text("KM/H", *iFont, hudColor, w - margin, margin + 48.0 + smallHeight, align::Right);
            text(std::to_string(static_cast<int>(std::round(speed))), *iHugeFont, hudColor, w - margin - unitsExtents.cx - unitsExtents.cy * 0.4, margin + 40.0 + smallHeight, align::Right);
        }

        // bottom left: minimap
        paint_minimap(aGc, ng::rect{ ng::point{ margin, margin }, ng::size{ 260.0, 150.0 } });

        // centre messages
        auto const centreY = h * 0.62;
        if (iRace.current_phase() == race::phase::Countdown)
        {
            auto const count = static_cast<int>(std::ceil(iRace.countdown()));
            text(std::to_string(std::max(count, 1)), *iHugeFont, accent, w / 2.0, centreY, align::Centre);
            text("Arrows/WASD: fly   Z/X: airbrakes   Space: turbo   C: camera   P: pause   R: restart   L: lighting   V: livery   F3: statistics   Esc: menu", *iSmallFont, hudColor, w / 2.0, centreY - smallHeight * 3.0, align::Centre);
        }
        else if (iRace.race_time() < 1.0 && iRace.current_phase() == race::phase::Racing)
            text("GO!", *iHugeFont, ng::color{ 0x3C, 0xF0, 0x7A }, w / 2.0, centreY, align::Centre);
        if (iRace.current_phase() == race::phase::Racing && !craft.finished())
        {
            if (iRace.wrong_way() && std::fmod(iClock, 0.6) < 0.4)
                text("WRONG WAY", *iLargeFont, warning, w / 2.0, centreY, align::Centre);
            else if (iFinalLapBanner > 0.0)
                text("FINAL LAP", *iLargeFont, ng::color{ 0xFF, 0xD0, 0x40 }, w / 2.0, centreY, align::Centre);
            // the winner has finished: the time left to
            if (auto const timeLeft = iRace.finish_time_left())
                text("FINISH WITHIN " + std::to_string(static_cast<int>(std::ceil(*timeLeft))) + "s", *iFont, warning, w / 2.0,
                    centreY - fontHeight * 1.4, align::Centre);
        }
        if (craft.finished() && iRace.current_phase() == race::phase::Racing)
            text("FINISHED " + ordinal(position), *iLargeFont, accent, w / 2.0, centreY, align::Centre);
        if (iRace.current_phase() == race::phase::Results)
        {
            scalar rowY = h * 0.72;
            text("RESULTS", *iLargeFont, accent, w / 2.0, rowY, align::Centre);
            rowY -= fontHeight * 1.2;
            // columns as wide as their widest entry (the fonts' sizes depend on the display's DPI)
            auto const standings = iRace.standings();
            std::vector<std::array<std::string, 4>> rows;
            for (std::size_t i = 0; i < standings.size(); ++i)
            {
                auto const& c = iRace.crafts()[standings[i]];
                // (whoever hadn't finished when the race ended didn't)
                rows.push_back({ c.finishTime ? ordinal(i + 1) : std::string{ "DNF" }, c.name, c.finishTime ? format_time(*c.finishTime) : std::string{},
                    c.bestLap ? "BEST " + format_time(*c.bestLap) : std::string{} });
            }
            std::array<ng::font const*, 4> const columnFonts{ &*iFont, &*iFont, &*iFont, &*iSmallFont };
            std::array<scalar, 4> columnWidths{};
            for (auto const& row : rows)
                for (std::size_t column = 0; column < row.size(); ++column)
                    columnWidths[column] = std::max(columnWidths[column], aGc.text_extent(ng::string{ row[column] }, *columnFonts[column]).cx);
            auto const gap = aGc.text_extent(ng::string{ "00" }, *iFont).cx;
            scalar tableWidth = gap * (columnWidths.size() - 1);
            for (auto const width : columnWidths)
                tableWidth += width;
            auto const rowHeight = aGc.text_extent(ng::string{ "0" }, *iFont).cy * 1.3;
            for (std::size_t i = 0; i < rows.size(); ++i)
            {
                auto const colour = standings[i] == race::PlayerIndex ? accent : hudColor;
                scalar x = (w - tableWidth) / 2.0;
                for (std::size_t column = 0; column < rows[i].size(); ++column)
                {
                    // times right aligned
                    bool const rightAligned = column >= 2;
                    text(rows[i][column], *columnFonts[column], colour, rightAligned ? x + columnWidths[column] : x, rowY, rightAligned ? align::Right : align::Left);
                    x += columnWidths[column] + gap;
                }
                rowY -= rowHeight;
            }
            text("R: race again   Esc: menu", *iFont, hudColor, w / 2.0, rowY - 10.0, align::Centre);
        }
        if (iPaused)
            text("PAUSED", *iHugeFont, hudColor, w / 2.0, h * 0.45, align::Centre);
        text(std::string{ sPhysicsNames[static_cast<std::size_t>(iPhysicsModel)] } + " PHYSICS", *iSmallFont, ng::color{ 0x80, 0x90, 0xB0 }, w / 2.0, margin, align::Centre);
    }

    void race_view::paint_menu(ng::i_graphics_context& aGc) const
    {
        // n.b. game coordinates: y up, origin at the bottom left
        auto const area = client_rect();
        scalar const w = area.width();
        scalar const h = area.height();
        ng::color const hudColor = ng::color::White;
        ng::color const accent{ 0x00, 0xE5, 0xFF };
        ng::color const dim{ 0x80, 0x90, 0xB0 };
        auto text = [&](std::string const& aText, ng::font const& aFont, ng::color const& aColor, scalar aY)
        {
            ng::string const label{ aText };
            auto const extents = aGc.text_extent(label, aFont);
            aGc.draw_text(ng::point{ (w - extents.cx) / 2.0, aY }, label, aFont, ng::text_format{ aColor, ng::text_effect{ ng::text_effect_type::Outline, ng::color::Black, 2.0 } });
            return extents;
        };
        // n.b. the scene isn't dimmed behind the menu: the text is outlined
        auto const titleHeight = text("HOVER RACER", *iHugeFont, accent, h * 0.70).cy;
        auto const subtitleY = h * 0.70 - titleHeight * 0.45;
        text(iScreen == screen::Settings ? "SETTINGS" : iSuspended ? "PAUSED" : "a neoGFX example", *iFont, dim, subtitleY);

        auto const physicsName = std::string{ sPhysicsNames[static_cast<std::size_t>(iPhysicsModel)] };
        auto const shadowsName = std::string{ iShadowMode == shadow_mode::Off ? "OFF" : iShadowMode == shadow_mode::Scene ? "SCENE" :
            iShadowMode == shadow_mode::Cascaded ? "CASCADED" : "CAMERA" };
        bool const reversedDepth = ng::service<ng::i_rendering_engine>().scene_depth() == ng::scene_depth::Reversed;
        bool const floatDepth = ng::service<ng::i_rendering_engine>().depth_precision() == ng::depth_precision::Float32;
        auto const depthName = std::string{ reversedDepth ? "REVERSED" : "STANDARD" } + (floatDepth ? " FLOAT" : " 24-BIT");
        std::vector<std::string> const items = iScreen == screen::Settings ?
            std::vector<std::string>{ "TRACK  <  " + iTrack.name() + "  >", std::string{ "TIME  <  " } + sTimeNames[static_cast<std::size_t>(iTimeOfDay)] + "  >",
                "SHADOWS  <  " + shadowsName + "  >", "PHYSICS  <  " + physicsName + "  >", "LAPS  <  " + std::to_string(iRace.laps()) + "  >",
                "DEPTH  <  " + depthName + "  >", "BACK" } :
            iSuspended ? std::vector<std::string>{ "RESUME", "NEW RACE", "SETTINGS", "QUIT" } : std::vector<std::string>{ "RACE", "SETTINGS", "QUIT" };
        // the rows: from below the subtitle down to above the help and the selected setting's description (in the smaller
        // font if the window is too short for the large one)
        auto const smallHeight = aGc.text_extent(ng::string{ "0" }, *iSmallFont).cy;
        scalar const descriptionY = 30.0 + smallHeight * 1.6;
        ng::font const* rowFont = &*iLargeFont;
        auto rowHeight = aGc.text_extent(ng::string{ "0" }, *rowFont).cy;
        scalar const top = subtitleY - rowHeight * 1.6;
        auto const spacingFor = [&](scalar aRowHeight)
        {
            auto const bottom = descriptionY + smallHeight * 1.5 + aRowHeight * 0.2;
            return (top - bottom) / static_cast<scalar>(items.size() - 1u);
        };
        if (spacingFor(rowHeight) < rowHeight * 1.45)
        {
            rowFont = &*iFont;
            rowHeight = aGc.text_extent(ng::string{ "0" }, *rowFont).cy;
        }
        auto const spacing = std::min(rowHeight * 1.7, spacingFor(rowHeight));
        scalar rowWidth = 0.0;
        for (auto const& item : items)
            rowWidth = std::max(rowWidth, aGc.text_extent(ng::string{ item }, *rowFont).cx);
        rowWidth = std::max(rowWidth + rowHeight * 2.0, 520.0);
        scalar y = top;
        for (std::size_t i = 0; i < items.size(); ++i)
        {
            bool const selected = (i == iMenuSelection);
            if (selected)
                aGc.fill_rect(ng::rect{ ng::point{ (w - rowWidth) / 2.0, y - rowHeight * 0.2 }, ng::size{ rowWidth, rowHeight * 1.4 } }, ng::color{ 0x00, 0xE5, 0xFF, 0x38 });
            text(items[i], *rowFont, selected ? accent : hudColor, y);
            y -= spacing;
        }
        if (iScreen == screen::Settings && iMenuSelection == 0)
        {
            std::ostringstream description;
            description << iTrack.description() << " (" << std::fixed << std::setprecision(1) << iTrack.length() / 1000.0 << " km)";
            text(description.str(), *iSmallFont, dim, descriptionY);
        }
        else if (iScreen == screen::Settings && iMenuSelection == 1)
            text(iTimeOfDay == time_of_day::Morning ? "a low sun in the east, glinting off the glass" : iTimeOfDay == time_of_day::Noon ?
                "a high sun" : iTimeOfDay == time_of_day::Evening ? "a low sun in the west, the first windows lit" :
                "the moon and the city's lights", *iSmallFont, dim, descriptionY);
        else if (iScreen == screen::Settings && iMenuSelection == 2)
            text(iShadowMode == shadow_mode::Off ? "no shadows" : iShadowMode == shadow_mode::Scene ?
                "one shadow map covering the whole scene" : iShadowMode == shadow_mode::Cascaded ?
                "cascaded shadow maps: the nearest to the camera the sharpest" :
                "one shadow map following the camera (to 120m)", *iSmallFont, dim, descriptionY);
        else if (iScreen == screen::Settings && iMenuSelection == 3)
            text(sPhysicsDescriptions[static_cast<std::size_t>(iPhysicsModel)], *iSmallFont, dim, descriptionY);
        else if (iScreen == screen::Settings && iMenuSelection == 5)
            text(std::string{ reversedDepth ? "reversed depth (the far plane at 0)" : "standard depth (the far plane at 1)" } +
                (floatDepth ? ", a 32-bit float depth buffer (more memory bandwidth)" : ", a 24-bit depth buffer") +
                (reversedDepth && floatDepth ? ": precise at any distance" : ": less precise with distance"), *iSmallFont, dim, descriptionY);
        text("Up/Down: select   Left/Right: change   Enter: confirm   Esc: back", *iSmallFont, dim, 30.0);
    }

    void race_view::paint_minimap(ng::i_graphics_context& aGc, ng::rect const& aArea) const
    {
        aGc.fill_rect(aArea, ng::color{ 0x00, 0x00, 0x00, 0x70 });
        scalar const inset = 10.0;
        auto const spanX = std::max(iMapMax.x - iMapMin.x, 1.0);
        auto const spanZ = std::max(iMapMax.z - iMapMin.z, 1.0);
        auto const scale = std::min((aArea.width() - inset * 2.0) / spanX, (aArea.height() - inset * 2.0) / spanZ);
        auto const offsetX = aArea.x + (aArea.width() - spanX * scale) / 2.0;
        auto const offsetY = aArea.y + (aArea.height() - spanZ * scale) / 2.0;
        // north (-z) up
        auto to_map = [&](vec3 const& aPoint)
        {
            return ng::point{ offsetX + (aPoint.x - iMapMin.x) * scale, offsetY + (iMapMax.z - aPoint.z) * scale };
        };
        auto const& samples = iTrack.samples();
        ng::pen const trackPen{ ng::color{ 0x60, 0xC8, 0xFF, 0xC0 }, 3.0 };
        for (std::size_t i = 0; i < samples.size(); i += 8)
            aGc.draw_line(to_map(samples[i].position), to_map(samples[(i + 8) % samples.size()].position), trackPen);
        aGc.draw_circle(to_map(samples[0].position), 3.0, ng::pen{ ng::color::White }, ng::color::White);
        // the player last, on top
        for (std::size_t n = iRace.crafts().size(); n-- > 0;)
        {
            auto const i = (n + 1) % iRace.crafts().size();
            auto const position = iRace.pose(i).position;
            auto const& colour = sLiveries[i % sLiveries.size()].hull;
            aGc.draw_circle(to_map(position), i == race::PlayerIndex ? 6.0 : 4.0, ng::pen{ ng::color::Black }, colour);
        }
    }
}
