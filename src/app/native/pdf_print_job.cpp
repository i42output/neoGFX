// pdf_print_job.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
  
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
#include <cstring>
#include <filesystem>
#include <format>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <zlib.h>

#include "pdf_print_job.hpp"

namespace neogfx
{
    namespace
    {
        std::string number(double aValue)
        {
            auto result = std::format("{:.4f}", aValue); // (never in the user's locale)
            result.erase(result.find_last_not_of('0') + 1);
            if (result.back() == '.')
                result.pop_back();
            return result == "-0" ? "0" : result;
        }

        std::string rgb(color const& aColor)
        {
            return number(aColor.red() / 255.0) + ' ' + number(aColor.green() / 255.0) + ' ' + number(aColor.blue() / 255.0);
        }

        std::string deflated(std::string const& aData)
        {
            auto size = ::compressBound(static_cast<uLong>(aData.size()));
            std::string result(size, '\0');
            if (::compress2(reinterpret_cast<Bytef*>(result.data()), &size, reinterpret_cast<Bytef const*>(aData.data()), static_cast<uLong>(aData.size()), Z_DEFAULT_COMPRESSION) != Z_OK)
                throw i_print_service::print_error{ "can't compress" };
            result.resize(size);
            return result;
        }

        std::string hex(std::u16string_view aText)
        {
            std::string result;
            for (auto const ch : aText)
                result += std::format("{:04X}", static_cast<unsigned>(ch));
            return result;
        }

        std::u16string to_utf16(std::u32string const& aText)
        {
            std::u16string result;
            for (auto const ch : aText)
                if (ch < 0x10000)
                    result += static_cast<char16_t>(ch);
                else
                {
                    result += static_cast<char16_t>(0xD800 + ((ch - 0x10000) >> 10));
                    result += static_cast<char16_t>(0xDC00 + ((ch - 0x10000) & 0x3FF));
                }
            return result;
        }

        std::string text_string(std::string const& aUtf8)
        {
            std::u32string text;
            for (std::size_t i = 0; i < aUtf8.size();)
            {
                auto const lead = static_cast<unsigned char>(aUtf8[i]);
                std::size_t const length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
                char32_t ch = length == 1 ? lead : lead & (0x7F >> length);
                for (std::size_t j = 1; j < length && i + j < aUtf8.size(); ++j)
                    ch = (ch << 6) | (static_cast<unsigned char>(aUtf8[i + j]) & 0x3F);
                text += ch;
                i += length;
            }
            return "<FEFF" + hex(to_utf16(text)) + ">";
        }

        // the tables of one font of a font file
        class sfnt
        {
        public:
            sfnt(void const* aData, std::size_t aSize, std::uint32_t aIndex) :
                iData{ static_cast<std::uint8_t const*>(aData), aSize }
            {
                std::size_t offset = 0;
                if (tag(0) == "ttcf")
                    offset = u32(12 + 4 * std::size_t{ aIndex });
                auto const count = u16(offset + 4);
                for (std::size_t i = 0; i < count; ++i)
                {
                    auto const entry = offset + 12 + 16 * i;
                    std::size_t const start = u32(entry + 8), length = u32(entry + 12);
                    if (start <= iData.size() && length <= iData.size() - start)
                        iTables[tag(entry)] = iData.substr(start, length);
                }
            }
        public:
            bool has(std::string const& aTag) const { return iTables.contains(aTag); }
            std::string table(std::string const& aTag) const
            {
                auto const existing = iTables.find(aTag);
                return existing != iTables.end() ? std::string{ reinterpret_cast<char const*>(existing->second.data()), existing->second.size() } : std::string{};
            }
            // a TrueType font with only the outlines of the glyphs given (and those they are made from); the glyphs keep their indexes
            std::string subset(std::set<std::uint32_t> aGlyphs) const
            {
                auto const head = table("head"), loca = table("loca"), glyf = table("glyf"), maxp = table("maxp");
                if (head.size() < 54 || maxp.size() < 6 || loca.empty())
                    throw i_print_service::print_error{ "bad font" };
                bool const longOffsets = be16(head, 50) != 0;
                std::size_t const count = be16(maxp, 4);
                auto const offset_of = [&](std::size_t aGlyph) -> std::size_t
                {
                    auto const at = aGlyph * (longOffsets ? 4 : 2);
                    if (at + (longOffsets ? 4 : 2) > loca.size())
                        return glyf.size();
                    return std::min(longOffsets ? std::size_t{ be32(loca, at) } : be16(loca, at) * std::size_t{ 2 }, glyf.size());
                };
                aGlyphs.insert(0u);
                std::vector<std::uint32_t> toVisit{ aGlyphs.begin(), aGlyphs.end() };
                while (!toVisit.empty())
                {
                    auto const glyph = toVisit.back();
                    toVisit.pop_back();
                    if (glyph >= count)
                        continue;
                    auto at = offset_of(glyph);
                    auto const end = offset_of(glyph + 1u);
                    if (end < at + 10 || static_cast<std::int16_t>(be16(glyf, at)) >= 0)
                        continue;
                    at += 10;
                    for (bool more = true; more && at + 4 <= end;)
                    {
                        auto const flags = be16(glyf, at);
                        if (auto const part = be16(glyf, at + 2); aGlyphs.insert(part).second)
                            toVisit.push_back(part);
                        at += 4 + ((flags & 0x0001) ? 4 : 2) + ((flags & 0x0008) ? 2 : (flags & 0x0040) ? 4 : (flags & 0x0080) ? 8 : 0);
                        more = (flags & 0x0020) != 0;
                    }
                }
                std::string newGlyf, newLoca;
                for (std::size_t glyph = 0; glyph < count; ++glyph)
                {
                    put32(newLoca, static_cast<std::uint32_t>(newGlyf.size()));
                    if (auto const start = offset_of(glyph), end = offset_of(glyph + 1); end > start && aGlyphs.contains(static_cast<std::uint32_t>(glyph)))
                    {
                        newGlyf.append(glyf, start, end - start);
                        newGlyf.resize((newGlyf.size() + 3) & ~std::size_t{ 3 }, '\0');
                    }
                }
                put32(newLoca, static_cast<std::uint32_t>(newGlyf.size()));
                auto newHead = head;
                newHead[50] = 0;
                newHead[51] = 1; // long offsets
                std::map<std::string, std::string> tables{ { "glyf", newGlyf }, { "head", newHead }, { "loca", newLoca }, { "maxp", maxp } };
                for (auto const name : { "cvt ", "fpgm", "hhea", "hmtx", "prep" })
                    if (has(name))
                        tables[name] = table(name);
                std::string result;
                put32(result, 0x00010000u);
                auto const n = static_cast<std::uint16_t>(tables.size());
                std::uint16_t power = 1, selector = 0;
                while (power * 2 <= n)
                {
                    power *= 2;
                    ++selector;
                }
                for (auto const value : { n, static_cast<std::uint16_t>(power * 16), selector, static_cast<std::uint16_t>((n - power) * 16) })
                    put16(result, value);
                std::size_t start = 12 + 16 * tables.size();
                for (auto const& [name, contents] : tables)
                {
                    std::uint32_t checksum = 0;
                    for (std::size_t i = 0; i < contents.size(); ++i)
                        checksum += std::uint32_t{ static_cast<std::uint8_t>(contents[i]) } << (24 - 8 * (i % 4));
                    result += name;
                    put32(result, checksum);
                    put32(result, static_cast<std::uint32_t>(start));
                    put32(result, static_cast<std::uint32_t>(contents.size()));
                    start += (contents.size() + 3) & ~std::size_t{ 3 };
                }
                for (auto const& [name, contents] : tables)
                {
                    result += contents;
                    result.resize((result.size() + 3) & ~std::size_t{ 3 }, '\0');
                }
                return result;
            }
        private:
            std::uint8_t at(std::size_t aOffset) const
            {
                if (aOffset >= iData.size())
                    throw i_print_service::print_error{ "bad font" };
                return iData[aOffset];
            }
            std::uint16_t u16(std::size_t aOffset) const { return static_cast<std::uint16_t>(at(aOffset) << 8 | at(aOffset + 1)); }
            std::uint32_t u32(std::size_t aOffset) const { return std::uint32_t{ u16(aOffset) } << 16 | u16(aOffset + 2); }
            std::string tag(std::size_t aOffset) const
            {
                std::string result;
                for (std::size_t i = 0; i < 4; ++i)
                    result += static_cast<char>(at(aOffset + i));
                return result;
            }
            static std::uint16_t be16(std::string const& aData, std::size_t aOffset)
            {
                return static_cast<std::uint16_t>(static_cast<std::uint8_t>(aData.at(aOffset)) << 8 | static_cast<std::uint8_t>(aData.at(aOffset + 1)));
            }
            static std::uint32_t be32(std::string const& aData, std::size_t aOffset) { return std::uint32_t{ be16(aData, aOffset) } << 16 | be16(aData, aOffset + 2); }
            static void put16(std::string& aData, std::uint16_t aValue)
            {
                aData += static_cast<char>(aValue >> 8);
                aData += static_cast<char>(aValue & 0xFF);
            }
            static void put32(std::string& aData, std::uint32_t aValue)
            {
                put16(aData, static_cast<std::uint16_t>(aValue >> 16));
                put16(aData, static_cast<std::uint16_t>(aValue & 0xFFFF));
            }
        private:
            std::basic_string_view<std::uint8_t> iData;
            std::map<std::string, std::basic_string_view<std::uint8_t>> iTables;
        };
    }

    pdf_print_job::pdf_print_job(print_settings const& aSettings, std::string const& aPath) :
        iSettings{ aSettings },
        iPath{ aPath },
        iFile{ std::filesystem::path{ std::u8string{ aPath.begin(), aPath.end() } }, std::ios::binary | std::ios::trunc },
        iScale{ 72.0 / aSettings.resolution },
        iExtents{ aSettings.page_extents() / 25.4 * 72.0 }
    {
        if (!iFile)
            throw i_print_service::print_error{ "can't write " + aPath };
        iFile << "%PDF-1.7\n%\xE2\xE3\xCF\xD3\n";
        iCatalog = new_object();
        iPages = new_object();
    }

    pdf_print_job::~pdf_print_job()
    {
        if (!iEnded)
        {
            iFile.close();
            std::error_code ec;
            std::filesystem::remove(std::filesystem::path{ std::u8string{ iPath.begin(), iPath.end() } }, ec);
        }
    }

    std::size_t pdf_print_job::new_object()
    {
        iOffsets.push_back(0);
        return iOffsets.size();
    }

    void pdf_print_job::write_object(std::size_t aObject, std::string const& aContents)
    {
        iOffsets[aObject - 1] = static_cast<std::size_t>(iFile.tellp());
        iFile << aObject << " 0 obj\n" << aContents << "\nendobj\n";
    }

    void pdf_print_job::write_stream(std::size_t aObject, std::string const& aDictionary, std::string const& aData)
    {
        auto const data = deflated(aData);
        write_object(aObject, std::format("<<{} /Filter /FlateDecode /Length {}>>\nstream\n", aDictionary, data.size()) + data + "\nendstream");
    }

    std::string pdf_print_job::position(point const& aPoint) const
    {
        return number(aPoint.x) + ' ' + number(aPoint.y) + ' ';
    }

    std::string pdf_print_job::path(print_path const& aPath) const
    {
        std::string result;
        for (auto const& s : aPath.segments)
            switch (s.type)
            {
            case print_path::segment::Move:
                result += position(s.p[0]) + "m ";
                break;
            case print_path::segment::Line:
                result += position(s.p[0]) + "l ";
                break;
            case print_path::segment::Curve:
                result += position(s.p[0]) + position(s.p[1]) + position(s.p[2]) + "c ";
                break;
            case print_path::segment::Close:
                result += "h ";
                break;
            }
        return result;
    }

    std::string pdf_print_job::alpha(double aAlpha)
    {
        auto const value = number(aAlpha);
        auto const name = std::format("/A{}", static_cast<int>(std::round(aAlpha * 1000.0)));
        iPageStates[name] = "<</ca " + value + " /CA " + value + ">>";
        return name + " gs ";
    }

    // (a shading in the current coordinates and, if its colours' alphas differ, the graphics state that masks it)
    std::string pdf_print_job::shading(print_gradient const& aGradient)
    {
        auto stops = aGradient.stops;
        if (stops.empty())
            return {};
        std::stable_sort(stops.begin(), stops.end(), [](auto const& lhs, auto const& rhs) { return lhs.first < rhs.first; });
        if (stops.front().first > 0.0)
            stops.insert(stops.begin(), { 0.0, stops.front().second });
        if (stops.back().first < 1.0)
            stops.emplace_back(1.0, stops.back().second);
        auto const make = [&](bool aAlpha)
        {
            auto const component = [&](color const& aColor) { return aAlpha ? number(aColor.alpha() / 255.0) : rgb(aColor); };
            std::string functions, bounds, encode;
            for (std::size_t i = 0; i + 1 < stops.size(); ++i)
            {
                functions += "<</FunctionType 2 /Domain [0 1] /N 1 /C0 [" + component(stops[i].second) + "] /C1 [" + component(stops[i + 1].second) + "]>> ";
                if (i > 0)
                    bounds += number(stops[i].first) + ' ';
                encode += "0 1 ";
            }
            auto const radius = std::hypot(aGradient.to.x - aGradient.from.x, aGradient.to.y - aGradient.from.y);
            return std::string{ "<</ShadingType " } + (aGradient.radial ? "3" : "2") + " /ColorSpace " + (aAlpha ? "/DeviceGray" : "/DeviceRGB") +
                " /Coords [" + (aGradient.radial ? position(aGradient.from) + "0 " + position(aGradient.from) + number(radius) : position(aGradient.from) + position(aGradient.to)) +
                "] /Extend [true true] /Function <</FunctionType 3 /Domain [0 1] /Functions [" + functions + "] /Bounds [" + bounds + "] /Encode [" + encode + "]>>>>";
        };
        std::string result;
        if (std::any_of(stops.begin(), stops.end(), [&](auto const& s) { return s.second.alpha() != stops[0].second.alpha(); }))
        {
            auto const form = new_object();
            write_stream(form, std::format("/Type /XObject /Subtype /Form /BBox [-32000 -32000 32000 32000] /Group <</S /Transparency /CS /DeviceGray>> /Resources <</Shading <</S0 {}>>>>", make(true)), "/S0 sh");
            auto const name = std::format("/M{}", form);
            iPageStates[name] = std::format("<</SMask <</S /Luminosity /G {} 0 R>>>>", form);
            result += name + " gs ";
        }
        else
            result += alpha(stops[0].second.alpha() / 255.0);
        auto const name = std::format("/S{}", iPageShadings.size());
        iPageShadings[name] = make(false);
        return result + name + " sh ";
    }

    void pdf_print_job::begin_page()
    {
        iContents = std::format("{} 0 0 {} 0 {} cm\n", number(iScale), number(-iScale), number(iExtents.cy));
        iPageFonts.clear();
        iPageImages.clear();
        iPageStates.clear();
        iPageShadings.clear();
    }

    void pdf_print_job::push_clip(rect const& aRect)
    {
        iContents += "q " + position(aRect.top_left()) + number(aRect.cx) + ' ' + number(aRect.cy) + " re W n\n";
    }

    void pdf_print_job::pop_clip()
    {
        iContents += "Q\n";
    }

    void pdf_print_job::fill(print_path const& aPath, print_paint const& aPaint)
    {
        if (std::holds_alternative<color>(aPaint))
        {
            auto const& c = std::get<color>(aPaint);
            iContents += alpha(c.alpha() / 255.0) + rgb(c) + " rg " + path(aPath) + "f*\n";
        }
        else
            iContents += "q " + path(aPath) + "W* n " + shading(std::get<print_gradient>(aPaint)) + "Q\n";
    }

    void pdf_print_job::stroke(print_path const& aPath, print_stroke const& aStroke)
    {
        color c;
        if (std::holds_alternative<color>(aStroke.paint))
            c = std::get<color>(aStroke.paint);
        else if (auto const& stops = std::get<print_gradient>(aStroke.paint).stops; !stops.empty())
            c = stops[stops.size() / 2].second; // (lines are too thin for a gradient to matter)
        std::string dash;
        for (auto const& d : aStroke.dash)
            dash += number(d) + ' ';
        iContents += alpha(c.alpha() / 255.0) + rgb(c) + " RG " + number(aStroke.width) + " w [" + dash + "] 0 d " + path(aPath) + "S\n";
    }

    pdf_print_job::font_resource& pdf_print_job::font(print_glyph_run const& aRun, std::size_t& aId)
    {
        auto existing = std::find_if(iFonts.begin(), iFonts.end(), [&](font_resource const& f) { return f.data == aRun.fontData && f.index == aRun.fontIndex; });
        if (existing == iFonts.end())
        {
            iFonts.push_back(font_resource{ aRun.fontData, aRun.fontDataSize, aRun.fontIndex, aRun.fontName, new_object(), {} });
            existing = std::prev(iFonts.end());
        }
        aId = static_cast<std::size_t>(existing - iFonts.begin());
        return *existing;
    }

    void pdf_print_job::draw_glyphs(print_glyph_run const& aRun)
    {
        if (aRun.glyphs.empty())
            return;
        std::size_t id = 0;
        auto& f = font(aRun, id);
        iPageFonts.insert(id);
        iContents += "BT " + alpha(aRun.ink.alpha() / 255.0) + rgb(aRun.ink) + " rg " + std::format("/F{} ", id) + number(aRun.emSize) + " Tf ";
        iContents += aRun.emulatedBold ? rgb(aRun.ink) + " RG " + number(aRun.emSize / 30.0) + " w [] 0 d 2 Tr " : "0 Tr ";
        for (auto const& g : aRun.glyphs)
        {
            if (auto& text = f.glyphs[g.index]; text.empty())
                text = g.text;
            iContents += std::string{ "1 0 " } + (aRun.emulatedItalic ? "0.25" : "0") + " -1 " + position(g.origin) + std::format("Tm <{:04X}> Tj ", g.index);
        }
        iContents += "ET\n";
    }

    void pdf_print_job::draw_image(rect const& aRect, print_image const& aImage)
    {
        std::string pixels, mask;
        std::size_t const count = std::size_t{ aImage.width } * aImage.height;
        if (count == 0 || aImage.pixels.size() < count * 4)
            return;
        pixels.reserve(count * 3);
        mask.reserve(count);
        bool opaque = true;
        for (std::size_t i = 0; i < count; ++i)
        {
            pixels.append(reinterpret_cast<char const*>(&aImage.pixels[i * 4]), 3);
            mask += static_cast<char>(aImage.pixels[i * 4 + 3]);
            opaque = opaque && aImage.pixels[i * 4 + 3] == 255;
        }
        std::string maskReference;
        if (!opaque)
        {
            auto const object = new_object();
            write_stream(object, std::format("/Type /XObject /Subtype /Image /Width {} /Height {} /ColorSpace /DeviceGray /BitsPerComponent 8", aImage.width, aImage.height), mask);
            maskReference = std::format(" /SMask {} 0 R", object);
        }
        auto const object = new_object();
        write_stream(object, std::format("/Type /XObject /Subtype /Image /Width {} /Height {} /ColorSpace /DeviceRGB /BitsPerComponent 8{}", aImage.width, aImage.height, maskReference), pixels);
        auto const name = std::format("/I{}", object);
        iPageImages[name] = object;
        iContents += "q " + alpha(1.0) + number(aRect.cx) + " 0 0 " + number(-aRect.cy) + ' ' + number(aRect.x) + ' ' + number(aRect.y + aRect.cy) + " cm " + name + " Do Q\n";
    }

    void pdf_print_job::end_page()
    {
        std::string fonts, images, states, shadings;
        for (auto const f : iPageFonts)
            fonts += std::format("/F{} {} 0 R ", f, iFonts[f].object);
        for (auto const& [name, object] : iPageImages)
            images += std::format("{} {} 0 R ", name, object);
        for (auto const& [name, state] : iPageStates)
            states += name + ' ' + state + ' ';
        for (auto const& [name, shading] : iPageShadings)
            shadings += name + ' ' + shading + ' ';
        auto const contents = new_object(), page = new_object();
        write_stream(contents, {}, iContents);
        write_object(page, std::format("<</Type /Page /Parent {} 0 R /MediaBox [0 0 {} {}] /Contents {} 0 R /Resources <</Font <<{}>> /XObject <<{}>> /ExtGState <<{}>> /Shading <<{}>>>>>>",
            iPages, number(iExtents.cx), number(iExtents.cy), contents, fonts, images, states, shadings));
        iPageObjects.push_back(page);
    }

    void pdf_print_job::write_font(font_resource const& aFont)
    {
        FT_Library library;
        if (FT_Init_FreeType(&library) != 0)
            throw i_print_service::print_error{ "can't use FreeType" };
        struct done { FT_Library library; ~done() { FT_Done_FreeType(library); } } cleanup{ library }; // (and its faces)
        FT_Face face;
        if (FT_New_Memory_Face(library, static_cast<FT_Byte const*>(aFont.data), static_cast<FT_Long>(aFont.size), static_cast<FT_Long>(aFont.index), &face) != 0)
            throw i_print_service::print_error{ "can't read font" };
        double const unit = 1000.0 / (face->units_per_EM != 0 ? face->units_per_EM : 1000);
        sfnt const tables{ aFont.data, aFont.size, aFont.index };
        bool const trueType = tables.has("glyf");
        std::string name;
        for (auto const ch : aFont.name)
            if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '-')
                name += ch;
        name = std::format("{}{}{}{}{}{}+{}", char('A' + aFont.object / 17576 % 26), char('A' + aFont.object / 676 % 26), char('A' + aFont.object / 26 % 26), char('A' + aFont.object % 26), 'N', 'G', name.empty() ? "Font" : name);
        std::set<std::uint32_t> used;
        std::string widths, map;
        std::size_t mapped = 0;
        std::vector<std::string> mapBlocks;
        for (auto const& [glyph, text] : aFont.glyphs)
        {
            used.insert(glyph);
            if (FT_Load_Glyph(face, glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING) == 0)
                widths += std::format("{} [{}] ", glyph, number(face->glyph->metrics.horiAdvance * unit));
            if (!text.empty())
            {
                map += std::format("<{:04X}> <{}>\n", glyph, hex(to_utf16(text)));
                if (++mapped == 100) // (the most that a block can have)
                {
                    mapBlocks.push_back(std::format("{} beginbfchar\n{}endbfchar\n", mapped, map));
                    map.clear();
                    mapped = 0;
                }
            }
        }
        if (mapped != 0)
            mapBlocks.push_back(std::format("{} beginbfchar\n{}endbfchar\n", mapped, map));
        auto const file = new_object(), descriptor = new_object(), descendant = new_object(), toUnicode = new_object();
        if (trueType)
        {
            auto const subset = tables.subset(used);
            write_stream(file, std::format("/Length1 {}", subset.size()), subset);
        }
        else if (tables.has("CFF "))
            write_stream(file, "/Subtype /CIDFontType0C", tables.table("CFF "));
        else
            throw i_print_service::print_error{ "can't embed " + aFont.name };
        bool const italic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
        write_object(descriptor, std::format("<</Type /FontDescriptor /FontName /{} /Flags {} /FontBBox [{} {} {} {}] /ItalicAngle {} /Ascent {} /Descent {} /CapHeight {} /StemV {} /{} {} 0 R>>",
            name, 4 | (FT_IS_FIXED_WIDTH(face) ? 1 : 0) | (italic ? 64 : 0), number(face->bbox.xMin * unit), number(face->bbox.yMin * unit), number(face->bbox.xMax * unit), number(face->bbox.yMax * unit),
            italic ? -12 : 0, number(face->ascender * unit), number(face->descender * unit), number(face->ascender * unit * 0.8), (face->style_flags & FT_STYLE_FLAG_BOLD) ? 140 : 80,
            trueType ? "FontFile2" : "FontFile3", file));
        write_object(descendant, std::format("<</Type /Font /Subtype /{} /BaseFont /{} /CIDSystemInfo <</Registry (Adobe) /Ordering (Identity) /Supplement 0>> /FontDescriptor {} 0 R /DW 0 /W [{}]{}>>",
            trueType ? "CIDFontType2" : "CIDFontType0", name, descriptor, widths, trueType ? " /CIDToGIDMap /Identity" : ""));
        std::string cmap = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo <</Registry (Adobe) /Ordering (UCS) /Supplement 0>> def\n"
            "/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";
        for (auto const& block : mapBlocks)
            cmap += block;
        cmap += "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
        write_stream(toUnicode, {}, cmap);
        write_object(aFont.object, std::format("<</Type /Font /Subtype /Type0 /BaseFont /{} /Encoding /Identity-H /DescendantFonts [{} 0 R] /ToUnicode {} 0 R>>", name, descendant, toUnicode));
    }

    void pdf_print_job::end()
    {
        for (auto const& f : iFonts)
            write_font(f);
        std::string kids;
        for (auto const page : iPageObjects)
            kids += std::format("{} 0 R ", page);
        write_object(iPages, std::format("<</Type /Pages /Kids [{}] /Count {}>>", kids, iPageObjects.size()));
        write_object(iCatalog, std::format("<</Type /Catalog /Pages {} 0 R>>", iPages));
        auto const info = new_object();
        write_object(info, "<</Title " + text_string(iSettings.title) + " /Producer (neoGFX)>>");
        auto const start = static_cast<std::size_t>(iFile.tellp());
        iFile << "xref\n0 " << iOffsets.size() + 1 << "\n0000000000 65535 f \n";
        for (auto const offset : iOffsets)
            iFile << std::format("{:010} 00000 n \n", offset);
        iFile << std::format("trailer\n<</Size {} /Root {} 0 R /Info {} 0 R>>\nstartxref\n{}\n%%EOF\n", iOffsets.size() + 1, iCatalog, info, start);
        iFile.close();
        if (!iFile)
            throw i_print_service::print_error{ "can't write " + iPath };
        iEnded = true;
    }

    std::unique_ptr<i_print_job> start_pdf_job(print_settings const& aSettings)
    {
        return std::make_unique<pdf_print_job>(aSettings, aSettings.file);
    }
}
