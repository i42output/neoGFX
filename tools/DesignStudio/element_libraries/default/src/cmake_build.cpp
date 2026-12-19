// cmake_build.cpp
/*
  neoGFX Design Studio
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

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>

#include "cmake_build.hpp"

namespace neogfx::DesignStudio
{
    namespace
    {
        std::string utf8(std::filesystem::path const& aPath)
        {
            auto const text = aPath.u8string();
            return std::string{ text.begin(), text.end() };
        }

        std::filesystem::path path_of(std::string const& aText)
        {
            return std::filesystem::path{ std::u8string{ aText.begin(), aText.end() } };
        }

        std::string contents(std::filesystem::path const& aFile)
        {
            std::ifstream input{ aFile, std::ios::binary };
            std::ostringstream result;
            result << input.rdbuf();
            return result.str();
        }

        // (whether a CMakeLists.txt is a top-level one: whether it has a project command)
        bool top_level(std::filesystem::path const& aFolder)
        {
            std::istringstream lines{ contents(aFolder / "CMakeLists.txt") };
            for (std::string line; std::getline(lines, line);)
            {
                auto const first = line.find_first_not_of(" \t");
                if (first == std::string::npos)
                    continue;
                std::string command = line.substr(first, 7u);
                std::transform(command.begin(), command.end(), command.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (command != "project")
                    continue;
                auto const next = line.find_first_not_of(" \t", first + 7u);
                if (next != std::string::npos && line[next] == '(')
                    return true;
            }
            return false;
        }

        std::optional<std::string> cached(std::filesystem::path const& aBuildFolder, std::string const& aName)
        {
            std::istringstream lines{ contents(aBuildFolder / "CMakeCache.txt") };
            for (std::string line; std::getline(lines, line);)
                if (line.rfind(aName + ":", 0u) == 0u)
                {
                    auto value = line.substr(line.find('=') + 1u);
                    while (!value.empty() && value.back() == '\r')
                        value.pop_back();
                    return value;
                }
            return {};
        }

        bool same_folder(std::filesystem::path const& aLhs, std::filesystem::path const& aRhs)
        {
            std::error_code ec;
            return std::filesystem::equivalent(aLhs, aRhs, ec) && !ec;
        }

        // ("-DA=1 \"-DB=x y\"" -> -DA=1, -DB=x y)
        std::vector<std::string> split(std::string const& aText)
        {
            std::vector<std::string> result;
            std::string argument;
            bool quoted = false;
            bool any = false;
            for (char ch : aText)
                if (ch == '\"')
                {
                    quoted = !quoted;
                    any = true;
                }
                else if (!quoted && std::isspace(static_cast<unsigned char>(ch)))
                {
                    if (any)
                        result.push_back(argument);
                    argument.clear();
                    any = false;
                }
                else
                {
                    argument += ch;
                    any = true;
                }
            if (any)
                result.push_back(argument);
            return result;
        }

        // cmake: the one on the PATH or (Windows) else where it, or a Visual Studio that comes with it, is installed
        std::string cmake()
        {
#ifdef _WIN32
            wchar_t found[MAX_PATH];
            if (::SearchPathW(nullptr, L"cmake.exe", nullptr, MAX_PATH, found, nullptr) != 0u)
                return "cmake";
            for (auto const variable : { L"ProgramFiles", L"ProgramW6432", L"ProgramFiles(x86)" })
            {
                wchar_t folder[MAX_PATH];
                auto const length = ::GetEnvironmentVariableW(variable, folder, MAX_PATH);
                if (length == 0u || length >= MAX_PATH)
                    continue;
                std::filesystem::path const programFiles{ folder };
                std::error_code ec;
                if (auto const candidate = programFiles / "CMake" / "bin" / "cmake.exe"; std::filesystem::is_regular_file(candidate, ec))
                    return utf8(candidate);
                // (...\Microsoft Visual Studio\<version>\<edition>: the latest version's)
                std::filesystem::path latest;
                for (auto const& version : std::filesystem::directory_iterator{ programFiles / "Microsoft Visual Studio", ec })
                    for (auto const& edition : std::filesystem::directory_iterator{ version.path(), ec })
                        if (auto const candidate = edition.path() / "Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"; 
                            std::filesystem::is_regular_file(candidate, ec) && (latest.empty() || candidate.native() > latest.native()))
                            latest = candidate;
                if (!latest.empty())
                    return utf8(latest);
            }
#endif
            return "cmake";
        }

        using json = boost::property_tree::ptree;

        json read_json(std::filesystem::path const& aFile)
        {
            std::istringstream input{ contents(aFile) };
            json result;
            boost::property_tree::read_json(input, result);
            return result;
        }

        struct program
        {
            std::string target;
            std::filesystem::path path;
        };

        // the programs that a project's folder makes, of a configured build: what CMake says of them (its file API: see build)
        std::vector<program> programs(cmake_project const& aProject)
        {
            auto const reply = aProject.build / ".cmake" / "api" / "v1" / "reply";
            std::filesystem::path index;
            for (auto const& file : std::filesystem::directory_iterator{ reply })
                if (file.path().filename().string().rfind("index-", 0u) == 0u && file.path().filename().native() > index.filename().native())
                    index = file.path();
            auto const answers = read_json(index);
            std::string modelFile;
            for (auto const& object : answers.get_child("objects"))
                if (object.second.get<std::string>("kind") == "codemodel")
                    modelFile = object.second.get<std::string>("jsonFile");
            auto const model = read_json(reply / path_of(modelFile));
            std::vector<program> result;
            auto const& configurations = model.get_child("configurations");
            json const* configuration = nullptr;
            for (auto const& c : configurations)
                if (configuration == nullptr || c.second.get<std::string>("name") == aProject.configuration)
                    configuration = &c.second;
            if (configuration == nullptr)
                return result;
            for (auto const& t : configuration->get_child("targets"))
            {
                auto const target = read_json(reply / path_of(t.second.get<std::string>("jsonFile")));
                if (target.get<std::string>("type") != "EXECUTABLE" || !same_folder(aProject.source / path_of(target.get<std::string>("paths.source")), aProject.folder))
                    continue;
                auto const artifacts = target.get_child_optional("artifacts");
                if (!artifacts)
                    continue;
                // (the program is the artifact named as the target's file is: the others are e.g. its symbols and import library)
                for (auto const& artifact : *artifacts)
                {
                    auto const path = path_of(artifact.second.get<std::string>("path"));
                    if (utf8(path.filename()) == target.get<std::string>("nameOnDisk", ""))
                    {
                        result.push_back({ target.get<std::string>("name"), (aProject.build / path).lexically_normal() });
                        break;
                    }
                }
            }
            // (first, the one named as the project is ("My Game": e.g. "my_game"), if there is one)
            auto const simplified = [](std::string const& aName)
            {
                std::string result;
                for (unsigned char ch : aName)
                    if (std::isalnum(ch) || ch >= 0x80u)
                        result += static_cast<char>(std::tolower(ch));
                return result;
            };
            std::stable_partition(result.begin(), result.end(), [&](program const& p) { return simplified(p.target) == simplified(aProject.name); });
            return result;
        }
    }

    cmake_project::cmake_project(std::filesystem::path const& aProjectFile, std::filesystem::path const& aBuildFolder, std::string const& aConfiguration, std::string const& aOptions) :
        folder{ aProjectFile.parent_path() }, name{ utf8(aProjectFile.stem()) }, source{ folder }, 
        configuration{ aConfiguration.empty() ? "Debug" : aConfiguration }, options{ split(aOptions) }
    {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(folder / "CMakeLists.txt", ec))
            throw std::runtime_error{ "The project has no CMakeLists.txt (in " + utf8(folder) + ")" };
        while (!top_level(source))
        {
            auto const parent = source.parent_path();
            if (parent.empty() || parent == source)
                throw std::runtime_error{ "Neither the project's CMakeLists.txt nor one in a folder above it has a project command" };
            source = parent;
        }
        build = source;
        build += "-build";
        if (aBuildFolder.is_absolute())
        {
            auto const home = cached(aBuildFolder, "CMAKE_HOME_DIRECTORY");
            if (home && same_folder(path_of(*home), source))
                build = aBuildFolder;
        }
        else if (!aBuildFolder.empty())
            build = (source / aBuildFolder).lexically_normal();
    }

    bool cmake_project::configured() const
    {
        std::error_code ec;
        return std::filesystem::is_regular_file(build / "CMakeCache.txt", ec);
    }

    std::filesystem::path build(cmake_project const& aProject, std::function<void(std::string const&)> const& aOutput, std::atomic<bool> const& aStop)
    {
        auto const run = [&](command_line const& aCommand, char const* aFailure)
        {
            std::string text = ">";
            for (auto const& argument : aCommand)
                text += " " + (argument.find(' ') != std::string::npos ? "\"" + argument + "\"" : argument);
            aOutput(text + "\n");
            auto const result = run_program(aCommand, aProject.source, aOutput, aStop);
            if (aStop)
                throw std::runtime_error{ "Build cancelled" };
            if (result != 0)
                throw std::runtime_error{ aFailure };
        };
        auto const program = cmake();
        // (CMake asked (by its file API) which programs there are, and where they are built)
        auto const query = aProject.build / ".cmake" / "api" / "v1" / "query" / "client-neogfx-design-studio";
        std::filesystem::create_directories(query);
        std::ofstream{ query / "codemodel-v2" };
        command_line configure{ program, "-S", utf8(aProject.source), "-B", utf8(aProject.build) };
        // (one configuration's build folder: made for ours; that of something that the project is part of is left as it was made)
        if (!aProject.configured() || (!aProject.part_of_another() && cached(aProject.build, "CMAKE_BUILD_TYPE")))
            configure.push_back("-DCMAKE_BUILD_TYPE=" + aProject.configuration);
        configure.insert(configure.end(), aProject.options.begin(), aProject.options.end());
        run(configure, "CMake failed");
        std::vector<DesignStudio::program> made;
        try
        {
            made = programs(aProject);
        }
        catch (std::exception const& e)
        {
            throw std::runtime_error{ std::string{ "Unable to find out from CMake what the project builds: " } + e.what() };
        }
        if (made.empty() && aProject.part_of_another())
            throw std::runtime_error{ "The CMake build in " + utf8(aProject.build) + " doesn't build a program in " + utf8(aProject.folder) + 
                " (it may need an option: see Settings, Projects, Build)" };
        command_line make{ program, "--build", utf8(aProject.build), "--config", aProject.configuration, 
            "--parallel", std::to_string(std::max(1u, std::thread::hardware_concurrency())) }; // (no number: make runs as many as it can, all at once)
        if (aProject.part_of_another())
        {
            make.push_back("--target");
            make.push_back(made.front().target);
        }
        run(make, "Build failed");
        return made.empty() ? std::filesystem::path{} : made.front().path;
    }
}
