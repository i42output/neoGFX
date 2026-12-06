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

#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <neolib/file/json.hpp>

#include <neogfx/gfx/i_scene_graph.hpp>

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
}
