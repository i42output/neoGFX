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

#include <hover_racer/animal_print.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace hover_racer
{
    namespace
    {
        // Everything is on the unit torus (u, v in [0, 1) wrapping) so that the prints tile.

        std::uint32_t hash(std::int32_t aX, std::int32_t aY, std::uint32_t aSeed)
        {
            std::uint32_t h = static_cast<std::uint32_t>(aX) * 0x8DA6B343u ^ static_cast<std::uint32_t>(aY) * 0xD8163841u ^ aSeed * 0xCB1AB31Fu;
            h ^= h >> 13;
            h *= 0x5BD1E995u;
            h ^= h >> 15;
            return h;
        }

        double unit(std::uint32_t aHash)
        {
            return static_cast<double>(aHash & 0xFFFFFFu) / static_cast<double>(0x1000000u);
        }

        std::int32_t wrap(std::int32_t aValue, std::int32_t aPeriod)
        {
            auto const result = aValue % aPeriod;
            return result < 0 ? result + aPeriod : result;
        }

        double smoothstep(double aEdge0, double aEdge1, double aX)
        {
            auto const t = std::clamp((aX - aEdge0) / (aEdge1 - aEdge0), 0.0, 1.0);
            return t * t * (3.0 - 2.0 * t);
        }

        // value noise with aPeriod lattice cells across the tile (0..1)
        double noise(double aU, double aV, std::int32_t aPeriod, std::uint32_t aSeed)
        {
            auto const x = aU * aPeriod;
            auto const y = aV * aPeriod;
            auto const x0 = static_cast<std::int32_t>(std::floor(x));
            auto const y0 = static_cast<std::int32_t>(std::floor(y));
            auto const fx = smoothstep(0.0, 1.0, x - x0);
            auto const fy = smoothstep(0.0, 1.0, y - y0);
            auto corner = [&](std::int32_t dx, std::int32_t dy) { return unit(hash(wrap(x0 + dx, aPeriod), wrap(y0 + dy, aPeriod), aSeed)); };
            auto const top = corner(0, 0) + (corner(1, 0) - corner(0, 0)) * fx;
            auto const bottom = corner(0, 1) + (corner(1, 1) - corner(0, 1)) * fx;
            return top + (bottom - top) * fy;
        }

        // fractal noise (0..1)
        double fbm(double aU, double aV, std::int32_t aPeriod, std::uint32_t aSeed, int aOctaves = 4)
        {
            double sum = 0.0;
            double amplitude = 0.5;
            double total = 0.0;
            for (int octave = 0; octave < aOctaves; ++octave)
            {
                sum += noise(aU, aV, aPeriod << octave, aSeed + static_cast<std::uint32_t>(octave) * 101u) * amplitude;
                total += amplitude;
                amplitude *= 0.5;
            }
            return sum / total;
        }

        // cellular (Worley) noise: aCells feature points across the tile, one per cell, jittered; distances in cell units
        struct cell
        {
            double f1;                  // distance to the nearest feature point
            double f2;                  // ... and the next nearest
            std::uint32_t id;           // the nearest point's cell
            double dx;                  // offset from the nearest point
            double dy;
        };

        cell cellular(double aU, double aV, std::int32_t aCells, double aJitter, std::uint32_t aSeed, bool aStaggered = false)
        {
            auto const x = aU * aCells;
            auto const y = aV * aCells;
            auto const cx = static_cast<std::int32_t>(std::floor(x));
            auto const cy = static_cast<std::int32_t>(std::floor(y));
            cell result{ 1e9, 1e9, 0u, 0.0, 0.0 };
            for (std::int32_t dy = -2; dy <= 2; ++dy)
                for (std::int32_t dx = -2; dx <= 2; ++dx)
                {
                    auto const ix = cx + dx;
                    auto const iy = cy + dy;
                    auto const wx = wrap(ix, aCells);
                    auto const wy = wrap(iy, aCells);
                    auto const h = hash(wx, wy, aSeed);
                    double const stagger = (aStaggered && (wy % 2) == 1) ? 0.5 : 0.0;
                    auto const px = ix + 0.5 + stagger + (unit(h) - 0.5) * aJitter;
                    auto const py = iy + 0.5 + (unit(h * 0x9E3779B9u) - 0.5) * aJitter;
                    auto const ox = x - px;
                    auto const oy = y - py;
                    auto const d = std::sqrt(ox * ox + oy * oy);
                    if (d < result.f1)
                    {
                        result.f2 = result.f1;
                        result.f1 = d;
                        result.id = static_cast<std::uint32_t>(wy * aCells + wx);
                        result.dx = ox;
                        result.dy = oy;
                    }
                    else if (d < result.f2)
                        result.f2 = d;
                }
            return result;
        }

        struct color
        {
            double r, g, b;
        };

        color to_color(print_colors::rgb const& aColor)
        {
            return color{ aColor.red / 255.0, aColor.green / 255.0, aColor.blue / 255.0 };
        }

        color mix(color const& aFrom, color const& aTo, double aAmount)
        {
            auto const t = std::clamp(aAmount, 0.0, 1.0);
            return color{ aFrom.r + (aTo.r - aFrom.r) * t, aFrom.g + (aTo.g - aFrom.g) * t, aFrom.b + (aTo.b - aFrom.b) * t };
        }

        color shade(color const& aColor, double aFactor)
        {
            return color{ aColor.r * aFactor, aColor.g * aFactor, aColor.b * aFactor };
        }

        color tiger(double u, double v, double aPixel, color const& base, color const& pattern, color const& accent, std::uint32_t seed)
        {
            // stripes across the body (bands of v), wavy, tapering where the mask thins them
            auto const wave = fbm(u, v, 4, seed) - 0.5;
            auto const s = 0.5 + 0.5 * std::sin(2.0 * std::numbers::pi * (7.0 * v + 1.2 * wave + 0.25 * std::sin(2.0 * std::numbers::pi * u)));
            auto const width = 0.12 + 0.5 * smoothstep(0.35, 0.75, fbm(u, v, 3, seed + 7u));
            auto const edge = aPixel * 20.0;
            auto const stripe = smoothstep(1.0 - width - edge, 1.0 - width + edge, s);
            auto const coat = mix(base, accent, 0.45 * smoothstep(0.45, 0.8, fbm(u, v, 2, seed + 13u)));
            return mix(coat, pattern, stripe);
        }

        color leopard(double u, double v, double aPixel, color const& base, color const& pattern, color const& accent, std::uint32_t seed)
        {
            std::int32_t const cells = 5;
            auto const edge = aPixel * cells * 1.5;
            auto const c = cellular(u, v, cells, 0.75, seed);
            // rosettes: a broken ring (the rim) around a tinted centre
            auto const wobble = (fbm(u, v, 16, seed + 3u) - 0.5) * 0.12;
            auto const radius = 0.30 + 0.08 * (unit(c.id * 0x27D4EB2Du) - 0.5) + wobble;
            auto const thickness = 0.10;
            auto const angle = std::atan2(c.dy, c.dx);
            auto const broken = 0.5 + 0.5 * std::sin(angle * 3.0 + unit(c.id * 0x165667B1u) * 6.0);
            auto const rim = smoothstep(radius - thickness - edge, radius - thickness + edge, c.f1) *
                (1.0 - smoothstep(radius + thickness - edge, radius + thickness + edge, c.f1)) * smoothstep(0.15, 0.35, broken);
            auto const centre = 1.0 - smoothstep(radius - thickness - edge, radius - thickness + edge, c.f1);
            auto result = mix(base, accent, centre * 0.8);
            // small spots between the rosettes
            auto const small = cellular(u, v, 11, 0.9, seed + 31u);
            auto const between = smoothstep(0.48, 0.55, c.f1);
            auto const spot = (1.0 - smoothstep(0.16 - edge, 0.16 + edge, small.f1 * (1.0 + (unit(small.id) - 0.5) * 0.6))) * between;
            return mix(result, pattern, std::max(rim, spot));
        }

        color giraffe(double u, double v, double aPixel, color const& base, color const& pattern, color const& accent, std::uint32_t seed)
        {
            std::int32_t const cells = 6;
            auto const edge = aPixel * cells * 1.5;
            auto const warpU = u + (fbm(u, v, 8, seed + 5u) - 0.5) * 0.04;
            auto const warpV = v + (fbm(u, v, 8, seed + 9u) - 0.5) * 0.04;
            auto const c = cellular(warpU - std::floor(warpU), warpV - std::floor(warpV), cells, 0.85, seed);
            // patches (each a slightly different tint, darker at the middle) separated by lines of the coat
            auto const border = 1.0 - smoothstep(0.10 - edge, 0.10 + edge, c.f2 - c.f1);
            auto patch = mix(pattern, accent, unit(c.id * 0x85EBCA6Bu) * 0.55);
            patch = shade(patch, 0.8 + 0.2 * smoothstep(0.0, 0.6, c.f1));
            return mix(patch, base, border);
        }

        color snake(double u, double v, double aPixel, color const& base, color const& pattern, color const& accent, std::uint32_t seed)
        {
            std::int32_t const cells = 16;
            auto const edge = aPixel * cells * 1.5;
            auto const c = cellular(u, v, cells, 0.0, seed, true);
            // a diamond back pattern, then scales: outlined, shaded across each one
            auto const du = u * 3.0;
            auto const dv = v * 2.0;
            auto const diamond = std::abs(du - std::floor(du) - 0.5) + std::abs(dv - std::floor(dv) - 0.5);
            auto const inDiamond = 1.0 - smoothstep(0.30 - 0.02, 0.30 + 0.02, diamond);
            auto const ringOfDiamond = (1.0 - smoothstep(0.38 - 0.02, 0.38 + 0.02, diamond)) * (1.0 - inDiamond);
            auto scale = mix(base, accent, inDiamond);
            scale = mix(scale, pattern, ringOfDiamond);
            scale = shade(scale, 1.1 - 0.45 * smoothstep(0.0, 0.7, c.f1) + 0.25 * std::clamp(-c.dy, 0.0, 0.5));
            auto const outline = 1.0 - smoothstep(0.06 - edge, 0.06 + edge, c.f2 - c.f1);
            return mix(scale, shade(pattern, 0.6), outline * 0.85);
        }

        color zebra(double u, double v, double aPixel, color const& base, color const& pattern, color const& accent, std::uint32_t seed)
        {
            auto const wave = fbm(u, v, 3, seed) - 0.5;
            auto const fork = fbm(u, v, 6, seed + 17u) - 0.5;
            auto const s = std::sin(2.0 * std::numbers::pi * (9.0 * v + 1.6 * wave + 0.35 * std::sin(2.0 * std::numbers::pi * (u + 0.3 * fork))));
            auto const edge = aPixel * 30.0;
            auto const stripe = smoothstep(-0.05 - edge, -0.05 + edge, s);
            auto const coat = mix(base, accent, 0.25 * fbm(u, v, 2, seed + 23u));
            return mix(coat, pattern, stripe);
        }

        color cheetah(double u, double v, double aPixel, color const& base, color const& pattern, color const& accent, std::uint32_t seed)
        {
            std::int32_t const cells = 12;
            auto const edge = aPixel * cells * 1.5;
            auto const c = cellular(u, v, cells, 0.8, seed);
            auto const radius = 0.17 + 0.10 * unit(c.id * 0xC2B2AE35u);
            auto const ragged = 1.0 + (fbm(u, v, 24, seed + 3u) - 0.5) * 0.6;
            auto const spot = 1.0 - smoothstep(radius - edge, radius + edge, c.f1 * ragged);
            auto const coat = mix(base, accent, 0.5 * smoothstep(0.4, 0.8, fbm(u, v, 3, seed + 11u)));
            return mix(coat, pattern, spot);
        }

        color cow(double u, double v, double aPixel, color const& base, color const& pattern, color const& accent, std::uint32_t seed)
        {
            auto const n = 0.75 * fbm(u, v, 4, seed, 3) + 0.25 * fbm(u, v, 16, seed + 5u, 2);
            auto const edge = aPixel * 4.0;
            auto const patch = smoothstep(0.52 - edge, 0.52 + edge, n);
            auto const halo = smoothstep(0.50 - edge, 0.50 + edge, n) * (1.0 - patch);
            return mix(mix(base, accent, halo), pattern, patch);
        }

        std::array<std::uint32_t, 256> const& crc_table()
        {
            static std::array<std::uint32_t, 256> const sTable = []()
            {
                std::array<std::uint32_t, 256> table{};
                for (std::uint32_t n = 0; n < 256u; ++n)
                {
                    std::uint32_t c = n;
                    for (int k = 0; k < 8; ++k)
                        c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                    table[n] = c;
                }
                return table;
            }();
            return sTable;
        }

        void put_u32(std::vector<std::uint8_t>& aOut, std::uint32_t aValue)
        {
            aOut.push_back(static_cast<std::uint8_t>(aValue >> 24));
            aOut.push_back(static_cast<std::uint8_t>(aValue >> 16));
            aOut.push_back(static_cast<std::uint8_t>(aValue >> 8));
            aOut.push_back(static_cast<std::uint8_t>(aValue));
        }

        void put_chunk(std::vector<std::uint8_t>& aOut, char const (&aType)[5], std::vector<std::uint8_t> const& aData)
        {
            put_u32(aOut, static_cast<std::uint32_t>(aData.size()));
            auto const start = aOut.size();
            aOut.insert(aOut.end(), aType, aType + 4);
            aOut.insert(aOut.end(), aData.begin(), aData.end());
            std::uint32_t crc = 0xFFFFFFFFu;
            for (auto i = start; i < aOut.size(); ++i)
                crc = crc_table()[(crc ^ aOut[i]) & 0xFFu] ^ (crc >> 8);
            put_u32(aOut, crc ^ 0xFFFFFFFFu);
        }
    }

    std::vector<std::uint8_t> generate_print(animal_print aPrint, print_colors const& aColors, std::uint32_t aSize, std::uint32_t aSeed)
    {
        auto const base = to_color(aColors.base);
        auto const pattern = to_color(aColors.pattern);
        auto const accent = to_color(aColors.accent);
        double const pixel = 1.0 / aSize;
        std::vector<std::uint8_t> result(static_cast<std::size_t>(aSize) * aSize * 4u);
        for (std::uint32_t y = 0; y < aSize; ++y)
            for (std::uint32_t x = 0; x < aSize; ++x)
            {
                double const u = (x + 0.5) * pixel;
                double const v = (y + 0.5) * pixel;
                color c;
                switch (aPrint)
                {
                case animal_print::Tiger:
                default:
                    c = tiger(u, v, pixel, base, pattern, accent, aSeed);
                    break;
                case animal_print::Leopard:
                    c = leopard(u, v, pixel, base, pattern, accent, aSeed);
                    break;
                case animal_print::Giraffe:
                    c = giraffe(u, v, pixel, base, pattern, accent, aSeed);
                    break;
                case animal_print::Snake:
                    c = snake(u, v, pixel, base, pattern, accent, aSeed);
                    break;
                case animal_print::Zebra:
                    c = zebra(u, v, pixel, base, pattern, accent, aSeed);
                    break;
                case animal_print::Cheetah:
                    c = cheetah(u, v, pixel, base, pattern, accent, aSeed);
                    break;
                case animal_print::Cow:
                    c = cow(u, v, pixel, base, pattern, accent, aSeed);
                    break;
                }
                auto* const out = &result[(static_cast<std::size_t>(y) * aSize + x) * 4u];
                out[0] = static_cast<std::uint8_t>(std::round(std::clamp(c.r, 0.0, 1.0) * 255.0));
                out[1] = static_cast<std::uint8_t>(std::round(std::clamp(c.g, 0.0, 1.0) * 255.0));
                out[2] = static_cast<std::uint8_t>(std::round(std::clamp(c.b, 0.0, 1.0) * 255.0));
                out[3] = 0xFFu;
            }
        return result;
    }

    std::vector<std::uint8_t> encode_png(std::vector<std::uint8_t> const& aPixels, std::uint32_t aWidth, std::uint32_t aHeight)
    {
        // scanlines (filter type 0 (none) then RGBA)
        std::vector<std::uint8_t> raw;
        raw.reserve(static_cast<std::size_t>(aHeight) * (aWidth * 4u + 1u));
        for (std::uint32_t y = 0; y < aHeight; ++y)
        {
            raw.push_back(0u);
            auto const row = aPixels.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * aWidth * 4u);
            raw.insert(raw.end(), row, row + static_cast<std::ptrdiff_t>(aWidth * 4u));
        }
        // zlib stream of stored (uncompressed) deflate blocks
        std::vector<std::uint8_t> zlib{ 0x78u, 0x01u };
        std::size_t offset = 0;
        do
        {
            auto const length = std::min<std::size_t>(raw.size() - offset, 0xFFFFu);
            bool const last = (offset + length == raw.size());
            zlib.push_back(last ? 1u : 0u);
            zlib.push_back(static_cast<std::uint8_t>(length));
            zlib.push_back(static_cast<std::uint8_t>(length >> 8));
            zlib.push_back(static_cast<std::uint8_t>(~length));
            zlib.push_back(static_cast<std::uint8_t>(~length >> 8));
            zlib.insert(zlib.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset), raw.begin() + static_cast<std::ptrdiff_t>(offset + length));
            offset += length;
        } while (offset < raw.size());
        std::uint32_t a = 1u;
        std::uint32_t b = 0u;
        for (auto byte : raw)
        {
            a = (a + byte) % 65521u;
            b = (b + a) % 65521u;
        }
        put_u32(zlib, (b << 16) | a);

        std::vector<std::uint8_t> png{ 0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n' };
        std::vector<std::uint8_t> header;
        put_u32(header, aWidth);
        put_u32(header, aHeight);
        header.insert(header.end(), { 8u, 6u, 0u, 0u, 0u }); // 8 bits, RGBA, deflate, adaptive filtering, no interlace
        put_chunk(png, "IHDR", header);
        put_chunk(png, "IDAT", zlib);
        put_chunk(png, "IEND", {});
        return png;
    }
}
