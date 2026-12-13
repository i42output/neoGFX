// app.cpp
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

#include <string>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <boost/locale.hpp> 
#include <boost/algorithm/string/predicate.hpp>

#include <neolib/file/file.hpp>
#include <neolib/file/xml.hpp>
#include <neolib/core/scoped.hpp>
#include <neolib/core/string_utils.hpp>
#include <neolib/task/event.hpp>
#include <neolib/app/power.hpp>
#include <neogfx/gfx/image.hpp>
#include <neogfx/gfx/i_gradient_manager.hpp>
#include <neogfx/gfx/text/i_emoticon_translator.hpp>
#include <neogfx/app/app.hpp>
#include <neogfx/hid/surface_manager.hpp>
#include <neogfx/hid/i_window_manager.hpp>
#include <neogfx/hid/i_surface_window.hpp>
#include <neogfx/hid/i_hid_devices.hpp>
#include <neogfx/app/resource_manager.hpp>
#include <neogfx/gui/window/window.hpp>
#include <neogfx/gui/widget/i_menu.hpp>
#include <neogfx/gui/widget/i_menu_item_widget.hpp>
#include <neogfx/gui/widget/i_toolbar_button.hpp>
#include <neogfx/app/i_clipboard.hpp>
#include <neogfx/core/i_transition_animator.hpp>
#include <neogfx/gui/window/i_native_window.hpp>
#include <neogfx/gui/window/context_menu.hpp>
#include <neogfx/gui/dialog/language_dialog.hpp>

template<> neolib::i_async_task& services::start_service<neolib::i_async_task>()
{
    return neogfx::app::instance().thread();
}

template<> neogfx::i_app& services::start_service<neogfx::i_app>()
{
    return neogfx::app::instance();
}

namespace neogfx
{
    program_options::program_options(int argc, char* argv[]) :
        program_options{ argc, argv, boost::program_options::options_description{} }
    {
    }

    program_options::program_options(int argc, char* argv[], boost::program_options::options_description const& aAppOptions)
    {
        boost::program_options::options_description description{ "Allowed options" };
        description.add_options()
            ("console", "open console")
            ("fullscreen", boost::program_options::value<std::string>()->implicit_value(""s), "run full screen")
            ("dpi", boost::program_options::value<std::string>()->implicit_value(""s), "DPI override")
            ("nest", "display child windows nested within main window rather than using the main desktop")
            ("gl", "use OpenGL renderer")
            ("vk", "use Vulkan renderer (default: without this option DirectX (Windows) and then OpenGL are tried if Vulkan is unavailable)")
            ("dx", "use DirectX (Direct3D 12) renderer (default: tried, if Vulkan is unavailable, before OpenGL)")
            ("software", "use software renderer (Windows: DirectX on WARP; Linux: Vulkan on a CPU device such as lavapipe)")
            ("turbo", "use turbo mode");
        if (!aAppOptions.options().empty())
            description.add(aAppOptions);
        boost::program_options::store(boost::program_options::parse_command_line(argc, argv, description), iOptions);
        if (options().count("gl") + options().count("vk") + options().count("dx") + options().count("software") > 1)
            throw invalid_options("more than one renderer specified");
    }

    const boost::program_options::variables_map& program_options::options() const
    {
        return iOptions;
    }

    bool program_options::console() const
    {
        return options().count("console") == 1;
    }

    neogfx::renderer program_options::renderer() const
    {
        if (options().count("gl") == 1)
            return neogfx::renderer::OpenGL;
        else if (options().count("dx") == 1)
            return neogfx::renderer::DirectX;
        else if (options().count("software") == 1)
            return neogfx::renderer::Software;
        else
            return neogfx::renderer::Vulkan;
    }

    std::optional<size_u32> program_options::full_screen() const
    {
        if (options().count("fullscreen") == 1)
        {
            auto screenResolution = iOptions["fullscreen"].as<std::string>();
            if (screenResolution.empty())
                return size_u32{};
            else
            {
                neolib::vecarray<string, 2> bits;
                neolib::tokens(screenResolution, ","s, bits, 2, false, false);
                if (bits.size() == 2)
                {
                    auto result = size_u32{ boost::lexical_cast<std::uint32_t>(bits[0]), boost::lexical_cast<std::uint32_t>(bits[1]) };
                    if (result.cx != 0 && result.cx != 0)
                        return result;
                }
            }
            throw invalid_options("invalid fullscreen resolution");
        }
        return std::optional<size_u32>{};
    }

    std::optional<size_u32> program_options::dpi_override() const
    {
        if (options().count("dpi") == 1)
        {
            auto dpiOverride = iOptions["dpi"].as<std::string>();
            if (dpiOverride.empty())
                return std::optional<size_u32>{};
            else
            {
                neolib::vecarray<string, 2> bits;
                neolib::tokens(dpiOverride, ","s, bits, 2, false, false);
                if (bits.size() == 2)
                {
                    auto result = size_u32{ boost::lexical_cast<std::uint32_t>(bits[0]), boost::lexical_cast<std::uint32_t>(bits[1]) };
                    if (result.cx != 0 && result.cx != 0)
                        return result;
                }
            }
            throw invalid_options("invalid dpi override");
        }
        return std::optional<size_u32>{};
    }

    bool program_options::turbo() const
    {
        return options().count("turbo") == 1;
    }

    bool program_options::nest() const
    {
        return options().count("nest") == 1;
    }

    namespace
    {
        std::atomic<app*> sFirstInstance;
    }

    namespace
    {
        // the user's language (e.g. "en-GB" for an "en_GB.UTF-8" system locale)
        std::string system_language()
        {
            try
            {
                std::string locale = boost::locale::util::get_system_locale();
                locale = locale.substr(0, locale.find_first_of(".@"));
                std::replace(locale.begin(), locale.end(), '_', '-');
                if (locale == "C" || locale == "POSIX")
                    return {};
                return locale;
            }
            catch (...)
            {
                return {};
            }
        }
    }

    app::loader::loader(const neogfx::program_options& aProgramOptions, app& aApp) : iApp(aApp)
    {
        app* np = nullptr;
        sFirstInstance.compare_exchange_strong(np, &aApp);
        if (sFirstInstance == &aApp)
        {
#if defined(_WIN32)
            if (aProgramOptions.console())
            {
                AllocConsole();
                freopen("CONOUT$", "w", stdout);
                freopen("CONOUT$", "w", stderr); 
                std::cout.sync_with_stdio(false);
                std::cout.sync_with_stdio(true);
                std::cerr.sync_with_stdio(false);
                std::cerr.sync_with_stdio(true);
            }
#endif
            service<i_rendering_engine>().initialize();
        }
    }

    app::loader::~loader()
    {
        // (this module's layout caches emptied while the plugins whose items they may refer to are still loaded: see layout_cache_base)
        layout_cache_base::empty_all();
        iApp.plugin_manager().plugin_unloaded([&](auto& plugin) 
            { 
                iApp.iThread->cancel_io_context(plugin.module_services()); 
            });
        iApp.plugin_manager().unload_plugins();
        iApp.iThread.reset();
        teardown_service<i_animator>();
        teardown_service<i_gradient_manager>();
        teardown_service<i_rendering_engine>();
        app* tp = &iApp;
        app* np = nullptr;
        sFirstInstance.compare_exchange_strong(tp, np);
    }

    app::app(const neolib::i_application_info& aAppInfo, std::optional<neogfx::program_options> aProgramOptions)
        try :
        neolib::application<object<i_app>>{ aAppInfo },
        iThread{ std::make_unique<app_thread>("neogfx::app", true) },
        iProgramOptions{ aProgramOptions ? std::move(*aProgramOptions) : neogfx::program_options{ aAppInfo.arguments().argc(), aAppInfo.arguments().argv() } },
        iLoader{ std::make_unique<loader>(iProgramOptions, *this) },
        iName{ aAppInfo.name() },
        iQuitWhenLastWindowClosed{ true },
        iInExec{ false },
        iDefaultWindowIcon{ image{ ":/neogfx/resources/icons/neoGFX.png" } },
        iCurrentStyle{ iStyles.begin() },
        iStandardActionManager{ thread(), *this, [this](neolib::callback_timer& aTimer)
        {
            aTimer.again();
            if (service<i_clipboard>().sink_active())
            {
                auto& sink = service<i_clipboard>().active_sink();
                if (sink.can_undo())
                    actionUndo.enable();
                else
                    actionUndo.disable();
                if (sink.can_redo())
                    actionRedo.enable();
                else
                    actionRedo.disable();
                if (sink.can_cut())
                    actionCut.enable();
                else
                    actionCut.disable();
                if (sink.can_copy())
                    actionCopy.enable();
                else
                    actionCopy.disable();
                if (sink.can_paste())
                    actionPaste.enable();
                else
                    actionPaste.disable();
                if (sink.can_delete_selected())
                    actionDelete.enable();
                else
                    actionDelete.disable();
                if (sink.can_select_all())
                    actionSelectAll.enable();
                else
                    actionSelectAll.disable();
            }
            else
            {
                actionUndo.disable();
                actionRedo.disable();
                actionCut.disable();
                actionCopy.disable();
                actionPaste.disable();
                actionDelete.disable();
                actionSelectAll.disable();
            }
        }, std::chrono::milliseconds{ 100 } },
        iAppContext{ thread(), "neogfx::app::iAppContext" },
        actionFileNew{ "&New..."_t, ":/neogfx/resources/icons/new.svg" },
        actionFileOpen{ "&Open..."_t, ":/neogfx/resources/icons/open.svg" },
        actionFileClose{ "&Close"_t },
        actionFileCloseAll{ "Close All"_t },
        actionFileSave{ "&Save"_t, ":/neogfx/resources/icons/save.svg" },
        actionFileSaveAll{ "Save A&ll"_t },
        actionFileExit{ "E&xit"_t },
        actionUndo{ "Undo"_t, ":/neogfx/resources/icons/undo.svg" },
        actionRedo{ "Redo"_t, ":/neogfx/resources/icons/redo.svg" },
        actionCut{ "Cut"_t, ":/neogfx/resources/icons/cut.svg" },
        actionCopy{ "Copy"_t, ":/neogfx/resources/icons/copy.svg" },
        actionPaste{ "Paste"_t, ":/neogfx/resources/icons/paste.svg" },
        actionDelete{ "Delete"_t },
        actionSelectAll{ "Select All"_t }
    {
        base_type::pin();
        thread().pin();
            
        neolib::event_mutex().set_multi_threaded_spinlock();

        actionFileNew.set_shortcut("Ctrl+Shift+N");
        actionFileOpen.set_shortcut("Ctrl+Shift+O");
        actionFileClose.set_shortcut("Ctrl+F4");
        actionFileSave.set_shortcut("Ctrl+S");
        actionFileSaveAll.set_shortcut("Ctrl+Shift+S");
        actionFileExit.set_shortcut("Alt+F4");
        actionUndo.set_shortcut("Ctrl+Z");
        actionRedo.set_shortcut("Ctrl+Shift+Z");
        actionCut.set_shortcut("Ctrl+X");
        actionCopy.set_shortcut("Ctrl+C");
        actionPaste.set_shortcut("Ctrl+V");
        actionDelete.set_shortcut("Del");
        actionSelectAll.set_shortcut("Ctrl+A");

        service<i_basic_services>();
        service<i_context_menu>();
        service<i_hid_devices>().enumerate_devices();
        service<i_keyboard>().grab_keyboard(*this);

        if (program_options().full_screen())
            service<i_surface_manager>().display().enter_fullscreen(video_mode{ *program_options().full_screen() });

        if (program_options().turbo())
            neolib::service<neolib::i_power>().enable_turbo_mode();
        
        service<i_emoticon_translator>();

        style lightStyle("Light");
        register_style(lightStyle);
        style darkStyle("Dark");
        darkStyle.palette().set_color(color_role::Theme, color{ 0x35, 0x35, 0x35 });
        register_style(darkStyle);

        add_action(actionFileNew);
        add_action(actionFileOpen);
        add_action(actionFileClose);
        add_action(actionFileCloseAll);
        add_action(actionFileSave);
        add_action(actionFileSaveAll);
        add_action(actionFileExit);
        add_action(actionUndo);
        add_action(actionRedo);
        add_action(actionCut);
        add_action(actionCopy);
        add_action(actionPaste);
        add_action(actionDelete);
        add_action(actionSelectAll);

        actionFileExit.triggered([this]() { quit(0); });
        actionUndo.triggered([this]() { service<i_clipboard>().active_sink().undo(service<i_clipboard>()); });
        actionRedo.triggered([this]() { service<i_clipboard>().active_sink().redo(service<i_clipboard>()); });
        actionCut.triggered([this]() { service<i_clipboard>().cut(); });
        actionCopy.triggered([this]() { service<i_clipboard>().copy(); });
        actionPaste.triggered([this]() { service<i_clipboard>().paste(); });
        actionDelete.triggered([this]() { service<i_clipboard>().delete_selected(); });
        actionSelectAll.triggered([this]() { service<i_clipboard>().select_all(); });
    
        load_translations();
        if (auto const savedLanguage = saved_language())
            set_language(*savedLanguage);
        else
            set_language(system_language());

        plugin_manager().plugin_load_failure([](i_string const& reason)
        {
            service<i_basic_services>().display_error_dialog("Plugin Load Failure"_t, reason);
        });
        // (a plugin's embedded translations: its resources are merged into ours by its entry point)
        plugin_manager().plugin_loaded([this](neolib::i_plugin&)
        {
            load_embedded_translations();
        });
    }
    catch (std::exception& e)
    {
        service<debug::logger>() << neolib::logger::severity::Debug << "neogfx::app::app: terminating with exception: " << e.what() << std::endl;
        // (not translatable strings: the app, which translates them, no longer exists here)
        service<i_basic_services>().display_error_dialog(aAppInfo.name().empty() ? string{ "Abnormal Program Termination" } : string{ "Abnormal Program Termination - " } + aAppInfo.name(), string{ "main: terminating with exception: " } + e.what());
        throw;
    }
    catch (...)
    {
        service<debug::logger>() << neolib::logger::severity::Debug << "neogfx::app::app: terminating with unknown exception" << std::endl;
        service<i_basic_services>().display_error_dialog(aAppInfo.name().empty() ? string{ "Abnormal Program Termination" } : string{ "Abnormal Program Termination - " } + aAppInfo.name(), string{ "main: terminating with unknown exception" });
        throw;
    }

    app::~app()
    {
        service<i_keyboard>().ungrab_keyboard(*this);
        service<i_resource_manager>().clean();
    }

    app& app::instance()
    {
        app* instance = sFirstInstance.load();
        if (instance == nullptr)
            throw no_instance();
        return *instance;
    }

    app_thread& app::thread() const noexcept
    {
        return *iThread;
    }

    const i_program_options& app::program_options() const noexcept
    {
        return iProgramOptions;
    }

    i_string const& app::name() const noexcept
    {
        return iName;
    }

    void app::set_name(i_string const& aName)
    {
        iName = aName;
        NameChanged();
    }
    
    int app::exec(bool aQuitWhenLastWindowClosed)
    {
        neolib::scoped_flag sf{ iInExec };
        try
        {
            service<i_surface_manager>().layout_surfaces();
            service<i_surface_manager>().invalidate_surfaces();
            // the language of the user interface: chosen once (if the app has translations: neoGFX's own are not reason enough to ask) and saved (see save_language)
            if (!saved_language() && iAppTranslations && !languages().empty())
            {
                neolib::scoped_flag sfQuit{ iQuitWhenLastWindowClosed, false };
                // (owned by the main window (if there is one yet) which is activated again when the dialog is dismissed)
                i_window* const mainWindow = find_main_window();
                std::optional<language_dialog> dialog;
                if (mainWindow != nullptr)
                    dialog.emplace(*mainWindow);
                else
                    dialog.emplace();
                if (dialog->exec() == dialog_result::Accepted)
                    save_language();
                dialog.reset();
                if (mainWindow != nullptr)
                    mainWindow->activate();
            }
            iQuitWhenLastWindowClosed = aQuitWhenLastWindowClosed;
            ExecutionStarted();
            while (iQuitResultCode == std::nullopt)
            {
                if (!process_events(iAppContext))
                {
                    if (neolib::service<neolib::i_power>().turbo_mode_active())
                        neolib::this_thread::relax();
                    else
                        neolib::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
                }
            }
            return *iQuitResultCode;
        }
        catch (std::exception& e)
        {
            thread().halt();
            service<debug::logger>() << neolib::logger::severity::Debug << "neogfx::app::exec: terminating with exception: " << e.what() << std::endl;
            service<i_surface_manager>().display_error_message(iName.empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + iName, "neogfx::app::exec: terminating with exception: "_t + e.what());
            std::exit(EXIT_FAILURE);
        }
        catch (...)
        {
            thread().halt();
            service<debug::logger>() << neolib::logger::severity::Debug << "neogfx::app::exec: terminating with unknown exception" << std::endl;
            service<i_surface_manager>().display_error_message(iName.empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + iName, "neogfx::app::exec: terminating with unknown exception"_t);
            std::exit(EXIT_FAILURE);
        }
    }

    bool app::in_exec() const
    {
        return iInExec;
    }

    void app::quit(int aResultCode)
    {
        if (iQuitResultCode == std::nullopt)
        {
            iQuitResultCode = aResultCode;
            QuitRequested.trigger(aResultCode);
        }
    }

    void app::cancel_quit()
    {
        iQuitResultCode = std::nullopt;
    }

    dimension app::x2_dpi_scale_factor() const
    {
        return neogfx::x2_dpi_scale_factor(service<i_surface_manager>().display().metrics().ppi());
    }

    dimension app::xn_dpi_scale_factor() const
    {
        return neogfx::xn_dpi_scale_factor(service<i_surface_manager>().display().metrics().ppi());
    }

    const i_texture& app::default_window_icon() const
    {
        return iDefaultWindowIcon;
    }

    void app::set_default_window_icon(const i_texture& aIcon)
    {
        iDefaultWindowIcon = aIcon;
    }

    void app::set_default_window_icon(const i_image& aIcon)
    {
        iDefaultWindowIcon = aIcon;
    }

    const i_style& app::current_style() const
    {
        if (iCurrentStyle == iStyles.end())
            throw style_not_found();
        return iCurrentStyle->second;;
    }

    i_style& app::current_style()
    {
        if (iCurrentStyle == iStyles.end())
            throw style_not_found();
        return iCurrentStyle->second;
    }

    i_style& app::change_style(i_string const& aStyleName)
    {
        style_list::iterator existingStyle = iStyles.find(aStyleName);
        if (existingStyle == iStyles.end())
            throw style_not_found();
        if (iCurrentStyle != existingStyle)
        {
            iCurrentStyle = existingStyle;
            CurrentStyleChanged(style_aspect::Style);
            service<i_surface_manager>().layout_surfaces();
            service<i_surface_manager>().invalidate_surfaces();
        }
        return iCurrentStyle->second;
    }

    i_style& app::register_style(const i_style& aStyle)
    {
        if (iStyles.find(aStyle.name()) != iStyles.end())
            throw style_exists();
        style_list::iterator newStyle = iStyles.insert(std::make_pair(aStyle.name(), style(aStyle.name(), aStyle))).first;
        if (iCurrentStyle == iStyles.end())
        {
            iCurrentStyle = newStyle;
            service<i_surface_manager>().invalidate_surfaces();
        }
        return newStyle->second;
    }

    i_string const& app::language() const
    {
        std::scoped_lock lock{ iTranslationMutex };
        return iLanguage;
    }

    void app::set_language(i_string const& aLanguage)
    {
        {
            std::scoped_lock lock{ iTranslationMutex };
            if (iLanguage == aLanguage)
                return;
            iLanguage = aLanguage;
            update_current_translations();
        }
        notify_language_changed();
    }

    void app::save_language()
    {
        auto const file = language_file();
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream output{ file, std::ios::out | std::ios::binary | std::ios::trunc };
        output << language().to_std_string();
    }

    neolib::vector<string> const& app::languages() const
    {
        return iLanguages;
    }

    void app::clear_translations()
    {
        {
            std::scoped_lock lock{ iTranslationMutex };
            iTranslations.clear();
            iLanguages.clear();
            iAppTranslations = false;
            update_current_translations();
        }
        if (!language().empty())
            notify_language_changed();
    }

    void app::load_translations()
    {
        // .xneol files beside the program and those embedded in it (resources)
        for (auto const& file : std::filesystem::directory_iterator{ std::filesystem::path{ neolib::program_directory() } })
            if (file.path().extension() == ".xneol")
                load_translations(file.path());
        load_embedded_translations();
    }

    // .xneol resources not yet loaded (e.g. a plugin's, once merged into ours)
    void app::load_embedded_translations()
    {
        std::vector<std::string> embedded;
        for (auto const& resource : service<i_resource_manager>().resources())
            if (resource.first().to_std_string_view().ends_with(".xneol") && iEmbeddedTranslations.insert(string{ resource.first() }).second)
                embedded.push_back(resource.first().to_std_string());
        for (auto const& uri : embedded)
        {
            // (neoGFX's own translations are ":/neogfx/resources/neogfx.<language>.xneol": see resources.nrc)
            if (!uri.starts_with(":/neogfx/resources/"))
                iAppTranslations = true;
            auto const resource = service<i_resource_manager>().load_resource(uri);
            std::istringstream input{ std::string{ static_cast<char const*>(resource->data()), resource->size() } };
            string fileLanguage;
            translation_list translations;
            read_translation_file(input, fileLanguage, translations);
            add_translations(fileLanguage, translations);
        }
    }

    void app::load_translations(i_string const& aTranslationFile)
    {
        auto const path = aTranslationFile.to_std_string();
        load_translations(std::filesystem::path{ std::u8string{ path.begin(), path.end() } });
    }

    void app::load_translations(std::filesystem::path const& aTranslationFile)
    {
        iAppTranslations = true;
        string fileLanguage;
        translation_list translations;
        read_translation_file(aTranslationFile, fileLanguage, translations);
        add_translations(fileLanguage, translations);
    }

    void app::add_translations(string const& aLanguage, translation_list const& aTranslations)
    {
        if (aLanguage.empty())
            return; // (not a translation file)
        {
            std::scoped_lock lock{ iTranslationMutex };
            auto& table = iTranslations[aLanguage];
            for (auto const& translation : aTranslations)
            {
                // (an empty target is a string not yet translated: it doesn't replace a translation of it (e.g. another file's))
                auto& target = table[std::make_pair(translation.source, translation.context)][plurality_range(translation.plurality)];
                if (!translation.target.empty() || target.empty())
                    target = translation.target;
            }
            iLanguages.clear();
            for (auto const& languageTranslations : iTranslations)
                iLanguages.push_back(languageTranslations.first);
            update_current_translations();
        }
        if (!language().empty())
            notify_language_changed();
    }

    i_string const& app::translate(i_string const& aTranslatableString, i_string const& aContext, std::int64_t aPlurality) const
    {
        std::scoped_lock lock{ iTranslationMutex };
        if (iCurrentTranslations == nullptr)
            return aTranslatableString;
        auto existing = iCurrentTranslations->find(std::make_pair(string{ aTranslatableString }, string{ aContext }));
        if (existing == iCurrentTranslations->end() && !aContext.empty())
            existing = iCurrentTranslations->find(std::make_pair(string{ aTranslatableString }, string{}));
        if (existing == iCurrentTranslations->end() || existing->second.empty())
            return aTranslatableString;
        // the target of the narrowest plurality range that includes aPlurality
        string const* result = nullptr;
        std::uint64_t resultWidth = 0u;
        for (auto const& target : existing->second)
            if (aPlurality >= target.first.first && aPlurality <= target.first.second)
            {
                auto const width = static_cast<std::uint64_t>(target.first.second) - static_cast<std::uint64_t>(target.first.first);
                if (result == nullptr || width < resultWidth)
                {
                    result = &target.second;
                    resultWidth = width;
                }
            }
        if (result == nullptr)
            result = &existing->second.begin()->second;
        if (result->empty())
            return aTranslatableString; // (not yet translated)
        return *result;
    }

    void app::register_translatable(i_string const& aTranslatable, i_string const& aTranslatableString, i_string const& aContext, std::int64_t aPlurality)
    {
        std::scoped_lock lock{ iTranslatablesMutex };
        iTranslatables[&aTranslatable] = std::make_tuple(string{ aTranslatableString }, string{ aContext }, aPlurality);
    }

    void app::unregister_translatable(i_string const& aTranslatable)
    {
        std::scoped_lock lock{ iTranslatablesMutex };
        iTranslatables.erase(&aTranslatable);
    }

    bool app::is_translatable(i_string const& aText, i_string& aTranslatableString, i_string& aContext, std::int64_t& aPlurality) const
    {
        {
            std::scoped_lock lock{ iTranslatablesMutex };
            auto existing = iTranslatables.find(&aText);
            if (existing == iTranslatables.end())
                return false;
            aTranslatableString = std::get<0>(existing->second);
            aContext = std::get<1>(existing->second);
            aPlurality = std::get<2>(existing->second);
        }
        // (not if it has been changed since it was translated)
        return aText == translate(aTranslatableString, aContext, aPlurality);
    }

    void app::update_current_translations()
    {
        iCurrentTranslations = nullptr;
        std::string const language = iLanguage.to_std_string();
        if (language.empty())
            return;
        // the language's translations or, failing that, its primary language's (e.g. "de" for "de-AT")
        std::string const primaryLanguage = language.substr(0, language.find('-'));
        for (auto const& candidate : { language, primaryLanguage })
            for (auto const& languageTranslations : iTranslations)
                if (boost::iequals(languageTranslations.first.to_std_string(), candidate))
                {
                    iCurrentTranslations = &languageTranslations.second;
                    return;
                }
    }

    // the language saved (see save_language): a file in the app's settings folder
    std::filesystem::path app::language_file() const
    {
        auto const settingsFolder = info().settings_folder().to_std_string();
        return std::filesystem::path{ std::u8string{ settingsFolder.begin(), settingsFolder.end() } } / "language";
    }

    std::optional<string> app::saved_language() const
    {
        std::error_code ec;
        auto const file = language_file();
        if (!std::filesystem::exists(file, ec))
            return {};
        std::ifstream input{ file, std::ios::in | std::ios::binary };
        std::string language;
        std::getline(input, language);
        language.erase(std::min(language.find_last_not_of(" \t\r") + 1u, language.size()));
        return string{ language };
    }

    void app::notify_language_changed()
    {
        LanguageChanged();
        service<i_surface_manager>().layout_surfaces();
        service<i_surface_manager>().invalidate_surfaces();
    }

    i_action& app::action_file_new()
    {
        return actionFileNew;
    }

    i_action& app::action_file_open()
    {
        return actionFileOpen;
    }

    i_action& app::action_file_close()
    {
        return actionFileClose;
    }

    i_action& app::action_file_close_all()
    {
        return actionFileCloseAll;
    }

    i_action& app::action_file_save()
    {
        return actionFileSave;
    }

    i_action& app::action_file_save_all()
    {
        return actionFileSaveAll;
    }

    i_action& app::action_file_exit()
    {
        return actionFileExit;
    }

    i_action& app::action_undo()
    {
        return actionUndo;
    }

    i_action& app::action_redo()
    {
        return actionRedo;
    }

    i_action& app::action_cut()
    {
        return actionCut;
    }

    i_action& app::action_copy()
    {
        return actionCopy;
    }

    i_action& app::action_paste()
    {
        return actionPaste;
    }

    i_action& app::action_delete()
    {
        return actionDelete;
    }

    i_action& app::action_select_all()
    {
        return actionSelectAll;
    }

    i_action& app::add_action(i_action& aAction)
    {
        auto& a = iActions.emplace(aAction.text(), ref_ptr<i_action>{ref_ptr<i_action>{}, &aAction});
        return *a.second();
    }

    i_action& app::add_action(i_ref_ptr<i_action> const& aAction)
    {
        auto& a = iActions.emplace(aAction->text(), aAction);
        return *a.second();
    }

    i_action& app::add_action(i_string const& aText)
    {
        auto newAction = make_ref<action>(aText);
        newAction->set_text(aText); // (aText itself: a translatable string's translation is kept up to date)
        auto& a = iActions.emplace(aText, newAction);
        return *a.second();
    }

    i_action& app::add_action(i_string const& aText, i_string const& aImageUri, dimension aDpiScaleFactor, texture_sampling aSampling)
    {
        auto newAction = make_ref<action>(aText, aImageUri, aDpiScaleFactor, aSampling);
        newAction->set_text(aText); // (aText itself: a translatable string's translation is kept up to date)
        auto& a = iActions.emplace(aText, newAction);
        return *a.second();
    }

    i_action& app::add_action(i_string const& aText, const i_texture& aImage)
    {
        auto newAction = make_ref<action>(aText, aImage);
        newAction->set_text(aText); // (aText itself: a translatable string's translation is kept up to date)
        auto& a = iActions.emplace(aText, newAction);
        return *a.second();
    }

    i_action& app::add_action(i_string const& aText, const i_image& aImage)
    {
        auto newAction = make_ref<action>(aText, aImage);
        newAction->set_text(aText); // (aText itself: a translatable string's translation is kept up to date)
        auto& a = iActions.emplace(aText, newAction);
        return *a.second();
    }

    void app::remove_action(i_action& aAction)
    {
        for (auto i = iActions.begin(); i != iActions.end(); ++i)
            if (&*i->second() == &aAction)
            {
                iActions.erase(i);
                break;
            }
    }

    i_action& app::find_action(i_string const& aText)
    {
        auto a = iActions.find(aText);
        if (a == iActions.end())
            throw action_not_found();
        return *a->second();
    }

    void app::add_mnemonic(i_mnemonic& aMnemonic)
    {
        // (once: e.g. a menu item adds its mnemonic whenever its text changes and removes it once, when it is destroyed)
        if (std::find(iMnemonics.begin(), iMnemonics.end(), &aMnemonic) == iMnemonics.end())
            iMnemonics.push_back(&aMnemonic);
    }

    void app::remove_mnemonic(i_mnemonic& aMnemonic)
    {
        auto n = std::find(iMnemonics.begin(), iMnemonics.end(), &aMnemonic);
        if (n != iMnemonics.end())
            iMnemonics.erase(n);
    }

    i_menu& app::add_standard_menu(i_menu& aParentMenu, standard_menu aStandardMenu)
    {
        switch (aStandardMenu)
        {
        case standard_menu::File:
            {
                auto& fileMenu = aParentMenu.add_sub_menu("&File"_t);
                fileMenu.add_action(action_file_new());
                fileMenu.add_action(action_file_open());
                fileMenu.add_separator();
                fileMenu.add_action(action_file_close());
                fileMenu.add_separator();
                fileMenu.add_action(action_file_save());
                fileMenu.add_separator();
                fileMenu.add_action(action_file_exit());
                return fileMenu;
            }
        case standard_menu::Edit:
            {
                auto& editMenu = aParentMenu.add_sub_menu("&Edit"_t);
                editMenu.add_action(action_undo());
                editMenu.add_action(action_redo());
                editMenu.add_separator();
                editMenu.add_action(action_cut());
                editMenu.add_action(action_copy());
                editMenu.add_action(action_paste());
                editMenu.add_action(action_delete());
                editMenu.add_separator();
                editMenu.add_action(action_select_all());
                return editMenu;
            }
        default:
            throw unknown_standard_menu();
        }
    }

    class help : public i_help
    {
    public:
        define_declared_event(HelpActivated, help_activated, const i_help_source&)
        define_declared_event(HelpDeactivated, help_deactivated, const i_help_source&)
    public:
        bool help_active() const override
        {
            return !iActiveSources.empty();
        }
        bool help_active(const i_help_source& aHelpSource) const override
        {
            auto existing = std::find(iActiveSources.rbegin(), iActiveSources.rend(), &aHelpSource);
            return existing != iActiveSources.rend();
        }
        const i_help_source& active_help() const override
        {
            if (help_active())
                return *iActiveSources.back();
            throw help_not_active();
        }
    public:
        void activate(const i_help_source& aHelpSource) override
        {
            iActiveSources.push_back(&aHelpSource);
            HelpActivated(aHelpSource);
        }
        void deactivate(const i_help_source& aHelpSource) override
        {
            auto existing = std::find(iActiveSources.rbegin(), iActiveSources.rend(), &aHelpSource);
            if (existing == iActiveSources.rend())
                    throw invalid_help_source();
            iActiveSources.erase(existing.base() - 1);
            HelpDeactivated(aHelpSource);
        }
    private:
        std::vector<const i_help_source*> iActiveSources;
    };

    i_help& app::help() const
    {
        if (iHelp == nullptr)
            iHelp = std::make_unique<neogfx::help>();
        return *iHelp;
    }

    bool app::process_events()
    {
        neogfx::event_processing_context epc{ thread() };
        return process_events(epc);
    }

    bool app::process_events(i_event_processing_context&)
    {
        bool didSome = false;
        try
        {
            if (!thread().in()) // not app thread
                return didSome;
            
            if (service<i_rendering_engine>().creating_window() || service<i_surface_manager>().initialising_surface())
                return didSome;

            bool hadStrongSurfaces = service<i_surface_manager>().any_strong_surfaces();

            didSome = (thread().do_work(neolib::yield_type::NoYield) || didSome);

            didSome = (do_process_events() || didSome);

            bool lastWindowClosed = hadStrongSurfaces && !service<i_surface_manager>().any_strong_surfaces();
            if (!in_exec() && lastWindowClosed)
                throw main_window_closed_prematurely();
            if (lastWindowClosed && iQuitWhenLastWindowClosed)
                quit(0);

            service<i_rendering_engine>().render_now();
        }
        catch (std::exception& e)
        {
            if (!thread().halted())
            {
                thread().halt();
                service<debug::logger>() << neolib::logger::severity::Debug << "neogfx::app::process_events: terminating with exception: " << e.what() << std::endl;
                service<i_surface_manager>().display_error_message(iName.empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + iName, "neogfx::app::process_events: terminating with exception: "_t + e.what());
                std::exit(EXIT_FAILURE);
            }
        }
        catch (...)
        {
            if (!thread().halted())
            {
                thread().halt();
                service<debug::logger>() << neolib::logger::severity::Debug << "neogfx::app::process_events: terminating with unknown exception" << std::endl;
                service<i_surface_manager>().display_error_message(iName.empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + iName, "neogfx::app::process_events: terminating with unknown exception"_t);
                std::exit(EXIT_FAILURE);
            }
        }
        return didSome;
    }

    i_event_processing_context& app::event_processing_context()
    {
        return iAppContext;
    }

    bool app::discover(const uuid& aId, void*& aObject)
    {
        aObject = nullptr;
        if (aId == i_async_task::iid())
            aObject = &static_cast<i_async_task&>(thread());
        if (aObject)
            return true;
        return base_type::discover(aId, aObject);
    }

    bool app::do_process_events()
    {
        bool lastWindowClosed = false;
        bool didSome = service<i_surface_manager>().process_events(lastWindowClosed);
        return didSome;
    }

    namespace
    {
        struct action_presence
        {
            bool presented = false;
            bool enabled = false;
        };

        void find_action_presence(i_menu_item const& aItem, i_action const& aAction, bool aPresenterEnabled, action_presence& aResult)
        {
            if (aItem.type() == menu_item_type::SubMenu)
            {
                auto const& subMenu = aItem.sub_menu();
                for (i_menu::item_index i = 0; i < subMenu.count(); ++i)
                    find_action_presence(subMenu.item_at(i), aAction, aPresenterEnabled, aResult);
            }
            else if (&aItem.action() == &aAction)
            {
                aResult.presented = true;
                aResult.enabled = aResult.enabled || aPresenterEnabled;
            }
        }

        void find_action_presence(i_widget const& aWidget, i_action const& aAction, action_presence& aResult)
        {
            auto const type = aWidget.object_type() & object_type::MASK_RESERVED_SPECIFIC;
            if (type == object_type::MenuItem || type == object_type::ToolbarButton)
            {
                bool const presenterEnabled = aWidget.effectively_enabled() && (!aWidget.has_root() || aWidget.root().window_enabled());
                if (type == object_type::MenuItem)
                    find_action_presence(static_cast<i_menu_item_widget const&>(aWidget).menu_item(), aAction, presenterEnabled, aResult);
                else if (&static_cast<i_toolbar_button const&>(aWidget).action() == &aAction)
                {
                    aResult.presented = true;
                    aResult.enabled = aResult.enabled || presenterEnabled;
                }
            }
            for (auto const& child : aWidget.children())
                find_action_presence(*child, aAction, aResult);
        }

        // an action presented only in disabled windows (e.g. the owner of an active modal dialog) must not respond to its shortcut
        bool action_shortcut_blocked(i_action const& aAction)
        {
            action_presence result;
            auto const& wm = service<i_window_manager>();
            for (std::size_t w = 0; w < wm.window_count() && !result.enabled; ++w)
                find_action_presence(wm.window(w).as_widget(), aAction, result);
            return result.presented && !result.enabled;
        }
    }

    bool app::key_pressed(scan_code_e aScanCode, key_code_e aKeyCode, key_modifier aKeyModifier)
    {
        if (aScanCode == ScanCode_LALT)
            for (auto& m : iMnemonics)
                m->mnemonic_widget().update();
        if (aScanCode == ScanCode_TAB && iKeySequence.empty() &&
            (aKeyModifier & key_modifier::CTRL) != key_modifier::None && (aKeyModifier & key_modifier::ALT) == key_modifier::None)
        {
            // Ctrl+Tab / Ctrl+Shift+Tab: when a nested window is active cycle activation between the windows of its nest; this 
            // takes precedence over action shortcuts which only see the key if there is no other nested window to activate
            auto& wm = service<i_window_manager>();
            if (wm.window_activated() && wm.active_window().has_native_window() && wm.active_window().native_window().is_nested())
            {
                auto& activeNativeWindow = wm.active_window().native_window();
                auto& windowNest = service<i_surface_manager>().find_nest(activeNativeWindow);
                auto const count = windowNest.nested_window_count();
                std::size_t current = 0;
                while (current < count && &windowNest.nested_window(current) != &activeNativeWindow)
                    ++current;
                if (current < count)
                {
                    bool const forward = (aKeyModifier & key_modifier::SHIFT) == key_modifier::None;
                    for (std::size_t step = 1; step < count; ++step)
                    {
                        auto& candidate = windowNest.nested_window((forward ? current + step : current + count - step) % count);
                        if (candidate.visible() && candidate.enabled() &&
                            (candidate.surface_window().style() & window_style::NoActivate) != window_style::NoActivate)
                        {
                            candidate.surface_window().native_window_focus_gained();
                            return true;
                        }
                    }
                }
            }
        }
        bool partialMatches = false;
        iKeySequence.push_back(std::make_pair(aKeyCode, aKeyModifier));
        for (auto& a : iActions)
            if (a.second()->is_enabled() && a.second()->shortcut() != std::nullopt)
            {
                auto matchResult = a.second()->shortcut()->matches(iKeySequence.begin(), iKeySequence.end());
                if (matchResult == key_sequence::match::Full)
                {
                    // the standard edit actions act on the focused widget so are exempt
                    bool const standardEditAction = &*a.second() == &actionUndo || &*a.second() == &actionRedo || &*a.second() == &actionCut ||
                        &*a.second() == &actionCopy || &*a.second() == &actionPaste || &*a.second() == &actionDelete || &*a.second() == &actionSelectAll;
                    if (!standardEditAction && action_shortcut_blocked(*a.second()))
                        continue;
                    iKeySequence.clear();
                    a.second()->triggered()();
                    if (a.second()->is_checkable())
                        a.second()->toggle();
                    return true;
                }
                else if (matchResult == key_sequence::match::Partial)
                    partialMatches = true;
            }
        if (!partialMatches)
            iKeySequence.clear();
        return false;
    }

    bool app::key_released(scan_code_e aScanCode, key_code_e, key_modifier)
    {
        if (aScanCode == ScanCode_LALT)
            for (auto& m : iMnemonics)
                m->mnemonic_widget().update();
        return false;
    }

    namespace
    {
        struct mnemonic_sorter
        {
            bool operator()(i_mnemonic* lhs, i_mnemonic* rhs) const
            {
                if (!lhs->mnemonic_widget().has_surface() && !rhs->mnemonic_widget().has_surface())
                    return lhs < rhs;
                else if (lhs->mnemonic_widget().has_surface() && !rhs->mnemonic_widget().has_surface())
                    return true;
                else if (!lhs->mnemonic_widget().has_surface() && rhs->mnemonic_widget().has_surface())
                    return false;
                else if (lhs->mnemonic_widget().same_surface(rhs->mnemonic_widget()))
                    return lhs < rhs;
                else if (lhs->mnemonic_widget().surface().is_owner_of(rhs->mnemonic_widget().surface()))
                    return false;
                else if (rhs->mnemonic_widget().surface().is_owner_of(lhs->mnemonic_widget().surface()))
                    return true;
                else if (lhs->mnemonic_widget().has_surface() && lhs->mnemonic_widget().surface().surface_type() == surface_type::Window && lhs->mnemonic_widget().surface().as_surface_window().native_window().is_active())
                    return true;
                else if (rhs->mnemonic_widget().has_surface() && rhs->mnemonic_widget().surface().surface_type() == surface_type::Window && rhs->mnemonic_widget().surface().as_surface_window().native_window().is_active())
                    return false;
                else
                    return &lhs->mnemonic_widget().surface() < &rhs->mnemonic_widget().surface();
            }
        };
    }

    bool app::text_input(i_string const&)
    {
        return false;
    }

    bool app::sys_text_input(i_string const& aInput)
    {
        static boost::locale::generator gen;
        static std::locale loc = gen("en_US.UTF-8");
        // the mnemonics that can be used: not those of a window that isn't active or of a widget that ignores mouse events (one that 
        // isn't operable, e.g. a menu item of a menu bar being designed in Design Studio, so neither is its mnemonic); sorted as a copy 
        // (the mnemonics added stay as they are)
        std::vector<i_mnemonic*> mnemonics;
        for (auto m : iMnemonics)
            if (!(m->mnemonic_widget().has_root() && !m->mnemonic_widget().root().is_active()) && !m->mnemonic_widget().ignore_mouse_events())
                mnemonics.push_back(m);
        std::sort(mnemonics.begin(), mnemonics.end(), mnemonic_sorter());
        i_surface* lastWindowSurface = nullptr;
        for (auto& m : mnemonics)
        {
            if (m->mnemonic_widget().has_surface() && m->mnemonic_widget().surface().surface_type() == surface_type::Window)
            {
                if (lastWindowSurface == nullptr)
                    lastWindowSurface = &m->mnemonic_widget().surface();
                else if (lastWindowSurface != &m->mnemonic_widget().surface())
                    continue;
            }
            if (boost::locale::to_lower(m->mnemonic().as_std_string(), loc) == boost::locale::to_lower(aInput.to_std_string(), loc))
            {
                m->mnemonic_execute();
                return true;
            }
        }
        return false;
    }
}