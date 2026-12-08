// scene_components.hpp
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
#pragma once

#include <neogfx/neogfx.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <neolib/file/json.hpp>

#include <neogfx/gfx/i_scene_graph.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>

namespace neogfx::game
{
    // Game components on scene graph nodes, kept in a node's glTF extensions (see i_node::extensions()):
    //
    //   "extensions": { "NEOGFX_game": { "components": { "<component>": { <properties> }, ... } } }
    //
    // so that a scene, whether made in Design Studio, in Blender (as custom properties copied into the extension)
    // or in code, carries a game's spawn points, colliders, pickups and the like with it. What a component means is
    // up to the game.
    inline constexpr char const* scene_components_extension = "NEOGFX_game";

    class scene_component
    {
    public:
        using json_document = neolib::json;
        using json_value = json_document::json_value;
        using json_object = json_document::json_object;
        using json_array = json_document::json_array;
    public:
        scene_component(std::string aName, std::shared_ptr<json_document const> aDocument, json_value const& aProperties) :
            iName{ std::move(aName) }, iDocument{ std::move(aDocument) }, iProperties{ &aProperties } {}
    public:
        std::string const& name() const
        {
            return iName;
        }
        bool has(std::string_view aProperty) const
        {
            return property(aProperty) != nullptr;
        }
        double number(std::string_view aProperty, double aDefault = 0.0) const
        {
            auto const value = property(aProperty);
            return value && is_number(*value) ? value->as<double>() : aDefault;
        }
        std::string text(std::string_view aProperty, std::string const& aDefault = {}) const
        {
            auto const value = property(aProperty);
            return value && value->type() == neolib::json_type::String ? value->text().to_std_string() : aDefault;
        }
        bool boolean(std::string_view aProperty, bool aDefault = false) const
        {
            auto const value = property(aProperty);
            return value && value->type() == neolib::json_type::Bool ? value->as<bool>() : aDefault;
        }
        std::vector<double> numbers(std::string_view aProperty) const
        {
            std::vector<double> result;
            auto const value = property(aProperty);
            if (value && value->type() == neolib::json_type::Array)
                for (json_value const* element : value->as<json_array>()) // (const: as<double>() converts only when const)
                    if (is_number(*element))
                        result.push_back(element->as<double>());
            return result;
        }
        // the component's properties (an object), for anything the helpers above don't cover
        json_value const& properties() const
        {
            return *iProperties;
        }
    private:
        json_value const* property(std::string_view aProperty) const
        {
            if (iProperties->type() != neolib::json_type::Object)
                return nullptr;
            auto const& object = iProperties->as<json_object>();
            std::string const key{ aProperty };
            return object.has(key) ? &object.at(key) : nullptr;
        }
        static bool is_number(json_value const& aValue)
        {
            switch (aValue.type())
            {
            case neolib::json_type::Double:
            case neolib::json_type::Int64:
            case neolib::json_type::Uint64:
            case neolib::json_type::Int:
            case neolib::json_type::Uint:
                return true;
            default:
                return false;
            }
        }
    private:
        std::string iName;
        std::shared_ptr<json_document const> iDocument;
        json_value const* iProperties;
    };

    // a node's game components (in the order they were written)
    inline std::vector<scene_component> scene_components(scene_graph::i_node const& aNode)
    {
        std::vector<scene_component> result;
        auto const& extensions = aNode.extensions();
        if (extensions.empty())
            return result;
        auto document = std::make_shared<scene_component::json_document>();
        std::istringstream input{ extensions.to_std_string() };
        if (!document->read(input) || !document->has_root() || document->root().type() != neolib::json_type::Object)
            return result;
        auto const& root = document->root().as<scene_component::json_object>();
        if (!root.has(scene_components_extension))
            return result;
        auto const& extension = root.at(scene_components_extension);
        if (extension.type() != neolib::json_type::Object || !extension.as<scene_component::json_object>().has("components"))
            return result;
        auto const& components = extension.as<scene_component::json_object>().at("components");
        if (components.type() != neolib::json_type::Object || !components.has_children())
            return result;
        for (auto component = components.first_child(); component != nullptr; component = component->is_last_sibling() ? nullptr : component->next_sibling())
            result.emplace_back(component->name().to_std_string(), document, *component);
        return result;
    }

    inline std::optional<scene_component> find_scene_component(scene_graph::i_node const& aNode, std::string_view aComponent)
    {
        for (auto& component : scene_components(aNode))
            if (component.name() == aComponent)
                return component;
        return {};
    }

    // the nodes (of the whole graph) that have a component
    inline std::vector<scene_graph::index> nodes_with_scene_component(scene_graph::i_scene_graph const& aGraph, std::string_view aComponent)
    {
        std::vector<scene_graph::index> result;
        for (scene_graph::index n = 0u; n < aGraph.node_count(); ++n)
            if (find_scene_component(aGraph.node(n), aComponent))
                result.push_back(n);
        return result;
    }

    // a string as a JSON string (quoted and escaped)
    inline std::string to_json_string(std::string const& aText)
    {
        std::string result = "\"";
        for (auto const ch : aText)
        {
            if (ch == '"' || ch == '\\')
                result += '\\';
            result += ch;
        }
        return result + "\"";
    }

    namespace scene_components_detail
    {
        // JSON text (e.g. a node's extensions): whitespace skipped from aPos
        inline std::size_t json_skip_space(std::string const& aText, std::size_t aPos)
        {
            while (aPos < aText.size() && std::isspace(static_cast<unsigned char>(aText[aPos])))
                ++aPos;
            return aPos;
        }
        // JSON text: the end of the value at (or after whitespace from) aPos
        inline std::size_t json_value_end(std::string const& aText, std::size_t aPos)
        {
            aPos = json_skip_space(aText, aPos);
            if (aPos >= aText.size())
                return aPos;
            if (aText[aPos] == '"')
            {
                for (++aPos; aPos < aText.size() && aText[aPos] != '"'; ++aPos)
                    if (aText[aPos] == '\\')
                        ++aPos;
                return std::min<std::size_t>(aPos + 1u, aText.size());
            }
            if (aText[aPos] == '{' || aText[aPos] == '[')
            {
                int depth = 0;
                while (aPos < aText.size())
                {
                    auto const ch = aText[aPos];
                    if (ch == '"')
                    {
                        aPos = json_value_end(aText, aPos);
                        continue;
                    }
                    if (ch == '{' || ch == '[')
                        ++depth;
                    else if ((ch == '}' || ch == ']') && --depth == 0)
                        return aPos + 1u;
                    ++aPos;
                }
                return aPos;
            }
            while (aPos < aText.size() && aText[aPos] != ',' && aText[aPos] != '}' && aText[aPos] != ']')
                ++aPos;
            return aPos;
        }
        // JSON text: an object's (aObject: its '{') member: where its key starts, its value starts and its value ends
        struct json_member
        {
            std::size_t start;
            std::size_t valueStart;
            std::size_t end;
        };
        inline std::optional<json_member> find_json_member(std::string const& aText, std::size_t aObject, std::string_view aKey)
        {
            auto position = json_skip_space(aText, aObject + 1u);
            while (position < aText.size() && aText[position] == '"')
            {
                auto const keyEnd = json_value_end(aText, position);
                std::string_view const key{ aText.data() + position + 1u, keyEnd > position + 1u ? keyEnd - position - 2u : 0u };
                auto const colon = json_skip_space(aText, keyEnd);
                if (colon >= aText.size() || aText[colon] != ':')
                    return {};
                auto const valueStart = json_skip_space(aText, colon + 1u);
                auto const valueEnd = json_value_end(aText, valueStart);
                if (key == aKey)
                    return json_member{ position, valueStart, valueEnd };
                position = json_skip_space(aText, valueEnd);
                if (position >= aText.size() || aText[position] != ',')
                    break;
                position = json_skip_space(aText, position + 1u);
            }
            return {};
        }
    }

    // A node's extensions (JSON) with a game component (see scene_components) added (with aProperties (a JSON object), if 
    // it hasn't it) or removed; the rest as written.
    inline std::string with_scene_component(std::string aExtensions, std::string const& aComponent, bool aPresent, std::string const& aProperties = "{}")
    {
        std::string const extensionName = scene_components_extension;
        auto const is_object = [&](std::size_t aPosition) { return aPosition < aExtensions.size() && aExtensions[aPosition] == '{'; };
        // (a member inserted first in an object (aObject: its '{'))
        auto const insert_member = [&](std::size_t aObject, std::string const& aMember)
        {
            auto const next = scene_components_detail::json_skip_space(aExtensions, aObject + 1u);
            bool const empty = next < aExtensions.size() && aExtensions[next] == '}';
            aExtensions.insert(aObject + 1u, aMember + (empty ? "" : ","));
        };
        auto const root = scene_components_detail::json_skip_space(aExtensions, 0u);
        if (root >= aExtensions.size())
            return aPresent ? "{\"" + extensionName + "\":{\"components\":{\"" + aComponent + "\":" + aProperties + "}}}" : std::string{};
        if (!is_object(root))
            return aExtensions;
        auto const extension = scene_components_detail::find_json_member(aExtensions, root, extensionName);
        if (!extension)
        {
            if (aPresent)
                insert_member(root, "\"" + extensionName + "\":{\"components\":{\"" + aComponent + "\":" + aProperties + "}}");
            return aExtensions;
        }
        if (!is_object(extension->valueStart))
            return aExtensions;
        auto const components = scene_components_detail::find_json_member(aExtensions, extension->valueStart, "components");
        if (!components)
        {
            if (aPresent)
                insert_member(extension->valueStart, "\"components\":{\"" + aComponent + "\":" + aProperties + "}");
            return aExtensions;
        }
        if (!is_object(components->valueStart))
            return aExtensions;
        auto const member = scene_components_detail::find_json_member(aExtensions, components->valueStart, aComponent);
        if (aPresent && !member)
            insert_member(components->valueStart, "\"" + aComponent + "\":" + aProperties);
        else if (!aPresent && member)
        {
            // (with the comma after it, else the one before it)
            auto start = member->start;
            auto end = scene_components_detail::json_skip_space(aExtensions, member->end);
            if (end < aExtensions.size() && aExtensions[end] == ',')
                end = scene_components_detail::json_skip_space(aExtensions, end + 1u);
            else
            {
                end = member->end;
                auto before = start;
                while (before > components->valueStart + 1u && std::isspace(static_cast<unsigned char>(aExtensions[before - 1u])))
                    --before;
                if (before > components->valueStart + 1u && aExtensions[before - 1u] == ',')
                    start = before - 1u;
            }
            aExtensions.erase(start, end - start);
        }
        return aExtensions;
    }

    // Physics extensions' colliders (KHR_physics_rigid_bodies with KHR_implicit_shapes, and OMI_physics_body with
    // OMI_physics_shape) as "collider" components (see game_scene::level): a node with such a collider (and no "collider"
    // component) is given one with its shape: { "shape": "box", "extents": [x, y, z] }, { "shape": "sphere", "radius": r },
    // { "shape": "capsule"|"cylinder", "radius": r, "height": h } (a tapered one's larger radius), { "shape": "plane", 
    // "size": [x, z], "doubleSided": b } or, for a mesh, { "shape": "convex"|"mesh", "mesh": m }. aDocumentExtensions: the
    // glTF document's extensions, where the shapes are (see file::gltf::extensions()). Triggers and motion are not used (a
    // moving body is solid where it starts). Returns the colliders added.
    inline std::size_t apply_physics_colliders(scene_graph::scene_graph_model& aModel, std::string const& aDocumentExtensions)
    {
        using json_value = scene_component::json_value;
        using json_object = scene_component::json_object;
        using json_array = scene_component::json_array;
        auto const parse = [](std::string const& aText) -> std::shared_ptr<neolib::json>
        {
            if (aText.empty())
                return nullptr;
            auto document = std::make_shared<neolib::json>();
            std::istringstream input{ aText };
            if (!document->read(input) || !document->has_root() || document->root().type() != neolib::json_type::Object)
                return nullptr;
            return document;
        };
        auto const member = [](json_value const* aObject, std::string const& aKey) -> json_value const*
        {
            if (aObject == nullptr || aObject->type() != neolib::json_type::Object)
                return nullptr;
            auto const& object = aObject->as<json_object>();
            return object.has(aKey) ? &object.at(aKey) : nullptr;
        };
        auto const is_number = [](json_value const* aValue)
        {
            if (aValue == nullptr)
                return false;
            switch (aValue->type())
            {
            case neolib::json_type::Double:
            case neolib::json_type::Int64:
            case neolib::json_type::Uint64:
            case neolib::json_type::Int:
            case neolib::json_type::Uint:
                return true;
            default:
                return false;
            }
        };
        auto const number = [&](json_value const* aValue, double aDefault)
        {
            return is_number(aValue) ? aValue->as<double>() : aDefault;
        };
        auto const element = [](json_value const* aArray, double aIndex) -> json_value const*
        {
            if (aArray == nullptr || aArray->type() != neolib::json_type::Array || aIndex < 0.0)
                return nullptr;
            std::size_t i = 0u;
            for (json_value const* e : aArray->as<json_array>())
                if (i++ == static_cast<std::size_t>(aIndex))
                    return e;
            return nullptr;
        };
        auto const text_of = [](double aValue)
        {
            std::ostringstream text;
            text.precision(9);
            text << aValue;
            return text.str();
        };
        // a collider for a mesh (its convex hull or its triangles)
        auto const mesh_collider = [&](double aMesh, bool aConvex) -> std::optional<std::string>
        {
            if (aMesh < 0.0 || static_cast<scene_graph::index>(aMesh) >= aModel.mesh_count())
                return {};
            return std::string{ "{\"shape\":\"" } + (aConvex ? "convex" : "mesh") + "\",\"mesh\":" + text_of(aMesh) + "}";
        };
        // a collider for a shape (KHR_implicit_shapes' and OMI_physics_shape's shapes are alike: centred, heights along y; 
        // OMI's capsule's height is between its ends' centres, as KHR's is taken to be)
        auto const shape_collider = [&](json_value const* aShape) -> std::optional<std::string>
        {
            auto const typeValue = member(aShape, "type");
            if (typeValue == nullptr || typeValue->type() != neolib::json_type::String)
                return {};
            auto const type = typeValue->text().to_std_string();
            auto const properties = member(aShape, type);
            auto const radius = std::max(number(member(properties, "radiusTop"), 0.5), number(member(properties, "radiusBottom"), 0.5));
            if (type == "box")
            {
                auto const size = member(properties, "size");
                return "{\"shape\":\"box\",\"extents\":[" + text_of(number(element(size, 0.0), 1.0)) + "," + text_of(number(element(size, 1.0), 1.0)) + "," +
                    text_of(number(element(size, 2.0), 1.0)) + "]}";
            }
            if (type == "sphere")
                return "{\"shape\":\"sphere\",\"radius\":" + text_of(number(member(properties, "radius"), 0.5)) + "}";
            if (type == "capsule" || type == "cylinder")
                return "{\"shape\":\"" + type + "\",\"radius\":" + text_of(radius) + ",\"height\":" + 
                    text_of(number(member(properties, "height"), type == "capsule" ? 1.0 : 2.0)) + "}";
            if (type == "plane")
            {
                std::string result = "{\"shape\":\"plane\"";
                if (is_number(member(properties, "sizeX")) && is_number(member(properties, "sizeZ")))
                    result += ",\"size\":[" + text_of(number(member(properties, "sizeX"), 0.0)) + "," + text_of(number(member(properties, "sizeZ"), 0.0)) + "]";
                auto const doubleSided = member(properties, "doubleSided");
                if (doubleSided && doubleSided->type() == neolib::json_type::Bool && doubleSided->as<bool>())
                    result += ",\"doubleSided\":true";
                return result + "}";
            }
            if (type == "convex" || type == "trimesh")
                return mesh_collider(number(member(properties, "mesh"), -1.0), type == "convex");
            return {};
        };
        auto const document = parse(aDocumentExtensions);
        auto const documentRoot = document ? &document->root() : nullptr;
        auto const khrShapes = member(member(documentRoot, "KHR_implicit_shapes"), "shapes");
        auto const omiShapes = member(member(documentRoot, "OMI_physics_shape"), "shapes");
        std::size_t added = 0u;
        for (scene_graph::index n = 0u; n < aModel.node_count(); ++n)
        {
            auto& node = aModel.node(n);
            if (node.extensions().empty() || find_scene_component(node, "collider"))
                continue;
            auto const extensions = parse(node.extensions().to_std_string());
            if (!extensions)
                continue;
            std::optional<std::string> collider;
            if (auto const geometry = member(member(member(&extensions->root(), "KHR_physics_rigid_bodies"), "collider"), "geometry"))
            {
                if (is_number(member(geometry, "shape")))
                    collider = shape_collider(element(khrShapes, number(member(geometry, "shape"), -1.0)));
                else
                {
                    auto const convexHull = member(geometry, "convexHull");
                    collider = mesh_collider(number(member(geometry, "mesh"), -1.0), convexHull && convexHull->type() == neolib::json_type::Bool && convexHull->as<bool>());
                }
            }
            else if (auto const omiCollider = member(member(&extensions->root(), "OMI_physics_body"), "collider"))
                collider = shape_collider(element(omiShapes, number(member(omiCollider, "shape"), -1.0)));
            if (!collider)
                continue;
            node.set_extensions(neolib::string{ with_scene_component(node.extensions().to_std_string(), "collider", true, *collider) });
            ++added;
        }
        return added;
    }

    // "model": { "uri": "<a .gltf or .glb file>" }: a node that refers to a model (another glTF's scene, e.g. a building made
    // in Blender) by its file's path, relative to the scene's file (or absolute). The scene doesn't contain the model: where
    // the scene is used (a game, an editor) the model's content is added to it as the node's children (see
    // resolve_model_references), so changes to the model's file are seen wherever it is referred to. The model's own
    // colliders ("collider" components and physics extensions' colliders: see apply_physics_colliders) count unless
    // "colliders": false.
    inline constexpr char const* model_component = "model";

    // models already read (by their files' paths, with their modification times), for resolving references again
    using model_cache = std::map<std::string, std::pair<std::filesystem::file_time_type, std::shared_ptr<scene_graph::scene_graph_model const>>>;

    // Add each model referred to (see model_component) to aModel: its active scene's root nodes (and what they use: see
    // scene_graph_model::append) as the children of the node referring to it (without their colliders if "colliders": false). 
    // Paths are relative to aFolder (the scene's file's); models referring to models are resolved in turn (up to a depth). The
    // nodes added come after aModel's own (their indices from aModel's node count before); returns, for each of them in turn, 
    // the node whose reference added it. A reference that cannot be read is skipped (aWarnings, if given, says why). 
    // aWithColliders, if given, is given the referring nodes whose models have colliders of their own (whether used or not).
    inline std::vector<scene_graph::index> resolve_model_references(scene_graph::scene_graph_model& aModel, std::filesystem::path const& aFolder,
        std::vector<std::string>* aWarnings = nullptr, model_cache* aCache = nullptr, std::vector<scene_graph::index>* aWithColliders = nullptr, 
        std::uint32_t aDepth = 0u)
    {
        std::vector<scene_graph::index> owners;
        if (aDepth > 8u)
            return owners;
        for (auto const n : nodes_with_scene_component(aModel, model_component))
        {
            auto const reference = find_scene_component(aModel.node(n), model_component);
            auto const uri = reference->text("uri");
            bool const colliders = reference->boolean("colliders", true);
            if (uri.empty())
                continue;
            std::filesystem::path path{ uri };
            if (path.is_relative())
                path = aFolder / path;
            path = path.lexically_normal();
            try
            {
                std::shared_ptr<scene_graph::scene_graph_model const> model;
                std::error_code ec;
                auto const modified = std::filesystem::last_write_time(path, ec);
                if (aCache)
                    if (auto const existing = aCache->find(path.string()); existing != aCache->end() && !ec && existing->second.first == modified)
                        model = existing->second.second;
                if (!model)
                {
                    neogfx::file::gltf file{ path.string() };
                    auto resolved = std::make_shared<scene_graph::scene_graph_model>(file.model());
                    apply_physics_colliders(*resolved, file.extensions());
                    resolve_model_references(*resolved, path.parent_path(), aWarnings, aCache, nullptr, aDepth + 1u);
                    model = resolved;
                    if (aCache && !ec)
                        (*aCache)[path.string()] = std::make_pair(modified, model);
                }
                auto const before = aModel.node_count();
                auto const meshesBefore = aModel.mesh_count();
                aModel.append(*model, n);
                owners.insert(owners.end(), aModel.node_count() - before, n);
                // (its own colliders: noted; removed if not wanted; those of its meshes referring to them where they now are)
                bool hasColliders = false;
                for (auto added = before; added < aModel.node_count(); ++added)
                    if (auto const collider = find_scene_component(aModel.node(added), "collider"))
                    {
                        hasColliders = true;
                        auto extensions = aModel.node(added).extensions().to_std_string();
                        if (!colliders)
                            extensions = with_scene_component(extensions, "collider", false);
                        else if (collider->number("mesh", -1.0) >= 0.0)
                        {
                            auto const properties = "{\"shape\":" + to_json_string(collider->text("shape", "mesh")) + ",\"mesh\":" + 
                                std::to_string(static_cast<scene_graph::index>(collider->number("mesh", 0.0)) + meshesBefore) + "}";
                            extensions = with_scene_component(with_scene_component(extensions, "collider", false), "collider", true, properties);
                        }
                        else
                            continue;
                        aModel.node(added).set_extensions(neolib::string{ extensions });
                    }
                if (hasColliders && aWithColliders)
                    aWithColliders->push_back(n);
            }
            catch (std::exception const& e)
            {
                if (aWarnings)
                    aWarnings->push_back("model '" + uri + "': " + e.what());
            }
        }
        return owners;
    }
}
