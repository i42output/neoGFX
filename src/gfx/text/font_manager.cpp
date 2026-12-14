// font_manager.cpp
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

#include <filesystem>
#include <neolib/core/string_utils.hpp>
#include <neolib/core/string_utf.hpp>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_LCD_FILTER_H
#include FT_GLYPH_H
#include FT_OUTLINE_H
#include FT_BITMAP_H
#ifdef u8
#undef u8
#include <harfbuzz/hb.h>
#include <harfbuzz/hb-ft.h>
#include <harfbuzz/hb-ucdn/ucdn.h>
#define u8
#else
#include <harfbuzz/hb.h>
#include <harfbuzz/hb-ot.h>
#endif
#ifdef _WIN32
#include <Shlobj.h>
#endif

#include <neolib/file/file.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>
#include <neogfx/gfx/text/font_manager.hpp>
#include <neogfx/gfx/text/text_category_map.hpp>
#include <neogfx/gfx/text/glyph_text.ipp>
#include "../../gfx/text/native/native_font_face.hpp"
#include "../../gfx/text/native/native_font.hpp"
#include "math_layout.hpp"

template <>
neogfx::i_font_manager& services::start_service<neogfx::i_font_manager>()
{
    return services::service<neogfx::i_rendering_engine>().font_manager();
}

namespace neogfx
{
    namespace detail
    {
        namespace platform_specific
        {
            optional<font_info> default_system_font_info(system_font_role aRole)
            {
#ifdef WIN32
#if 1 // Has Microsoft (tm) changed their mind on this? (See VS2019 font usage)
                if (service<i_font_manager>().has_font("Segoe UI", "Regular") && (aRole == system_font_role::Caption || aRole == system_font_role::Menu || aRole == system_font_role::StatusBar))
                    return font_info{ "Segoe UI", "Regular", 9 };
#endif
                if (aRole == system_font_role::Widget)
                {
                    std::wstring defaultFontFaceName = L"Microsoft Sans Serif";
                    HKEY hkeyDefaultFont;
                    if (::RegOpenKeyEx(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes",
                        0, KEY_READ, &hkeyDefaultFont) == ERROR_SUCCESS)
                    {
                        DWORD dwType;
                        wchar_t byteBuffer[LF_FACESIZE + 1];
                        DWORD dwBufferSize = sizeof(byteBuffer);
                        if (RegQueryValueEx(hkeyDefaultFont, L"MS Shell Dlg 2", NULL, &dwType,
                            (LPBYTE)&byteBuffer, &dwBufferSize) == ERROR_SUCCESS)
                        {
                            defaultFontFaceName = (LPCTSTR)byteBuffer;
                        }
                        else if (RegQueryValueEx(hkeyDefaultFont, L"MS Shell Dlg", NULL, &dwType,
                            (LPBYTE)&byteBuffer, &dwBufferSize) == ERROR_SUCCESS)
                        {
                            defaultFontFaceName = (LPCTSTR)byteBuffer;
                        }
                        ::RegCloseKey(hkeyDefaultFont);
                    }
                    return font_info(neolib::utf16_to_utf8(reinterpret_cast<const char16_t*>(defaultFontFaceName.c_str())), font_style::Normal, 8);
                }
                else
                    return {};
#elif defined(__linux__)
                // (the first of the usual desktops' sans serif fonts that there is)
                for (auto const& family : { "Noto Sans", "Cantarell", "Ubuntu", "DejaVu Sans", "Liberation Sans", "FreeSans" })
                    if (service<i_font_manager>().has_font(family, "Regular") || service<i_font_manager>().has_font(family, "Book"))
                        return font_info{ family, font_style::Normal, 9 };
                return {};
#else
                return {};
#endif
            }

            std::string get_system_font_directory()
            {
#ifdef WIN32
                char szPath[MAX_PATH];
                if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_FONTS, NULL, 0, szPath)))
                    return neolib::tidy_path(szPath);
                else
                    throw std::logic_error("neogfx::detail::platform_specific::get_system_font_directory: Error");
#elif defined(__linux__)
                return "/usr/share/fonts";
#else
                throw std::logic_error("neogfx::detail::platform_specific::get_system_font_directory: Unknown system");
#endif
            }

            std::vector<std::string> get_local_font_directories()
            {
                // Trademarks acknowledged (Microsoft® and Adobe®).
                std::vector<std::string> result;
#ifdef WIN32
                char szPath[MAX_PATH];
                if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, szPath)))
                    result.push_back(neolib::tidy_path(szPath) + "/Microsoft/Windows/Fonts");
                else
                    throw std::logic_error("neogfx::detail::platform_specific::get_local_font_directory: Error");
                std::string const adobeFonts = neolib::user_settings_directory() + "/Adobe/CoreSync/plugins/livetype/r";
                if (std::filesystem::exists(adobeFonts))
                    result.push_back(adobeFonts);
#elif defined(__linux__)
                result.push_back("/usr/local/share/fonts");
                if (auto const dataHome = std::getenv("XDG_DATA_HOME"); dataHome != nullptr && *dataHome != '\0')
                    result.push_back(std::string{ dataHome } + "/fonts");
                else if (auto const home = std::getenv("HOME"); home != nullptr)
                    result.push_back(std::string{ home } + "/.local/share/fonts");
                if (auto const home = std::getenv("HOME"); home != nullptr)
                    result.push_back(std::string{ home } + "/.fonts");
#else
                throw std::logic_error("neogfx::detail::platform_specific::get_local_font_directory: Unknown system");
#endif
                return result;
            }

            fallback_font_info default_fallback_font_info()
            {
#ifdef WIN32
                // Use the GDI font link (fallback) lists from the registry, i.e. the fonts Windows itself
                // falls back to when the base font lacks a glyph. Entries are "<file>,<family>[,<scale>,<scale>]".
                std::vector<string> fallbackFontFamilies;
                auto add_family = [&fallbackFontFamilies](string const& aFamily)
                {
                    if (!aFamily.empty() && std::find(fallbackFontFamilies.begin(), fallbackFontFamilies.end(), aFamily) == fallbackFontFamilies.end())
                        fallbackFontFamilies.push_back(aFamily);
                };
                auto add_system_link = [&add_family](wchar_t const* aBaseFamily)
                {
                    wchar_t const* const systemLinkKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink";
                    DWORD size = 0;
                    if (::RegGetValueW(HKEY_LOCAL_MACHINE, systemLinkKey, aBaseFamily, RRF_RT_REG_MULTI_SZ, NULL, NULL, &size) != ERROR_SUCCESS || size == 0)
                        return;
                    std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 2, L'\0');
                    size = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
                    if (::RegGetValueW(HKEY_LOCAL_MACHINE, systemLinkKey, aBaseFamily, RRF_RT_REG_MULTI_SZ, NULL, &buffer[0], &size) != ERROR_SUCCESS)
                        return;
                    for (wchar_t const* entry = &buffer[0]; *entry != L'\0'; )
                    {
                        std::wstring const link{ entry };
                        entry += link.size() + 1;
                        auto const familyStart = link.find(L',');
                        if (familyStart == std::wstring::npos)
                            continue;
                        auto const familyEnd = link.find(L',', familyStart + 1);
                        std::wstring const family = link.substr(familyStart + 1, familyEnd == std::wstring::npos ? std::wstring::npos : familyEnd - familyStart - 1);
                        add_family(neolib::utf16_to_utf8(reinterpret_cast<const char16_t*>(family.c_str())));
                    }
                };
                add_system_link(L"Segoe UI");
                add_system_link(L"Tahoma");
                add_system_link(L"Microsoft Sans Serif");
                // The GDI font link lists only cover CJK and symbols; the per-script fonts below are what DirectWrite
                // falls back to for the remaining scripts (Indic, African, Canadian Syllabics, Thai, etc.) and are not
                // in the registry, so they are appended here (followed by the previous hard-coded defaults).
                for (auto const& family : {
                    "Segoe UI Symbol", "Segoe UI Historic", "Nirmala UI", "Ebrima", "Gadugi", "Euphemia", "Leelawadee UI",
                    "Javanese Text", "Myanmar Text", "Mongolian Baiti", "Microsoft Himalaya", "Microsoft New Tai Lue",
                    "Microsoft PhagsPa", "Microsoft Tai Le", "Microsoft Yi Baiti", "Sylfaen",
                    "Noto Sans CJK JP", "Arial Unicode MS" })
                    add_family(family);
                return fallback_font_info{ std::move(fallbackFontFamilies) };
#elif defined(__linux__)
                // (the Noto fonts, as the usual desktops (with fontconfig) fall back to, then the other usual fonts; the "UI"
                // variants first, if installed: they have Noto Sans's line height whereas e.g. Noto Sans Arabic's is half as tall again)
                std::vector<string> fallbackFontFamilies;
                for (auto const& family : {
                    "Noto Sans", "Noto Sans CJK SC", "Noto Sans CJK JP", "Noto Sans CJK KR", "Noto Sans Arabic UI", "Noto Sans Arabic",
                    "Noto Sans Hebrew", "Noto Sans Devanagari UI", "Noto Sans Devanagari", "Noto Sans Thai UI", "Noto Sans Thai",
                    "Noto Sans Symbols", "Noto Sans Symbols2", "Noto Sans Math",
                    "DejaVu Sans", "FreeSans", "FreeSerif", "Droid Sans Fallback", "WenQuanYi Micro Hei" })
                    fallbackFontFamilies.push_back(family);
                return fallback_font_info{ std::move(fallbackFontFamilies) };
#else
                throw std::logic_error("neogfx::detail::platform_specific::default_fallback_font_info: Unknown system");
#endif
            }
        }
    }

    fallback_font_info::fallback_font_info(std::vector<string> aFallbackFontFamilies) :
        iFallbackFontFamilies(std::move(aFallbackFontFamilies))
    {
    }

    void fallback_font_info::add_first(string const& aFontFamilyName)
    {
        auto existing = std::find(iFallbackFontFamilies.begin(), iFallbackFontFamilies.end(), aFontFamilyName);
        if (existing != iFallbackFontFamilies.end())
            iFallbackFontFamilies.erase(existing);
        iFallbackFontFamilies.insert(iFallbackFontFamilies.begin(), aFontFamilyName);
    }

    bool fallback_font_info::has_fallback_for(i_string const& aFontFamilyName) const
    {
        if (iFallbackFontFamilies.empty())
            return false;
        return std::find(iFallbackFontFamilies.begin(), iFallbackFontFamilies.end(), aFontFamilyName) != std::prev(iFallbackFontFamilies.end());
    }

    i_string const& fallback_font_info::fallback_for(i_string const& aFontFamilyName) const
    {
        auto f = std::find(iFallbackFontFamilies.begin(), iFallbackFontFamilies.end(), aFontFamilyName);
        if (f == iFallbackFontFamilies.end())
            return *iFallbackFontFamilies.begin();
        ++f;
        if (f == iFallbackFontFamilies.end())
            throw no_fallback();
        return *f;
    }

    class glyph_text_factory : public i_glyph_text_factory
    {
    public:
        struct cluster
        {
            std::string::size_type from;
            glyph_char::flags_e flags;
        };
        typedef std::vector<cluster> cluster_map_t;
        struct glyph_run
        {
            const char32_t* start;
            const char32_t* end;
            text_direction currentLineDirection;
            text_direction direction;
            bool mnemonic;
            hb_script_t script;
            std::uint8_t level;
        };
        typedef std::vector<glyph_run> run_list;
    public:
        glyph_text create_glyph_text() override;
        glyph_text create_glyph_text(font const& aFont) override;
        glyph_text to_glyph_text(i_graphics_context const& aGc, char const* aUtf8Begin, char const* aUtf8End, i_font_selector const& aFontSelector, bool aAlignBaselines = true) override;
        glyph_text to_glyph_text(i_graphics_context const& aGc, char32_t const* aUtf32Begin, char32_t const* aUtf32End, i_font_selector const& aFontSelector, bool aAlignBaselines = true) override;
    };

    class glyph_shapes
    {
    public:
        struct not_using_fallback : std::logic_error { not_using_fallback() : std::logic_error("neogfx::graphics_context::glyph_shapes::not_using_fallback") {} };
    public:
        class glyphs
        {
        public:
            glyphs(i_graphics_context const& aParent, const font& aFont, const glyph_text_factory::glyph_run& aGlyphRun, bool aLigatures) :
                iParent{ aParent },
                iFont{ static_cast<font_face_handle*>(aFont.native_font_face().handle())->harfbuzzFont },
                iGlyphRun{ aGlyphRun },
                iBuf{ static_cast<font_face_handle*>(aFont.native_font_face().handle())->harfbuzzBuf },
                iGlyphCount{ 0u }
            {
                hb_buffer_set_direction(iBuf, aGlyphRun.direction == text_direction::RTL ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
                hb_buffer_set_script(iBuf, aGlyphRun.script);
                hb_buffer_set_cluster_level(iBuf, HB_BUFFER_CLUSTER_LEVEL_CHARACTERS);
                hb_buffer_add_utf32(iBuf, reinterpret_cast<const std::uint32_t*>(aGlyphRun.start), static_cast<int>(aGlyphRun.end - aGlyphRun.start), 0, static_cast<int>(aGlyphRun.end - aGlyphRun.start));
                scoped_kerning sk{ aFont.kerning() };
                // Ligatures (a single glyph covering more than one character) are enabled by default
                // by HarfBuzz; when disabled for this font (see font::ligatures()) we turn the standard
                // and discretionary ligature features off so that every cluster maps to a single glyph.
                static hb_feature_t noLigatures[2];
                static bool init = [](hb_feature_t* features) {
                    hb_feature_from_string("liga=0", -1, &features[0]);
                    hb_feature_from_string("dlig=0", -1, &features[1]); 
                    return true;
                    }(noLigatures);
                if (aLigatures)
                    hb_shape(iFont, iBuf, nullptr, 0);
                else
                    hb_shape(iFont, iBuf, noLigatures, 2);
                unsigned int glyphCount = 0;
                auto glyphInfo = hb_buffer_get_glyph_infos(iBuf, &glyphCount);
                iGlyphInfo.assign(glyphInfo, glyphInfo + glyphCount);
                auto glyphPos = hb_buffer_get_glyph_positions(iBuf, &glyphCount);
                iGlyphPos.assign(glyphPos, glyphPos + glyphCount);
                iGlyphCount = glyphCount;
            }
            ~glyphs()
            {
                hb_buffer_clear_contents(iBuf);
            }
        public:
            std::uint32_t glyph_count() const
            {
                return iGlyphCount;
            }
            const hb_glyph_info_t& glyph_info(std::uint32_t aIndex) const
            {
                return iGlyphInfo[aIndex];
            }
            const hb_glyph_position_t& glyph_position(std::uint32_t aIndex) const
            {
                return iGlyphPos[aIndex];
            }
            bool needs_fallback_font() const
            {
                for (std::uint32_t i = 0; i < glyph_count(); ++i)
                {
                    auto const tc = get_text_category(service<i_font_manager>().emoji_atlas(), std::next(iGlyphRun.start, glyph_info(i).cluster), iGlyphRun.end);
                    if (glyph_info(i).codepoint == 0 && tc != text_category::Whitespace && tc != text_category::Emoji)
                        return true;
                }
                return false;
            }
            bool has_visible_glyphs() const
            {
                for (std::uint32_t i = 0; i < glyph_count(); ++i)
                {
                    auto const tc = get_text_category(service<i_font_manager>().emoji_atlas(), std::next(iGlyphRun.start, glyph_info(i).cluster), iGlyphRun.end);
                    if (glyph_info(i).codepoint != 0 && tc != text_category::Whitespace && tc != text_category::Emoji)
                        return true;
                }
                return false;
            }
        private:
            i_graphics_context const& iParent;
            hb_font_t* iFont;
            const glyph_text_factory::glyph_run& iGlyphRun;
            hb_buffer_t* iBuf;
            std::uint32_t iGlyphCount;
            std::vector<hb_glyph_info_t> iGlyphInfo;
            std::vector<hb_glyph_position_t> iGlyphPos;
        };
        typedef std::list<glyphs> glyphs_list;
        typedef std::vector<std::pair<glyphs_list::const_iterator, std::uint32_t>> result_type;
    public:
        glyph_shapes(i_graphics_context const& aParent, const font& aFont, const glyph_text_factory::glyph_run& aGlyphRun)
        {
            thread_local std::vector<font> fontsTried;
            auto tryFont = aFont;
            fontsTried.push_back(aFont);
            bool const ligatures = aFont.ligatures();
            // A fallback font may only form ligatures if no earlier font in the chain contributed any
            // visible glyphs to this run, otherwise a ligature in the fallback font could span a
            // character already rendered by the earlier font and its cluster would go unmatched below.
            bool fallbackLigatures = ligatures;
            iGlyphsList.emplace_back(glyphs{ aParent, tryFont, aGlyphRun, ligatures });
            while (iGlyphsList.back().needs_fallback_font())
            {
                fallbackLigatures = fallbackLigatures && !iGlyphsList.back().has_visible_glyphs();
                if (tryFont.has_fallback() && std::find(fontsTried.begin(), fontsTried.end(), tryFont.fallback()) == fontsTried.end())
                {
                    tryFont = tryFont.fallback();
                    fontsTried.push_back(tryFont);
                    iGlyphsList.emplace_back(glyphs{ aParent, tryFont, aGlyphRun, fallbackLigatures });
                }
                else
                {
                    std::u32string lastResort{ aGlyphRun.start, aGlyphRun.end };
                    for (std::uint32_t i = 0; i < iGlyphsList.back().glyph_count(); ++i)
                        if (iGlyphsList.back().glyph_info(i).codepoint == 0)
                            lastResort[iGlyphsList.back().glyph_info(i).cluster] = neolib::INVALID_CHAR32; // replacement character
                    iGlyphsList.emplace_back(glyphs{ aParent, aFont, glyph_text_factory::glyph_run{
                        &lastResort[0], &lastResort[0] + lastResort.size(), 
                        aGlyphRun.currentLineDirection, aGlyphRun.direction, 
                        aGlyphRun.mnemonic, aGlyphRun.script }, ligatures });
                    break;
                }
            }
            fontsTried.clear();
            auto const g = iGlyphsList.begin();
            iResults.reserve(g->glyph_count());
            for (std::uint32_t i = 0; i < g->glyph_count(); ++i)
            {
                auto const& gi = g->glyph_info(i);
                auto glyph_match = [&](glyphs const& aGlyphs, std::uint32_t aIndex) -> bool
                {
                    auto const& hgi = aGlyphs.glyph_info(aIndex);
                    if (hgi.cluster != gi.cluster)
                        return false;
                    auto tc = get_text_category(service<i_font_manager>().emoji_atlas(), aGlyphRun.start + hgi.cluster, aGlyphRun.end);
                    return hgi.codepoint != 0 || tc == text_category::Whitespace || tc == text_category::Emoji;
                };
                if (glyph_match(*g, i))
                    iResults.push_back(std::make_pair(g, i));
                else
                {
                    auto next = std::next(g);
                    bool found = false;
                    while (!found && next != iGlyphsList.end())
                    {
                        for (std::uint32_t j = 0; j < next->glyph_count(); ++j)
                        {
                            if (glyph_match(*next, j))
                            {
                                iResults.push_back(std::make_pair(next, j));
                                found = true;
                            }
                        }
                        ++next;
                    }
                }
            }
        }
    public:
        std::uint32_t glyph_count() const
        {
            return static_cast<std::uint32_t>(iResults.size());
        }
        const hb_glyph_info_t& glyph_info(std::uint32_t aIndex) const
        {
            return iResults[aIndex].first->glyph_info(iResults[aIndex].second);
        }
        const hb_glyph_position_t& glyph_position(std::uint32_t aIndex) const
        {
            return iResults[aIndex].first->glyph_position(iResults[aIndex].second);
        }
        bool using_fallback(std::uint32_t aIndex) const
        {
            return iResults[aIndex].first != iGlyphsList.begin();
        }
        std::uint32_t fallback_index(std::uint32_t aIndex) const
        {
            if (!using_fallback(aIndex))
                throw not_using_fallback();
            return static_cast<std::uint32_t>(std::distance(iGlyphsList.begin(), iResults[aIndex].first) - 1);
        }
    private:
        glyphs_list iGlyphsList;
        result_type iResults;
    };

    glyph_text glyph_text_factory::create_glyph_text()
    {
        return *make_ref<glyph_text_content>();
    }

    glyph_text glyph_text_factory::create_glyph_text(font const& aFont)
    {
        return *make_ref<glyph_text_content>(aFont);
    }

    glyph_text glyph_text_factory::to_glyph_text(i_graphics_context const& aGc, char const* aUtf8Begin, char const* aUtf8End, i_font_selector const& aFontSelector, bool aAlignBaselines)
    {
        thread_local cluster_map_t clusterMap;
        clusterMap.clear();

        thread_local std::u32string codePoints;
        codePoints.clear();

        auto& clusterMapRef = clusterMap;
        codePoints = neolib::utf8_to_utf32(std::string_view{ aUtf8Begin, aUtf8End }, [&clusterMapRef](std::string::size_type aFrom, std::u32string::size_type)
        {
            clusterMapRef.push_back(glyph_text_factory::cluster{ aFrom });
        });

        if (codePoints.empty())
            return aFontSelector.select_font(0);

        return to_glyph_text(aGc, codePoints.data(), codePoints.data() + codePoints.size(), font_selector{ [&aFontSelector, &clusterMapRef](std::u32string::size_type aIndex)->font
        {
            return aFontSelector.select_font(clusterMapRef[aIndex].from);
        } }, aAlignBaselines);
    }

    glyph_text glyph_text_factory::to_glyph_text(i_graphics_context const& aGc, char32_t const* aUtf32Begin, char32_t const* aUtf32End, i_font_selector const& aFontSelector, bool aAlignBaselines)
    {
        auto const& emojiAtlas = service<i_font_manager>().emoji_atlas();

        auto refResult = make_ref<glyph_text_content>(aFontSelector.select_font(0));
        auto& result = *refResult;

        if (aUtf32End == aUtf32Begin)
            return result;

        bool hasEmojis = false;

        thread_local std::vector<character_type> textDirections;
        textDirections.clear();

        std::u32string::size_type codePointCount = aUtf32End - aUtf32Begin;

        thread_local std::vector<std::u32string::size_type> clusters;
        clusters.clear();
        for (std::u32string::size_type c = 0; c < codePointCount; ++c)
            clusters.push_back(c);

        thread_local std::u32string adjustedCodepoints;
        adjustedCodepoints.clear();

        if (!aGc.password())
            adjustedCodepoints.assign(aUtf32Begin, aUtf32End);
        else
            adjustedCodepoints.assign(codePointCount, neolib::utf8_to_utf32(aGc.password_mask())[0]);

        auto codePoints = &adjustedCodepoints[0];

        thread_local run_list runs;
        runs.clear();

        text_category previousCategory = get_text_category(emojiAtlas, codePoints, codePoints + codePointCount);
        if (aGc.mnemonic_set() && codePoints[0] == static_cast<char32_t>(aGc.mnemonic()) && 
            (codePointCount == 1 || codePoints[1] != static_cast<char32_t>(aGc.mnemonic())))
            previousCategory = text_category::Mnemonic;
        bool newLine = false;
        bool previousNewLine = false;
        text_direction currentLineDirection = get_text_direction(emojiAtlas, codePoints, codePoints + codePointCount);
        text_direction previousLineDirection = currentLineDirection;
        text_direction previousDirection = currentLineDirection;
        text_direction previousStrongDirection = currentLineDirection;
        std::uint8_t previousLevel = (currentLineDirection == text_direction::RTL ? 1 : 0);
        const char32_t* runStart = &codePoints[0];
        std::u32string::size_type lastCodePointIndex = codePointCount - 1;
        font previousFont = aFontSelector.select_font(0);
        hb_script_t previousScript = hb_unicode_script(static_cast<font_face_handle*>(previousFont.native_font_face().handle())->harfbuzzUnicodeFuncs, codePoints[0]);

        std::deque<std::pair<text_direction, bool>> directionStack;
        const char32_t LRE = U'\u202A';
        const char32_t RLE = U'\u202B';
        const char32_t LRO = U'\u202D';
        const char32_t RLO = U'\u202E';
        const char32_t PDF = U'\u202C';

        for (std::size_t codePointIndex = 0; codePointIndex <= lastCodePointIndex; ++codePointIndex)
        {
            font const currentFont = aFontSelector.select_font(codePointIndex);
            switch (codePoints[codePointIndex])
            {
            case PDF:
                if (!directionStack.empty())
                    directionStack.pop_back();
                previousStrongDirection = directionStack.empty() ? currentLineDirection : directionStack.back().first;
                break;
            case LRE:
                directionStack.push_back(std::make_pair(text_direction::LTR, false));
                previousStrongDirection = text_direction::LTR;
                break;
            case RLE:
                directionStack.push_back(std::make_pair(text_direction::RTL, false));
                previousStrongDirection = text_direction::RTL;
                break;
            case LRO:
                directionStack.push_back(std::make_pair(text_direction::LTR, true));
                previousStrongDirection = text_direction::LTR;
                break;
            case RLO:
                directionStack.push_back(std::make_pair(text_direction::RTL, true));
                previousStrongDirection = text_direction::RTL;
                break;
            default:
                break;
            }

            hb_unicode_funcs_t* unicodeFuncs = static_cast<font_face_handle*>(currentFont.native_font_face().handle())->harfbuzzUnicodeFuncs;
            
            text_category currentCategory = get_text_category(emojiAtlas, codePoints + codePointIndex, codePoints + codePointCount);
            
            if (aGc.mnemonic_set() && codePoints[codePointIndex] == static_cast<char32_t>(aGc.mnemonic()) &&
                (codePointCount - 1 == codePointIndex || codePoints[codePointIndex + 1] != static_cast<char32_t>(aGc.mnemonic())))
                currentCategory = text_category::Mnemonic;
            
            previousNewLine = newLine;
            newLine = (codePoints[codePointIndex] == U'\r' || codePoints[codePointIndex] == U'\n');
            if (newLine || previousNewLine)
            {
                if (newLine)
                    currentLineDirection = text_direction::LTR;
                else
                    currentLineDirection = get_text_direction(emojiAtlas, codePoints + codePointIndex, codePoints + codePointCount, currentLineDirection);
                previousStrongDirection = currentLineDirection;
            }

            text_direction const embeddingDirection = directionStack.empty() ? currentLineDirection : directionStack.back().first;

            text_direction currentDirection = currentLineDirection;
            if (!newLine)
            {
                if (!directionStack.empty() && directionStack.back().second == true) // LRO/RLO
                    currentDirection = embeddingDirection;
                else
                    currentDirection = get_text_direction(emojiAtlas, codePoints + codePointIndex, codePoints + codePointCount, embeddingDirection, previousStrongDirection, previousDirection, previousCategory);
            }

            // UAX #9 embedding level (X1-X9) and resolved level (I1/I2) of this character.
            std::uint8_t embeddingLevel = (currentLineDirection == text_direction::RTL ? 1 : 0);
            for (auto const& embedding : directionStack)
                embeddingLevel = (embedding.first == text_direction::LTR ? (embeddingLevel + 2) & ~1 : (embeddingLevel + 1) | 1);
            std::uint8_t currentLevel = embeddingLevel;
            if (!newLine && !(!directionStack.empty() && directionStack.back().second == true))
            {
                bool const evenLevel = (embeddingLevel % 2 == 0);
                if (is_part_of_number(emojiAtlas, codePoints + codePointIndex, codePoints + codePointCount, previousCategory))
                    currentLevel += (evenLevel ? (previousStrongDirection == text_direction::RTL ? 2 : 0) : 1);
                else if (currentDirection == (evenLevel ? text_direction::RTL : text_direction::LTR))
                    currentLevel += 1;
            }

            if (currentCategory == text_category::LTR || currentCategory == text_category::RTL)
                previousStrongDirection = currentDirection;
            
            textDirections.push_back(character_type{ currentCategory, currentDirection });

            hb_script_t currentScript = hb_unicode_script(unicodeFuncs, codePoints[codePointIndex]);
            if (currentScript == HB_SCRIPT_COMMON || currentScript == HB_SCRIPT_INHERITED)
                currentScript = previousScript;

            bool newRun =
                previousFont != currentFont ||
                currentCategory == text_category::Mnemonic ||
                previousCategory == text_category::Mnemonic ||
                previousLineDirection != currentLineDirection ||
                previousDirection != currentDirection ||
                previousLevel != currentLevel;

            if (currentCategory == text_category::Emoji)
                hasEmojis = true;
            
            if (newRun && codePointIndex > 0)
            {
                runs.emplace_back(runStart, &codePoints[codePointIndex], previousLineDirection, previousDirection, previousCategory == text_category::Mnemonic, previousScript, previousLevel);
                runStart = &codePoints[codePointIndex];
            }

            previousLineDirection = currentLineDirection;
            previousDirection = currentDirection;
            previousLevel = currentLevel;
            previousCategory = currentCategory;
            previousScript = currentScript;
            previousFont = currentFont;
        }

        runs.emplace_back(runStart, &codePoints[lastCodePointIndex + 1], previousLineDirection, previousDirection, previousCategory == text_category::Mnemonic, previousScript, previousLevel);

        float lineStart = 0.0f;
        vec2f previousAdvance = {};
        quadf_2d previousCell = {};

        // UAX #9 L2: from the highest level down to the lowest odd level, reverse every maximal contiguous
        // sequence of runs at that level or higher. A line break is a level 0 run (see newLine handling above)
        // so each line is reordered independently.
        int highestLevel = 0;
        int lowestOddLevel = 256; // levels are std::uint8_t
        for (auto const& run : runs)
        {
            highestLevel = std::max(highestLevel, static_cast<int>(run.level));
            if (run.level % 2 == 1)
                lowestOddLevel = std::min(lowestOddLevel, static_cast<int>(run.level));
        }
        for (int level = highestLevel; level >= lowestOddLevel; --level)
        {
            for (auto runFrom = runs.begin(); runFrom != runs.end();)
            {
                if (runFrom->level < level)
                {
                    ++runFrom;
                    continue;
                }
                auto runTo = std::next(runFrom);
                while (runTo != runs.end() && runTo->level >= level)
                    ++runTo;
                std::reverse(runFrom, runTo);
                runFrom = runTo;
            }
        }

        for (std::size_t i = 0; i < runs.size(); ++i)
        {
            if (runs[i].mnemonic)
                continue;
            
            bool drawMnemonic = (i > 0 && runs[i - 1].mnemonic);
            std::string::size_type sourceClusterRunStart = runs[i].start - &codePoints[0];
            glyph_shapes shapes{ aGc, aFontSelector.select_font(sourceClusterRunStart), runs[i] };

            // Number of characters in this run: the cluster of the logically last glyph in the run
            // extends to here (not just one character), which matters when that glyph is a ligature.
            std::u32string::size_type const runLength = runs[i].end - runs[i].start;

            for (std::uint32_t j = 0; j < shapes.glyph_count(); ++j)
            {
                std::u32string::size_type startCluster = shapes.glyph_info(j).cluster;
                std::u32string::size_type endCluster;
                if (runs[i].direction != text_direction::RTL)
                {
                    std::uint32_t k = j + 1;
                    while (k < shapes.glyph_count() && shapes.glyph_info(k).cluster == startCluster)
                        ++k;
                    endCluster = (k < shapes.glyph_count() ? shapes.glyph_info(k).cluster : runLength);
                }
                else
                {
                    std::uint32_t k = j;
                    while (k > 0 && shapes.glyph_info(k).cluster == startCluster)
                        --k;
                    endCluster = (shapes.glyph_info(k).cluster != startCluster ? shapes.glyph_info(k).cluster : runLength);
                }
                if (endCluster <= startCluster)
                    endCluster = startCluster + 1;
                startCluster += (runs[i].start - &codePoints[0]);
                endCluster += (runs[i].start - &codePoints[0]);

                if (textDirections[startCluster].category == text_category::Whitespace && aUtf32Begin[startCluster] == U'\r')
                    result.line_breaks().push_back(result.size());

                neogfx::font selectedFont = aFontSelector.select_font(startCluster);
                neogfx::font font = selectedFont;
                if (shapes.using_fallback(j))
                {
                    font = font.has_fallback() ? font.fallback() : selectedFont;
                    for (auto fi = shapes.fallback_index(j); font != selectedFont && fi > 0; --fi)
                        font = font.has_fallback() ? font.fallback() : selectedFont;
                }
                    
                auto const& glyphPosition = shapes.glyph_position(j);

                float const cellHeight = static_cast<float>(font.height());

                vec2f advance = textDirections[startCluster].category != text_category::Emoji ?
                    vec2{ glyphPosition.x_advance / 64.0, glyphPosition.y_advance / 64.0 }.as<float>() :
                    vec2{ cellHeight, 0.0 }.as<float>().round();
                vec2f offset = vec2{ glyphPosition.x_offset / 64.0, glyphPosition.y_offset / 64.0 }.as<float>();
                // (a hinted font's glyphs on whole pixels; an unhinted font's where they are exactly, so that its text scales smoothly 
                // with its size)
                if (font.info().hinting())
                {
                    advance = advance.round();
                    offset = offset.round();
                }

                auto& newGlyph = result.emplace_back(
                    shapes.glyph_info(j).codepoint,
                    glyph_char::cluster_range{ static_cast<std::uint32_t>(clusters[startCluster]), static_cast<std::uint32_t>(clusters[startCluster] + (endCluster - startCluster)) },
                    textDirections[startCluster],
                    glyph_char::flags_e{},
                    font.id(),
                    quadf_2d{},
                    quadf_2d{});

                if (category(newGlyph) == text_category::Whitespace)
                    newGlyph.value = codePoints[startCluster];
                else if (category(newGlyph) == text_category::Emoji)
                    try { newGlyph.value = emojiAtlas.emoji(aUtf32Begin[startCluster], font.height()); }
                    catch (...) { newGlyph.type.category = text_category::FontEmoji; }
                if ((selectedFont.style() & font_style::Underline) == font_style::Underline)
                    set_underline(newGlyph, true);
                if ((selectedFont.style() & font_style::Strike) == font_style::Strike)
                    set_strike(newGlyph, true);
                if ((selectedFont.style() & font_style::Superscript) == font_style::Superscript)
                    set_superscript(newGlyph, true, (selectedFont.style() & font_style::BelowAscenderLine) == font_style::BelowAscenderLine);
                if ((selectedFont.style() & font_style::Subscript) == font_style::Subscript)
                    set_subscript(newGlyph, true, (selectedFont.style() & font_style::AboveBaseline) == font_style::AboveBaseline);
                if (aGc.is_subpixel_rendering_on() && !font.is_bitmap_font())
                    set_subpixel(newGlyph, true);
                if (drawMnemonic && ((j == 0 && runs[i].direction == text_direction::LTR) || (j == shapes.glyph_count() - 1 && runs[i].direction == text_direction::RTL)))
                    set_mnemonic(newGlyph, true);

                if (category(newGlyph) == text_category::Whitespace)
                {
                    if (newGlyph.value == U'\r' || newGlyph.value == U'\n')
                    {
                        lineStart = previousCell[0].x + previousAdvance.x;
                        advance = {};
                    }
                    else if (newGlyph.value == U'\t' && aGc.has_tab_stops())
                    {
                        // todo: tab stop list and tab alignment
                        if (!aGc.tab_stops().stops().empty() || aGc.tab_stops().default_stop().alignment != alignment::Left)
                            throw not_yet_implemented("Extended tab stop functionality not yet implemented");
                        auto const tabStopPos = static_cast<float>(aGc.tab_stops().default_stop().pos);
                        advance.x = tabStopPos - std::fmod((previousCell[0] + previousAdvance).x - lineStart, tabStopPos);
                    }
                }

                if (category(newGlyph) != text_category::Emoji)
                {
                    auto const& fontGlyph = font.glyph(newGlyph);
                    auto const& fontGlyphExtents = fontGlyph.texture().extents().as<float>();
                    float const cellWidth = (category(newGlyph) != text_category::Whitespace ? std::max(advance.x, fontGlyphExtents.cx) : advance.x);
                    auto const& glyphMetrics = fontGlyph.metrics();

                    newGlyph.cell = quadf_2d{
                        previousCell[0] + previousAdvance,
                        previousCell[0] + previousAdvance + vec2f{ cellWidth, 0.0f },
                        previousCell[0] + previousAdvance + vec2f{ cellWidth, cellHeight },
                        previousCell[0] + previousAdvance + vec2f{ 0.0f, cellHeight } };

                    newGlyph.shape = category(newGlyph) != text_category::Whitespace ? 
                        quadf_2d{
                            offset,
                            offset + vec2f{ fontGlyphExtents.cx, 0.0f },
                            offset + vec2f{ fontGlyphExtents.cx, fontGlyphExtents.cy },
                            offset + vec2f{ 0.0f, fontGlyphExtents.cy } } : 
                        quadf_2d{};

                    if (fontGlyph.has_outline_texture())
                    {
                        auto const& fontOutlineGlyphExtents = fontGlyph.outline_texture().extents().as<float>();
                        auto const adjustedOffset = offset - vec2f{ 
                            static_cast<float>(font.info().outline().radius), static_cast<float>(font.info().outline().radius) };
                        newGlyph.outlineShape = category(newGlyph) != text_category::Whitespace ?
                            quadf_2d{
                                adjustedOffset,
                                adjustedOffset + vec2f{ fontOutlineGlyphExtents.cx, 0.0f },
                                adjustedOffset + vec2f{ fontOutlineGlyphExtents.cx, fontOutlineGlyphExtents.cy },
                                adjustedOffset + vec2f{ 0.0f, fontOutlineGlyphExtents.cy } } :
                            quadf_2d{};
                    }

                    vec2f const shapeAdjust = vec2{
                        glyphMetrics.bearing.x,
                        glyphMetrics.bearing.y - glyphMetrics.extents.y + -font.descender() }.as<float>();
                    newGlyph.shape += shapeAdjust;
                    if (newGlyph.outlineShape)
                        newGlyph.outlineShape.value() += shapeAdjust;
                }
                else
                {
                    float const cellWidth = advance.x;

                    newGlyph.cell = quadf_2d{
                        previousCell[0] + previousAdvance,
                        previousCell[0] + previousAdvance + vec2f{ cellWidth, 0.0f },
                        previousCell[0] + previousAdvance + vec2f{ cellWidth, cellHeight },
                        previousCell[0] + previousAdvance + vec2f{ 0.0f, cellHeight } };

                    newGlyph.shape = quadf_2d{
                        vec2f{ 0.0f, 0.0f },
                        vec2f{ cellWidth, 0.0f },
                        vec2f{ cellWidth, cellHeight },
                        vec2f{ 0.0f, cellHeight } };
                }

                if (aGc.logical_coordinate_system() == logical_coordinate_system::AutomaticGui)
                {
                    for (auto& v : newGlyph.shape)
                        v.y = -v.y + cellHeight;
                    if (newGlyph.outlineShape)
                        for (auto& v : newGlyph.outlineShape.value())
                            v.y = -v.y + cellHeight;
                }

                previousAdvance = advance;
                previousCell = newGlyph.cell;
            }
        }
        if (hasEmojis)
        {
            auto refEmojiResult = make_ref<glyph_text_content>(aFontSelector.select_font(0));
            auto& emojiResult = *refEmojiResult;
            emojiResult.line_breaks() = result.line_breaks();
            vec2f advanceAdjust = {};
            for (auto i = result.begin(); i != result.end();)
            {
                auto cluster = i->clusters.first;
                auto chStart = aUtf32Begin[cluster];
                if (category(*i) == text_category::Emoji)
                {
                    if (!emojiResult.empty() && is_emoji(emojiResult.back()) && emojiResult.back().clusters == i->clusters)
                    {
                        // probable variant selector fubar'd by harfbuzz
                        auto s = emojiResult.back().clusters;
                        if (s.second < codePointCount && get_text_category(emojiAtlas, aUtf32Begin[s.second]) == text_category::Control)
                        {
                            ++s.first;
                            ++s.second;
                            i->clusters = s;
                            set_category(*i, text_category::Control);
                            i->cell = {};
                        }
                    }
                    thread_local std::u32string sequence;
                    sequence.clear();
                    sequence += chStart;
                    thread_local std::u32string partial;
                    partial.clear();
                    for (auto j = i + 1; j != result.end(); ++j)
                    {
                        auto ch = aUtf32Begin[cluster + (j - i)];
                        thread_local std::u32string nextPartial;
                        if (emojiAtlas.is_emoji(sequence + ch, nextPartial) || !nextPartial.empty())
                        {
                            partial = nextPartial;
                            sequence += ch;
                        }
                        else
                            break;
                    }
                    if (sequence.size() > 1)
                    {
                        auto g = *i;
                        g.value = emojiAtlas.emoji(partial.empty() ? sequence : partial, aFontSelector.select_font(cluster).height());
                        g.clusters = glyph_char::cluster_range{ g.clusters.first, g.clusters.first + static_cast<std::uint32_t>(sequence.size()) };
                        g.cell += advanceAdjust;
                        emojiResult.push_back(g);
                        for (auto& lineBreak : emojiResult.line_breaks())
                            if (lineBreak >= emojiResult.size())
                                lineBreak -= sequence.size() - 1;
                        std::advance(i, sequence.size());
                        if (i != result.end())
                            advanceAdjust = -vec2f{ i->cell[0].x - g.cell[1].x, 0.0f };
                    }
                    else
                    {
                        auto g = *i++;
                        g.cell += advanceAdjust;
                        emojiResult.push_back(g);
                    }
                }
                else
                {
                    auto g = *i++;
                    g.cell += advanceAdjust;
                    emojiResult.push_back(g);
                }
            }
            if (aAlignBaselines)
                return emojiResult.align_baselines();
            else
                return emojiResult;
        }
        if (aAlignBaselines)
            return result.align_baselines();
        else
            return result;
    }

    namespace
    {
        enum class sfnt_kind { none, truetype, cff, collection, woff, woff2 };

        sfnt_kind sniff(const std::filesystem::path& aPath)
        {
            std::ifstream f{ aPath, std::ios::binary };
            std::array<unsigned char, 4> tag{};
            if (!f.read(reinterpret_cast<char*>(tag.data()), 4))
                return sfnt_kind::none;
            auto const v = (std::uint32_t{ tag[0] } << 24) | (std::uint32_t{ tag[1] } << 16) |
                (std::uint32_t{ tag[2] } << 8) | std::uint32_t{ tag[3] };
            switch (v)
            {
            case 0x00010000: return sfnt_kind::truetype;
            case 0x74727565: return sfnt_kind::truetype;   // 'true'
            case 0x4F54544F: return sfnt_kind::cff;        // 'OTTO'
            case 0x74746366: return sfnt_kind::collection; // 'ttcf'
            case 0x774F4646: return sfnt_kind::woff;
            case 0x774F4632: return sfnt_kind::woff2;
            default:         return sfnt_kind::none;
            }
        }

        bool has_font_extension(std::filesystem::path const& aPath)
        {
            // FreeType-loadable face containers only; metrics-only sidecars
            // (.afm/.pfm/.inf) and .ini/.dat/.txt are deliberately absent.
            static constexpr std::string_view sFontExtensions[] =
            {
                ".ttf", ".ttc", ".otf", ".otc",  // SFNT (+ collections)
                ".fon", ".fnt",                  // Windows bitmap
                ".pfa", ".pfb",                  // Type 1
                ".cff", ".pfr", ".bdf", ".pcf",  // misc FreeType drivers
                ".dfont",                        // Mac datafork suitcase
                ".woff", ".woff2"                // FT 2.9+ / 2.10.2+ (needs brotli)
            };

            auto ext = aPath.extension().string();
            if (ext.empty())
                return false;
            std::transform(ext.begin(), ext.end(), ext.begin(),
                [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });

            return std::find(std::begin(sFontExtensions), std::end(sFontExtensions), ext) != std::end(sFontExtensions);
        }
    }

    font_manager::font_manager() :
        iGlyphTextFactory{ std::make_unique<neogfx::glyph_text_factory>() },
        iGlyphAtlas{ size{1024.0, 1024.0} },
        iEmojiAtlas{}
    {
        FT_Error error = FT_Init_FreeType(&iFontLib);
        if (error)
            throw error_initializing_font_library();
        error = FT_Library_SetLcdFilter(iFontLib, FT_LCD_FILTER_NONE);
        if (error)
            throw error_initializing_font_library();
        auto enumerate = [this](const std::string fontsDirectory)
        {
#ifdef _WIN32
            using directory_iterator = std::filesystem::directory_iterator;
            auto constexpr options = std::filesystem::directory_options::none;
#else
            // (font directories have subdirectories (e.g. one for each package of fonts) outside Windows)
            using directory_iterator = std::filesystem::recursive_directory_iterator;
            auto constexpr options = std::filesystem::directory_options::skip_permission_denied;
#endif
            if (std::filesystem::exists(fontsDirectory))
                for (directory_iterator file(fontsDirectory, options); file != directory_iterator(); ++file)
                {
                    if (!std::filesystem::is_regular_file(file->status()) || (!has_font_extension(file->path()) && sniff(file->path()) == sfnt_kind::none))
                        continue;
                    try
                    {
                        if (is_font_file(string{ file->path().string() }))
                        {
                            auto font = iNativeFonts.emplace(iNativeFonts.end(), iFontLib, file->path().string());
                            iFontFamilies[font->family_name()].push_back(font);
                            for (auto const& otherFamily : font->other_families())
                            {
                                auto otherFont = iNativeFonts.emplace(iNativeFonts.end(), iFontLib, file->path().string(), otherFamily);
                                iFontFamilies[otherFont->family_name()].push_back(otherFont);
                            }
                        }
                    }
                    catch (native_font::failed_to_load_font&)
                    {
                    }
                    catch (...)
                    {
                        throw;
                    }
                }
        };
        enumerate(detail::platform_specific::get_system_font_directory());
        auto const localFontDirectories = detail::platform_specific::get_local_font_directories();
        for (auto const& path : localFontDirectories)
            enumerate(path);
        for (auto& family : iFontFamilies)
        {
            std::optional<native_font_list::iterator> bold;
            std::optional<native_font_list::iterator> italic;
            std::optional<native_font_list::iterator> boldItalic;
            std::vector<native_font_list::iterator> emulatedBold;
            std::vector<native_font_list::iterator> emulatedItalic;
            std::vector<native_font_list::iterator> emulatedBoldItalic;
            for (auto& font : family.second)
            {
                if (font->has_style(font_style::Bold))
                    bold = font;
                if (font->has_style(font_style::Italic))
                    italic = font;
                if (font->has_style(font_style::BoldItalic))
                    boldItalic = font;
                if (font->has_style(font_style::EmulatedBold))
                    emulatedBold.push_back(font);
                if (font->has_style(font_style::EmulatedItalic))
                    emulatedItalic.push_back(font);
                if (font->has_style(font_style::EmulatedBoldItalic))
                    emulatedBoldItalic.push_back(font);
            }
            if (bold)
                for (auto& f : emulatedBold)
                    (*f).remove_style(font_style::EmulatedBold);
            if (italic)
                for (auto& f : emulatedItalic)
                    (*f).remove_style(font_style::EmulatedItalic);
            if (boldItalic)
                for (auto& f : emulatedBoldItalic)
                    (*f).remove_style(font_style::EmulatedBoldItalic);
            std::sort(family.second.begin(), family.second.end(),
                [](auto const& f1, auto const& f2) { return f1->min_style() < f2->min_style() || (f1->min_style() == f2->min_style() && f1->min_weight() < f2->min_weight()); });
        }
    }

    font_manager::~font_manager()
    {
        iIdCache.clear();
        iFontFamilies.clear();
        iNativeFonts.clear();
        FT_Done_FreeType(iFontLib);
    }

    void* font_manager::font_library_handle() const
    {
        return iFontLib;
    }

    i_optional<font_info> const& font_manager::default_system_font_info(system_font_role aRole) const
    {
        // n.b. found or not (e.g. no Toolbar font on Windows): looked up once, as the lookup scans every font family
        auto existing = iDefaultSystemFontInfo.find(aRole);
        if (existing == iDefaultSystemFontInfo.end())
            existing = iDefaultSystemFontInfo.emplace(aRole, detail::platform_specific::default_system_font_info(aRole)).first;
        return existing->second;
    }

    const i_fallback_font_info& font_manager::default_fallback_font_info() const
    {
        if (iDefaultFallbackFontInfo == std::nullopt)
            iDefaultFallbackFontInfo = detail::platform_specific::default_fallback_font_info();
        return *iDefaultFallbackFontInfo;
    }

    void font_manager::add_fallback_font_family(i_string const& aFontFamilyName)
    {
        (void)default_fallback_font_info();
        iDefaultFallbackFontInfo->add_first(string{ aFontFamilyName });
    }

    i_native_font_face& font_manager::create_default_font(const i_device_resolution& aDevice)
    {
        return create_font(service<i_app>().current_style().font_info(), aDevice);
    }

    bool font_manager::has_fallback_font(const i_native_font_face& aExistingFont) const
    {
        return default_fallback_font_info().has_fallback_for(aExistingFont.family_name());
    }
        
    i_native_font_face& font_manager::create_fallback_font(const i_native_font_face& aExistingFont)
    {
        if (!has_fallback_font(aExistingFont))
            throw no_fallback_font();
        if (aExistingFont.fallback_cached())
            return aExistingFont.fallback();
        struct : i_device_resolution
        {
            size iResolution;
            virtual dimension horizontal_dpi() const { return iResolution.cx; }
            virtual dimension vertical_dpi() const { return iResolution.cy; }
            virtual dimension ppi() const { return iResolution.magnitude() / std::sqrt(2.0); }
        } deviceResolution;
        deviceResolution.iResolution = size(aExistingFont.horizontal_dpi(), aExistingFont.vertical_dpi());
        string fallbackFontFamily = aExistingFont.family_name();
        try
        {
            bool found = false;
            while (!found)
            {
                fallbackFontFamily = default_fallback_font_info().fallback_for(fallbackFontFamily);
                found = (iFontFamilies.find(fallbackFontFamily) != iFontFamilies.end());
            }
        }
        catch (...)
        {
        }
        // (the fallback font has the existing font's outline and hinting so that substituted glyphs match the glyphs around them)
        auto const fallbackStyle = (aExistingFont.style() & ~font_style::Emulated);
        auto& fallbackFont = add_font(find_best_font(fallbackFontFamily, fallbackStyle, aExistingFont.size()).create_face(
            fallbackStyle, aExistingFont.size(), aExistingFont.outline(), aExistingFont.hinting(), deviceResolution));
        return fallbackFont;
    }

    i_native_font_face& font_manager::create_font(i_string const& aFamilyName, neogfx::font_style aStyle, font::point_size aSize, const i_device_resolution& aDevice)
    {
        if (aStyle == neogfx::font_style::Emulated)
            aStyle = neogfx::font_style::Normal;
        return add_font(find_best_font(aFamilyName, aStyle, aSize).create_face(aStyle, aSize, {}, true, aDevice));
    }

    i_native_font_face& font_manager::create_font(i_string const& aFamilyName, neogfx::font_style aStyle, i_string const& aStyleName, font::point_size aSize, const i_device_resolution& aDevice)
    {
        return add_font(find_font(aFamilyName, aStyleName, aSize).create_face(aStyle, aStyleName, aSize, {}, true, aDevice));
    }

    i_native_font_face& font_manager::create_font(const font_info& aFontInfo, const i_device_resolution& aDevice)
    {
        return add_font(find_font(aFontInfo).create_face(aFontInfo, aDevice));
    }

    i_native_font_face& font_manager::create_font(i_native_font& aFont, neogfx::font_style aStyle, font::point_size aSize, const i_device_resolution& aDevice)
    {
        if (aStyle == neogfx::font_style::Emulated)
            aStyle = neogfx::font_style::Normal;
        return add_font(aFont.create_face(aStyle, aSize, {}, true, aDevice));
    }

    i_native_font_face& font_manager::create_font(i_native_font& aFont, neogfx::font_style aStyle, i_string const& aStyleName, font::point_size aSize, const i_device_resolution& aDevice)
    {
        return add_font(aFont.create_face(aStyle, aStyleName, aSize, {}, true, aDevice));
    }

    i_native_font_face& font_manager::create_font(i_native_font& aFont, const font_info& aFontInfo, const i_device_resolution& aDevice)
    {
        return add_font(aFont.create_face(aFontInfo, aDevice));
    }

    bool font_manager::is_font_file(i_string const& aFileName) const
    {
        FT_Face face;
        FT_Error error = FT_New_Face(iFontLib, aFileName.c_str(), 0, &face);
        if (error)
            return false;
        FT_Done_Face(face);
        return true;
    }

    void font_manager::load_font_from_file(i_string const& aFileName, i_string& aFamilyName)
    {
        auto resource = service<i_resource_manager>().load_resource(aFileName);
        load_font_from_memory(resource->cdata(), resource->size(), aFamilyName);
    }

    void font_manager::load_font_from_memory(const void* aData, std::size_t aSizeInBytes, i_string& aFamilyName)
    {
        auto font = iNativeFonts.emplace(iNativeFonts.end(), iFontLib, aData, aSizeInBytes);
        iFontFamilies[font->family_name()].push_back(font);
        aFamilyName = font->family_name();
        for (auto const& otherFamily : font->other_families())
        {
            auto otherFont = iNativeFonts.emplace(iNativeFonts.end(), iFontLib, aData, aSizeInBytes, otherFamily);
            iFontFamilies[otherFont->family_name()].push_back(otherFont);
        }
    }

    std::uint32_t font_manager::font_family_count() const
    {
        return static_cast<std::uint32_t>(iFontFamilies.size());
    }

    i_string const& font_manager::font_family(std::uint32_t aFamilyIndex) const
    {
        if (aFamilyIndex < font_family_count())
            return std::next(iFontFamilies.begin(), aFamilyIndex)->first;
        throw bad_font_family_index();
    }

    std::uint32_t font_manager::font_style_count(std::uint32_t aFamilyIndex) const
    {
        if (aFamilyIndex < font_family_count())
        {
            std::uint32_t styles = 0;
            for (auto& font : std::next(iFontFamilies.begin(), aFamilyIndex)->second)
                styles += font->style_count();
            return styles;
        }
        throw bad_font_family_index();
    }

    font_style font_manager::font_style(std::uint32_t aFamilyIndex, std::uint32_t aStyleIndex) const
    {
        if (aFamilyIndex < font_family_count() && aStyleIndex < font_style_count(aFamilyIndex))
        {
            for (auto& font : std::next(iFontFamilies.begin(), aFamilyIndex)->second)
            {
                if (aStyleIndex < font->style_count())
                    return font->style(aStyleIndex);
                aStyleIndex -= font->style_count();
            }
        }
        throw bad_font_family_index();
    }

    i_string const& font_manager::font_style_name(std::uint32_t aFamilyIndex, std::uint32_t aStyleIndex) const
    {
        if (aFamilyIndex < font_family_count() && aStyleIndex < font_style_count(aFamilyIndex))
        {
            for (auto& font : std::next(iFontFamilies.begin(), aFamilyIndex)->second)
            {
                if (aStyleIndex < font->style_count())
                    return font->style_name(aStyleIndex);
                aStyleIndex -= font->style_count();
            }
        }
        throw bad_font_family_index();
    }

    bool font_manager::is_font_family_monospace(std::uint32_t aFamilyIndex) const
    {
        if (aFamilyIndex < font_family_count())
        {
            auto const& fonts = std::next(iFontFamilies.begin(), aFamilyIndex)->second;
            if (fonts.empty())
                return false;
            for (auto const& font : fonts)
                if (!font->is_monospace())
                    return false;
            return true;
        }
        throw bad_font_family_index();
    }

    font_id font_manager::allocate_font_id()
    {
        return iIdCache.next_cookie();
    }

    const font& font_manager::font_from_id(font_id aId) const
    {
        return iIdCache[aId];
    }

    i_glyph_text_factory& font_manager::glyph_text_factory() const
    {
        return *iGlyphTextFactory;
    }

    math_metrics font_manager::typeset_math(font const& aMathFont, i_string const& aLatex, bool aDisplay, i_vector<math_glyph>& aGlyphs, i_vector<math_rule>& aRules) const
    {
        auto const layout = math_layout::typeset(static_cast<font_face_handle*>(aMathFont.native_font_face().handle())->harfbuzzFont,
            aLatex.to_std_string_view(), aDisplay);
        aGlyphs.clear();
        for (auto const& g : layout.glyphs)
            aGlyphs.push_back(math_glyph{ g.glyph, g.scale, g.x, g.y });
        aRules.clear();
        for (auto const& r : layout.rules)
            aRules.push_back(math_rule{ r.x, r.y, r.width, r.height });
        return math_metrics{ layout.width, layout.ascent, layout.descent, layout.error };
    }

    const i_texture_atlas& font_manager::glyph_atlas() const
    {
        return iGlyphAtlas;
    }

    i_texture_atlas& font_manager::glyph_atlas()
    {
        return iGlyphAtlas;
    }

    const i_emoji_atlas& font_manager::emoji_atlas() const
    {
        return iEmojiAtlas;
    }

    i_emoji_atlas& font_manager::emoji_atlas()
    {
        return iEmojiAtlas;
    }

    void font_manager::add_ref(font_id aId, long aCount)
    {
        font_from_id(aId).native_font_face().add_ref(aCount);
    }

    void font_manager::release(font_id aId, long aCount)
    {
        font_from_id(aId).native_font_face().release(aCount);
    }

    long font_manager::use_count(font_id aId) const
    {
        return font_from_id(aId).native_font_face().use_count();
    }

    i_native_font& font_manager::find_font(i_string const& aFamilyName, i_string const& aStyleName, font::point_size aSize)
    {
        auto family = iFontFamilies.find(aFamilyName);
        if (family == iFontFamilies.end() && default_system_font_info(system_font_role::Widget) != std::nullopt)
            family = iFontFamilies.find(default_system_font_info(system_font_role::Widget)->family_name());
        if (family == iFontFamilies.end())
            throw no_matching_font_found();
        std::multimap<std::uint32_t, native_font_list::iterator> matches;
        for (auto& f : family->second)
        {
            for (std::uint32_t s = 0; s < f->style_count(); ++s)
                if (neolib::ci_equal_to{}(f->style_name(s), aStyleName))
                    return *f;
        }
        return find_best_font(aFamilyName, font_style::Normal, aSize);
    }

    i_native_font& font_manager::find_font(font_info const& aFontInfo)
    {
        if (aFontInfo.style_name_available())
        {
            auto& candidateFont = find_font(aFontInfo.family_name(), aFontInfo.style_name(), aFontInfo.size());
            auto const styleOverride = (aFontInfo.style_maybe() & font_style::BoldItalic);
            if (styleOverride == font_style::Invalid || candidateFont.has_style(styleOverride))
                return candidateFont;
        }
        return find_best_font(aFontInfo.family_name(), aFontInfo.style(), aFontInfo.size());
    }

    namespace
    {
        std::uint32_t matching_bits(std::uint32_t lhs, std::uint32_t rhs)
        {
            if (lhs == rhs)
                return 32;
            std::uint32_t matches = 0;
            std::uint32_t test = 1;
            while (test != 0)
            {
                if ((lhs & rhs) & test)
                    ++matches;
                test <<= 1;
            }
            return matches;
        }
    }

    i_native_font& font_manager::find_best_font(i_string const& aFamilyName, neogfx::font_style aStyle, font::point_size)
    {
        if (aStyle == neogfx::font_style::Emulated)
            aStyle = neogfx::font_style::Normal;
        auto family = iFontFamilies.find(aFamilyName);
        if (family == iFontFamilies.end() && default_system_font_info(system_font_role::Widget) != std::nullopt)
            family = iFontFamilies.find(default_system_font_info(system_font_role::Widget)->family_name());
        if (family == iFontFamilies.end())
            throw no_matching_font_found();
        struct match
        {
            std::uint32_t matchingBits;
            neogfx::font_style style;
            font_weight weight;
            i_native_font* font;
        };
        std::optional<match> bestNormalFont;
        std::optional<match> bestBoldFont;
        std::optional<match> bestOtherFont;
        for (auto& f : family->second)
        {
            for (std::uint32_t s = 0; s < f->style_count(); ++s)
            {
                auto const matchingBits = matching_bits(static_cast<std::uint32_t>(f->style(s)), static_cast<std::uint32_t>(aStyle));
                auto const& styleName = f->style_name(s);
                auto const weight = font_info::weight_from_style_name(styleName);
                if (weight <= font_weight::Normal && (
                    bestNormalFont == std::nullopt ||
                    bestNormalFont->matchingBits < matchingBits ||
                    (bestNormalFont->matchingBits == matchingBits && bestNormalFont->weight < weight)))
                {
                    bestNormalFont = match{ matchingBits, f->style(s), weight, &*f };
                }
                else if (weight >= font_weight::Bold && (
                    bestBoldFont == std::nullopt ||
                    bestBoldFont->matchingBits < matchingBits ||
                    (bestBoldFont->style & font_style::Emulated) == font_style::Emulated ||
                    (bestBoldFont->matchingBits == matchingBits && bestBoldFont->weight > weight)))
                {
                    bestBoldFont = match{ matchingBits, f->style(s), weight, &*f };
                }
                else if (bestOtherFont == std::nullopt ||
                    bestOtherFont->matchingBits < matchingBits ||
                    (bestOtherFont->style & font_style::Emulated) == font_style::Emulated ||
                    (bestOtherFont->matchingBits == matchingBits && bestOtherFont->weight < weight))
                {
                    bestOtherFont = match{ matchingBits, f->style(s), weight, &*f };
                }
            }
        }
        if ((aStyle & neogfx::font_style::Bold) != neogfx::font_style::Bold)
        {
            if (bestNormalFont != std::nullopt)
                return *bestNormalFont->font;
            else if (bestOtherFont != std::nullopt)
                return *bestOtherFont->font;
            else if (bestBoldFont != std::nullopt)
                return *bestBoldFont->font;
            else
                throw no_matching_font_found();
        }
        else
        {
            if (bestBoldFont != std::nullopt)
                return *bestBoldFont->font;
            else if (bestOtherFont != std::nullopt)
                return *bestOtherFont->font;
            else if (bestNormalFont != std::nullopt)
                return *bestNormalFont->font;
            else
                throw no_matching_font_found();
        }
    }

    i_native_font_face& font_manager::add_font(const ref_ptr<i_native_font_face>& aNewFont)
    {
        if (!iIdCache.contains(aNewFont->id()))
            iIdCache.add(aNewFont->id(), font{ *aNewFont });
        // cleanup opportunity
        cleanup();
        return *aNewFont;
    }

    void font_manager::cleanup()
    {
        for (auto i = iIdCache.begin(); i != iIdCache.end();)
        {
            auto& cacheEntry = *i;
            if (cacheEntry.native_font_face().use_count() == 1)
                i = iIdCache.erase(i);
            else
                ++i;
        }
    }
}