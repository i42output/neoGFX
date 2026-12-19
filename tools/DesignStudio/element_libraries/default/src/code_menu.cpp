// code_menu.cpp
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

#include <neogfx/neogfx.hpp>

#include <algorithm>
#include <chrono>
#include <fstream>

#include <neolib/core/service.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i_basic_services.hpp>
#include <neogfx/app/file_dialog.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
#include <neogfx/gui/widget/widget.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include "cmake_build.hpp"
#include "code_images.hpp"
#include "code_menu.hpp"

namespace neogfx::DesignStudio
{
    namespace
    {
        std::vector<std::string> const SourceFiles{ "*.c", "*.cc", "*.cpp", "*.cxx", "*.h", "*.hh", "*.hpp", "*.hxx", "*.inl", "*.ipp" };

        code_menu*& the_code_menu()
        {
            static code_menu* sInstance = nullptr;
            return sInstance;
        }

        std::filesystem::path path_of(std::string const& aText)
        {
            return std::filesystem::path{ std::u8string{ aText.begin(), aText.end() } };
        }

        std::string utf8(std::filesystem::path const& aPath)
        {
            auto const text = aPath.u8string();
            return std::string{ text.begin(), text.end() };
        }

        bool same_file(std::string const& aLhs, std::string const& aRhs)
        {
            std::error_code ec;
            return aLhs == aRhs || (std::filesystem::equivalent(path_of(aLhs), path_of(aRhs), ec) && !ec);
        }

        bool editor_open(i_element const& aElement)
        {
            return aElement.has_layout_item() && aElement.layout_item().is_widget() && aElement.layout_item().as_widget().is_root() &&
                !aElement.layout_item().as_widget().root().is_closed();
        }
    }

    code_menu::code_menu(uuid const& aGroup) :
        iNewFile{ "New Source File..."_t },
        iOpenFile{ "Open Source File..."_t },
        iAddFile{ "Add Source File..."_t },
        iDebugConfiguration{ string{ "Debug" } }, // (their names, as CMake's: not translated)
        iReleaseConfiguration{ string{ "Release" } },
        iRelWithDebInfoConfiguration{ "Release with Debug Info"_t }, // (CMake's: RelWithDebInfo)
        iBuild{ "Build"_t, code_images::build() },
        iCancelBuild{ "Cancel Build"_t, code_images::cancel_build() },
        iStartDebugging{ "Start Debugging"_t, code_images::debug() },
        iStartWithoutDebugging{ "Start Without Debugging"_t, code_images::run() },
        iBreakAll{ "Break All"_t, code_images::pause() },
        iStopDebugging{ "Stop Debugging"_t, code_images::stop() },
        iStepInto{ "Step Into"_t, code_images::step_into() },
        iStepOver{ "Step Over"_t, code_images::step_over() },
        iStepOut{ "Step Out"_t, code_images::step_out() },
        iToggleBreakpoint{ "Toggle Breakpoint"_t },
        iNewBreakpoint{ "New Breakpoint"_t },
        iDeleteAllBreakpoints{ "Delete All Breakpoints"_t },
        iDisableAllBreakpoints{ "Disable All Breakpoints"_t },
        iConfigurationMenu{ "Configuration"_t },
        iMenu{ "Code"_t }
    {
        the_code_menu() = this;
        for (auto* a : { &iSeparator, &iNewFile, &iOpenFile, &iAddFile, &iDebugConfiguration, &iReleaseConfiguration, &iRelWithDebInfoConfiguration, &iBuild, &iCancelBuild, &iStartDebugging, &iStartWithoutDebugging, &iBreakAll, &iStopDebugging,
            &iStepInto, &iStepOver, &iStepOut, &iToggleBreakpoint, &iNewBreakpoint, &iDeleteAllBreakpoints, &iDisableAllBreakpoints })
            a->set_group(aGroup);
        iConfigurationMenu.set_group(aGroup);
        iMenu.set_group(aGroup);
        iDebugConfiguration.set_checkable(true);
        iReleaseConfiguration.set_checkable(true);
        iRelWithDebInfoConfiguration.set_checkable(true);
        iConfigurationMenu.add_action(iDebugConfiguration);
        iConfigurationMenu.add_action(iReleaseConfiguration);
        iConfigurationMenu.add_action(iRelWithDebInfoConfiguration);
        // (the shortcuts are also those that the Script menu (if there is one) has: ours are set while a script's editor isn't the one last 
        // active (see update_actions))
        iShortcuts = {
            { &iStartDebugging, "F5" }, { &iStartWithoutDebugging, "Ctrl+F5" }, { &iBreakAll, "Ctrl+Alt+Break" }, { &iStopDebugging, "Shift+F5" },
            { &iStepInto, "F11" }, { &iStepOver, "F10" }, { &iStepOut, "Shift+F11" },
            { &iToggleBreakpoint, "F9" } };
        iBuild.set_shortcut("F7"); // (always: the Script menu has no Build)
        iMenu.add_action(iNewFile);
        iMenu.add_action(iOpenFile);
        iMenu.add_action(iAddFile);
        iMenu.add_action(iSeparator);
        iMenu.add_sub_menu(iConfigurationMenu);
        iMenu.add_action(iBuild);
        iMenu.add_action(iCancelBuild);
        iMenu.add_action(iSeparator);
        iMenu.add_action(iStartDebugging);
        iMenu.add_action(iStartWithoutDebugging);
        iMenu.add_action(iBreakAll);
        iMenu.add_action(iStopDebugging);
        iMenu.add_action(iSeparator);
        iMenu.add_action(iStepInto);
        iMenu.add_action(iStepOver);
        iMenu.add_action(iStepOut);
        iMenu.add_action(iSeparator);
        iMenu.add_action(iToggleBreakpoint);
        iMenu.add_action(iNewBreakpoint);
        iMenu.add_action(iDeleteAllBreakpoints);
        iMenu.add_action(iDisableAllBreakpoints);
    }

    code_menu::~code_menu()
    {
        the_code_menu() = nullptr;
        iPoller.reset();
        // (a build is ended; a program being run isn't: what it writes is no longer read)
        if (iBuilding)
            iBuilding->stop = true;
        for (auto& r : iRunning)
            r->stop = true;
        if (iBuilding)
            iBuilding->thread.join();
        for (auto& r : iRunning)
            r->thread.join();
    }

    void code_menu::ide_ready(i_ide& aIde, i_settings& aSettings)
    {
        iIde = &aIde;
        iSettings = &aSettings;
        aIde.add_sub_menu(id::MenuBar, iMenu);
        for (auto* a : { &iBuild, &iCancelBuild, &iSeparator, &iStartDebugging, &iStartWithoutDebugging, &iBreakAll, &iStopDebugging, &iSeparator, &iStepInto, &iStepOver, &iStepOut })
            aIde.add_action(id::CodeToolbar, *a);
        for (auto const& s : iShortcuts)
            service<i_app>().add_action(*s.first);
        service<i_app>().add_action(iBuild);
        iDebugger.ide_ready(aIde);
        auto const guarded = [](string const& aWhat, std::function<void()> const& aAction)
        {
            return [aWhat, aAction]()
            {
                try
                {
                    aAction();
                }
                catch (std::exception const& e)
                {
                    service<i_surface_manager>().display_error_message(aWhat, string{ e.what() });
                }
            };
        };
        iSink += iNewFile.triggered(guarded("New Source File"_t, [this]() { new_source_file(); }));
        iSink += iOpenFile.triggered(guarded("Open Source File"_t, [this]() { open_source_files(); }));
        iSink += iAddFile.triggered(guarded("Add Source File"_t, [this]() { add_source_files(); }));
        iSink += iDebugConfiguration.triggered([this]() { set_configuration(string{ "Debug" }); });
        iSink += iReleaseConfiguration.triggered([this]() { set_configuration(string{ "Release" }); });
        iSink += iRelWithDebInfoConfiguration.triggered([this]() { set_configuration(string{ "RelWithDebInfo" }); });
        iSink += iBuild.triggered(guarded("Build"_t, [this]() { build(after_build::Nothing); }));
        iSink += iCancelBuild.triggered([this]() { if (iBuilding) iBuilding->stop = true; });
        iSink += iStartDebugging.triggered(guarded("Start Debugging"_t, [this]() 
        { 
            if (iDebugger.debugging())
                iDebugger.execute(i_script_debugger::command::Continue);
            else
                build(after_build::Debug);
        }));
        iSink += iStartWithoutDebugging.triggered(guarded("Start Without Debugging"_t, [this]() { build(after_build::Run); }));
        iSink += iBreakAll.triggered([this]() { iDebugger.break_all(); });
        iSink += iStopDebugging.triggered([this]() { iDebugger.stop_debugging(); });
        iSink += iStepInto.triggered(guarded("Step Into"_t, [this]() { step(i_script_debugger::command::StepInto); }));
        iSink += iStepOver.triggered(guarded("Step Over"_t, [this]() { step(i_script_debugger::command::StepOver); }));
        iSink += iStepOut.triggered(guarded("Step Out"_t, [this]() { step(i_script_debugger::command::StepOut); }));
        iSink += iToggleBreakpoint.triggered([this]() { iDebugger.toggle_breakpoint(); });
        iSink += iNewBreakpoint.triggered([this]() { iDebugger.new_breakpoint(); });
        iSink += iDeleteAllBreakpoints.triggered([this]() { iDebugger.delete_all_breakpoints(); });
        iSink += iDisableAllBreakpoints.triggered([this]() { iDebugger.disable_all_breakpoints(); });
        // (stopped in (or the caller selected is in) a source file that isn't open: opened (one that is shows where itself))
        iSink += iDebugger.LocationChanged(guarded("Debug"_t, [this]()
        {
            neolib::string file;
            std::uint32_t line = 0u, column = 0u, endLine = 0u, endColumn = 0u;
            bool top = false;
            if (!iDebugger.location(file, line, column, endLine, endColumn, top) || !iIde->projects().project_active())
                return;
            bool shown = false;
            iIde->projects().active_project().root().visit([&](i_element& aElement)
            {
                if (aElement.group() == element_group::SourceFile && editor_open(aElement) && same_file(aElement.id().to_std_string(), file.to_std_string()))
                    shown = true;
            });
            if (!shown)
                open(file.to_std_string());
        }));
        iPoller.emplace(neolib::service<neolib::i_async_task>(), [this](neolib::callback_timer& aTimer)
        {
            poll();
            aTimer.again();
        }, std::chrono::milliseconds{ 20 });
        update_actions();
    }

    void code_menu::editor_activated(i_element& aElement)
    {
        auto* const self = the_code_menu();
        if (self == nullptr || self->iIde == nullptr)
            return;
        self->iInScript = (aElement.group() == element_group::Script);
        self->iIde->show_editor(aElement);
    }

    void code_menu::new_source_file()
    {
        auto& project = iIde->projects().active_project();
        auto folder = path_of(project.path().to_std_string()).parent_path();
        std::error_code ec;
        if (std::filesystem::is_directory(folder / "src", ec))
            folder /= "src";
        auto const chosen = save_file_dialog(iIde->workspace().root().as_widget(), file_dialog_spec{ "New Source File", utf8(folder / "new.cpp"), SourceFiles, "Source Files" });
        if (!chosen)
            return;
        auto file = path_of(*chosen);
        if (file.extension().empty())
            file += ".cpp";
        // (one that there already is is left as it is)
        if (!std::filesystem::exists(file, ec))
        {
            std::ofstream output{ file, std::ios::binary };
            if (file.extension().string().rfind(".h", 0u) == 0u)
                output << "#pragma once\n\n";
            output.close();
            if (!output)
                throw std::runtime_error{ "Unable to write file: " + utf8(file) };
        }
        add(utf8(file));
        open(utf8(file));
    }

    void code_menu::open_source_files()
    {
        if (auto const files = open_file_dialog(iIde->workspace().root().as_widget(), file_dialog_spec{ "Open Source File", {}, SourceFiles, "Source Files" }, true))
            for (auto const& file : *files)
                open(file);
    }

    void code_menu::add_source_files()
    {
        if (auto const files = open_file_dialog(iIde->workspace().root().as_widget(), file_dialog_spec{ "Add Source File", {}, SourceFiles, "Source Files" }, true))
            for (auto const& file : *files)
                add(file);
    }

    // (to the project's code, unless it is already in it; one opened beside the project is moved into it)
    void code_menu::add(std::string const& aFile)
    {
        auto& project = iIde->projects().active_project();
        i_element* code = nullptr;
        i_element* existing = nullptr;
        project.root().visit([&](i_element& aElement)
        {
            if (aElement.type().to_std_string_view() == "code")
                code = &aElement;
            else if (aElement.group() == element_group::SourceFile && same_file(aElement.id().to_std_string(), aFile))
                existing = &aElement;
        });
        if (code == nullptr)
            return;
        if (existing == nullptr)
            project.create_element(*code, "source_file"_s, string{ aFile });
        else if (!project.in_project(*existing))
        {
            project.add_to_project(*existing);
            project.move_element(*existing, *code);
        }
    }

    // (in its editor, a window nested in the workspace: its element the project's, if it has one, else one beside the project)
    void code_menu::open(std::string const& aFile)
    {
        auto& project = iIde->projects().active_project();
        i_element* existing = nullptr;
        project.root().visit([&](i_element& aElement)
        {
            if (aElement.group() == element_group::SourceFile && same_file(aElement.id().to_std_string(), aFile))
                existing = &aElement;
        });
        auto& element = existing != nullptr ? *existing : project.open_element("source_file"_s, string{ aFile });
        iIde->show_editor(element);
        if (!editor_open(element))
        {
            auto& workspace = iIde->workspace();
            auto scratch = make_ref<widget<>>(workspace.root().as_widget());
            element.create_layout_item(*scratch);
            if (!element.has_layout_item() || !element.layout_item().is_widget())
                return;
            auto window = ref_ptr<i_widget>{ element.layout_item().as_widget() };
            workspace.add(window);
            // (placed, then nested: once nested, a window that was open before is put back where it was)
            window->move(point{ 32.0_dip, 32.0_dip });
            if (window->is_root() && window->root().is_nested())
                service<i_surface_manager>().nest_for(workspace, nest_type::MDI).add(window->root().native_window());
        }
        if (element.layout_item().as_widget().is_root())
            element.layout_item().as_widget().root().surface().as_surface_window().native_window_focus_gained();
    }

    void code_menu::set_configuration(string const& aConfiguration)
    {
        iSettings->change_setting(iSettings->setting("projects.build.configuration"_s), aConfiguration);
        update_actions();
    }

    // the project (saved) built, on a thread of its own, and then its program debugged or run
    void code_menu::build(after_build aAfter)
    {
        if (iBuilding || iDebugger.debugging() || !iIde->projects().project_active())
        {
            service<i_basic_services>().system_beep();
            return;
        }
        auto& project = iIde->projects().active_project();
        // (as File|Save does: its files open in editors too)
        if (project.dirty())
            service<i_app>().action_file_save().triggered().sync_trigger();
        if (project.dirty() || !project.has_path())
            return;
        auto const setting = [this](char const* aName) { return iSettings->setting(string{ aName }).value<string>().to_std_string(); };
        auto const cmake = std::make_shared<cmake_project>(path_of(project.path().to_std_string()), path_of(setting("projects.build.folder")), 
            setting("projects.build.configuration"), setting("projects.build.cmake_options"));
        if (cmake->part_of_another() && !cmake->configured() && message_box::question(iIde->workspace().root().as_widget(), "Build"_t, 
            string{ cmake->name + " is built as part of " + utf8(cmake->source) + ", which has not been built in " + utf8(cmake->build) + " yet. "
                "Building it there builds all that it needs, which may take a long time.\n\n"
                "(To use a build folder that there already is, set it in Settings: Projects, Build.)\n\nBuild it?" }) != standard_button::Yes)
            return;
        iIde->show_output(output_tab::Build);
        iIde->clear_output(output_tab::Build);
        iBuildOutput = "------ Build: " + cmake->name + ", " + cmake->configuration + " ------\n";
        iBuildStarted = std::chrono::steady_clock::now();
        iAfterBuild = aAfter;
        iBuilding = std::make_unique<job>();
        iBuilding->thread = std::thread{ [cmake, &building = *iBuilding]()
        {
            auto const output = [&building](std::string const& aText)
            {
                std::lock_guard<std::mutex> lock{ building.mutex };
                building.output += aText;
            };
            std::filesystem::path program;
            std::string failure;
            try
            {
                program = DesignStudio::build(*cmake, output, building.stop);
            }
            catch (std::exception const& e)
            {
                failure = e.what();
            }
            if (!failure.empty())
                output(failure + "\n");
            std::lock_guard<std::mutex> lock{ building.mutex };
            building.program = program;
            building.succeeded = failure.empty();
            building.done = true;
        } };
        update_actions();
    }

    void code_menu::run(std::filesystem::path const& aProgram)
    {
        auto& running = *iRunning.emplace_back(std::make_unique<job>());
        running.thread = std::thread{ [aProgram, &running]()
        {
            auto const output = [&running](std::string const& aText)
            {
                std::lock_guard<std::mutex> lock{ running.mutex };
                running.output += aText;
            };
            auto const name = utf8(aProgram.filename());
            try
            {
                auto const result = run_program({ utf8(aProgram) }, aProgram.parent_path(), output, running.stop, false);
                output(name + " has exited with code " + std::to_string(result) + "\n");
            }
            catch (std::exception const& e)
            {
                output(std::string{ e.what() } + "\n");
            }
            std::lock_guard<std::mutex> lock{ running.mutex };
            running.done = true;
        } };
    }

    void code_menu::step(i_script_debugger::command aCommand)
    {
        // (into or over, if no program is being debugged: it is, from its entry)
        if (iDebugger.debugging())
            iDebugger.execute(aCommand);
        else if (aCommand != i_script_debugger::command::StepOut)
            build(after_build::DebugFromEntry);
    }

    // (what a job has output since: whether it is done. Of a build's, its beginning (an error's cause comes before the errors (there can be 
    // megabytes of them) that it causes) and its end)
    bool code_menu::take_output(job& aJob, std::string& aOutput, bool aIsBuild)
    {
        static constexpr std::size_t MaxBeginning = 200000u;
        static constexpr std::size_t MaxEnd = 4000u;
        std::string output;
        bool done = false;
        {
            std::lock_guard<std::mutex> lock{ aJob.mutex };
            output = std::exchange(aJob.output, {});
            done = aJob.done;
        }
        if (!aIsBuild || (!aJob.omitted && aJob.shown + output.size() <= MaxBeginning))
        {
            aOutput += output;
            aJob.shown += output.size();
            return done;
        }
        if (!aJob.omitted)
        {
            // (whole lines)
            auto const end = output.rfind('\n', MaxBeginning - aJob.shown);
            aOutput += output.substr(0u, end == std::string::npos ? 0u : end + 1u) + "[...]\n";
            output.erase(0u, end == std::string::npos ? 0u : end + 1u);
            aJob.omitted.emplace();
        }
        auto& omitted = *aJob.omitted;
        omitted += output;
        if (omitted.size() > MaxEnd)
            omitted.erase(0u, std::min(omitted.find('\n', omitted.size() - MaxEnd), omitted.size() - 1u) + 1u);
        if (done)
            aOutput += omitted;
        return done;
    }

    void code_menu::poll()
    {
        if (iBuilding && take_output(*iBuilding, iBuildOutput, true))
        {
            auto const built = std::move(iBuilding);
            built->thread.join();
            auto const seconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - iBuildStarted).count() / 100;
            iBuildOutput += std::string{ "------ Build " } + (built->succeeded ? "succeeded" : built->stop ? "cancelled" : "failed") + 
                " (" + std::to_string(seconds / 10) + "." + std::to_string(seconds % 10) + " s) ------\n";
            if (built->succeeded && iAfterBuild != after_build::Nothing)
            {
                if (built->program.empty())
                    iBuildOutput += "The project doesn't build a program to run\n";
                else
                {
                    iIde->show_output(output_tab::Program);
                    if (iRunning.empty()) // (else what they have written is kept)
                    {
                        iOutput.clear();
                        iIde->clear_output(output_tab::Program);
                    }
                    iOutput += utf8(built->program) + "\n";
                    if (iAfterBuild == after_build::Run)
                        run(built->program);
                    else
                        iDebugger.start(built->program, iAfterBuild == after_build::DebugFromEntry);
                }
            }
        }
        for (auto r = iRunning.begin(); r != iRunning.end();)
            if (take_output(**r, iOutput, false))
            {
                (**r).thread.join();
                r = iRunning.erase(r);
            }
            else
                ++r;
        iDebugger.poll(iOutput);
        // (the longer it takes to write the less often it is written: a program that writes a lot doesn't keep the IDE from being used)
        if (auto const now = std::chrono::steady_clock::now(); !(iBuildOutput.empty() && iOutput.empty()) && now >= iNextWrite)
        {
            if (!iBuildOutput.empty())
                iIde->write_output(output_tab::Build, string{ std::exchange(iBuildOutput, {}) });
            if (!iOutput.empty())
                iIde->write_output(output_tab::Program, string{ std::exchange(iOutput, {}) });
            auto const written = std::chrono::steady_clock::now();
            iNextWrite = written + 4 * (written - now);
        }
        update_actions();
    }

    void code_menu::update_actions()
    {
        bool const active = iIde->projects().project_active();
        bool const debugging = iDebugger.debugging();
        bool const stopped = iDebugger.stopped();
        bool const canStart = active && !debugging && !iBuilding;
        auto const enable = [](auto& aWhat, bool aEnable)
        {
            if (aWhat.is_enabled() != aEnable)
                aWhat.enable(aEnable);
        };
        enable(iMenu, active);
        enable(iNewFile, active);
        enable(iOpenFile, active);
        enable(iAddFile, active);
        auto const configuration = iSettings->setting("projects.build.configuration"_s).value<string>().to_std_string();
        for (auto const& c : std::initializer_list<std::pair<action*, char const*>>{ 
            { &iDebugConfiguration, "Debug" }, { &iReleaseConfiguration, "Release" }, { &iRelWithDebInfoConfiguration, "RelWithDebInfo" } })
        {
            enable(*c.first, active && !iBuilding);
            if (bool const chosen = (configuration == c.second); c.first->is_checked() != chosen)
                c.first->set_checked(chosen);
        }
        enable(iBuild, canStart);
        enable(iCancelBuild, iBuilding != nullptr);
        if (auto const text = (debugging ? "Continue"_t : "Start Debugging"_t); iStartDebugging.text() != text)
            iStartDebugging.set_text(text);
        enable(iStartDebugging, canStart || stopped);
        enable(iStartWithoutDebugging, canStart);
        enable(iBreakAll, debugging && !stopped);
        enable(iStopDebugging, debugging);
        enable(iStepInto, canStart || stopped);
        enable(iStepOver, canStart || stopped);
        enable(iStepOut, stopped);
        // (the shortcuts ours, or the Script menu's: that of what is being debugged or, if nothing is, of the editor last active)
        auto& services = neolib::services::get_service_provider();
        bool const script = !debugging && (iInScript || 
            (services.service_registered(i_script_debugger::iid()) && services.service<i_script_debugger>().debugging()));
        if (iShortcutsSet == script)
        {
            iShortcutsSet = !script;
            for (auto const& s : iShortcuts)
                if (iShortcutsSet)
                    s.first->set_shortcut(s.second);
                else
                    s.first->set_shortcut(optional_key_sequence{});
            if (services.service_registered(i_script_debugger::iid()))
                services.service<i_script_debugger>().enable_shortcuts(script);
        }
    }
}
