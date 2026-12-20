// scene_editor_paint.cpp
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

#include "scene_editor.hpp"

// (scene_editor: the brushes placed, and paint mode)
namespace neogfx::DesignStudio
{
    // a new node at aBase (its base's centre), else the focus of the view (on the ground in front of the camera), made the selection
    scene_editor::node_index scene_editor::add_brush(scene_template_detail::brush_shape aShape, std::optional<vec3> const& aBase)
    {
        auto const revision = iModel->revision();
        begin_change();
        auto const& shape = scene_template_detail::brush_shape_of(aShape);
        auto const at = aBase ? *aBase : new_node_position();
        auto const size = shape.size;
        auto const n = iModel->add_node(unique_name(aShape == scene_template_detail::brush_shape::Box ? std::string{ "brush" } : std::string{ shape.name }),
            vec3{ at.x, at.y + size.y / 2.0, at.z }, vec4{ 0.0, 0.0, 0.0, 1.0 }, size,
            new_node_parent(), scene_template_detail::brush_mesh(*iModel, aShape, color{ 160, 160, 160 }));
        iModel->node(n).set_extensions(scene_template_detail::components(scene_template_detail::brush_collider(aShape)));
        attach_root(n);
        end_nodes_added(revision, { n });
        select(n);
        return n;
    }

    // paint mode (the Paint button): the selection becomes the paintbrush (see start_painting); a drag over surfaces paints copies
    // of it there (see paint_at), one change a stroke
    bool scene_editor::paint_mode() const
    {
        return iPaint.is_checked();
    }

    // (the selection made the paintbrush (by name: kept as nodes are renumbered); with none, paint mode left)
    void scene_editor::start_painting()
    {
        if (!iSelection)
        {
            iPaint.set_checked(false);
            status_bar().set_message("Select what to paint with, then Paint"_t);
            return;
        }
        iAddBrush.set_checked(false);
        iPaintbrush.clear();
        auto const name_of = [&](node_index aNode)
        {
            auto const& name = iModel->node(aNode).name();
            return name.has_value() ? name.value().to_std_string() : "#" + std::to_string(aNode);
        };
        iPaintbrush.push_back(name_of(*iSelection));
        for (auto n : selection_roots())
            if (n != *iSelection)
                iPaintbrush.push_back(name_of(n));
        status_bar().set_message(string{ "Painting with " + iPaintbrush[0] });
        iPaintbrushName.set_text(string{ "Paintbrush: " + iPaintbrush[0] });
        iViewport.update();
    }

    std::optional<scene_editor::node_index> scene_editor::node_named(std::string const& aName) const
    {
        if (!aName.empty() && aName[0] == '#')
        {
            auto const n = static_cast<node_index>(std::stoul(aName.substr(1)));
            return n < iModel->node_count() ? std::optional<node_index>{ n } : std::nullopt;
        }
        for (node_index n = 0u; n < iModel->node_count(); ++n)
            if (iModel->node(n).name().has_value() && iModel->node(n).name().value().to_std_string() == aName)
                return n;
        return {};
    }

    // (a stroke begun (aErase: erasing): the paintbrush found, and the copies' spacing: its footprint (its width or depth, the 
    // greater), as many as the Spacing setting)
    void scene_editor::begin_stroke(bool aErase)
    {
        iStroke = std::nullopt;
        paint_stroke stroke;
        stroke.erase = aErase;
        for (auto const& name : iPaintbrush)
            if (auto const n = node_named(name))
                stroke.brush.push_back(*n);
        if (stroke.brush.empty())
        {
            status_bar().set_message("The paintbrush has gone: select what to paint with, then Paint"_t);
            iPaint.set_checked(false);
            return;
        }
        stroke.primary = stroke.brush[0];
        select(stroke.primary, stroke.brush, true);
        if (auto const bounds = selection_bounds())
            stroke.spacing = std::max({ bounds->second.x - bounds->first.x, bounds->second.z - bounds->first.z, 0.1 }) * iPaintSpacing.value();
        iStroke = stroke;
    }

    // (the component (in its glTF extras) of a copy painted with the paintbrush: see paint_at and erase_at)
    std::string scene_editor::painted_with() const
    {
        return iPaintbrush.empty() ? std::string{} : "painted_with:" + iPaintbrush[0];
    }

    // (a copy of the paintbrush painted where the mouse is over a surface (not the paintbrush, nor this stroke's copies), unless
    // too near another of the stroke's (see begin_stroke): its base on the surface, upright (or aligned to the surface), turned 
    // about its up at random and scaled at random (as the settings say), marked as painted with the paintbrush; erasing, see 
    // erase_at)
    void scene_editor::paint_at(point const& aPosition)
    {
        if (!iStroke)
            return;
        auto& stroke = *iStroke;
        if (stroke.erase)
        {
            erase_at(aPosition);
            return;
        }
        auto excluded = stroke.brush;
        excluded.insert(excluded.end(), stroke.copies.begin(), stroke.copies.end());
        auto const surface = pick_surface(aPosition, excluded);
        if (!surface)
            return;
        auto const hit = surface->first;
        if (std::any_of(stroke.at.begin(), stroke.at.end(), [&](vec3 const& aAt) { return (aAt - hit).magnitude() < stroke.spacing; }))
            return;
        if (!stroke.changed)
        {
            begin_change();
            stroke.changed = true;
        }
        select(stroke.primary, stroke.brush, true);
        duplicate(false);
        if (!iSelection)
            return;
        // (turned, aligned and scaled about its base's centre, which is put on the surface)
        auto const bounds = selection_bounds();
        if (!bounds)
            return;
        vec3 const pivot{ (bounds->first.x + bounds->second.x) / 2.0, bounds->first.y, (bounds->first.z + bounds->second.z) / 2.0 };
        vec3 const up{ 0.0, 1.0, 0.0 };
        auto const yaw = iPaintTurn.is_checked() ? std::uniform_real_distribution<scalar>{ 0.0, 2.0 * std::numbers::pi }(iPaintRandom) : 0.0;
        vec4 tilt{ 0.0, 0.0, 0.0, 1.0 };
        if (iPaintAlign.is_checked())
        {
            auto const cosine = std::clamp(up.dot(surface->second), -1.0, 1.0);
            if (cosine < -0.9999)
                tilt = scene_graph::scene_graph_3d::axis_angle(vec3{ 1.0, 0.0, 0.0 }, std::numbers::pi);
            else if (cosine < 0.9999)
                tilt = scene_graph::scene_graph_3d::axis_angle(up.cross(surface->second).normalized(), std::acos(cosine));
        }
        auto const turn = scene_graph::scene_graph_3d::multiply(tilt, scene_graph::scene_graph_3d::axis_angle(up, yaw));
        auto const least = std::min(iPaintScaleLeast.value(), iPaintScaleMost.value());
        auto const most = std::max(iPaintScaleLeast.value(), iPaintScaleMost.value());
        auto const scale = most > least ? std::uniform_real_distribution<scalar>{ least, most }(iPaintRandom) : least;
        auto const roots = selection_roots();
        auto const tag = painted_with();
        for (auto n : roots)
        {
            auto const world = world_of(n);
            if (!world)
                continue;
            auto const position = hit + scene_editing::rotate(turn, (scene_editing::translation_of(*world) - pivot) * scale);
            auto const parent = parent_of(n);
            auto const parentWorld = parent ? world_of(*parent) : std::nullopt;
            auto const inverseParent = parentWorld ? scene_editing::inverse(*parentWorld) : std::nullopt;
            auto trs = scene_editing::node_trs(iModel->node(n));
            trs.translation = inverseParent ? scene_editing::transform_point(*inverseParent, position) : position;
            trs.rotation = scene_graph::scene_graph_3d::multiply(turn, trs.rotation);
            trs.scale = trs.scale * scale;
            iModel->node(n).set_trs(trs);
            iModel->node(n).set_extras(string{ game::with_scene_component(iModel->node(n).extras().to_std_string(), tag, true) });
        }
        stroke.at.push_back(hit);
        stroke.copies.insert(stroke.copies.end(), roots.begin(), roots.end());
        update_display(false);
        iViewport.update();
    }

    // (Shift+drag: the copies painted with the paintbrush (see painted_with) whose bases are near where the mouse is over a surface
    // (within half the spacing, across) erased)
    void scene_editor::erase_at(point const& aPosition)
    {
        auto& stroke = *iStroke;
        auto const surface = pick_surface(aPosition, stroke.brush);
        if (!surface)
            return;
        auto const tag = painted_with();
        auto const radius = std::max(stroke.spacing / 2.0, 0.25);
        std::vector<node_index> erased;
        for (node_index n = 0u; n < iModel->node_count(); ++n)
        {
            auto const extras = iModel->node(n).extras().to_std_string();
            if (game::with_scene_component(extras, tag, false) == extras)
                continue;
            auto const world = world_of(n);
            if (!world)
                continue;
            auto const offset = scene_editing::translation_of(*world) - surface->first;
            if (std::sqrt(offset.x * offset.x + offset.z * offset.z) < radius)
                erased.push_back(n);
        }
        if (erased.empty())
            return;
        if (!stroke.changed)
        {
            begin_change();
            stroke.changed = true;
        }
        select(erased.back(), erased, true);
        remove_selection();
        // (the paintbrush found again: removing renumbers the nodes)
        stroke.brush.clear();
        for (auto const& name : iPaintbrush)
            if (auto const n = node_named(name))
                stroke.brush.push_back(*n);
        stroke.primary = stroke.brush.empty() ? std::nullopt : std::optional<node_index>{ stroke.brush[0] };
        iViewport.update();
    }

    // (a stroke ended: its copies selected, its change ended)
    void scene_editor::end_stroke()
    {
        auto const stroke = std::move(*iStroke);
        iStroke = std::nullopt;
        if (!stroke.changed)
            return;
        select(stroke.copies.empty() ? std::nullopt : std::optional<node_index>{ stroke.copies.back() }, stroke.copies, true);
        end_change(false);
    }

    // (the triangles of a mesh's primitives, as of the model's geometry)
    std::vector<game::mesh> const& scene_editor::pick_meshes(scene_graph::index aMesh) const
    {
        auto const geometry = std::make_tuple(static_cast<std::size_t>(iModel->mesh_count()), static_cast<std::size_t>(iModel->accessor_count()), 
            iModel->buffer_count() > 0u ? std::as_const(*iModel).buffer(0u).byte_length() : std::size_t{ 0u });
        if (iPickGeometry != geometry)
        {
            iPickMeshes.clear();
            iPickGeometry = geometry;
        }
        auto existing = iPickMeshes.find(aMesh);
        if (existing == iPickMeshes.end())
        {
            std::vector<game::mesh> meshes;
            for (std::uint32_t p = 0u; p < iModel->mesh(aMesh).primitive_count(); ++p)
            {
                game::mesh m;
                if (scene_graph::to_ecs_mesh(*iModel, iModel->mesh(aMesh).primitive(p), m))
                    meshes.push_back(std::move(m));
            }
            existing = iPickMeshes.emplace(aMesh, std::move(meshes)).first;
        }
        return existing->second;
    }

    // (where the mouse is over a surface, world, and the surface's normal (towards the view): the nearest of the scene's meshes' 
    // triangles hit (not a hidden node's, nor any of aExcluded's or their descendants'), else of the boxes of the models referred to 
    // (their normal the vertical), else the ground (y 0))
    std::optional<std::pair<vec3, vec3>> scene_editor::pick_surface(point const& aPosition, std::vector<node_index> const& aExcluded) const
    {
        auto const ray = iViewport.ray(aPosition);
        if (!ray)
            return {};
        auto const world = scene_graph::world_transformations(*iModel, iModel->active_scene());
        auto const excluded = [&](node_index aNode)
        {
            return std::any_of(aExcluded.begin(), aExcluded.end(), [&](node_index aRoot) { return is_self_or_descendant(aNode, aRoot); });
        };
        std::optional<scalar> nearest;
        vec3 normal{ 0.0, 1.0, 0.0 };
        auto const consider = [&](vec3 const& aWorldHit, vec3 const& aNormal)
        {
            auto const distance = (aWorldHit - ray->first).magnitude();
            if (!nearest || distance < *nearest)
            {
                nearest = distance;
                normal = aNormal;
            }
        };
        for (node_index n = 0u; n < iModel->node_count() && n < world.size(); ++n)
        {
            if (!world[n] || hidden(n) || !iModel->node(n).has_mesh() || iModel->node(n).mesh() >= iModel->mesh_count() || excluded(n))
                continue;
            auto const bounds = scene_editing::mesh_bounds(*iModel, iModel->node(n).mesh());
            auto const inverse = scene_editing::inverse(*world[n]);
            if (!bounds || !inverse)
                continue;
            auto const localOrigin = scene_editing::transform_point(*inverse, ray->first);
            auto const localDirection = scene_editing::transform_direction(*inverse, ray->second);
            if (!scene_editing::ray_box(localOrigin, localDirection, bounds->first, bounds->second))
                continue;
            // (its triangles: Moller-Trumbore, either side)
            for (auto const& mesh : pick_meshes(iModel->node(n).mesh()))
                for (auto const& face : mesh.faces)
                {
                    if (face[0] >= mesh.vertices.size() || face[1] >= mesh.vertices.size() || face[2] >= mesh.vertices.size())
                        continue;
                    vec3 const a = mesh.vertices[face[0]].as<scalar>();
                    vec3 const e1 = mesh.vertices[face[1]].as<scalar>() - a;
                    vec3 const e2 = mesh.vertices[face[2]].as<scalar>() - a;
                    auto const p = localDirection.cross(e2);
                    auto const det = e1.dot(p);
                    if (std::abs(det) < 1e-12)
                        continue;
                    auto const s = localOrigin - a;
                    auto const u = s.dot(p) / det;
                    if (u < 0.0 || u > 1.0)
                        continue;
                    auto const q = s.cross(e1);
                    auto const v = localDirection.dot(q) / det;
                    if (v < 0.0 || u + v > 1.0)
                        continue;
                    auto const t = e2.dot(q) / det;
                    if (t > 1e-9)
                    {
                        auto faceNormal = scene_editing::transform_direction(*world[n], e1).cross(scene_editing::transform_direction(*world[n], e2));
                        if (faceNormal.magnitude() > 1e-12)
                            faceNormal = faceNormal.normalized();
                        if (faceNormal.dot(ray->second) > 0.0)
                            faceNormal = -faceNormal;
                        consider(scene_editing::transform_point(*world[n], localOrigin + localDirection * t), faceNormal);
                    }
                }
        }
        for_each_model_mesh([&](node_index aOwner, mat44 const& aWorld, std::pair<vec3, vec3> const& aBounds)
        {
            if (hidden(aOwner) || excluded(aOwner))
                return;
            auto const inverse = scene_editing::inverse(aWorld);
            if (!inverse)
                return;
            auto const localOrigin = scene_editing::transform_point(*inverse, ray->first);
            auto const localDirection = scene_editing::transform_direction(*inverse, ray->second);
            if (auto const t = scene_editing::ray_box(localOrigin, localDirection, aBounds.first, aBounds.second))
                consider(scene_editing::transform_point(aWorld, localOrigin + localDirection * *t), vec3{ 0.0, 1.0, 0.0 });
        });
        if (nearest)
            return std::make_pair(ray->first + ray->second.normalized() * *nearest, normal);
        if (ray->second.y < -1e-9)
        {
            auto const t = -ray->first.y / ray->second.y;
            if (t > 0.0 && t < 1000.0)
                return std::make_pair(ray->first + ray->second * t, vec3{ 0.0, 1.0, 0.0 });
        }
        return {};
    }

    // the cursor in brush and paint modes: a paint brush (white, outlined dark, so as to show over any scene), its hotspot the 
    // bristles' tip, made at the view's DPI scale (with its SVG not loaded, the usual cursor)
    std::optional<neogfx::mouse_cursor> scene_editor::brush_cursor()
    {
        auto const dpiScale = iViewport.dpi_scale_factor();
        if (!iBrushCursor || iBrushCursor->second != dpiScale)
        {
            neogfx::image const source{ ":/neogfx/DesignStudio/default_nel/resources/scene_editor/brush_cursor.svg", dpiScale };
            std::optional<neogfx::mouse_cursor> made;
            if (source.cpixels() != nullptr && source.extents().cx >= 1.0 && source.extents().cy >= 1.0)
            {
                custom_mouse_cursor cursor;
                cursor.id = custom_mouse_cursor::next_id();
                cursor.extents = basic_size<std::uint32_t>{ static_cast<std::uint32_t>(source.extents().cx), static_cast<std::uint32_t>(source.extents().cy) };
                auto const* const bytes = static_cast<std::uint8_t const*>(source.cpixels());
                cursor.pixels = std::make_shared<std::vector<std::uint8_t> const>(bytes, bytes + std::size_t{ cursor.extents.cx } * cursor.extents.cy * 4u);
                // (the tip, at (3, 29) of the SVG's 32 x 32)
                cursor.hotspot = basic_point<std::uint32_t>{ 
                    std::min(cursor.extents.cx - 1u, static_cast<std::uint32_t>(std::round(3.0 * dpiScale))),
                    std::min(cursor.extents.cy - 1u, static_cast<std::uint32_t>(std::round(29.0 * dpiScale))) };
                cursor.dpiScale = dpiScale;
                made = cursor;
            }
            iBrushCursor.emplace(made, dpiScale);
        }
        return iBrushCursor->first;
    }

    // brush mode (the Brush button): a click in the view puts a brush (see place_brush)
    bool scene_editor::brush_mode() const
    {
        return iAddBrush.is_checked();
    }

    // (the chosen brush's button checked, its icon glowing and its name bold and glowing)
    void scene_editor::choose_brush(scene_template_detail::brush_shape aShape)
    {
        iBrushShape = aShape;
        for (std::size_t i = 0u; i < iBrushButtons.size(); ++i)
        {
            auto& button = *iBrushButtons[i];
            bool const chosen = scene_template_detail::brush_shapes()[i].shape == aShape;
            button.set_checked(chosen);
            if (i < iBrushIcons.size())
                button.set_image(chosen ? iBrushIcons[i].second : iBrushIcons[i].first);
            brush_label_look(button, chosen);
        }
    }

    // (a brush's name: bold and glowing if chosen, else not (but with a glow that isn't seen, so that it is the same size: see 
    // size_brush_buttons))
    void scene_editor::brush_label_look(push_button& aButton, bool aChosen)
    {
        auto& text = aButton.label().text_widget();
        text.set_font(optional_font{});
        if (aChosen)
            text.set_font(text.font().with_style(text.font().style() | font_style::Bold));
        text.set_text_format(text_format{ text.text_color(), 
            text_effect{ text_effect_type::Glow, aChosen ? BrushGlowColor : BrushGlowColor.with_alpha(0.0), 4.0_dip } });
    }

    // (the brushes' buttons all one fixed size, so that choosing one doesn't move the others: their names wrapped to the widest 
    // word of any of them (bold, as a chosen one's), with room for two lines (so that every row is as high, a name wrapped or not),
    // the size the largest is when chosen; their icons at the top)
    void scene_editor::size_brush_buttons()
    {
        if (iBrushButtons.empty())
            return;
        auto const& regular = iBrushButtons[0]->label().text_widget().font();
        auto const bold = regular.with_style(regular.style() | font_style::Bold);
        graphics_context gc{ *iBrushButtons[0], graphics_context::type::Unattached };
        dimension longestWord = 0.0;
        for (auto const& shape : scene_template_detail::brush_shapes())
        {
            std::istringstream words{ translate(string{ shape.title }).to_std_string() };
            for (std::string word; words >> word;)
                longestWord = std::max(longestWord, gc.text_extent(string{ word }, bold).cx);
        }
        text_effect const glow{ text_effect_type::Glow, BrushGlowColor, 4.0_dip };
        dimension const textWidth = std::ceil(longestWord + glow.outset() * 2.0 + 4.0_dip);
        size largest;
        for (auto& button : iBrushButtons)
        {
            button->label().text_widget().set_maximum_size(size{ textWidth, size::max_dimension() });
            button->label().text_widget().set_size_hint(size_hint{ string{ "Wg\nWg" } });
            brush_label_look(*button, true);
            largest = largest.max(button->minimum_size());
        }
        for (auto& button : iBrushButtons)
        {
            button->set_fixed_size(largest.ceil());
            button->layout().set_alignment(alignment::Center | alignment::Top);
        }
    }

    // (a brush's icon, plain and glowing: the same size, the glow's margin around both)
    std::pair<texture, texture> scene_editor::brush_icons(neogfx::image const& aIcon) const
    {
        texture const source{ aIcon };
        auto const dpiScale = dpi_scale_factor();
        size const iconExtents = aIcon.extents() / aIcon.dpi_scale_factor() * dpiScale;
        scalar const glow = 3.0 * dpiScale;
        auto const margin = std::ceil(blur_filter{ rect{}, glow }.outset());
        auto const make = [&](bool aGlow)
        {
            texture result{ iconExtents + size{ margin * 2.0 }, dpiScale, texture_sampling::Multisample };
            graphics_context gc{ result };
            scoped_render_target srt{ gc };
            rect const all{ point{}, result.extents() };
            rect const target{ point{ margin, margin }, iconExtents };
            if (aGlow)
            {
                scoped_filter sf{ gc, blur_filter{ all, glow, gain{ 2.0 } } };
                sf.front_buffer().draw_texture(target, source, BrushGlowColor, shader_effect::ColorizeAlpha);
            }
            gc.draw_texture(target, source);
            return result;
        };
        return std::make_pair(make(false), make(true));
    }

    // (brush mode: a brush where the view is clicked, its base on top of what is there (a mesh's bounds), else on the ground, 
    // on the grid)
    void scene_editor::place_brush(point const& aPosition)
    {
        auto const ray = iViewport.ray(aPosition);
        if (!ray)
            return;
        std::optional<vec3> at;
        if (auto const hit = pick_nearest(aPosition, true))
        {
            at = ray->first + ray->second.normalized() * hit->first;
            auto const world = world_of(hit->second);
            auto const& node = iModel->node(hit->second);
            auto const bounds = node.has_mesh() ? scene_editing::mesh_bounds(*iModel, node.mesh()) : std::nullopt;
            if (world && bounds)
            {
                std::optional<scalar> top;
                for (int corner = 0; corner < 8; ++corner)
                {
                    auto const y = scene_editing::transform_point(*world, vec3{ (corner & 1) ? bounds->second.x : bounds->first.x,
                        (corner & 2) ? bounds->second.y : bounds->first.y, (corner & 4) ? bounds->second.z : bounds->first.z }).y;
                    top = top ? std::max(*top, y) : y;
                }
                at->y = *top;
            }
        }
        else if (ray->second.y < -1e-9)
        {
            auto const t = -ray->first.y / ray->second.y;
            if (t > 0.0 && t < 1000.0)
                at = ray->first + ray->second * t;
        }
        if (!at)
            return;
        add_brush(iBrushShape, vec3{ scene_editing::snapped(at->x, grid()), snapping() ? scene_editing::snapped(at->y, grid()) : at->y,
            scene_editing::snapped(at->z, grid()) });
    }
}
