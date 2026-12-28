// asset_toolbox.cpp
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

#include <neogfx/gfx/decode_image.hpp>

#include "asset_toolbox.hpp"

namespace neogfx::DesignStudio
{
    namespace asset_thumbnails
    {
        struct triangle
        {
            std::array<vec3, 3> p;
            std::array<vec3, 3> n;
            std::array<vec2, 3> uv;
            vec4 color{ 1.0, 1.0, 1.0, 1.0 };
            neogfx::image const* texture = nullptr;
        };

        // (a texture's colour at texture coordinates (glTF's: v down), wrapped, nearest)
        vec4 sample(neogfx::image const& aImage, vec2 const& aUv)
        {
            auto const w = static_cast<std::int64_t>(aImage.extents().cx), h = static_cast<std::int64_t>(aImage.extents().cy);
            auto const* pixels = static_cast<std::uint8_t const*>(aImage.cpixels());
            if (w <= 0 || h <= 0 || pixels == nullptr)
                return vec4{ 1.0, 1.0, 1.0, 1.0 };
            auto const u = aUv.x - std::floor(aUv.x), v = aUv.y - std::floor(aUv.y);
            auto const x = std::clamp<std::int64_t>(static_cast<std::int64_t>(u * w), 0, w - 1);
            auto const y = std::clamp<std::int64_t>(static_cast<std::int64_t>(v * h), 0, h - 1);
            auto const* p = pixels + (y * w + x) * 4;
            return vec4{ p[0] / 255.0, p[1] / 255.0, p[2] / 255.0, p[3] / 255.0 };
        }

        // Triangles drawn (on the CPU: no GPU work for a list's thumbnails) into an image aSize pixels square: seen from above and to
        // one side (orthographic, fitted), lit from above left, two-sided, at twice the size then halved (anti-aliased); transparent
        // where there is nothing. (The image's pixels: RGBA.)
        std::vector<std::uint8_t> render_pixels(std::vector<triangle> const& aTriangles, std::uint32_t aSize)
        {
            std::vector<std::uint8_t> result(static_cast<std::size_t>(aSize) * aSize * 4u);
            if (aTriangles.empty())
                return result;
            auto const n = aSize * 2u;
            std::vector<vec4> rgba(n * n, vec4{});
            std::vector<scalar> depth(n * n, std::numeric_limits<scalar>::lowest());
            auto const yaw = to_rad(35.0), pitch = to_rad(25.0);
            auto const view = [&](vec3 const& p)
            {
                auto const x1 = p.x * std::cos(yaw) - p.z * std::sin(yaw);
                auto const z1 = p.x * std::sin(yaw) + p.z * std::cos(yaw);
                auto const y2 = p.y * std::cos(pitch) - z1 * std::sin(pitch);
                auto const z2 = p.y * std::sin(pitch) + z1 * std::cos(pitch);
                return vec3{ x1, y2, z2 };
            };
            vec3 lo{ std::numeric_limits<scalar>::max(), std::numeric_limits<scalar>::max(), std::numeric_limits<scalar>::max() };
            vec3 hi{ std::numeric_limits<scalar>::lowest(), std::numeric_limits<scalar>::lowest(), std::numeric_limits<scalar>::lowest() };
            std::vector<std::array<vec3, 3>> projected;
            projected.reserve(aTriangles.size());
            for (auto const& t : aTriangles)
            {
                std::array<vec3, 3> v{ view(t.p[0]), view(t.p[1]), view(t.p[2]) };
                for (auto const& c : v)
                {
                    lo = lo.min(c);
                    hi = hi.max(c);
                }
                projected.push_back(v);
            }
            auto const extent = std::max({ hi.x - lo.x, hi.y - lo.y, 1e-9 });
            auto const scale = n * 0.88 / extent;
            auto const cx = (lo.x + hi.x) * 0.5, cy = (lo.y + hi.y) * 0.5;
            auto const to_screen = [&](vec3 const& v) { return vec3{ (v.x - cx) * scale + n * 0.5, n * 0.5 - (v.y - cy) * scale, v.z }; };
            vec3 const light = vec3{ -0.4, 0.8, 0.6 }.normalized();
            for (std::size_t i = 0u; i < aTriangles.size(); ++i)
            {
                auto const& t = aTriangles[i];
                std::array<vec3, 3> s{ to_screen(projected[i][0]), to_screen(projected[i][1]), to_screen(projected[i][2]) };
                std::array<vec3, 3> normals{ view(t.n[0]), view(t.n[1]), view(t.n[2]) };
                auto const area = (s[1].x - s[0].x) * (s[2].y - s[0].y) - (s[2].x - s[0].x) * (s[1].y - s[0].y);
                if (std::abs(area) < 1e-12)
                    continue;
                auto const minX = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::floor(std::min({ s[0].x, s[1].x, s[2].x }))));
                auto const maxX = std::min<std::int64_t>(n - 1, static_cast<std::int64_t>(std::ceil(std::max({ s[0].x, s[1].x, s[2].x }))));
                auto const minY = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::floor(std::min({ s[0].y, s[1].y, s[2].y }))));
                auto const maxY = std::min<std::int64_t>(n - 1, static_cast<std::int64_t>(std::ceil(std::max({ s[0].y, s[1].y, s[2].y }))));
                for (auto y = minY; y <= maxY; ++y)
                    for (auto x = minX; x <= maxX; ++x)
                    {
                        auto const px = x + 0.5, py = y + 0.5;
                        auto const w0 = ((s[1].x - px) * (s[2].y - py) - (s[2].x - px) * (s[1].y - py)) / area;
                        auto const w1 = ((s[2].x - px) * (s[0].y - py) - (s[0].x - px) * (s[2].y - py)) / area;
                        auto const w2 = 1.0 - w0 - w1;
                        if (w0 < 0.0 || w1 < 0.0 || w2 < 0.0)
                            continue;
                        auto const z = s[0].z * w0 + s[1].z * w1 + s[2].z * w2;
                        auto const index = static_cast<std::size_t>(y * n + x);
                        if (z <= depth[index])
                            continue;
                        depth[index] = z;
                        auto normal = normals[0] * w0 + normals[1] * w1 + normals[2] * w2;
                        normal = normal.magnitude() > 0.0 ? normal.normalized() : vec3{ 0.0, 0.0, 1.0 };
                        if (normal.z < 0.0)
                            normal = -normal;
                        auto base = t.color;
                        if (t.texture)
                        {
                            auto const texel = sample(*t.texture, t.uv[0] * w0 + t.uv[1] * w1 + t.uv[2] * w2);
                            base = vec4{ base.x * texel.x, base.y * texel.y, base.z * texel.z, base.w * texel.w };
                        }
                        auto const diffuse = 0.35 + 0.65 * std::max(0.0, normal.dot(light));
                        auto const half = (light + vec3{ 0.0, 0.0, 1.0 }).normalized();
                        auto const specular = 0.25 * std::pow(std::max(0.0, normal.dot(half)), 24.0);
                        rgba[index] = vec4{ std::min(1.0, base.x * diffuse + specular), std::min(1.0, base.y * diffuse + specular),
                            std::min(1.0, base.z * diffuse + specular), 1.0 };
                    }
            }
            auto* const out = result.data();
            for (std::uint32_t y = 0u; y < aSize; ++y)
                for (std::uint32_t x = 0u; x < aSize; ++x)
                {
                    vec4 sum{};
                    for (std::uint32_t k = 0u; k < 4u; ++k)
                    {
                        auto const& c = rgba[(y * 2u + k / 2u) * n + x * 2u + k % 2u];
                        sum += vec4{ c.x * c.w, c.y * c.w, c.z * c.w, c.w };
                    }
                    auto* p = out + (y * aSize + x) * 4u;
                    auto const alpha = sum.w / 4.0;
                    for (std::uint32_t k = 0u; k < 3u; ++k)
                        p[k] = static_cast<std::uint8_t>(std::round(std::clamp(alpha > 0.0 ? sum[k] / sum.w : 0.0, 0.0, 1.0) * 255.0));
                    p[3] = static_cast<std::uint8_t>(std::round(alpha * 255.0));
                }
            return result;
        }

        neogfx::image to_image(std::vector<std::uint8_t> const& aPixels, size const& aExtents)
        {
            neogfx::image result;
            result.resize(aExtents);
            std::memcpy(result.pixels(), aPixels.data(), std::min(aPixels.size(), result.size()));
            return result;
        }

        neogfx::image render(std::vector<triangle> const& aTriangles, std::uint32_t aSize)
        {
            return to_image(render_pixels(aTriangles, aSize), size{ static_cast<scalar>(aSize), static_cast<scalar>(aSize) });
        }

        // a sphere (for a material's thumbnail)
        std::vector<triangle> sphere(vec4 const& aColor, neogfx::image const* aTexture)
        {
            std::vector<triangle> result;
            std::uint32_t const rings = 16u, segments = 24u;
            auto const at = [](std::uint32_t r, std::uint32_t s)
            {
                auto const theta = std::numbers::pi * r / rings, phi = 2.0 * std::numbers::pi * s / segments;
                return vec3{ std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi) };
            };
            for (std::uint32_t r = 0u; r < rings; ++r)
                for (std::uint32_t s = 0u; s < segments; ++s)
                {
                    auto const a = at(r, s), b = at(r + 1u, s), c = at(r + 1u, s + 1u), d = at(r, s + 1u);
                    auto const uv = [&](std::uint32_t rr, std::uint32_t ss) { return vec2{ static_cast<scalar>(ss) / segments * 2.0, static_cast<scalar>(rr) / rings }; };
                    result.push_back(triangle{ { a, b, c }, { a, b, c }, { uv(r, s), uv(r + 1u, s), uv(r + 1u, s + 1u) }, aColor, aTexture });
                    result.push_back(triangle{ { a, c, d }, { a, c, d }, { uv(r, s), uv(r + 1u, s + 1u), uv(r, s + 1u) }, aColor, aTexture });
                }
            return result;
        }

        // an image of a scene's (decoded; empty if it can't be)
        std::optional<neogfx::image> scene_image(scene_graph::i_scene_graph const& aScene, scene_graph::index aImage)
        {
            try
            {
                std::vector<std::byte> data;
                if (!scene_graph::image_data(aScene, aImage, data) || data.empty())
                    return {};
                auto const hash = std::hash<std::string_view>{}(std::string_view{ reinterpret_cast<char const*>(data.data()), data.size() });
                std::string const uri = ":/neogfx/DesignStudio/assets/image/" + std::to_string(hash) + "_" + std::to_string(data.size());
                service<i_resource_manager>().add_resource(uri, data.data(), data.size());
                neogfx::image image{ string{ uri } };
                if (image.error() || image.is_empty())
                    return {};
                return image;
            }
            catch (...)
            {
                return {};
            }
        }

        // a mesh's triangles (each primitive in its material's base colour, textured if its material has a base colour texture)
        std::vector<triangle> mesh_triangles(scene_graph::i_scene_graph const& aScene, scene_graph::index aMesh,
            std::function<neogfx::image const*(scene_graph::index)> const& aTexture, std::size_t aLimit = 200000u)
        {
            std::vector<triangle> result;
            if (aMesh >= aScene.mesh_count())
                return result;
            auto const poly = mesh_editing::from_scene(aScene, aMesh);
            auto const step = std::max<std::size_t>(1u, poly.faces.size() / aLimit);
            for (std::size_t f = 0u; f < poly.faces.size(); f += step)
            {
                auto const& face = poly.faces[f];
                triangle t;
                vec4 color{ 1.0, 1.0, 1.0, 1.0 };
                neogfx::image const* texture = nullptr;
                if (face.element < poly.elements.size() && poly.elements[face.element].material < aScene.material_count())
                {
                    auto const& material = aScene.material(poly.elements[face.element].material);
                    auto const& factor = material.pbr_metallic_roughness().base_color_factor();
                    color = vec4{ std::pow(factor[0], 1.0 / 2.2), std::pow(factor[1], 1.0 / 2.2), std::pow(factor[2], 1.0 / 2.2), factor[3] };
                    if (material.pbr_metallic_roughness().base_color_texture().has_texture() && aTexture)
                        texture = aTexture(material.pbr_metallic_roughness().base_color_texture().texture());
                }
                auto const flat = poly.face_normal(static_cast<mesh_editing::face_index>(f));
                for (std::uint32_t c = 0u; c < 3u; ++c)
                {
                    t.p[c] = poly.position(face.corners[c].vertex);
                    t.n[c] = poly.hasNormals && face.corners[c].normal.magnitude() > 0.0 ? face.corners[c].normal : flat;
                    t.uv[c] = face.corners[c].uv;
                }
                t.color = color;
                t.texture = texture;
                result.push_back(t);
            }
            return result;
        }

        // What follows is called on the thumbnails' thread, so uses nothing that isn't its own (e.g. not the resource manager, which
        // neogfx::image's own decoding does)

        // an image file's thumbnail's pixels: the image, made smaller (its longer side no more than twice aSize)
        std::vector<std::uint8_t> image_file_pixels(std::string const& aPath, std::uint32_t aSize, size& aExtents)
        {
            std::ifstream input{ aPath, std::ios::binary };
            std::vector<char> const data{ std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{} };
            std::vector<std::uint8_t> pixels;
            if (data.empty() || !decode_image(data.data(), data.size(), pixels, aExtents))
                return {};
            auto const w = static_cast<std::size_t>(aExtents.cx), h = static_cast<std::size_t>(aExtents.cy), longest = std::max(w, h);
            auto const limit = static_cast<std::size_t>(aSize) * 2u;
            if (longest <= limit)
                return pixels;
            auto const w2 = std::max<std::size_t>(1u, w * limit / longest), h2 = std::max<std::size_t>(1u, h * limit / longest);
            std::vector<std::uint8_t> result(w2 * h2 * 4u);
            for (std::size_t y = 0u; y < h2; ++y)
                for (std::size_t x = 0u; x < w2; ++x)
                {
                    // (the average of the pixels it covers, weighted by their alpha)
                    std::uint64_t sum[4] = {}, count = 0u;
                    for (auto y1 = y * h / h2; y1 < std::max((y + 1u) * h / h2, y * h / h2 + 1u); ++y1)
                        for (auto x1 = x * w / w2; x1 < std::max((x + 1u) * w / w2, x * w / w2 + 1u); ++x1, ++count)
                        {
                            auto const* const p = &pixels[(y1 * w + x1) * 4u];
                            for (std::size_t c = 0u; c < 3u; ++c)
                                sum[c] += static_cast<std::uint64_t>(p[c]) * p[3];
                            sum[3] += p[3];
                        }
                    auto* const p = &result[(y * w2 + x) * 4u];
                    for (std::size_t c = 0u; c < 3u; ++c)
                        p[c] = static_cast<std::uint8_t>(sum[3] != 0u ? sum[c] / sum[3] : 0u);
                    p[3] = static_cast<std::uint8_t>(sum[3] / count);
                }
            aExtents = size{ static_cast<scalar>(w2), static_cast<scalar>(h2) };
            return result;
        }

        // a material file's thumbnail's pixels: its material, on a sphere
        std::vector<std::uint8_t> material_file_pixels(std::string const& aPath, std::uint32_t aSize)
        {
            neogfx::file::gltf const file{ aPath };
            auto const& model = file.model();
            vec4 color{ 1.0, 1.0, 1.0, 1.0 };
            std::optional<neogfx::image> texture;
            if (model.material_count() > 0u)
            {
                auto const& material = model.material(0u).pbr_metallic_roughness();
                auto const& factor = material.base_color_factor();
                color = vec4{ std::pow(factor[0], 1.0 / 2.2), std::pow(factor[1], 1.0 / 2.2), std::pow(factor[2], 1.0 / 2.2), 1.0 };
                if (material.base_color_texture().has_texture())
                {
                    auto const index = material.base_color_texture().texture();
                    std::vector<std::byte> data;
                    std::vector<std::uint8_t> pixels;
                    size extents;
                    if (index < model.texture_count() && model.texture(index).has_source() &&
                        scene_graph::image_data(model, model.texture(index).source(), data) && !data.empty() &&
                        decode_image(data.data(), data.size(), pixels, extents))
                        texture.emplace(to_image(pixels, extents));
                }
            }
            return render_pixels(sphere(color, texture ? &*texture : nullptr), aSize);
        }

        // a model file's thumbnail's pixels: all its meshes, untextured
        std::vector<std::uint8_t> model_file_pixels(std::string const& aPath, std::uint32_t aSize)
        {
            neogfx::file::gltf const file{ aPath };
            auto const& model = file.model();
            std::vector<triangle> triangles;
            auto const world = scene_graph::world_transformations(model, model.has_default_scene() ? model.default_scene() : 0u);
            for (scene_graph::index n = 0u; n < model.node_count() && n < world.size(); ++n)
            {
                if (!world[n] || !model.node(n).has_mesh())
                    continue;
                for (auto t : mesh_triangles(model, model.node(n).mesh(), {}, 50000u))
                {
                    for (std::uint32_t c = 0u; c < 3u; ++c)
                    {
                        auto const p = *world[n] * vec4{ t.p[c].x, t.p[c].y, t.p[c].z, 1.0 };
                        auto const q = *world[n] * vec4{ t.n[c].x, t.n[c].y, t.n[c].z, 0.0 };
                        t.p[c] = vec3{ p.x, p.y, p.z };
                        t.n[c] = vec3{ q.x, q.y, q.z };
                    }
                    triangles.push_back(t);
                }
            }
            if (triangles.empty())
                for (scene_graph::index m = 0u; m < model.mesh_count(); ++m)
                    for (auto const& t : mesh_triangles(model, m, {}, 50000u))
                        triangles.push_back(t);
            return render_pixels(triangles, aSize);
        }
    }

    asset_toolbox::asset_toolbox(i_layout& aLayout, i_ide& aIde, i_settings& aSettings) :
        widget<>{ aLayout },
        iIde{ aIde },
        iLayout{ *this },
        iSourceBox{ iLayout },
        iSourceRow{ iSourceBox.item_layout() },
        iScene{ iSourceRow, "Scene"_t },
        iProject{ iSourceRow, "Project"_t },
        iKindBox{ iLayout },
        iKindRow{ iKindBox.item_layout() },
        iTextures{ iKindRow, "Textures"_t },
        iMaterials{ iKindRow, "Materials"_t },
        iMeshes{ iKindRow, "Meshes"_t },
        iList{ iLayout },
        iToolbar{ iLayout },
        iImport{ "Import..."_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/import.svg" },
        iNewMaterial{ "New material"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/new_material.svg" },
        iDuplicate{ "Duplicate"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/duplicate.svg" },
        iDelete{ "Delete"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/delete.svg" },
        iRename{ "Rename"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/rename.svg" },
        iEditMesh{ "Edit mesh"_t, ":/neogfx/DesignStudio/default_nel/resources/scene_editor/modeling.svg" },
        iName{ iLayout },
        iMessage{ iLayout }
    {
        set_size_policy(size_constraint::Expanding);
        iLayout.set_padding(neogfx::padding{ 4.0_dip });
        iLayout.set_spacing(size{ 4.0_dip });
        // (nothing in it wider than it needs: its rows (the radio buttons, the toolbar) flow onto more lines when the pane is narrow,
        // and the name box and the message line are as wide as the pane, not as their text)
        for (auto* row : { &iSourceRow, &iKindRow })
        {
            row->set_spacing(size{ 4.0_dip });
            row->set_padding(neogfx::padding{});
        }
        // (each group of radio buttons in a group box without a title)
        for (auto* box : { &iSourceBox, &iKindBox })
            box->label().hide();
        iName.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
        iName.set_minimum_width(32.0_dip);
        iMessage.set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
        iMessage.set_minimum_width(32.0_dip);
        // (the toolbar: its actions' icons in the toolbars' icon size (a setting))
        iImport.set_tool_tip_text("Import textures and models into the project's assets folder"_t);
        iNewMaterial.set_tool_tip_text("New material (in the scene, or a material file in the assets folder)"_t);
        iDuplicate.set_tool_tip_text("Duplicate the selected asset"_t);
        iDelete.set_tool_tip_text("Delete the selected asset (a scene's: only if nothing uses it; a file: click twice)"_t);
        iRename.set_tool_tip_text("Rename the selected asset (to the name in the box below)"_t);
        iEditMesh.set_tool_tip_text("Edit the selected mesh (Model mode)"_t);
        for (auto* action : { &iImport, &iNewMaterial, &iDuplicate, &iDelete, &iRename, &iEditMesh })
            iToolbar.add_action(*action);
        auto& iconSize = aSettings.setting("environment.toolbars.icon_size"_s);
        auto icon_size_changed = [this, &iconSize]()
        {
            switch (iconSize.value<toolbar_icon_size>(true))
            {
            case toolbar_icon_size::Size8x8:
                iToolbar.set_button_image_extents(size{ 8.0_dip, 8.0_dip });
                break;
            case toolbar_icon_size::Size16x16:
                iToolbar.set_button_image_extents(size{ 16.0_dip, 16.0_dip });
                break;
            case toolbar_icon_size::Size24x24:
            default:
                iToolbar.set_button_image_extents(size{ 24.0_dip, 24.0_dip });
                break;
            case toolbar_icon_size::Size32x32:
                iToolbar.set_button_image_extents(size{ 32.0_dip, 32.0_dip });
                break;
            case toolbar_icon_size::Size48x48:
                iToolbar.set_button_image_extents(size{ 48.0_dip, 48.0_dip });
                break;
            case toolbar_icon_size::Size64x64:
                iToolbar.set_button_image_extents(size{ 64.0_dip, 64.0_dip });
                break;
            }
        };
        iSink += iconSize.changing(icon_size_changed);
        iSink += iconSize.changed(icon_size_changed);
        icon_size_changed();
        iList.set_size_policy(size_constraint::Expanding);
        iList.set_minimum_size(size{ 120.0_dip, 120.0_dip });
        iModel.set_column_name(0u, "Asset"_t);
        iPresentationModel.set_item_model(iModel);
        iPresentationModel.set_column_read_only(0u);
        iPresentationModel.Thumbnail = [this](asset_ref const& aAsset, item_presentation_model_index const& aIndex) { return thumbnail(aAsset, aIndex); };
        iList.set_presentation_model(iPresentationModel);
        iList.enable_drag_drop_source();
        iScene.set_on();
        iMeshes.set_on();
        for (i_widget* w : std::initializer_list<i_widget*>{ &iScene, &iProject, &iTextures, &iMaterials, &iMeshes })
            w->set_focus_policy(focus_policy::NoFocus);
        for (auto* button : { &iScene, &iProject, &iTextures, &iMaterials, &iMeshes })
            iSink += button->On([this]() { refresh(); });
        iSink += iList.selection_model().current_index_changed([this](optional_item_presentation_model_index const&, optional_item_presentation_model_index const&)
        {
            if (auto const asset = current())
                iName.set_text(string{ name_of(*asset) });
            update_buttons();
        });
        iSink += iList.mouse_event([this](neogfx::mouse_event const& aEvent)
        {
            if (aEvent.type() == mouse_event_type::ButtonDoubleClicked)
                edit_mesh();
        });
        iSink += iImport.triggered([this]() { import(); });
        iSink += iNewMaterial.triggered([this]() { new_material(); });
        iSink += iDuplicate.triggered([this]() { duplicate(); });
        iSink += iDelete.triggered([this]() { remove(); });
        iSink += iRename.triggered([this]() { rename(); });
        iSink += iEditMesh.triggered([this]() { edit_mesh(); });
        // (an asset dragged: what it is, for the scene editors' views)
        dragged_asset() = [this](i_drag_drop_object const& aObject) -> std::optional<asset_ref>
        {
            if (aObject.ddo_type() != i_drag_drop_item::otid())
                return {};
            auto const& item = static_cast<i_drag_drop_item const&>(aObject);
            if (&item.presentation_model() != static_cast<i_item_presentation_model const*>(&iPresentationModel))
                return {};
            return iModel.item(iPresentationModel.to_item_model_index(item.index()));
        };
        scene_assets_changed() = [this]() { if (iScene.is_on()) refresh(); };
        iSink += iIde.projects().project_activated([this](i_project&) { refresh(); });
        iSink += iIde.projects().project_deactivated([this](i_project&) { refresh(); });
        refresh();
    }

    asset_toolbox::~asset_toolbox()
    {
        if (iThumbnailThread.joinable())
        {
            {
                std::lock_guard<std::mutex> lock{ iThumbnailMutex };
                iStopMakingThumbnails = true;
            }
            iThumbnailWake.notify_all();
            iThumbnailThread.join(); // (at most the file it is on)
        }
        dragged_asset() = nullptr;
        scene_assets_changed() = nullptr;
    }

    // the list made again (the selected asset kept selected, if it is still there)
    void asset_toolbox::refresh()
    {
        auto const previous = current();
        iWantedThumbnails.clear(); // (their rows' indices are for the old list; those still shown are asked for again when painted)
        iModel.clear();
        auto const kind = this->kind();
        if (iScene.is_on())
        {
            if (auto const editor = scene_editor::active())
            {
                auto const& scene = editor->scene();
                auto const count = kind == asset_kind::Texture ? scene.texture_count() : kind == asset_kind::Material ? scene.material_count() : scene.mesh_count();
                for (scene_graph::index i = 0u; i < count; ++i)
                {
                    asset_ref const asset{ kind, false, i, {} };
                    iModel.insert_item(item_model_index{ iModel.rows() }, asset, string{ name_of(asset) });
                }
            }
        }
        else if (auto const folder = assets_folder())
        {
            std::error_code ec;
            std::vector<std::filesystem::path> files;
            if (std::filesystem::is_directory(*folder, ec))
                for (auto const& entry : std::filesystem::recursive_directory_iterator{ *folder, ec })
                    if (entry.is_regular_file() && kind_of_file(entry.path()) == kind)
                        files.push_back(entry.path());
            std::sort(files.begin(), files.end());
            for (auto const& file : files)
            {
                asset_ref const asset{ kind, true, scene_graph::invalid_index, file.string() };
                iModel.insert_item(item_model_index{ iModel.rows() }, asset, string{ name_of(asset) });
            }
        }
        if (previous)
            for (std::uint32_t row = 0u; row < iModel.rows(); ++row)
                if (iModel.item(item_model_index{ row }) == *previous)
                    iList.selection_model().set_current_index(iPresentationModel.from_item_model_index(item_model_index{ row }));
        update_buttons();
    }

    asset_kind asset_toolbox::kind() const
    {
        return iTextures.is_on() ? asset_kind::Texture : iMaterials.is_on() ? asset_kind::Material : asset_kind::Mesh;
    }

    std::optional<asset_kind> asset_toolbox::kind_of_file(std::filesystem::path const& aFile)
    {
        auto extension = aFile.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        auto const name = aFile.filename().string();
        if (extension == ".png" || extension == ".jpg" || extension == ".jpeg")
            return asset_kind::Texture;
        if (name.size() > 14u && name.substr(name.size() - 14u) == ".material.gltf")
            return asset_kind::Material;
        if (extension == ".gltf" || extension == ".glb")
            return asset_kind::Mesh;
        return {};
    }

    std::optional<std::filesystem::path> asset_toolbox::assets_folder() const
    {
        if (!iIde.projects().project_active() || !iIde.projects().active_project().has_path())
            return {};
        return std::filesystem::path{ iIde.projects().active_project().path().to_std_string() }.parent_path() / "assets";
    }

    std::optional<asset_ref> asset_toolbox::current() const
    {
        auto const& selection = iList.selection_model();
        if (!selection.has_current_index())
            return {};
        auto const index = iPresentationModel.to_item_model_index(selection.current_index());
        if (index.row() >= iModel.rows())
            return {};
        return iModel.item(index);
    }

    std::string asset_toolbox::name_of(asset_ref const& aAsset) const
    {
        if (aAsset.inProject)
        {
            auto name = std::filesystem::path{ aAsset.path }.filename().string();
            if (aAsset.kind == asset_kind::Material && name.size() > 14u)
                name = name.substr(0u, name.size() - 14u);
            return name;
        }
        auto const editor = scene_editor::active();
        if (!editor)
            return {};
        auto const& scene = editor->scene();
        auto const named = [&](auto const& aThing, std::string const& aKind)
        {
            return aThing.name() ? aThing.name()->to_std_string() : aKind + " " + std::to_string(aAsset.index);
        };
        switch (aAsset.kind)
        {
        case asset_kind::Texture:
            if (aAsset.index < scene.texture_count())
            {
                auto const& texture = scene.texture(aAsset.index);
                if (!texture.name() && texture.has_source() && texture.source() < scene.image_count() && scene.image(texture.source()).name())
                    return scene.image(texture.source()).name()->to_std_string();
                return named(texture, "texture");
            }
            break;
        case asset_kind::Material:
            if (aAsset.index < scene.material_count())
                return named(scene.material(aAsset.index), "material");
            break;
        case asset_kind::Mesh:
            if (aAsset.index < scene.mesh_count())
                return named(scene.mesh(aAsset.index), "mesh");
            break;
        }
        return {};
    }

    // (thumbnails: made when first shown (a project's on a thread, shown once made), kept by what they show)
    optional_texture asset_toolbox::thumbnail(asset_ref const& aAsset, item_presentation_model_index const& aIndex)
    {
        auto const key = thumbnail_key(aAsset);
        if (key.empty())
            return {};
        auto existing = iThumbnails.find(key);
        if (existing != iThumbnails.end())
            return existing->second;
        std::uint32_t const pixels = static_cast<std::uint32_t>(std::ceil(40.0 * dpi_scale_factor()));
        if (aAsset.inProject)
        {
            request_thumbnail(key, aAsset, aIndex, pixels);
            return {};
        }
        std::optional<texture> made;
        try
        {
            if (aAsset.kind == asset_kind::Texture)
            {
                auto const image = [&]() -> std::optional<neogfx::image>
                {
                    if (auto const editor = scene_editor::active(); editor && aAsset.index < editor->scene().texture_count() &&
                        editor->scene().texture(aAsset.index).has_source())
                        return asset_thumbnails::scene_image(editor->scene(), editor->scene().texture(aAsset.index).source());
                    return {};
                }();
                if (image)
                    made = texture{ *image };
            }
            else if (auto const editor = scene_editor::active())
            {
                auto const& scene = editor->scene();
                if (aAsset.kind == asset_kind::Material)
                    made = texture{ render_material(scene, aAsset.index, pixels) };
                else
                    made = texture{ asset_thumbnails::render(asset_thumbnails::mesh_triangles(scene, aAsset.index, texture_of(scene)), pixels) };
            }
        }
        catch (...)
        {
        }
        if (!made)
            return {};
        return iThumbnails.emplace(key, *made).first->second;
    }

    void asset_toolbox::request_thumbnail(std::string const& aKey, asset_ref const& aAsset, item_presentation_model_index const& aIndex, std::uint32_t aPixels)
    {
        if (iMakingThumbnail == aKey || iFailedThumbnails.find(aKey) != iFailedThumbnails.end() ||
            std::any_of(iWantedThumbnails.begin(), iWantedThumbnails.end(), [&](thumbnail_job const& aJob) { return aJob.key == aKey; }))
            return;
        iWantedThumbnails.push_back(thumbnail_job{ aKey, aAsset.kind, aAsset.path, aIndex, aPixels, {}, {} });
        if (!iAwaitingThumbnails)
        {
            iAwaitingThumbnails = true;
            iThumbnailTimer.emplace(*this, [this](widget_timer& aTimer)
            {
                update_thumbnails();
                if (iAwaitingThumbnails)
                    aTimer.again();
            }, std::chrono::milliseconds{ 10 });
        }
    }

    // (the one made taken from the thumbnails' thread and the next given to it)
    void asset_toolbox::update_thumbnails()
    {
        std::optional<thumbnail_job> made;
        {
            std::lock_guard<std::mutex> lock{ iThumbnailMutex };
            made.swap(iThumbnailMade);
        }
        if (made)
        {
            iMakingThumbnail.clear();
            if (made->pixels.empty())
                iFailedThumbnails.insert(made->key);
            else
                iThumbnails.emplace(made->key, texture{ asset_thumbnails::to_image(made->pixels, made->extents) });
            iList.update();
        }
        // (rows no longer visible don't need one: they ask again when they next are)
        std::erase_if(iWantedThumbnails, [this](thumbnail_job const& aJob) { return !iList.is_valid(aJob.index) || !iList.is_visible(aJob.index, true); });
        if (iMakingThumbnail.empty() && !iWantedThumbnails.empty())
        {
            iMakingThumbnail = iWantedThumbnails.front().key;
            {
                std::lock_guard<std::mutex> lock{ iThumbnailMutex };
                iThumbnailToMake = std::move(iWantedThumbnails.front());
            }
            iWantedThumbnails.pop_front();
            if (!iThumbnailThread.joinable())
                iThumbnailThread = std::thread{ [this]() { make_thumbnails(); } };
            iThumbnailWake.notify_one();
        }
        iAwaitingThumbnails = !iMakingThumbnail.empty();
    }

    // (the thumbnails' thread)
    void asset_toolbox::make_thumbnails()
    {
        std::unique_lock<std::mutex> lock{ iThumbnailMutex };
        for (;;)
        {
            iThumbnailWake.wait(lock, [this]() { return iStopMakingThumbnails || iThumbnailToMake; });
            if (iStopMakingThumbnails)
                return;
            auto job = std::move(*iThumbnailToMake);
            iThumbnailToMake.reset();
            lock.unlock();
            try
            {
                job.extents = size{ static_cast<scalar>(job.extent), static_cast<scalar>(job.extent) };
                switch (job.kind)
                {
                case asset_kind::Texture:
                    job.pixels = asset_thumbnails::image_file_pixels(job.path, job.extent, job.extents);
                    break;
                case asset_kind::Material:
                    job.pixels = asset_thumbnails::material_file_pixels(job.path, job.extent);
                    break;
                case asset_kind::Mesh:
                    job.pixels = asset_thumbnails::model_file_pixels(job.path, job.extent);
                    break;
                }
            }
            catch (...)
            {
                job.pixels.clear();
            }
            lock.lock();
            iThumbnailMade = std::move(job);
        }
    }

    std::string asset_toolbox::thumbnail_key(asset_ref const& aAsset) const
    {
        if (aAsset.inProject)
        {
            std::error_code ec;
            auto const time = std::filesystem::last_write_time(aAsset.path, ec);
            return "file:" + aAsset.path + ":" + (ec ? std::string{} : std::to_string(time.time_since_epoch().count()));
        }
        auto const editor = scene_editor::active();
        if (!editor)
            return {};
        auto const& scene = editor->scene();
        std::string key = std::to_string(reinterpret_cast<std::uintptr_t>(editor)) + ":" + std::to_string(static_cast<int>(aAsset.kind)) + ":" + std::to_string(aAsset.index);
        auto const material_key = [&](scene_graph::index aMaterial)
        {
            if (aMaterial >= scene.material_count())
                return std::string{ "-" };
            auto const& m = scene.material(aMaterial);
            auto const& f = m.pbr_metallic_roughness().base_color_factor();
            return std::to_string(f[0]) + "," + std::to_string(f[1]) + "," + std::to_string(f[2]) + "," + std::to_string(f[3]) + "," +
                std::to_string(m.pbr_metallic_roughness().base_color_texture().has_texture() ? m.pbr_metallic_roughness().base_color_texture().texture() : 9999999u);
        };
        switch (aAsset.kind)
        {
        case asset_kind::Texture:
            if (aAsset.index < scene.texture_count())
                key += ":" + std::to_string(scene.texture(aAsset.index).source());
            break;
        case asset_kind::Material:
            key += ":" + material_key(aAsset.index);
            break;
        case asset_kind::Mesh:
            if (aAsset.index < scene.mesh_count())
                for (std::uint32_t p = 0u; p < scene.mesh(aAsset.index).primitive_count(); ++p)
                {
                    auto const& primitive = scene.mesh(aAsset.index).primitive(p);
                    auto const position = primitive.attributes().attribute(scene_graph::vertex_attribute::POSITION);
                    key += ":" + std::to_string(position);
                    if (position < scene.accessor_count())
                    {
                        auto const& a = scene.accessor(position);
                        for (auto const v : a.min()) key += "," + std::to_string(v);
                        for (auto const v : a.max()) key += "," + std::to_string(v);
                    }
                    key += "/" + material_key(primitive.material());
                }
            break;
        }
        return key;
    }

    std::function<neogfx::image const*(scene_graph::index)> asset_toolbox::texture_of(scene_graph::i_scene_graph const& aScene)
    {
        return [this, &aScene](scene_graph::index aTexture) -> neogfx::image const*
        {
            if (aTexture >= aScene.texture_count() || !aScene.texture(aTexture).has_source())
                return nullptr;
            auto const source = aScene.texture(aTexture).source();
            auto const key = std::to_string(reinterpret_cast<std::uintptr_t>(&aScene)) + ":" + std::to_string(source);
            auto existing = iImages.find(key);
            if (existing == iImages.end())
                existing = iImages.emplace(key, asset_thumbnails::scene_image(aScene, source)).first;
            return existing->second ? &*existing->second : nullptr;
        };
    }

    neogfx::image asset_toolbox::render_material(scene_graph::i_scene_graph const& aScene, scene_graph::index aMaterial, std::uint32_t aPixels)
    {
        vec4 color{ 1.0, 1.0, 1.0, 1.0 };
        neogfx::image const* texture = nullptr;
        if (aMaterial < aScene.material_count())
        {
            auto const& material = aScene.material(aMaterial);
            auto const& factor = material.pbr_metallic_roughness().base_color_factor();
            color = vec4{ std::pow(factor[0], 1.0 / 2.2), std::pow(factor[1], 1.0 / 2.2), std::pow(factor[2], 1.0 / 2.2), 1.0 };
            if (material.pbr_metallic_roughness().base_color_texture().has_texture())
                texture = texture_of(aScene)(material.pbr_metallic_roughness().base_color_texture().texture());
        }
        return asset_thumbnails::render(asset_thumbnails::sphere(color, texture), aPixels);
    }

    void asset_toolbox::update_buttons()
    {
        auto const asset = current();
        bool const scene = iScene.is_on();
        iNewMaterial.enable(kind() == asset_kind::Material && (scene ? scene_editor::active() != nullptr : assets_folder().has_value()));
        iImport.enable(assets_folder().has_value());
        iDuplicate.enable(asset.has_value());
        iDelete.enable(asset.has_value());
        iRename.enable(asset.has_value());
        iEditMesh.enable(asset.has_value() && asset->kind == asset_kind::Mesh);
    }

    void asset_toolbox::message(std::string const& aMessage)
    {
        iMessage.set_text(string{ aMessage });
    }

    // ---- actions ----
    void asset_toolbox::import()
    {
        auto const folder = assets_folder();
        if (!folder)
            return;
        auto const files = open_file_dialog(*this, file_dialog_spec{ "Import Assets", folder->parent_path().string() + "/",
            { "*.png", "*.jpg", "*.jpeg", "*.gltf", "*.glb" }, "Textures and models" }, true);
        if (!files || files->empty())
            return;
        std::error_code ec;
        std::filesystem::create_directories(*folder, ec);
        std::size_t imported = 0u;
        for (auto const& file : *files)
        {
            std::filesystem::path const source{ file };
            auto const target = *folder / source.filename();
            if (std::filesystem::equivalent(source, target, ec))
                continue;
            std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec)
            {
                message("Couldn't import " + source.filename().string() + ": " + ec.message());
                continue;
            }
            ++imported;
            // (a .gltf's own files (its buffers and images, by relative URI) too)
            if (source.extension() == ".gltf")
            {
                std::ifstream input{ source };
                std::string const text{ std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{} };
                std::regex const uri{ "\"uri\"\\s*:\\s*\"([^\"]+)\"" };
                for (auto i = std::sregex_iterator{ text.begin(), text.end(), uri }; i != std::sregex_iterator{}; ++i)
                {
                    auto const relative = (*i)[1].str();
                    if (relative.rfind("data:", 0u) == 0u || relative.find("://") != std::string::npos)
                        continue;
                    auto const from = source.parent_path() / relative;
                    auto const to = folder->parent_path() / "assets" / relative;
                    std::filesystem::create_directories(to.parent_path(), ec);
                    std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
                }
            }
        }
        message("Imported " + std::to_string(imported) + " file(s)");
        iProject.set_on();
        refresh();
    }

    void asset_toolbox::new_material()
    {
        if (iScene.is_on())
        {
            if (auto const editor = scene_editor::active())
                editor->new_material();
            return;
        }
        auto const folder = assets_folder();
        if (!folder)
            return;
        std::error_code ec;
        std::filesystem::create_directories(*folder, ec);
        auto path = *folder / "material.material.gltf";
        for (std::size_t n = 2u; std::filesystem::exists(path, ec); ++n)
            path = *folder / ("material " + std::to_string(n) + ".material.gltf");
        scene_graph::scene_graph_3d model;
        model.add_material(color::White, false, path.filename().string().substr(0u, path.filename().string().size() - 14u));
        try
        {
            neogfx::file::gltf::write(model, path.string());
        }
        catch (std::exception const& e)
        {
            message(std::string{ "New material: " } + e.what());
        }
        refresh();
    }

    void asset_toolbox::duplicate()
    {
        auto const asset = current();
        if (!asset)
            return;
        if (!asset->inProject)
        {
            if (auto const editor = scene_editor::active())
                editor->duplicate_asset(*asset);
            return;
        }
        std::filesystem::path const source{ asset->path };
        auto const name = source.filename().string();
        auto const suffix = asset->kind == asset_kind::Material ? std::string{ ".material.gltf" } : source.extension().string();
        auto const stem = name.substr(0u, name.size() - suffix.size());
        std::error_code ec;
        auto target = source.parent_path() / (stem + " copy" + suffix);
        for (std::size_t n = 2u; std::filesystem::exists(target, ec); ++n)
            target = source.parent_path() / (stem + " copy " + std::to_string(n) + suffix);
        std::filesystem::copy_file(source, target, ec);
        if (ec)
            message("Duplicate: " + ec.message());
        refresh();
    }

    // (a scene's asset: only if nothing uses it; a project's file: deleted on a second click)
    void asset_toolbox::remove()
    {
        auto const asset = current();
        if (!asset)
            return;
        if (!asset->inProject)
        {
            std::string why;
            if (auto const editor = scene_editor::active(); editor && !editor->delete_asset(*asset, why))
                message("Not deleted: " + why);
            return;
        }
        auto const now = std::chrono::steady_clock::now();
        if (iDeleting != asset->path || now - iDeletingAt > std::chrono::seconds{ 5 })
        {
            iDeleting = asset->path;
            iDeletingAt = now;
            message("Click Delete again to delete " + std::filesystem::path{ asset->path }.filename().string());
            return;
        }
        iDeleting.clear();
        std::error_code ec;
        std::filesystem::remove(asset->path, ec);
        message(ec ? "Delete: " + ec.message() : "Deleted " + std::filesystem::path{ asset->path }.filename().string());
        refresh();
    }

    void asset_toolbox::rename()
    {
        auto const asset = current();
        auto name = iName.text().to_std_string();
        if (!asset || name.empty())
            return;
        if (!asset->inProject)
        {
            if (auto const editor = scene_editor::active())
                editor->rename_asset(*asset, name);
            return;
        }
        std::filesystem::path const source{ asset->path };
        auto const suffix = asset->kind == asset_kind::Material ? std::string{ ".material.gltf" } : source.extension().string();
        // (the name box shows the file's name with its extension: the name given without it (once or more: any it was given twice
        // by mistake taken off too), as the file's own is put back)
        auto const lower = [](std::string aText)
        {
            std::transform(aText.begin(), aText.end(), aText.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            return aText;
        };
        while (!suffix.empty() && name.size() > suffix.size() && lower(name.substr(name.size() - suffix.size())) == lower(suffix))
            name.resize(name.size() - suffix.size());
        auto const target = source.parent_path() / (name + suffix);
        std::error_code ec;
        if (std::filesystem::exists(target, ec))
            return message("Rename: " + target.filename().string() + " already exists");
        std::filesystem::rename(source, target, ec);
        if (ec)
            message("Rename: " + ec.message());
        refresh();
    }

    void asset_toolbox::edit_mesh()
    {
        auto const asset = current();
        if (!asset || asset->kind != asset_kind::Mesh)
            return;
        if (asset->inProject)
        {
            if (OnEditModelFile)
                OnEditModelFile(asset->path);
        }
        else if (auto const editor = scene_editor::active())
            editor->edit_mesh(asset->index);
    }
}
