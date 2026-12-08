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

    // A "collider" component's shape, in the space of the node that places it (the collider's node or, for a node with no mesh
    // of its own, each of its descendants with one): see scene_colliders. Heights are along y.
    struct scene_collider
    {
        enum class kind
        {
            Box,        // points: its min and max
            Sphere,     // points: its centre; radius
            Capsule,    // points: its ends' centres; radius
            Cylinder,   // points: its ends' centres; radius
            Plane,      // points: a point on it (its normal y): infinite (a finite one is a thin Box); solid behind it unless
                        // doubleSided (then a wall that can't be crossed)
            Convex,     // points: the convex hull's
            Triangles   // points: three per triangle (a mesh's surface)
        };
        scene_graph::index node = scene_graph::invalid_index;
        kind type = kind::Box;
        std::vector<vec3> points;
        scalar radius = 0.0;
        bool doubleSided = false;
    };

    // the local bounds of a mesh (its primitives' POSITION accessors' min and max)
    inline std::optional<std::pair<vec3, vec3>> mesh_bounds(scene_graph::i_scene_graph const& aGraph, scene_graph::index aMesh)
    {
        if (aMesh >= aGraph.mesh_count())
            return {};
        std::optional<std::pair<vec3, vec3>> result;
        auto const& mesh = aGraph.mesh(aMesh);
        for (std::uint32_t p = 0; p < mesh.primitive_count(); ++p)
        {
            auto const& attributes = mesh.primitive(p).attributes();
            if (!attributes.has_attribute(scene_graph::vertex_attribute::POSITION))
                continue;
            auto const accessorIndex = attributes.attribute(scene_graph::vertex_attribute::POSITION);
            if (accessorIndex >= aGraph.accessor_count())
                continue;
            auto const& accessor = aGraph.accessor(accessorIndex);
            if (accessor.min().size() < 3u || accessor.max().size() < 3u)
                continue;
            vec3 const min{ accessor.min()[0], accessor.min()[1], accessor.min()[2] };
            vec3 const max{ accessor.max()[0], accessor.max()[1], accessor.max()[2] };
            if (!result)
                result.emplace(min, max);
            else
                for (std::uint32_t a = 0; a < 3; ++a)
                {
                    result->first[a] = std::min(result->first[a], min[a]);
                    result->second[a] = std::max(result->second[a], max[a]);
                }
        }
        return result;
    }

    // the triangles (three points each, in the mesh's space) of a mesh's triangle primitives
    inline std::vector<vec3> mesh_triangles(scene_graph::i_scene_graph const& aGraph, scene_graph::index aMesh)
    {
        namespace sg = scene_graph;
        std::vector<vec3> result;
        if (aMesh >= aGraph.mesh_count())
            return result;
        auto const& mesh = aGraph.mesh(aMesh);
        for (std::uint32_t p = 0; p < mesh.primitive_count(); ++p)
        {
            auto const& primitive = mesh.primitive(p);
            auto const mode = primitive.mode();
            if ((mode != sg::rendering_mode::TRIANGLES && mode != sg::rendering_mode::TRIANGLE_STRIP && mode != sg::rendering_mode::TRIANGLE_FAN) ||
                !primitive.attributes().has_attribute(sg::vertex_attribute::POSITION))
                continue;
            std::uint32_t components = 0u;
            auto const values = sg::read_accessor(aGraph, primitive.attributes().attribute(sg::vertex_attribute::POSITION), components);
            if (components < 3u)
                continue;
            std::vector<vec3> positions;
            for (std::size_t v = 0u; v + 2u < values.size(); v += components)
                positions.push_back(vec3{ values[v], values[v + 1u], values[v + 2u] });
            std::vector<std::uint32_t> indices;
            if (primitive.has_indices())
                indices = sg::read_indices(aGraph, primitive.indices());
            else
                for (std::uint32_t v = 0u; v < positions.size(); ++v)
                    indices.push_back(v);
            auto const add = [&](std::size_t aA, std::size_t aB, std::size_t aC)
            {
                if (indices[aA] < positions.size() && indices[aB] < positions.size() && indices[aC] < positions.size())
                    for (auto i : { aA, aB, aC })
                        result.push_back(positions[indices[i]]);
            };
            if (mode == sg::rendering_mode::TRIANGLES)
                for (std::size_t i = 0u; i + 2u < indices.size(); i += 3u)
                    add(i, i + 1u, i + 2u);
            else if (mode == sg::rendering_mode::TRIANGLE_STRIP)
                for (std::size_t i = 0u; i + 2u < indices.size(); ++i)
                    add(i, i + 1u, i + 2u);
            else
                for (std::size_t i = 1u; i + 1u < indices.size(); ++i)
                    add(0u, i, i + 1u);
        }
        return result;
    }

    // The shapes of a node's "collider" component (none if it has none): "shape" (default "box"), "centre" ([x, y, z], default
    // the node's origin), "extents" ([x, y, z]; a box without them bounds the node's mesh, or, for a node with no mesh, each of
    // its descendants' that aWorld places), "radius", "height", "size" ([x, z]: a finite plane), "doubleSided", "mesh" (a
    // convex hull's or triangles' mesh, default the node's). aWorld: the scene's nodes' world transformations (see
    // scene_graph::world_transformations); aWarnings: why a collider has no shape.
    inline std::vector<scene_collider> scene_colliders(scene_graph::i_scene_graph const& aGraph, scene_graph::index aNode, 
        std::vector<std::optional<mat44>> const& aWorld, std::vector<std::string>* aWarnings = nullptr)
    {
        std::vector<scene_collider> result;
        if (aNode >= aGraph.node_count())
            return result;
        auto const& node = aGraph.node(aNode);
        auto const component = find_scene_component(node, "collider");
        if (!component)
            return result;
        auto const name = node.name().has_value() ? node.name().value().to_std_string() : std::string{};
        auto const centreNumbers = component->numbers("centre");
        vec3 const centre = centreNumbers.size() == 3u ? vec3{ centreNumbers[0], centreNumbers[1], centreNumbers[2] } : vec3{};
        auto const type = component->text("shape", "box");
        auto const add = [&](scene_collider::kind aType, std::vector<vec3> aPoints, scalar aRadius = 0.0, scene_graph::index aPlacer = scene_graph::invalid_index)
        {
            result.push_back(scene_collider{ aPlacer == scene_graph::invalid_index ? aNode : aPlacer, aType, std::move(aPoints), aRadius });
        };
        auto const box = [&](vec3 const& aHalf) { add(scene_collider::kind::Box, { centre - aHalf, centre + aHalf }); };
        if (type == "sphere")
            add(scene_collider::kind::Sphere, { centre }, component->number("radius", 0.5));
        else if (type == "capsule" || type == "cylinder")
        {
            vec3 const half{ 0.0, component->number("height", type == "capsule" ? 1.0 : 2.0) / 2.0, 0.0 };
            add(type == "capsule" ? scene_collider::kind::Capsule : scene_collider::kind::Cylinder, { centre - half, centre + half }, component->number("radius", 0.5));
        }
        else if (type == "plane")
        {
            auto const size = component->numbers("size");
            if (size.size() == 2u)
                box(vec3{ size[0] / 2.0, 0.0005, size[1] / 2.0 });
            else
            {
                add(scene_collider::kind::Plane, { centre });
                result.back().doubleSided = component->boolean("doubleSided");
            }
        }
        else if (type == "convex" || type == "mesh")
        {
            auto const meshNumber = component->number("mesh", -1.0);
            auto const mesh = meshNumber >= 0.0 ? static_cast<scene_graph::index>(meshNumber) : node.has_mesh() ? node.mesh() : scene_graph::invalid_index;
            auto triangles = mesh_triangles(aGraph, mesh);
            if (triangles.empty())
            {
                if (aWarnings)
                    aWarnings->push_back("collider '" + name + "': no triangles (ignored)");
            }
            else
                add(type == "convex" ? scene_collider::kind::Convex : scene_collider::kind::Triangles, std::move(triangles));
        }
        else if (auto const extents = component->numbers("extents"); extents.size() == 3u)
            box(vec3{ extents[0] / 2.0, extents[1] / 2.0, extents[2] / 2.0 });
        else if (auto const bounds = node.has_mesh() ? mesh_bounds(aGraph, node.mesh()) : std::nullopt)
            add(scene_collider::kind::Box, { bounds->first, bounds->second });
        else
        {
            // no mesh of its own (e.g. a node referring to a model): each of its descendants' meshes, as a box (a model's own
            // colliders are separate: see model_component)
            std::vector<scene_graph::index> pending{ node.children().begin(), node.children().end() };
            bool any = false;
            while (!pending.empty())
            {
                auto const d = pending.back();
                pending.pop_back();
                if (d >= aGraph.node_count())
                    continue;
                auto const& descendant = aGraph.node(d);
                pending.insert(pending.end(), descendant.children().begin(), descendant.children().end());
                if (d < aWorld.size() && aWorld[d] && descendant.has_mesh())
                {
                    any = true;
                    if (auto const descendantBounds = mesh_bounds(aGraph, descendant.mesh()))
                        add(scene_collider::kind::Box, { descendantBounds->first, descendantBounds->second }, 0.0, d);
                }
            }
            if (!any && aWarnings)
                aWarnings->push_back("collider '" + name + "' has no mesh, no extents and no descendants with meshes (ignored)");
        }
        return result;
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
