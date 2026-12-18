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

#include <hover_racer/circuit.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>
#include <neogfx/game/scene_components.hpp>

namespace hover_racer
{
    namespace sg = ng::scene_graph;

    namespace
    {
        vec3 transform_point(ng::mat44 const& aMatrix, vec3 const& aPoint)
        {
            return vec3{
                aMatrix[0][0] * aPoint.x + aMatrix[1][0] * aPoint.y + aMatrix[2][0] * aPoint.z + aMatrix[3][0],
                aMatrix[0][1] * aPoint.x + aMatrix[1][1] * aPoint.y + aMatrix[2][1] * aPoint.z + aMatrix[3][1],
                aMatrix[0][2] * aPoint.x + aMatrix[1][2] * aPoint.y + aMatrix[2][2] * aPoint.z + aMatrix[3][2] };
        }
    }

    circuit read_circuit(std::filesystem::path const& aFile)
    {
        auto const what = [&](std::string const& aWhy) { return std::runtime_error{ aFile.string() + ": " + aWhy }; };
        std::shared_ptr<sg::scene_graph_model> model;
        try
        {
            model = ng::file::gltf{ aFile.string() }.shared_model();
        }
        catch (std::exception const& e)
        {
            throw what(e.what());
        }
        auto const& graph = *model;
        auto const scene = graph.active_scene();
        if (scene == sg::invalid_index)
            throw what("no scene");
        auto const world = sg::world_transformations(graph, scene);
        circuit result;
        bool isCircuit = false;
        std::optional<vec3> start;
        std::vector<std::pair<scalar, vec3>> controlPoints;
        for (sg::index n = 0u; n < graph.node_count() && n < world.size(); ++n)
        {
            if (!world[n])
                continue;
            auto const& w = *world[n];
            vec3 const position{ w[3][0], w[3][1], w[3][2] };
            for (auto const& component : ng::game::scene_components(graph.node(n)))
            {
                if (component.name() == "circuit")
                {
                    isCircuit = true;
                    auto const& nodeName = graph.node(n).name();
                    result.name = component.text("name", nodeName ? nodeName->to_std_string() : std::string{});
                    result.description = component.text("description");
                    result.order = component.number("order");
                }
                else if (component.name() == "control_point")
                    controlPoints.emplace_back(component.number("order"), position);
                else if (component.name() == "start_line")
                    start = position;
                else if (component.name() == "boost_pad")
                    result.boostPads.push_back(position);
                else if (component.name() == "water")
                {
                    // (from above: the box's corners' extent in x and z)
                    auto const a = transform_point(w, vec3{ -0.5, 0.0, -0.5 });
                    auto const b = transform_point(w, vec3{ 0.5, 0.0, 0.5 });
                    auto const c = transform_point(w, vec3{ -0.5, 0.0, 0.5 });
                    auto const d = transform_point(w, vec3{ 0.5, 0.0, -0.5 });
                    result.water.push_back(water_area{
                        std::min({ a.x, b.x, c.x, d.x }), std::min({ a.z, b.z, c.z, d.z }),
                        std::max({ a.x, b.x, c.x, d.x }), std::max({ a.z, b.z, c.z, d.z }) });
                }
            }
        }
        if (!isCircuit)
            throw what("not a circuit (no \"circuit\" component)");
        if (controlPoints.size() < 4u)
            throw what("fewer than four control points");
        if (!start)
            throw what("no start line");
        // (in their order; equal orders in the scene's order)
        std::stable_sort(controlPoints.begin(), controlPoints.end(), [](auto const& aLeft, auto const& aRight) { return aLeft.first < aRight.first; });
        for (auto const& [order, point] : controlPoints)
            result.controlPoints.push_back(point);
        result.start = *start;
        return result;
    }

    std::vector<circuit> read_circuits(std::filesystem::path const& aFolder)
    {
        std::vector<std::filesystem::path> files;
        std::error_code error;
        for (auto const& entry : std::filesystem::directory_iterator{ aFolder, error })
        {
            auto const extension = entry.path().extension();
            if (entry.is_regular_file() && (extension == ".gltf" || extension == ".glb"))
                files.push_back(entry.path());
        }
        // (by name, so that circuits of the same order come in a fixed order)
        std::sort(files.begin(), files.end());
        std::vector<circuit> result;
        std::string problems;
        for (auto const& file : files)
        {
            try
            {
                result.push_back(read_circuit(file));
            }
            catch (std::exception const& e)
            {
                problems += std::string{ "\n" } + e.what();
            }
        }
        if (result.empty())
            throw std::runtime_error{ "no circuits in " + aFolder.string() + problems };
        std::stable_sort(result.begin(), result.end(), [](circuit const& aLeft, circuit const& aRight) { return aLeft.order < aRight.order; });
        return result;
    }
}
