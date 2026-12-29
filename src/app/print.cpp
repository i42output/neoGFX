// print.cpp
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
#include <cmath>
#include <map>
#include <numbers>

#include <ft2build.h>
#include FT_FREETYPE_H

#include <neogfx/app/print.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gfx/graphics_operations.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gfx/i_render_target.hpp>
#include <neogfx/gfx/i_standard_shader_program.hpp>
#include <neogfx/gfx/text/i_glyph.hpp>
#include "../gfx/text/native/i_native_font_face.hpp"
#include "../gfx/text/native/native_font_face.hpp"

namespace neogfx
{
    std::vector<paper_type> const& standard_papers()
    {
        static std::vector<paper_type> const sPapers
        {
            { "A3", { 297.0, 420.0 } }, { "A4", { 210.0, 297.0 } }, { "A5", { 148.0, 210.0 } }, { "B4", { 250.0, 353.0 } }, { "B5", { 176.0, 250.0 } },
            { "Letter", { 215.9, 279.4 } }, { "Legal", { 215.9, 355.6 } }, { "Tabloid", { 279.4, 431.8 } }, { "Executive", { 184.15, 266.7 } }
        };
        return sPapers;
    }

    print_layout to_print_layout(print_settings const& aSettings)
    {
        auto const extents = size{ aSettings.to_dots(aSettings.page_extents().cx), aSettings.to_dots(aSettings.page_extents().cy) }.round();
        auto const topLeft = point{ aSettings.to_dots(aSettings.margins.left), aSettings.to_dots(aSettings.margins.top) }.round();
        auto const bottomRight = point{ extents.cx - aSettings.to_dots(aSettings.margins.right), extents.cy - aSettings.to_dots(aSettings.margins.bottom) }.round();
        return { extents, rect{ topLeft, size{ std::max(1.0, bottomRight.x - topLeft.x), std::max(1.0, bottomRight.y - topLeft.y) } },
            aSettings.resolution / service<i_rendering_engine>().default_screen_metrics().ppi() };
    }

    texture make_print_texture(size const& aExtents)
    {
        texture result{ aExtents, 1.0, texture_sampling::Normal };
        // (set on the texture itself: a graphics context only queues it, and a picture's way up is decided when it's drawn, before then)
        result.native_texture().as_render_target().set_logical_coordinate_system(logical_coordinate_system::AutomaticGui);
        return result;
    }

    namespace
    {
        print_image read_image(texture const& aTexture, rect const& aArea)
        {
            auto const& target = aTexture.native_texture().as_render_target();
            print_image result{ static_cast<std::uint32_t>(aArea.cx), static_cast<std::uint32_t>(aArea.cy), {} };
            result.pixels.reserve(std::size_t{ result.width } * result.height * 4);
            for (std::uint32_t y = 0; y < result.height; ++y)
                for (std::uint32_t x = 0; x < result.width; ++x)
                {
                    // (a texture's first row is the bottom one, and its pixels are read with red and blue exchanged)
                    auto const c = target.read_pixel(point{ aArea.x + x, aTexture.extents().cy - 1.0 - (aArea.y + y) });
                    result.pixels.insert(result.pixels.end(), { c.blue(), c.green(), c.red(), c.alpha() });
                }
            return result;
        }

        void make_gray(print_image& aImage)
        {
            for (std::size_t i = 0; i + 3 < aImage.pixels.size(); i += 4)
            {
                auto const gray = static_cast<std::uint8_t>(std::round(aImage.pixels[i] * 0.299 + aImage.pixels[i + 1] * 0.587 + aImage.pixels[i + 2] * 0.114));
                aImage.pixels[i] = aImage.pixels[i + 1] = aImage.pixels[i + 2] = gray;
            }
        }

        bool overlap(rect const& aLeft, rect const& aRight)
        {
            return aLeft.x < aRight.right() && aRight.x < aLeft.right() && aLeft.y < aRight.bottom() && aRight.y < aLeft.bottom();
        }

        // Takes the drawing operations of a page's graphics context: what can be is made into the job's text, shapes and pictures; the rest
        // is drawn, as usual, on a layer that is put on the page as a picture.
        class page_recorder : public i_rendering_context_filter
        {
        private:
            struct state
            {
                point origin;
                double opacity = 1.0;
                optional_rect clip;
                std::vector<rect> clips;
                std::vector<mat44> transforms;
                bool gradient = false;
                std::uint32_t filterGradients = 0;
                std::uint32_t logicalOperations = 0;
                bool viewport = false;
                std::optional<stipple> dash;
            };
        public:
            page_recorder(i_print_job& aJob, print_settings const& aSettings, size const& aExtents) :
                iJob{ aJob }, iSettings{ aSettings }, iExtents{ aExtents }
            {
            }
        public:
            void finish()
            {
                put_layer();
                set_clip({});
            }
            bool enqueue_graphics_operation(graphics_operation::operation& aOperation) final
            {
                using namespace graphics_operation;
                std::visit([&](auto const& op) { take(op, aOperation); }, aOperation);
                return false;
            }
        private:
            // state
            template <typename T>
            void take(T const&, graphics_operation::operation const&) {} // (nothing on paper depends on it)
            void take(graphics_operation::set_origin const& op, graphics_operation::operation const&) { iState.origin = op.origin; }
            void take(graphics_operation::set_opacity const& op, graphics_operation::operation const&) { iState.opacity = op.opacity; }
            void take(graphics_operation::push_scissor const& op, graphics_operation::operation const&)
            {
                auto const r = op.rect + iState.origin;
                iState.clips.push_back(iState.clips.empty() ? r : iState.clips.back().intersection(r));
            }
            void take(graphics_operation::pop_scissor const&, graphics_operation::operation const&)
            {
                if (!iState.clips.empty())
                    iState.clips.pop_back();
            }
            void take(graphics_operation::set_transform const& op, graphics_operation::operation const&)
            {
                iState.transforms.clear();
                if (op.transform)
                    iState.transforms.push_back(*op.transform);
            }
            void take(graphics_operation::push_transform const& op, graphics_operation::operation const&)
            {
                iState.transforms.push_back(iState.transforms.empty() ? op.transform : iState.transforms.back() * op.transform);
            }
            void take(graphics_operation::pop_transform const&, graphics_operation::operation const&)
            {
                if (!iState.transforms.empty())
                    iState.transforms.pop_back();
            }
            void take(graphics_operation::set_gradient const&, graphics_operation::operation const&) { iState.gradient = true; }
            void take(graphics_operation::clear_gradient const&, graphics_operation::operation const&) { iState.gradient = false; }
            void take(graphics_operation::push_filter_gradient const& op, graphics_operation::operation const&) { ++iState.filterGradients; }
            void take(graphics_operation::pop_filter_gradient const&, graphics_operation::operation const&) { --iState.filterGradients; }
            void take(graphics_operation::push_logical_operation const&, graphics_operation::operation const&) { ++iState.logicalOperations; }
            void take(graphics_operation::pop_logical_operation const&, graphics_operation::operation const&) { --iState.logicalOperations; }
            void take(graphics_operation::set_viewport const& op, graphics_operation::operation const&) { iState.viewport = op.viewport.has_value(); }
            void take(graphics_operation::line_stipple_on const& op, graphics_operation::operation const&) { iState.dash = op.stipple; }
            void take(graphics_operation::line_stipple_off const&, graphics_operation::operation const&) { iState.dash = std::nullopt; }
            // drawing
            void take(graphics_operation::clear const& op, graphics_operation::operation const&)
            {
                if (op.color.alpha() == 0)
                    return;
                auto const origin = std::exchange(iState.origin, point{});
                draw(rectangle(rect{ point{}, iExtents }), rect{ point{}, iExtents }, pen{}, brush{ op.color }, {});
                iState.origin = origin;
            }
            void take(graphics_operation::set_pixel const& op, graphics_operation::operation const&) { draw(rectangle(rect{ op.point, size{ 1.0, 1.0 } }), rect{ op.point, size{ 1.0, 1.0 } }, pen{}, brush{ op.color }, {}); }
            void take(graphics_operation::draw_pixel const& op, graphics_operation::operation const&) { draw(rectangle(rect{ op.point, size{ 1.0, 1.0 } }), rect{ op.point, size{ 1.0, 1.0 } }, pen{}, brush{ op.color }, {}); }
            void take(graphics_operation::draw_line const& op, graphics_operation::operation const& all)
            {
                draw(print_path{}.move_to(op.from).line_to(op.to), rect{ op.from.min(op.to), op.from.max(op.to) }, op.pen, brush{}, all);
            }
            void take(graphics_operation::draw_triangle const& op, graphics_operation::operation const& all)
            {
                draw(print_path{}.move_to(op.p0).line_to(op.p1).line_to(op.p2).close(), rect{ op.p0.min(op.p1).min(op.p2), op.p0.max(op.p1).max(op.p2) }, op.pen, op.fill, all);
            }
            void take(graphics_operation::draw_rect const& op, graphics_operation::operation const& all) { draw(rectangle(op.rect), op.rect, op.pen, op.fill, all); }
            void take(graphics_operation::draw_rounded_rect const& op, graphics_operation::operation const& all) { draw(rounded(op.rect, op.radius, op.radius), op.rect, op.pen, op.fill, all); }
            void take(graphics_operation::draw_ellipse_rect const& op, graphics_operation::operation const& all) { draw(rounded(op.rect, op.radiusX, op.radiusY), op.rect, op.pen, op.fill, all); }
            void take(graphics_operation::draw_checkerboard const& op, graphics_operation::operation const& all) { draw_on_layer(all, op.rect); }
            void take(graphics_operation::draw_circle const& op, graphics_operation::operation const& all) { draw_ellipse(op.center, op.radius, op.radius, op.pen, op.fill, all); }
            void take(graphics_operation::draw_ellipse const& op, graphics_operation::operation const& all) { draw_ellipse(op.center, op.radiusA, op.radiusB, op.pen, op.fill, all); }
            void take(graphics_operation::draw_pie const& op, graphics_operation::operation const& all)
            {
                auto path = arc(op.center, op.radius, op.startAngle, op.endAngle);
                path.line_to(op.center).close();
                draw(path, around(op.center, op.radius, op.radius), op.pen, op.fill, all);
            }
            void take(graphics_operation::draw_arc const& op, graphics_operation::operation const& all) { draw(arc(op.center, op.radius, op.startAngle, op.endAngle), around(op.center, op.radius, op.radius), op.pen, op.fill, all); }
            void take(graphics_operation::draw_cubic_bezier const& op, graphics_operation::operation const& all)
            {
                draw(print_path{}.move_to(op.p0).curve_to(op.p1, op.p2, op.p3), rect{ op.p0.min(op.p1).min(op.p2).min(op.p3), op.p0.max(op.p1).max(op.p2).max(op.p3) }, op.pen, brush{}, all);
            }
            void take(graphics_operation::draw_path const& op, graphics_operation::operation const& all)
            {
                print_path path;
                std::vector<point> points;
                {
                    auto& ssbo = service<i_rendering_engine>().default_shader_program().shape_shader().shape_vertices();
                    scoped_lock_ssbo<vec4f> const vertices{ ssbo, op.path };
                    for (std::uint32_t i = 0; i < op.path.last - op.path.first; ++i)
                        points.emplace_back(vertices.data()[i].x, vertices.data()[i].y);
                }
                if (points.size() < 2)
                    return;
                switch (op.shape)
                {
                case path_shape::Polygon:
                case path_shape::LineLoop:
                case path_shape::LineStrip:
                    for (std::size_t i = 0; i < points.size(); ++i)
                        i == 0 ? path.move_to(points[i]) : path.line_to(points[i]);
                    if (op.shape != path_shape::LineStrip)
                        path.close();
                    break;
                case path_shape::Lines:
                    for (std::size_t i = 0; i + 1 < points.size(); i += 2)
                        path.move_to(points[i]).line_to(points[i + 1]);
                    break;
                default:
                    draw_on_layer(all, op.boundingRect);
                    return;
                }
                draw(path, op.boundingRect, op.pen, op.shape == path_shape::Polygon ? op.fill : brush{}, all);
            }
            void take(graphics_operation::draw_shape const&, graphics_operation::operation const& all) { draw_on_layer(all, page()); }
            void take(graphics_operation::draw_entities const&, graphics_operation::operation const& all) { draw_on_layer(all, page()); }
            void take(graphics_operation::draw_mesh const& op, graphics_operation::operation const& all)
            {
                optional_rect bounds;
                for (auto const& v : op.mesh.vertices)
                {
                    auto const p = op.transformation * vec4{ static_cast<scalar>(v.x), static_cast<scalar>(v.y), static_cast<scalar>(v.z), 1.0 };
                    rect const r{ point{ p.x, p.y }, size{} };
                    bounds = bounds ? rect{ bounds->top_left().min(r.top_left()), bounds->bottom_right().max(r.top_left()) } : r;
                }
                if (bounds)
                    draw_on_layer(all, op.filter ? page() : *bounds);
            }
            void take(graphics_operation::blit const& op, graphics_operation::operation const& all)
            {
                draw_on_layer(all, op.destinationRect);
                put_layer(); // (its source might not be there later)
            }
            void take(graphics_operation::draw_glyphs const& op, graphics_operation::operation const& all)
            {
                if (op.begin == op.end)
                    return;
                point const at{ op.point };
                bool const simple = is_simple() && iState.transforms.empty();
                auto const count = op.end - op.begin;
                std::ptrdiff_t start = 0;
                while (start < count)
                {
                    text_format_span const* format = nullptr;
                    for (auto const& span : op.attributes)
                        if (start >= span.start && start < span.end)
                            format = &span;
                    if (!format)
                    {
                        ++start;
                        continue;
                    }
                    bool const text = simple && is_text(op.begin[start], format->attributes);
                    auto end = start + 1;
                    while (end < count && end < format->end && (simple && is_text(op.begin[end], format->attributes)) == text)
                        ++end;
                    rect bounds{ point{ op.begin[start].cell[0] } + at, size{} };
                    for (auto g = start; g < end; ++g)
                        for (auto const& corner : op.begin[g].cell)
                            bounds = rect{ bounds.top_left().min(point{ corner } + at), bounds.bottom_right().max(point{ corner } + at) };
                    if (text)
                        draw_text(op, start, end, format->attributes, bounds, at);
                    else
                    {
                        auto part = op;
                        part.begin = op.begin + start;
                        part.end = op.begin + end;
                        part.attributes = text_format_spans{ text_format_span{ 0, end - start, format->attributes } };
                        auto const effects = bounds.cy; // (shadows and so on go outside the text)
                        draw_on_layer(graphics_operation::operation{ part }, bounds.inflated(delta{ effects, effects }));
                    }
                    start = end;
                }
            }
            // text
            static bool is_text(glyph_char const& aGlyph, text_format const& aFormat)
            {
                return !is_emoji(aGlyph) && std::holds_alternative<color>(aFormat.ink()) && !aFormat.effect() && !aFormat.effect2() && !aFormat.being_filtered() &&
                    (aFormat.paper() == std::nullopt || std::holds_alternative<color>(*aFormat.paper()));
            }
            void draw_text(graphics_operation::draw_glyphs const& op, std::ptrdiff_t aStart, std::ptrdiff_t aEnd, text_format const& aFormat, rect const& aBounds, point const& aPosition)
            {
                begin_drawing(aBounds.inflated(delta{ aBounds.cy / 4.0, aBounds.cy / 4.0 }) + iState.origin);
                auto const at = aPosition + iState.origin;
                if (aFormat.paper() != std::nullopt)
                    for (auto g = op.begin + aStart; g != op.begin + aEnd; ++g)
                    {
                        // (as one area rather than one for each glyph, as gaps can show between them on paper)
                        auto last = g;
                        while (std::next(last) != op.begin + aEnd && std::abs(std::next(last)->cell[0].x - last->cell[1].x) < 0.5f && std::next(last)->cell[0].y == g->cell[0].y && std::next(last)->cell[3].y == g->cell[3].y)
                            ++last;
                        iJob.fill(rectangle(rect{ point{ g->cell[0] } + at, point{ last->cell[2] } + at }), to_ink(std::get<color>(*aFormat.paper())));
                        g = last;
                    }
                auto const ink = to_ink(std::get<color>(aFormat.ink()));
                print_glyph_run run{};
                auto const finish_run = [&]()
                {
                    if (!run.glyphs.empty())
                        iJob.draw_glyphs(run);
                    run.glyphs.clear();
                };
                for (auto g = op.begin + aStart; g != op.begin + aEnd; ++g)
                {
                    if (is_whitespace(*g) || !has_font_glyph(*g))
                    {
                        // a space is put in so that words are still words when the text is copied
                        if (!is_line_breaking_whitespace(*g) && !run.glyphs.empty() && iSpace)
                            run.glyphs.push_back(print_glyph{ *iSpace, point{ g->cell[0].x + at.x, run.glyphs.back().origin.y }, U" " });
                        continue;
                    }
                    auto const& glyphFont = op.glyphText.content().glyph_font(*g);
                    auto const& handle = *static_cast<font_face_handle const*>(glyphFont.native_font_face().handle());
                    auto const face = handle.freetypeFace;
                    double const emSize = face->size->metrics.y_scale / 65536.0 * face->units_per_EM / 64.0;
                    bool const bold = (glyphFont.style() & font_style::EmulatedBold) == font_style::EmulatedBold;
                    bool const italic = (glyphFont.style() & font_style::EmulatedItalic) == font_style::EmulatedItalic;
                    if (run.glyphs.empty() || run.fontData != face->stream->base || run.fontIndex != static_cast<std::uint32_t>(face->face_index & 0xFFFF) ||
                        run.emSize != emSize || run.emulatedBold != bold || run.emulatedItalic != italic)
                    {
                        finish_run();
                        run = print_glyph_run{ face->stream->base, face->stream->size, static_cast<std::uint32_t>(face->face_index & 0xFFFF),
                            std::string{ face->family_name ? face->family_name : "" } + (face->style_name ? "-" + std::string{ face->style_name } : std::string{}), emSize, bold, italic, ink, {} };
                        auto const space = FT_Get_Char_Index(face, U' ');
                        iSpace = space != 0 ? std::optional<std::uint32_t>{ space } : std::nullopt;
                    }
                    // the baseline is where the glyph's picture says it is
                    auto const& metrics = op.glyphText.content().glyph(*g).metrics();
                    float left = g->shape[0].x, top = g->shape[0].y;
                    for (auto const& corner : g->shape)
                    {
                        left = std::min(left, corner.x);
                        top = std::min(top, corner.y);
                    }
                    run.glyphs.push_back(print_glyph{ g->value,
                        point{ g->cell[0].x + left - metrics.bearing.x + at.x, std::round(g->cell[0].y + top) + metrics.bearing.y + at.y }, text_of(face, g->value) });
                }
                finish_run();
                for (auto g = op.begin + aStart; g != op.begin + aEnd; ++g)
                {
                    auto const& face = op.glyphText.content().major_font().native_font_face();
                    auto const line = [&](double aAboveBaseline, double aThickness)
                    {
                        auto const y = g->cell[0].y + op.glyphText.content().baseline() - aAboveBaseline + at.y;
                        iJob.stroke(print_path{}.move_to(point{ g->cell[0].x + at.x, y }).line_to(point{ g->cell[1].x + at.x, y }), print_stroke{ ink, aThickness, {} });
                    };
                    if (underline(*g))
                        line(std::floor(face.underline_position()), std::max(1.0, std::round(face.underline_thickness())));
                    if (strike(*g))
                        line(std::round(op.glyphText.content().glyph_font(*g).ascender() * 0.3), std::max(1.0, std::round(face.underline_thickness())));
                }
            }
            // the character that a font's glyph is for (a ligature's, if the font has one)
            std::u32string text_of(FT_Face aFace, std::uint32_t aGlyph)
            {
                auto& texts = iTexts[aFace->stream->base + (aFace->face_index & 0xFFFF)];
                if (texts.empty())
                {
                    FT_UInt glyph;
                    for (auto ch = FT_Get_First_Char(aFace, &glyph); glyph != 0; ch = FT_Get_Next_Char(aFace, ch, &glyph))
                        texts.try_emplace(glyph, static_cast<char32_t>(ch));
                }
                auto const existing = texts.find(aGlyph);
                if (existing == texts.end())
                    return {};
                static std::map<char32_t, std::u32string> const sLigatures{ { U'\uFB00', U"ff" }, { U'\uFB01', U"fi" }, { U'\uFB02', U"fl" }, { U'\uFB03', U"ffi" }, { U'\uFB04', U"ffl" } };
                auto const ligature = sLigatures.find(existing->second);
                return ligature != sLigatures.end() ? ligature->second : std::u32string{ existing->second };
            }
            // shapes
            static print_path rectangle(rect const& aRect)
            {
                return print_path{}.move_to(aRect.top_left()).line_to(aRect.top_right()).line_to(aRect.bottom_right()).line_to(aRect.bottom_left()).close();
            }
            static print_path rounded(rect const& aRect, vec4 const& aRadiusX, vec4 const& aRadiusY)
            {
                // (a Bezier curve's control points for a quarter of an ellipse are this far, of the radius, from its corner)
                double constexpr k = 1.0 - 0.5522847498;
                auto const rx = [&](std::size_t i) { return std::clamp(aRadiusX[static_cast<vec4::size_type>(i)], 0.0, aRect.cx / 2.0); };
                auto const ry = [&](std::size_t i) { return std::clamp(aRadiusY[static_cast<vec4::size_type>(i)], 0.0, aRect.cy / 2.0); };
                auto const l = aRect.left(), t = aRect.top(), r = aRect.right(), b = aRect.bottom();
                return print_path{}.move_to({ l + rx(0), t })
                    .line_to({ r - rx(1), t }).curve_to({ r - rx(1) * k, t }, { r, t + ry(1) * k }, { r, t + ry(1) })
                    .line_to({ r, b - ry(2) }).curve_to({ r, b - ry(2) * k }, { r - rx(2) * k, b }, { r - rx(2), b })
                    .line_to({ l + rx(3), b }).curve_to({ l + rx(3) * k, b }, { l, b - ry(3) * k }, { l, b - ry(3) })
                    .line_to({ l, t + ry(0) }).curve_to({ l, t + ry(0) * k }, { l + rx(0) * k, t }, { l + rx(0), t }).close();
            }
            static rect around(point const& aCenter, dimension aRadiusX, dimension aRadiusY)
            {
                return rect{ point{ aCenter.x - aRadiusX, aCenter.y - aRadiusY }, size{ aRadiusX * 2.0, aRadiusY * 2.0 } };
            }
            static print_path arc(point const& aCenter, dimension aRadius, angle aStart, angle aEnd)
            {
                print_path result;
                while (aEnd <= aStart)
                    aEnd += 2.0 * std::numbers::pi;
                auto const parts = static_cast<int>(std::ceil((aEnd - aStart) / (std::numbers::pi / 2.0) - 1e-9));
                auto const step = (aEnd - aStart) / parts;
                auto const k = 4.0 / 3.0 * std::tan(step / 4.0) * aRadius;
                auto const on = [&](angle a) { return point{ aCenter.x + aRadius * std::cos(a), aCenter.y - aRadius * std::sin(a) }; }; // (anticlockwise)
                result.move_to(on(aStart));
                for (int i = 0; i < parts; ++i)
                {
                    auto const a = aStart + step * i, b = a + step;
                    auto const from = on(a), to = on(b);
                    result.curve_to({ from.x - k * std::sin(a), from.y - k * std::cos(a) }, { to.x + k * std::sin(b), to.y + k * std::cos(b) }, to);
                }
                return result;
            }
            void draw_ellipse(point const& aCenter, dimension aRadiusX, dimension aRadiusY, pen const& aPen, brush const& aFill, graphics_operation::operation const& aOperation)
            {
                auto const bounds = around(aCenter, aRadiusX, aRadiusY);
                draw(rounded(bounds, vec4{ aRadiusX, aRadiusX, aRadiusX, aRadiusX }, vec4{ aRadiusY, aRadiusY, aRadiusY, aRadiusY }), bounds, aPen, aFill, aOperation);
            }
            void draw(print_path aPath, rect const& aBounds, pen const& aPen, brush const& aFill, graphics_operation::operation const& aOperation)
            {
                bool const stroked = (aPen.width() != 0.0 && !std::holds_alternative<std::monostate>(aPen.color()));
                auto const fill = to_paint(aFill, aBounds);
                auto const stroke = (stroked ? to_paint(aPen.color(), aBounds) : std::optional<std::optional<print_paint>>{ std::optional<print_paint>{} });
                auto const inked = aBounds.inflated(delta{ aPen.width() / 2.0 + 1.0, aPen.width() / 2.0 + 1.0 });
                if (!fill || !stroke || !is_simple())
                {
                    draw_on_layer(aOperation, inked);
                    return;
                }
                if (!*fill && !*stroke)
                    return;
                auto const place = [&](point const& aPoint)
                {
                    if (iState.transforms.empty())
                        return aPoint + iState.origin;
                    auto const p = iState.transforms.back() * vec4{ aPoint.x, aPoint.y, 0.0, 1.0 };
                    return point{ p.x, p.y } + iState.origin;
                };
                for (auto& segment : aPath.segments)
                    for (auto& p : segment.p)
                        p = place(p);
                optional_rect placed;
                for (auto const& corner : { inked.top_left(), inked.top_right(), inked.bottom_right(), inked.bottom_left() })
                {
                    auto const p = place(corner);
                    placed = placed ? rect{ placed->top_left().min(p), placed->bottom_right().max(p) } : rect{ p, size{} };
                }
                begin_drawing(*placed);
                auto const at_place = [&](print_paint aPaint)
                {
                    if (auto* g = std::get_if<print_gradient>(&aPaint))
                    {
                        g->from = place(g->from);
                        g->to = place(g->to);
                    }
                    return aPaint;
                };
                if (*fill)
                    iJob.fill(aPath, at_place(**fill));
                if (*stroke)
                    iJob.stroke(aPath, print_stroke{ at_place(**stroke), aPen.width(), dashes() });
            }
            std::vector<dimension> dashes() const
            {
                std::vector<dimension> result;
                if (iState.dash)
                    for (auto const length : iState.dash->pattern)
                        result.push_back(std::max<dimension>(length, 0.0));
                if (std::all_of(result.begin(), result.end(), [](dimension d) { return d == 0.0; }))
                    result.clear();
                return result;
            }
            // paint (outer none: it can't be described; inner none: there isn't any)
            color to_ink(color aColor) const
            {
                if (!iSettings.color)
                {
                    auto const gray = static_cast<std::uint8_t>(std::round(aColor.red() * 0.299 + aColor.green() * 0.587 + aColor.blue() * 0.114));
                    aColor = color{ gray, gray, gray, aColor.alpha() };
                }
                return aColor.with_alpha(aColor.alpha() / 255.0 * iState.opacity);
            }
            template <typename Paint>
            std::optional<std::optional<print_paint>> to_paint(Paint const& aPaint, rect const& aBounds) const
            {
                if (std::holds_alternative<std::monostate>(aPaint))
                    return std::optional<print_paint>{};
                if (std::holds_alternative<color>(aPaint))
                {
                    auto const ink = to_ink(std::get<color>(aPaint));
                    return ink.alpha() != 0 ? std::optional<print_paint>{ ink } : std::optional<print_paint>{};
                }
                if (!std::holds_alternative<gradient>(aPaint))
                    return {};
                auto const& g = std::get<gradient>(aPaint);
                if (g.bounding_box() || g.tile() || g.exponents() || g.center() ||
                    (g.direction() != gradient_direction::Vertical && g.direction() != gradient_direction::Horizontal))
                    return {};
                print_gradient result;
                result.from = aBounds.top_left();
                result.to = (g.direction() == gradient_direction::Vertical ? aBounds.bottom_left() : aBounds.top_right());
                std::vector<scalar> positions;
                for (auto const& stop : g.color_stops())
                    positions.push_back(stop.first());
                for (auto const& stop : g.alpha_stops())
                    positions.push_back(stop.first());
                std::sort(positions.begin(), positions.end());
                positions.erase(std::unique(positions.begin(), positions.end()), positions.end());
                for (auto const p : positions)
                    result.stops.emplace_back(p, to_ink(color{ g.at(p) }));
                return std::optional<print_paint>{ result };
            }
            // whether nothing is set that changes how what's drawn looks in a way that can't be described
            bool is_simple() const
            {
                return !iState.gradient && iState.filterGradients == 0 && iState.logicalOperations == 0 && !iState.viewport;
            }
            // the job
            void set_clip(optional_rect const& aClip)
            {
                if (iClip == aClip)
                    return;
                if (iClip)
                    iJob.pop_clip();
                if (aClip)
                    iJob.push_clip(*aClip);
                iClip = aClip;
            }
            void begin_drawing(rect const& aBounds)
            {
                if (iLayerBounds && overlap(*iLayerBounds, aBounds))
                    put_layer(); // (it's under this)
                set_clip(iState.clips.empty() ? optional_rect{} : optional_rect{ iState.clips.back() });
            }
            // the layer
            rect page() const { return rect{ point{} - iState.origin, iExtents }; }
            void draw_on_layer(graphics_operation::operation const& aOperation, rect const& aBounds)
            {
                using namespace graphics_operation;
                auto bounds = aBounds + iState.origin;
                if (!iState.transforms.empty() || iState.viewport)
                    bounds = rect{ point{}, iExtents };
                if (!iState.clips.empty())
                    bounds = bounds.intersection(iState.clips.back());
                bounds = bounds.intersection(rect{ point{}, iExtents });
                if (bounds.cx <= 0.0 || bounds.cy <= 0.0)
                    return;
                if (!iLayer)
                    iLayer = make_print_texture(iExtents);
                if (!iLayerGc)
                {
                    iLayerGc.emplace(*iLayer);
                    iLayerGc->set_logical_coordinate_system(logical_coordinate_system::AutomaticGui);
                    iLayerGc->clear(color{ 0, 0, 0, 0 });
                }
                auto& rc = iLayerGc->rendering_context();
                if (!iState.clips.empty())
                {
                    rc.enqueue(set_origin{ point{} });
                    rc.enqueue(push_scissor{ iState.clips.back() });
                }
                rc.enqueue(set_origin{ iState.origin });
                rc.enqueue(graphics_operation::set_opacity{ iState.opacity });
                if (!iState.transforms.empty())
                    rc.enqueue(push_transform{ iState.transforms.back() });
                rc.enqueue(aOperation);
                if (!iState.transforms.empty())
                    rc.enqueue(pop_transform{});
                if (!iState.clips.empty())
                    rc.enqueue(pop_scissor{});
                iLayerBounds = iLayerBounds ? rect{ iLayerBounds->top_left().min(bounds.top_left()), iLayerBounds->bottom_right().max(bounds.bottom_right()) } : bounds;
            }
            void put_layer()
            {
                if (!iLayerGc)
                    return;
                iLayerGc->flush();
                iLayerGc.reset();
                auto const bounds = rect{ iLayerBounds->top_left().floor(), iLayerBounds->bottom_right().ceil().min(point{ iExtents.cx, iExtents.cy }) };
                iLayerBounds = std::nullopt;
                auto image = read_image(*iLayer, bounds);
                // (what's drawn on nothing comes out with its alpha multiplied in)
                for (std::size_t i = 0; i + 3 < image.pixels.size(); i += 4)
                    if (auto const alpha = image.pixels[i + 3]; alpha != 0 && alpha != 255)
                        for (std::size_t c = 0; c < 3; ++c)
                            image.pixels[i + c] = static_cast<std::uint8_t>(std::min(255, image.pixels[i + c] * 255 / alpha));
                if (!iSettings.color)
                    make_gray(image);
                set_clip({});
                iJob.draw_image(bounds, image);
            }
        private:
            i_print_job& iJob;
            print_settings const& iSettings;
            size iExtents;
            state iState;
            optional_rect iClip;
            std::optional<std::uint32_t> iSpace;
            std::map<void const*, std::map<std::uint32_t, char32_t>> iTexts;
            std::optional<texture> iLayer;
            std::optional<graphics_context> iLayerGc;
            optional_rect iLayerBounds;
        };
    }

    texture draw_print_page(i_printable const& aPrintable, print_settings const& aSettings, std::uint32_t aPage)
    {
        auto const extents = to_print_layout(aSettings).extents;
        texture result = make_print_texture(extents);
        graphics_context gc{ result };
        gc.set_logical_coordinate_system(logical_coordinate_system::AutomaticGui);
        gc.clear(color{ 255, 255, 255 });
        scoped_scissor scissor{ gc, rect{ point{}, extents } };
        aPrintable.draw_page(gc, aPage);
        gc.flush();
        return result;
    }

    void print(i_printable& aPrintable, print_settings const& aSettings)
    {
        auto const layout = to_print_layout(aSettings);
        aPrintable.lay_out(layout);
        auto const count = aPrintable.page_count();
        auto const job = (aSettings.file.empty() ? service<i_print_service>().start_job(aSettings) : start_pdf_job(aSettings));
        auto const print_page = [&](std::uint32_t aPage)
        {
            job->begin_page();
            if (aSettings.method == print_method::Images)
            {
                auto image = read_image(draw_print_page(aPrintable, aSettings, aPage), rect{ point{}, layout.extents });
                if (!aSettings.color)
                    make_gray(image);
                job->draw_image(rect{ point{}, layout.extents }, image);
            }
            else
            {
                texture const target = make_print_texture(layout.extents);
                page_recorder recorder{ *job, aSettings, layout.extents };
                {
                    graphics_context gc{ target };
                    gc.set_logical_coordinate_system(logical_coordinate_system::AutomaticGui);
                    gc.add_filter(recorder);
                    aPrintable.draw_page(gc, aPage);
                    recorder.finish();
                    gc.remove_filter(recorder);
                }
            }
            job->end_page();
        };
        if (aSettings.pages.empty())
            for (std::uint32_t page = 0; page < count; ++page)
                print_page(page);
        else
            for (auto const& [first, last] : aSettings.pages)
                for (auto page = std::max(first, 1u); page <= last && page <= count; ++page)
                    print_page(page - 1u);
        job->end();
    }
}
