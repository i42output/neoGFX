#include <boost/lexical_cast.hpp>
#include <neolib/neolib.hpp>
#include <neolib/chrono/fast_clock.hpp>

#include "test.hpp"
#include <neogfx/gfx/gradient.hpp>
#include <neogfx/gui/widget/group_box.hpp>
#include <neogfx/gui/widget/splitter.hpp>
#include <neogfx/gui/widget/text_widget.hpp>
#include <neogfx/gfx/scene_graph.hpp>
#include <neogfx/game/scene_graph_canvas.hpp>
#include <neogfx/support/file/gfx/gltf.hpp>
#include <neogfx/app/i_resource_manager.hpp>
#include <neolib/io/http.hpp>
#include <neogfx/gfx/i_rendering_engine.hpp>
#include <neogfx/gui/widget/i_skin_manager.hpp>
#include <neogfx/gfx/i_standard_shader_program.hpp>
#include <sstream>
#include <fstream>
#include <map>
#include <numeric>
#include <array>

void signal_handler(int signal)
{
    if (signal == SIGABRT) 
    {
        ng::service<ng::debug::logger>() << "SIGABRT received" << std::endl;
    }
    else 
    {
        ng::service<ng::debug::logger>() << "Unexpected signal " << signal << " received" << std::endl;
    }
    std::_Exit(EXIT_FAILURE);
}

class test_widget : public ng::widget<>
{
public:
    using widget::widget;
public:
    ng::logical_coordinate_system logical_coordinate_system() const final
    {
        return ng::logical_coordinate_system::AutomaticGame;
    }
public:
    void paint(ng::i_graphics_context& aGc) const final
    {
        aGc.flush();
    }
};

class window : ng::window
{
public:
    window() :
        ng::window{ ng::size{ 200.0, 200.0 }, ng::window_style::SplashScreen },
        iChild{ *this }
    {
        iChild.set_logical_coordinate_system(ng::logical_coordinate_system::AutomaticGame);
        iChild.move(ng::point{ 10.0, 40.0 });
        iChild.resize(ng::size{ 180.0, 150.0 });

        iChild.Painting([](ng::i_graphics_context& aGc)
            {
                aGc.flush();
                //aGc.fill_rect(ng::rect{ ng::point{}, ng::size{ 10.0 } }, ng::color::Red);
            });

        tex1.emplace(ng::size{ 40.0 }, 1.0, ng::texture_sampling::Normal);
        ng::graphics_context gc{ tex1.value() };
        {
            ng::scoped_render_target srt{ gc };
//            gc.fill_rect(ng::rect{ ng::point{ 5.0 }, ng::size{ 10.0 } }, ng::color::White);
  //          gc.draw_line(ng::point{ 0.0 }, ng::point{ 20.0 }, ng::color::White);
    //        gc.draw_line(ng::point{ 20.0, 0.0 }, ng::point{ 0.0, 20.0 }, ng::color::White);
            gc.draw_text(ng::point{}, "A", gc.default_font().with_size(24.0), ng::color::Yellow);
        }

        tex2 = ng::colored_icon(*tex1, ng::color::LightGreen);
    }
public:
    void render_ex(ng::i_graphics_context& aGc) const override
    {
#if 0
        std::cout << "radius: " << iRadius << std::endl;

        aGc.fill_rect(client_rect(), ng::color::Grey20);

        aGc.draw_texture(ng::point{ 100.0 }, *tex2);

        {
            ng::scoped_filter filter{ aGc, ng::blur_filter{ client_rect(), iRadius, ng::blurring_algorithm::Gaussian } };
            filter.front_buffer().draw_line(ng::point{ 0.0 }, ng::point{ 200.0 }, ng::color::Red);
            filter.front_buffer().draw_line(ng::point{ 200.0, 0.0 }, ng::point{ 0.0, 200.0 }, ng::color::Blue);
            filter.front_buffer().fill_rect(ng::rect{ ng::point{ 5.0, 5.0 }, ng::size{ 1.0 } }, ng::color::Red);
            filter.front_buffer().fill_rect(ng::rect{ ng::point{ 10.0, 10.0 }, ng::size{ 1.0 } }, ng::color::Red.with_alpha(0.999));
            filter.front_buffer().draw_text(ng::point{ 20.0, 20.0 }, "A", font().with_size(16.0), ng::color::Red);
            filter.front_buffer().draw_texture(ng::point{ 40.0, 40.0}, *tex1, ng::color::Red);
        }

        aGc.fill_rect(ng::rect{ ng::point{ 5.0, 5.0 }, ng::size{ 1.0 } }, ng::color::White);
        aGc.fill_rect(ng::rect{ ng::point{ 10.0, 10.0 }, ng::size{ 1.0 } }, ng::color::White);
        aGc.draw_text(ng::point{ 20.0, 20.0 }, "A", font().with_size(16.0), ng::color::White);
        aGc.draw_texture(ng::point{ 40.0, 40.0 }, *tex1);
#else
        ng::window::render_ex(aGc);
#endif
    }
    void paint(ng::i_graphics_context& aGc) const override
    {
        auto const clientRect = client_rect(false);
   //     aGc.draw_line(clientRect.top_left(), clientRect.bottom_right(), ng::color::White);
   //     aGc.draw_line(clientRect.bottom_left(), clientRect.top_right(), ng::color::White);
        aGc.draw_texture(ng::point{ 40.0, 40.0 }, *tex1);
    }
    void mouse_button_clicked(ng::mouse_button aButton, const ng::point& aPosition, ng::key_modifier aKeyModifier) final
    {
        if (++iRadius == 6.0)
            iRadius = 0.0;
        update();
    }
private:
    ng::widget<> iChild;
    mutable std::optional<ng::texture> tex1;
    mutable std::optional<ng::texture> tex2;
    double iRadius = 0.0;
};

int main(int argc, char* argv[])
{
    auto previous_handler = std::signal(SIGABRT, signal_handler);
    if (previous_handler == SIG_ERR) 
    {
        ng::service<ng::debug::logger>() << "SIGABRT handler setup failed" << std::endl;
        return EXIT_FAILURE;
    }

    /* Yes this is an 800 line (and counting) function and whilst in general such long functions are
    egregious this function is a special case: it is test code which mostly just creates widgets. 
    Most of this code is about to disappear into code auto-generated by the neoGFX resource compiler! */

    test::main_app app{ argc, argv, "neoGFX Test App (Pre-Release)" };

    static struct debug_mutexes : neolib::i_mutex_profiler_observer
    {
        void mutex_contended(neolib::i_lockable& aMutex, const std::chrono::microseconds& aContendedFor,
            neolib::mutex_lock_info const* aPreviousLocks, std::size_t aPreviousLocksCount) noexcept final
        {
            ng::service<ng::debug::logger>() << "Mutex " << typeid(aMutex).name() << " contended for " << aContendedFor << std::endl;
        }
    } sDebugMutexes;
    ng::service<neolib::i_mutex_profiler>().enable(std::chrono::milliseconds{ 1 }, 10u, true);
    ng::service<neolib::i_mutex_profiler>().subscribe(sDebugMutexes);

    try
    {
        app.register_style(ng::style("Keypad"));
        app.change_style("Keypad");
        app.current_style().palette().set_color(ng::color_role::Theme, ng::color::Black);
        app.change_style("Dark");

        app.plugin_manager().load_plugins();

#if 0
        window w;
#else

        test::main_window window{ app };

        window.labelDPI.set_text(ng::string{ (std::ostringstream{} << "DPI: " <<
            window.device_metrics().horizontal_dpi() << " x " << window.device_metrics().vertical_dpi()).str() });

        auto ds = window.textEdit.default_style();
        ds.paragraph().set_padding(ng::padding{ 0, 4.0_dip });
        window.textEdit.set_default_style(ds);

        window.textEdit.ObjectAcceptable([&](ng::i_drag_drop_object const& aObject, ng::optional_point const& aDropPosition, ng::drop_operation& aAcceptableAs)
        {
            if (aObject.ddo_type() == ng::i_drag_drop_file_list::otid())
                aAcceptableAs = ng::drop_operation::Copy;
        });

        window.textEdit.ObjectDropped([&](ng::i_drag_drop_object const& aObject, ng::optional_point const& aDropPosition)
        {
            auto const& files = static_cast<ng::i_drag_drop_file_list const&>(aObject);
            std::ifstream file{ files.file_paths()[0].to_std_string() };
            window.textEdit.set_plain_text(ng::string{ std::istreambuf_iterator<char>{file}, {} });
        });

        app.actionArcadeMode.checked([&]() { neolib::service<neolib::i_power>().enable_turbo_mode(); });
        app.actionArcadeMode.unchecked([&]() { neolib::service<neolib::i_power>().disable_turbo_mode(); });

        neolib::service<neolib::i_power>().turbo_mode_entered([&]() { app.actionArcadeMode.check(); });
        neolib::service<neolib::i_power>().turbo_mode_left([&]() { app.actionArcadeMode.uncheck(); });

        app.actionFileOpen.triggered([&]()
        {
            ng::service<ng::i_window_manager>().save_mouse_cursor();
            ng::service<ng::i_window_manager>().set_mouse_cursor(ng::mouse_system_cursor::WaitArrow, true);
            auto textFile = ng::open_file_dialog(window, ng::file_dialog_spec{ "Edit Text File", {}, { "*.txt" }, "Text Files" });
            if (textFile)
            {
                std::ifstream file{ (*textFile)[0] };
                window.textEdit.set_plain_text(ng::string{ std::istreambuf_iterator<char>{file}, {} });
            }
            ng::service<ng::i_window_manager>().restore_mouse_cursor(window);
        });

        app.actionShowStatusBar.set_checked(true);

        app.actionShowStatusBar.checked([&]()
        {
            window.statusBar.show();
        });
        
        app.actionShowStatusBar.unchecked([&]()
        {
            window.statusBar.hide();
        });

        app.add_action("Goldenrod Style"_s).set_shortcut("Ctrl+Alt+Shift+G").triggered([]()
        {
            ng::service<ng::i_app>().change_style("Keypad").palette().set_color(ng::color_role::Theme, ng::color::LightGoldenrod);
        });

        app.actionContacts.triggered([]()
        {
            ng::service<ng::i_app>().change_style("Keypad").palette().set_color(ng::color_role::Theme, ng::color::White);
        });
        
        neolib::callback_timer ct{ app.thread(), [&app](neolib::callback_timer& aTimer)
        {
            aTimer.again();
            if (ng::service<ng::i_clipboard>().sink_active())
            {
                auto& sink = ng::service<ng::i_clipboard>().active_sink();
                if (sink.can_paste())
                {
                    app.actionPasteAndGo.enable();
                }
                else
                {
                    app.actionPasteAndGo.disable();
                }
            }
        }, std::chrono::milliseconds{ 100 } };

        app.actionPasteAndGo.triggered([&app]()
        {
            ng::service<ng::i_clipboard>().paste();
        });

        neolib::random menuPrng{ 0 };
        for (int i = 1; i <= 5; ++i)
        {
            auto& sm = window.menuFavourites.add_sub_menu(ng::string{ "More_" + boost::lexical_cast<std::string>(i) });
            for (int j = 1; j <= 5; ++j)
            {
                auto& sm2 = sm.add_sub_menu(ng::string{ "More_" + boost::lexical_cast<std::string>(i) + "_" + boost::lexical_cast<std::string>(j) });
                int n = menuPrng(100);
                for (int k = 1; k < n; ++k)
                {
                    auto& action = app.add_action(ng::string{ "More_" + boost::lexical_cast<std::string>(i) + "_" + boost::lexical_cast<std::string>(j) + "_" + boost::lexical_cast<std::string>(k) }, ":/test/resources/icons/bookmark.svg"_s);
                    sm2.add_action(action);
                    action.triggered([&]()
                    {
                        window.textEdit.set_text(action.text());
                    });
                }
            }
        }

        app.actionColorDialog.triggered([&window]()
        {
            ng::color_dialog cd(window);
            cd.exec();
        });

        app.actionManagePlugins.triggered([&]()
            {
                ng::service<ng::i_rendering_engine>().enable_frame_rate_limiter(!ng::service<ng::i_rendering_engine>().frame_rate_limited());
            });

        app.actionNextTab.triggered([&]() { window.tabPages.select_next_tab(); });
        app.actionPreviousTab.triggered([&]() { window.tabPages.select_previous_tab(); });

        auto display_controller_info = [&](ng::i_game_controller const& aController, bool aConnected)
        {
            std::ostringstream oss;
            oss << aController.product_name() << " {" << aController.product_id() << "} " << (aConnected ? "connected." : "disconnected.") << std::endl;
            window.textEdit.append_text(ng::string{ oss.str() }, true);
        };
        for (auto const& controller : ng::service<ng::i_game_controllers>().controllers())
            display_controller_info(*controller, true);
        ng::service<ng::i_game_controllers>().controller_connected([&](ng::i_game_controller& aController) { display_controller_info(aController, true); } );
        ng::service<ng::i_game_controllers>().controller_disconnected([&](ng::i_game_controller& aController) { display_controller_info(aController, false); });
        window.gradientWidget.gradient_changed([&]()
        {
            auto s = window.textEdit.default_style();
            auto s2 = window.textEditEditor.default_style();
            if (!window.editOutline.is_checked())
            {
                s.character().set_glyph_color(window.gradientWidget.gradient());
                s2.character().set_glyph_color(window.gradientWidget.gradient());
                if (window.editGlow.is_checked())
                {
                    s.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Glow, window.gradientWidget.gradient(), window.effectWidthSlider.value(), {}, window.effectAux1Slider.value() });
                    s2.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Glow, window.gradientWidget.gradient(), window.effectWidthSlider.value(), {}, window.effectAux1Slider.value() });
                }
                else if (window.editShadow.is_checked())
                {
                    s.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Shadow, window.gradientWidget.gradient(), window.effectWidthSlider.value(), {}, window.effectAux1Slider.value() });
                    s2.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Shadow, window.gradientWidget.gradient(), window.effectWidthSlider.value(), {}, window.effectAux1Slider.value() });
                }
            }
            else
            {
                s.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Outline, window.gradientWidget.gradient() });
                s2.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Outline, window.gradientWidget.gradient() });
            }
            s2.character().set_paper_color(ng::color_or_gradient{});
            window.textEdit.set_default_style(s);
            window.textEditEditor.set_default_style(s2);
        });

        window.button1.clicked([&window]()
        {
            static const ng::tab_container_style sPlacements[] =
            {
                ng::tab_container_style::TabAlignmentTop,
                ng::tab_container_style::TabAlignmentTop | ng::tab_container_style::TabOrientationVertical,
                ng::tab_container_style::TabAlignmentBottom,
                ng::tab_container_style::TabAlignmentBottom | ng::tab_container_style::TabOrientationVertical,
                ng::tab_container_style::TabAlignmentLeft,
                ng::tab_container_style::TabAlignmentLeft | ng::tab_container_style::TabOrientationVertical,
                ng::tab_container_style::TabAlignmentRight,
                ng::tab_container_style::TabAlignmentRight | ng::tab_container_style::TabOrientationVertical
            };
            auto const placementMask = ng::tab_container_style::TabAlignmentMask | ng::tab_container_style::TabOrientationMask;
            auto const style = window.tabPages.tab_container_style();
            std::size_t next = 0u;
            for (std::size_t i = 0u; i < std::size(sPlacements); ++i)
                if (sPlacements[i] == (style & placementMask))
                {
                    next = (i + 1u) % std::size(sPlacements);
                    break;
                }
            window.tabPages.set_tab_container_style((style & ~placementMask) | sPlacements[next]);
        });
        window.buttonChina.clicked([&window]() 
        { 
            window.set_title_text(u8"一只敏捷的狐狸跳过一只懒狗。"_t); 
            if (window.buttonChina.has_maximum_size())
                window.buttonChina.set_maximum_size({});
            else 
                window.buttonChina.set_maximum_size(ng::size{ 128_dip, 64_dip });
        });

        std::optional<ng::scoped_mouse_cursor> smc;
        window.buttonChina.Clicked([&]() 
            { 
                if (smc == std::nullopt)
                    smc.emplace(window, ng::mouse_system_cursor::WaitArrow);
                else
                    smc = std::nullopt;
            });

        window.button5.Clicked([&]()
            {
                window.button5.set_text(window.textEdit.text());
            });

        for (std::int32_t i = 1; i <= 100; ++i)
            window.dropList3.model().insert_item(window.dropList3.model().end(), "Example_"_t + boost::lexical_cast<std::string>(i));
        neolib::random prng;
        for (std::int32_t i = 1; i <= 250; ++i)
        {
            std::string randomString;
            for (std::uint32_t j = prng(12); j-- > 0;)
                randomString += static_cast<char>('A' + prng('z' - 'A'));
            window.dropList4.model().insert_item(window.dropList4.model().end(), randomString);
        }
        window.toggleEditable.Toggled([&]()
        {
            window.dropList.set_editable(!window.dropList.editable());
            window.dropList2.set_editable(!window.dropList2.editable());
            window.dropList3.set_editable(!window.dropList3.editable());
            window.dropList4.set_editable(!window.dropList4.editable());
        });
        window.buttonGenerateUuid.clicked([&]() { window.textEdit.set_text(to_string(neolib::generate_uuid())); });
        window.dropList.SelectionChanged([&](const ng::optional_item_model_index& aIndex) { window.textEdit.set_text(ng::string{ aIndex != std::nullopt ? window.dropList.model().cell_data(*aIndex).to_string() : std::string{} }); });
        window.dropList2.SelectionChanged([&](const ng::optional_item_model_index& aIndex) { window.textEdit.set_text(ng::string{ aIndex != std::nullopt ? window.dropList2.model().cell_data(*aIndex).to_string() : std::string{} }); });
        window.dropList3.SelectionChanged([&](const ng::optional_item_model_index& aIndex) { window.textEdit.set_text(ng::string{ aIndex != std::nullopt ? window.dropList3.model().cell_data(*aIndex).to_string() : std::string{} }); });
        window.dropList4.SelectionChanged([&](const ng::optional_item_model_index& aIndex) { window.textEdit.set_text(ng::string{ aIndex != std::nullopt ? window.dropList4.model().cell_data(*aIndex).to_string() : std::string{} }); });
        window.textField1.input_box().TextChanged([&window]()
        {
            window.button1.set_text(window.textField1.input_box().text());
        });
        window.spinBox1.ValueChanged([&window]() { window.slider1.set_value(window.spinBox1.value()); });
        bool colorCycle = false;
        window.button6.clicked([&colorCycle]() { colorCycle = !colorCycle; });
        window.buttonArcadeMode.clicked([&app]() { app.actionArcadeMode.toggle(); });
        window.button7.clicked([&app]() { app.actionMute.toggle(); });
        window.button8.clicked([&app]() { if (app.actionContacts.is_enabled()) app.actionContacts.disable(); else app.actionContacts.enable(); });
        prng.seed(3);
        auto transitionPrng = prng;
        std::vector<ng::transition_id> transitions;
        std::vector<ng::push_button*> bouncingButtons;
        for (std::uint32_t i = 0; i < 10; ++i)
        {
            auto& button = window.layout3.emplace<ng::push_button>(std::string(1, 'A' + i));
            ng::color randomColor = ng::color{ prng(255), prng(255), prng(255) };
            button.set_base_color(randomColor);
            button.clicked([&, randomColor]() { window.textEdit.set_palette_color(ng::color_role::Background, randomColor.same_lightness_as(app.current_style().palette().color(ng::color_role::Background))); });
            button.Position.set_transition(ng::service<ng::i_animator>(), ng::easing::OutBounce, transitionPrng.get(1.0, 2.0), false);
            transitions.push_back(button.Position.transition().id());
            bouncingButtons.push_back(&button);
        }
        ng::event<> startAnimation;
        startAnimation([&bouncingButtons, &transitions, &transitionPrng]()
        {
            for (auto t : transitions)
                ng::service<ng::i_animator>().transition(t).reset(true, true);
            for (auto button : bouncingButtons)
            {
                // (set_position is public through the widget interface)
                ng::i_widget& widget = *button;
                ng::point finalPosition;
                {
                    // the high starting position is set without a transition so that the transition is from it to the final position
                    // (suppressing also ends any transition in progress, at its end, which is the final position)
                    ng::scoped_property_transition_suppression noTransition{ button->Position };
                    finalPosition = widget.position();
                    widget.set_position(ng::point{ finalPosition.x, finalPosition.y - transitionPrng.get(600.0, 800.0) }.ceil());
                }
                widget.set_position(finalPosition);
            }
        });
        // the buttons bounce once resizing has stopped and layout has settled: a layout that moves a button during its bounce 
        // restarts its transition from where it was last laid out, replacing the bounce with a small move
        neolib::callback_timer bounceTimer{ app.thread(), [&startAnimation](neolib::callback_timer&)
        {
            startAnimation.trigger();
        }, std::chrono::milliseconds{ 250 }, false };
        window.mainWindow.Window([&bounceTimer](const ng::window_event& aEvent)
        { 
            if (aEvent.type() == ng::window_event_type::Resized)
                bounceTimer.reset();
        });
        auto showHideTabs = [&window]()
        {
            if (window.checkTriState.is_checked())
                window.tabPages.hide_tab(8);
            else
                window.tabPages.show_tab(8);
            if (window.checkTriState.is_indeterminate())
                window.tabPages.hide_tab(9);
            else
                window.tabPages.show_tab(9);
        };
        window.checkTriState.checked([&window, showHideTabs]()
        {
            static std::uint32_t n;
            if ((n++)%2 == 1)
                window.checkTriState.set_indeterminate();
            showHideTabs();
        });
        window.checkTriState.Unchecked([&window, showHideTabs]()
        {
            showHideTabs();
        });
        window.checkWordWrap.check();
        window.checkWordWrap.checked([&]()
        {
            window.textEdit.set_word_wrap(true);
        });
        window.checkWordWrap.Unchecked([&]()
        {
            window.textEdit.set_word_wrap(false);
        });
        window.checkPassword.checked([&]()
        {
            window.textField2.hint().set_text("Enter password"_s);
            window.textField2.input_box().set_password(true);
            ng::service<ng::i_rendering_engine>().stencil_based_invalidation_on();

        });
        window.checkPassword.Unchecked([&]()
        {
            window.textField2.hint().set_text("Enter text"_s);
            window.textField2.input_box().set_password(false);
            ng::service<ng::i_rendering_engine>().stencil_based_invalidation_off();
            });
        window.checkGroupBoxCheckable.checked([&window]()
        {
            window.groupBox.set_checkable(true);
            window.labelFPS.show();
        });
        window.checkGroupBoxCheckable.Unchecked([&window]()
        {
            window.groupBox.set_checkable(false);
            window.labelFPS.hide();
        });
        window.labelFPS.hide();
        std::optional<ng::sink> sink1;
        window.checkColumns.checked([&]()
        {
            window.checkPassword.disable();
            window.textEdit.set_columns(3);
            sink1.emplace();
            *sink1 += window.gradientWidget.GradientChanged([&]()
            {
                auto cs = window.textEdit.column(2);
                cs.style.emplace(
                    ng::text_edit::character_style{ ng::optional_font{}, ng::color_or_gradient{}, ng::color_or_gradient{},
                        ng::text_effect{ ng::text_effect_type::Outline, ng::color::White } });
                window.textEdit.set_column(2, cs);
            });
            ng::service<ng::i_rendering_engine>().rendering_queue_optimization_on();
        });
        window.checkColumns.Unchecked([&]()
        {
            window.checkPassword.enable();
            window.textEdit.remove_columns();
            sink1 = std::nullopt;
            ng::service<ng::i_rendering_engine>().rendering_queue_optimization_off();
        });
        window.checkKerning.Toggled([&app, &window]()
        {
            auto fi = app.current_style().font_info();
            if (window.checkKerning.is_checked())
            {
                fi.enable_kerning();
                auto newTextEditFont = window.textEdit.font().info();
                newTextEditFont.enable_kerning();
                window.textEdit.set_font(newTextEditFont);
            }
            else
            {
                fi.disable_kerning();
                auto newTextEditFont = window.textEdit.font().info();
                newTextEditFont.disable_kerning();
                window.textEdit.set_font(newTextEditFont);
            }
            app.current_style().set_font_info(fi);
        });
        window.checkSubpixel.Toggled([&app, &window]()
        {
            if (window.checkSubpixel.is_checked())
                ng::service<ng::i_rendering_engine>().subpixel_rendering_on();
            else
                ng::service<ng::i_rendering_engine>().subpixel_rendering_off();
        });
        window.editNormal.checked([&]()
        {
            auto s = window.textEdit.default_style();
            s.character().set_text_effect(ng::optional_text_effect{});
            window.textEdit.set_default_style(s);
        });
        window.editOutline.checked([&]()
        {
            window.effectWidthSlider.set_value(1);
            auto s = window.textEdit.default_style();
            s.character().set_text_color(app.current_style().palette().color(ng::color_role::Text).light() ? ng::color::Black : ng::color::White);
            s.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Outline, app.current_style().palette().color(ng::color_role::Text) });
            window.textEdit.set_default_style(s);
            auto s2 = window.textEditEditor.default_style();
            s2.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Outline, ng::color::White });
            window.textEditEditor.set_default_style(s2);
        });
        window.editGlow.checked([&]()
        {
            window.effectWidthSlider.set_value(2);
            window.effectAux1Slider.set_value(5);
            auto s = window.textEdit.default_style();
            s.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Glow, ng::color::Orange.lighter(0x40), window.effectWidthSlider.value(), {}, window.effectAux1Slider.value() });
            window.textEdit.set_default_style(s);
            s = window.textEditEditor.default_style();
            s.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Glow, ng::color::Orange.lighter(0x40), window.effectWidthSlider.value(), {}, window.effectAux1Slider.value() });
            window.textEditEditor.set_default_style(s);
        });
        window.effectWidthSlider.ValueChanged([&]()
        {
            auto s = window.textEdit.default_style();
            auto& textEffect = s.character().text_effect();
            if (textEffect == std::nullopt)
                return;
            s.character().set_text_effect(ng::text_effect{ window.editGlow.is_checked() ? 
                ng::text_effect_type::Glow : window.editShadow.is_checked() ? 
                    ng::text_effect_type::Shadow : ng::text_effect_type::Outline, 
                textEffect->color(), window.effectWidthSlider.value(), {}, textEffect->aux1() });
            window.textEdit.set_default_style(s);
            std::ostringstream oss;
            oss << window.effectWidthSlider.value() << std::endl << window.effectAux1Slider.value() << std::endl;
            window.textEditSmall.set_text(ng::string{ oss.str() });
        });
        window.effectAux1Slider.ValueChanged([&]()
        {
            window.editGlow.check();
            auto s = window.textEdit.default_style();
            auto& textEffect = s.character().text_effect();
            if (textEffect == std::nullopt)
                return;
            s.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Glow, textEffect->color(), textEffect->width(), {}, window.effectAux1Slider.value()});
            window.textEdit.set_default_style(s);
            std::ostringstream oss;
            oss << window.effectWidthSlider.value() << std::endl << window.effectAux1Slider.value() << std::endl;
            window.textEditSmall.set_text(ng::string{ oss.str() });
        });
        window.editShadow.checked([&]()
        {
            auto s = window.textEdit.default_style();
            s.character().set_text_effect(ng::text_effect{ ng::text_effect_type::Shadow, {} });
            window.textEdit.set_default_style(s);
        });
        window.radioSliderFont.checked([&window, &app]()
        {
            app.current_style().set_font_info(app.current_style().font_info().with_size(window.slider1.normalized_value() * 18.0 + 4));
        });
        auto update_theme_color = [&window]()
        {
            auto themeColor = ng::service<ng::i_app>().current_style().palette().color(ng::color_role::Theme).to_hsv();
            themeColor.set_hue(window.slider1.normalized_value() * 360.0);
            ng::service<ng::i_app>().current_style().palette().set_color(ng::color_role::Theme, themeColor.to_rgb<ng::color>());
        };
        window.slider1.ValueChanged([update_theme_color, &window, &app]()
        {
            window.spinBox1.set_value(window.slider1.value());
            if (window.radioSliderFont.is_checked())
                app.current_style().set_font_info(app.current_style().font_info().with_size(window.slider1.normalized_value() * 18.0 + 4));
            else if (window.radioThemeColor.is_checked())
                update_theme_color();
        });
        window.slider1.set_normalized_value((app.current_style().font_info().size() - 4) / 18.0);
        window.radioThemeColor.checked([update_theme_color, &window, &app]()
        {
            window.slider1.set_normalized_value(ng::service<ng::i_app>().current_style().palette().color(ng::color_role::Theme).to_hsv().hue() / 360.0);
            update_theme_color();
        });

        window.webViewUrl.can_accept_text([](ng::i_string const& aUrl, bool& aAccept)
        {
            aAccept = true;
        });
        window.webViewUrl.accept_text([&](ng::i_string const& aUrl)
        {
            window.webView.load_url(aUrl);
        });
        window.webView.navigated_to([&](ng::i_string const& aUrl)
        {
            window.webViewUrl.set_text(aUrl);
            window.webViewUrl.cursor().set_position(0);
        });

        app.actionGameControllerCalibration.triggered([&window]()
        {
            ng::game_controller_dialog gameControllerDialog(window);
            gameControllerDialog.exec();
        });

        window.themeColor.clicked([&window]()
        {
            static std::optional<ng::color_dialog::custom_color_list> sCustomColors;
            if (sCustomColors == std::nullopt)
            {
                sCustomColors = ng::color_dialog::custom_color_list{};
                std::fill(sCustomColors->begin(), sCustomColors->end(), ng::color::White);
            }
            auto oldColor = ng::service<ng::i_app>().current_style().palette().color(ng::color_role::Theme);
            ng::color_dialog colorPicker(window, ng::service<ng::i_app>().current_style().palette().color(ng::color_role::Theme));
            colorPicker.set_custom_colors(*sCustomColors);
            colorPicker.SelectionChanged([&]()
            {
                ng::service<ng::i_app>().current_style().palette().set_color(ng::color_role::Theme, colorPicker.selected_color());
            });
            if (colorPicker.exec() == ng::dialog_result::Accepted)
                ng::service<ng::i_app>().current_style().palette().set_color(ng::color_role::Theme, colorPicker.selected_color());
            else
                ng::service<ng::i_app>().current_style().palette().set_color(ng::color_role::Theme, oldColor);
            *sCustomColors = colorPicker.custom_colors();
        });

        window.themeFont.clicked([&]()
        {
            bool const changeEditFont = window.textEdit.has_focus();
            ng::font_dialog fontPicker(window, changeEditFont ? window.textEdit.font() : ng::service<ng::i_app>().current_style().font_info());
            if (fontPicker.exec() == ng::dialog_result::Accepted)
            {
                if (changeEditFont)
                {
                    window.textEdit.set_font(fontPicker.selected_font());
                    window.textEditEditor.set_font(fontPicker.selected_font());
                }
                else
                    ng::service<ng::i_app>().current_style().set_font(fontPicker.selected_font());
            }
        });

        window.editColor.clicked([&]()
        {
            static std::optional<ng::color_dialog::custom_color_list> sCustomColors;
            static ng::color sInk = ng::service<ng::i_app>().current_style().palette().color(ng::color_role::Text);
            ng::color_dialog colorPicker(window, sInk);
            if (sCustomColors != std::nullopt)
                colorPicker.set_custom_colors(*sCustomColors);
            if (colorPicker.exec() == ng::dialog_result::Accepted)
            {
                sInk = colorPicker.selected_color();
                auto s = window.textEdit.default_style();
                s.character().set_glyph_color(sInk);
                window.textEdit.set_default_style(s);
                auto s2 = window.textField1.input_box().default_style();
                s2.character().set_glyph_color(sInk);
                window.textField1.input_box().set_default_style(s2);
                window.textField2.input_box().set_default_style(s2);
            }
            sCustomColors = colorPicker.custom_colors();
        });

        ng::vertical_spacer spacer1{ window.layout4 };
        window.button9.clicked([&app]()
        {
            if (app.current_style().name() == "Light")
                app.change_style("Dark");
            else
                app.change_style("Light");
        });
        for (std::uint32_t skinIndex = 0u; skinIndex < ng::service<ng::i_skin_manager>().skin_count(); ++skinIndex)
        {
            auto const& skin = ng::service<ng::i_skin_manager>().skin(skinIndex);
            window.dropListSkin.model().insert_item(window.dropListSkin.model().end(), skin.name());
            if (&skin == &ng::service<ng::i_skin_manager>().active_skin())
            {
                window.dropListSkin.selection_model().set_current_index(ng::item_presentation_model_index{ skinIndex });
                window.dropListSkin.accept_selection();
            }
        }
        window.dropListSkin.SelectionChanged([&](const ng::optional_item_model_index& aIndex)
        {
            if (aIndex == std::nullopt)
                return;
            auto const skinName = window.dropListSkin.model().cell_data(*aIndex).to_string();
            auto& skinManager = ng::service<ng::i_skin_manager>();
            for (std::uint32_t skinIndex = 0u; skinIndex < skinManager.skin_count(); ++skinIndex)
                if (skinManager.skin(skinIndex).name() == skinName)
                {
                    skinManager.activate_skin(skinManager.skin(skinIndex));
                    break;
                }
        });
        for (std::uint32_t row = 0u; row < 3u; ++row)
            for (std::uint32_t col = 0u; col < 3u; ++col)
                window.keypad.add_item_at_position(row, col, ng::make_ref<keypad_button>(window.textEdit, row * 3u + col + 1u));
        window.keypad.add_item_at_position(3u, 1u, ng::make_ref<keypad_button>(window.textEdit, 0u));
        window.keypad.add_span(3u, 1u, 1u, 2u);

        neolib::callback_timer animation(app.thread(), [&](neolib::callback_timer& aTimer)
        {
            if (!window.has_native_surface()) // todo: shouldn't need this check
                return;

            aTimer.again();

            if (window.labelFPS.visible())
            {
                std::ostringstream oss;
                oss << window.fps() << "/" << window.potential_fps() << " FPS/PFPS";
                window.labelFPS.set_text(ng::string{ oss.str() });
            }

            if (colorCycle)
            {
                const double PI = 2.0 * std::acos(0.0);
                double brightness = ::sin((neolib::this_process::elapsed_ms() / 16 % 360) * (PI / 180.0)) / 2.0 + 0.5;
                neolib::random prng{ neolib::this_process::elapsed_ms() / 5000 };
                ng::color randomColor = ng::color{ prng(255), prng(255), prng(255) };
                randomColor = randomColor.to_hsv().with_brightness(brightness).to_rgb<ng::color>();
                window.button6.set_base_color(randomColor);
            }
        }, std::chrono::milliseconds{ 16 });

        app.action_file_new().triggered([&]()
        {
        });

        std::uint32_t standardButtons = 0;
        std::uint32_t standardButton = 1;
        while (standardButton != 0)
        {
            auto bd = ng::dialog_button_box::standard_button_details(static_cast<ng::standard_button>(standardButton));
            if (bd.first != ng::button_role::Invalid)
            {
                auto& button = window.groupMessageBoxButtons.item_layout().emplace<ng::check_box>(bd.second);
                button.checked([&standardButtons, standardButton]() { standardButtons |= standardButton; });
                button.Unchecked([&standardButtons, standardButton]() { standardButtons &= ~standardButton; });
            }
            standardButton <<= 1;
        }
        window.buttonOpenMessageBox.clicked([&]()
        {
            ng::standard_button result;
            if (window.radioMessageBoxIconInformation.is_checked())
                result = ng::message_box::information(window, window.lineEditMessageBoxTitle.text(), window.textEditMessageBoxText.text(), window.textEditMessageBoxDetailedText.text(), static_cast<ng::standard_button>(standardButtons));
            else if (window.radioMessageBoxIconQuestion.is_checked())
                result = ng::message_box::question(window, window.lineEditMessageBoxTitle.text(), window.textEditMessageBoxText.text(), window.textEditMessageBoxDetailedText.text(), static_cast<ng::standard_button>(standardButtons));
            else if (window.radioMessageBoxIconStop.is_checked())
                result = ng::message_box::stop(window, window.lineEditMessageBoxTitle.text(), window.textEditMessageBoxText.text(), window.textEditMessageBoxDetailedText.text(), static_cast<ng::standard_button>(standardButtons));
            else if (window.radioMessageBoxIconWarning.is_checked())
                result = ng::message_box::warning(window, window.lineEditMessageBoxTitle.text(), window.textEditMessageBoxText.text(), window.textEditMessageBoxDetailedText.text(), static_cast<ng::standard_button>(standardButtons));
            else if (window.radioMessageBoxIconError.is_checked())
                result = ng::message_box::error(window, window.lineEditMessageBoxTitle.text(), window.textEditMessageBoxText.text(), window.textEditMessageBoxDetailedText.text(), static_cast<ng::standard_button>(standardButtons));
            window.labelMessageBoxResult.set_text("Result = "_s + ng::dialog_button_box::standard_button_details(result).second);
        });

        // Item Views

        ng::service<ng::i_window_manager>().save_mouse_cursor();
        ng::service<ng::i_window_manager>().set_mouse_cursor(ng::mouse_system_cursor::Wait, true);

        ng::table_view& tableView1 = window.tableView1;
        ng::table_view& tableView2 = window.tableView2;

        tableView1.set_minimum_size(ng::size(128, 128));
        tableView2.set_minimum_size(ng::size(128, 128));
        window.button10.clicked([&tableView1, &tableView2]()
        {
            if (tableView1.column_header().visible())
                tableView1.column_header().hide();
            else
                tableView1.column_header().show();
            if (tableView2.column_header().visible())
                tableView2.column_header().hide();
            else
                tableView2.column_header().show();
        });

        my_item_model itemModel;
        #ifdef NDEBUG
        itemModel.reserve(500);
        #else
        itemModel.reserve(100);
        #endif
        ng::event_processing_context epc{ app.thread() };
        for (std::uint32_t row = 0; row < itemModel.capacity(); ++row)
        {
            #ifdef NDEBUG
            if (row % 100 == 0)
                app.process_events(epc);
            #else
            if (row % 10 == 0)
                app.process_events(epc);
            #endif
            neolib::random prng;
            for (std::uint32_t col = 0; col < 9; ++col)
            {
                if (col == 0)
                    itemModel.insert_item(ng::item_model_index(row), row + 1);
                else if (col == 1)
                    itemModel.insert_cell_data(ng::item_model_index(row, col), row + 1);
                else if (col != 7)
                {
                    std::string randomString;
                    for (std::uint32_t j = prng(12); j-- > 0;)
                        randomString += static_cast<char>('A' + prng('z' - 'A'));
                    itemModel.insert_cell_data(ng::item_model_index(row, col), randomString);
                }
            }
        } 

        itemModel.set_column_min_value(0, 0u);
        itemModel.set_column_max_value(0, 9999u);
        itemModel.set_column_min_value(1, 0u);
        itemModel.set_column_max_value(1, 9999u);
        itemModel.set_column_step_value(1, 1u);
        tableView1.set_model(itemModel);
        my_item_presentation_model ipm1{ itemModel, true };
        tableView1.set_presentation_model(ipm1);
        ipm1.set_column_editable_when_focused(4);   
        ipm1.set_column_editable_when_focused(5);
        ipm1.set_column_editable_when_focused(6);
        ipm1.set_column_editable_when_focused(7);
        ipm1.set_column_editable_when_focused(8);
        tableView2.set_model(itemModel);
        my_item_presentation_model ipm2{ itemModel, true };
        ipm2.set_column_editable_when_focused(0);
        ipm2.set_column_editable_when_focused(1);
        ipm2.set_column_editable_when_focused(2);
        ipm2.set_column_editable_when_focused(3);
        tableView2.set_presentation_model(ipm2);
        tableView2.column_header().set_expand_last_column(ng::last_column_expansion::ExpandToFitContent);
        tableView1.Keyboard([&tableView1](const ng::keyboard_event& ke)
        {
            if (ke.type() == ng::keyboard_event_type::KeyPressed && ke.scan_code() == ng::ScanCode_DELETE && 
                tableView1.model().rows() > 0 && tableView1.selection_model().has_current_index())
                tableView1.model().erase(tableView1.model().begin() + 
                    tableView1.presentation_model().to_item_model_index(tableView1.selection_model().current_index()).row());
            if (ke.type() == ng::keyboard_event_type::KeyPressed && ke.scan_code() == ng::ScanCode_INSERT && 
                tableView1.selection_model().has_current_index())
                tableView1.model().insert_item(tableView1.model().begin() + 
                    tableView1.presentation_model().to_item_model_index(tableView1.selection_model().current_index()).row(), "NEW");
        });

        ipm1.ItemChecked([&](const ng::item_presentation_model_index& aIndex) { ipm2.check(ipm2.from_item_model_index(ipm1.to_item_model_index(aIndex))); });
        ipm1.ItemIndeterminate([&](const ng::item_presentation_model_index& aIndex) { ipm2.set_indeterminate(ipm2.from_item_model_index(ipm1.to_item_model_index(aIndex))); });
        ipm1.ItemUnchecked([&](const ng::item_presentation_model_index& aIndex) { ipm2.uncheck(ipm2.from_item_model_index(ipm1.to_item_model_index(aIndex))); });

        auto update_column5_heading = [&](bool aReadOnly, bool aUnselectable)
        {
            std::string heading;
            if (aReadOnly)
                heading = "Read only";
            if (aUnselectable)
            {
                if (!heading.empty())
                    heading += "/\n";
                heading += "Unselectable";
            }
            if (heading.empty())
                heading = "Five";
            else
                heading = "*****" + heading + "*****";
            itemModel.set_column_name(5, heading);
        };

        ng::item_tree_model treeModel;
        auto entities = treeModel.insert_item(treeModel.send(), "Entity");
        auto components = treeModel.insert_item(treeModel.send(), "Component");
        auto systems = treeModel.insert_item(treeModel.send(), "System");
        auto animals = treeModel.append_item(entities, "Animals");
        treeModel.append_item(animals, "Kitten");
        treeModel.append_item(animals, "Hedgehog");
        auto dolphins = treeModel.append_item(animals, "Dolphins");
        treeModel.append_item(dolphins, "T. truncatus");
        treeModel.append_item(dolphins, "O. orca");
        auto people = treeModel.append_item(entities, "People");
        auto athletes = treeModel.append_item(people, "Athletes (London 2012 Gold Medalists, Running)");
        treeModel.append_item(athletes, "Usain Bolt");
        treeModel.append_item(athletes, "Usain Bolt");
        treeModel.append_item(athletes, "Kirani James");
        treeModel.append_item(athletes, "David Rudisha");
        treeModel.append_item(athletes, "Taoufik Makhloufi");
        treeModel.append_item(athletes, "Mo Farah");
        treeModel.append_item(athletes, "Mo Farah");
        treeModel.append_item(athletes, "Shelly-Ann Fraser-Pryce");
        treeModel.append_item(athletes, "Allyson Felix");
        treeModel.append_item(athletes, "Sanya Richards-Ross");
        treeModel.append_item(athletes, "Caster Semenya");
        treeModel.append_item(athletes, "Maryam Yusuf Jamal");
        treeModel.append_item(athletes, "Meseret Defar Tola");
        treeModel.append_item(athletes, "Tirunesh Dibaba Kenene");

        my_item_tree_presentation_model itpm1{ treeModel };
        my_item_tree_presentation_model itpm2{ treeModel, true };

        window.treeView1.set_model(treeModel);
        window.treeView1.set_presentation_model(itpm1);
        window.treeView2.set_model(treeModel);
        window.treeView2.set_presentation_model(itpm2);

        window.checkTableViewsCheckable.checked([&]() { ipm1.set_column_checkable(0, true); ipm2.set_column_checkable(0, true); ipm1.set_column_checkable(1, true); ipm2.set_column_checkable(1, true); itpm1.set_column_checkable(0, true); itpm2.set_column_checkable(0, true); });
        window.checkTableViewsCheckable.unchecked([&]() { ipm1.set_column_checkable(0, false); ipm2.set_column_checkable(0, false); ipm1.set_column_checkable(1, false); ipm2.set_column_checkable(1, false); itpm1.set_column_checkable(0, false); itpm2.set_column_checkable(0, false); });
        window.checkTableViewsCheckableTriState.checked([&]() { ipm1.set_column_tri_state_checkable(0, true); ipm1.set_column_tri_state_checkable(1, true); ipm2.set_column_tri_state_checkable(0, true); ipm2.set_column_tri_state_checkable(1, true); itpm1.set_column_tri_state_checkable(0, true); itpm2.set_column_tri_state_checkable(0, true); });
        window.checkTableViewsCheckableTriState.unchecked([&]() { ipm1.set_column_tri_state_checkable(0, false); ipm1.set_column_tri_state_checkable(1, false); ipm2.set_column_tri_state_checkable(0, false); ipm2.set_column_tri_state_checkable(1, false); itpm1.set_column_tri_state_checkable(0, false); itpm2.set_column_tri_state_checkable(0, false); });
        window.checkColumn5ReadOnly.checked([&]() { ipm1.set_column_read_only(5, true); ipm2.set_column_read_only(5, true); update_column5_heading(true, window.checkColumn5Unselectable.is_checked()); });
        window.checkColumn5ReadOnly.unchecked([&]() { ipm1.set_column_read_only(5, false); ipm2.set_column_read_only(5, false); update_column5_heading(false, window.checkColumn5Unselectable.is_checked()); });
        window.checkColumn5Unselectable.checked([&]() { ipm1.set_column_selectable(5, false); ipm2.set_column_selectable(5, false); update_column5_heading(window.checkColumn5ReadOnly.is_checked(), true); });
        window.checkColumn5Unselectable.unchecked([&]() { ipm1.set_column_selectable(5, true); ipm2.set_column_selectable(5, true); update_column5_heading(window.checkColumn5ReadOnly.is_checked(), false); });

        window.checkUpperTableViewImages.checked([&] { for (std::uint32_t c = 0u; c <= 6u; c += 2u) ipm1.set_column_image_size(c, ng::size{ 16_dip }); itpm1.set_column_image_size(0, ng::size{ 16_dip }); });
        window.checkUpperTableViewImages.unchecked([&] { for (std::uint32_t c = 0u; c <= 6u; c += 2u) ipm1.set_column_image_size(c, {}); itpm1.set_column_image_size(0, {}); });
        window.radioUpperTableViewMonochrome.checked([&] { ipm1.set_color_role({}); window.tableView1.update(); itpm1.set_color_role({}); window.treeView1.update(); });
        window.radioUpperTableViewColoredText.checked([&] { ipm1.set_color_role(ng::color_role::Text); window.tableView1.update(); itpm1.set_color_role(ng::color_role::Text); window.treeView1.update(); });
        window.radioUpperTableViewColoredCells.checked([&] { ipm1.set_color_role(ng::color_role::Background); window.tableView1.update(); itpm1.set_color_role(ng::color_role::Background); window.treeView1.update(); });
        window.checkLowerTableViewImages.checked([&] { for (std::uint32_t c = 0u; c <= 6u; c += 2u) ipm2.set_column_image_size(c, ng::size{ 16_dip }); itpm2.set_column_image_size(0, ng::size{ 16_dip }); });
        window.checkLowerTableViewImages.unchecked([&] { for (std::uint32_t c = 0u; c <= 6u; c += 2u) ipm2.set_column_image_size(c, {}); itpm2.set_column_image_size(0, {}); });
        window.radioLowerTableViewMonochrome.checked([&] { ipm2.set_color_role({}); window.tableView2.update(); itpm2.set_color_role({}); window.treeView2.update(); });
        window.radioLowerTableViewColoredText.checked([&] { ipm2.set_color_role(ng::color_role::Text); window.tableView2.update(); itpm2.set_color_role(ng::color_role::Text); window.treeView2.update(); });
        window.radioLowerTableViewColoredCells.checked([&] { ipm2.set_color_role(ng::color_role::Background); window.tableView2.update(); itpm2.set_color_role(ng::color_role::Background); window.treeView2.update(); });

        ng::basic_item_model<ng::easing> easingItemModelUpperTableView;
        window.dropListEasingUpperTableView.SelectionChanged([&](const ng::optional_item_model_index& aIndex) 
        { 
            tableView1.vertical_scrollbar().set_transition(easingItemModelUpperTableView.item(*aIndex), 0.75); 
        });
        for (auto i = 0; i < ng::standard_easings().size(); ++i)
            easingItemModelUpperTableView.insert_item(easingItemModelUpperTableView.end(), ng::standard_easings()[i], ng::to_string(ng::standard_easings()[i]));
        easing_item_presentation_model easingPresentationModelUpperTableView{ window.dropListEasingUpperTableView, easingItemModelUpperTableView, false };
        window.dropListEasingUpperTableView.set_size_policy(ng::size_constraint::Minimum);
        window.dropListEasingUpperTableView.set_model(easingItemModelUpperTableView);
        window.dropListEasingUpperTableView.set_presentation_model(easingPresentationModelUpperTableView);
        window.dropListEasingUpperTableView.selection_model().set_current_index(ng::item_presentation_model_index{ ng::standard_easing_index(ng::easing::One) });
        window.dropListEasingUpperTableView.accept_selection();

        ng::basic_item_model<ng::easing> easingItemModelLowerTableView;
        window.dropListEasingLowerTableView.SelectionChanged([&](const ng::optional_item_model_index& aIndex)
        {
            tableView2.vertical_scrollbar().set_transition(easingItemModelLowerTableView.item(*aIndex), 0.75);
        });
        for (auto i = 0; i < ng::standard_easings().size(); ++i)
            easingItemModelLowerTableView.insert_item(easingItemModelLowerTableView.end(), ng::standard_easings()[i], ng::to_string(ng::standard_easings()[i]));
        easing_item_presentation_model easingPresentationModelLowerTableView{ window.dropListEasingLowerTableView, easingItemModelLowerTableView, false };
        window.dropListEasingLowerTableView.set_size_policy(ng::size_constraint::Minimum);
        window.dropListEasingLowerTableView.set_model(easingItemModelLowerTableView);
        window.dropListEasingLowerTableView.set_presentation_model(easingPresentationModelLowerTableView);
        window.dropListEasingLowerTableView.selection_model().set_current_index(ng::item_presentation_model_index{ ng::standard_easing_index(ng::easing::One) });
        window.dropListEasingLowerTableView.accept_selection();

        window.radioNoTableViewSelection.checked([&]() { window.tableView1.selection_model().set_mode(ng::item_selection_mode::NoSelection); window.tableView2.selection_model().set_mode(ng::item_selection_mode::NoSelection); });
        window.radioSingleTableViewSelection.checked([&]() { window.tableView1.selection_model().set_mode(ng::item_selection_mode::SingleSelection); window.tableView2.selection_model().set_mode(ng::item_selection_mode::SingleSelection); });
        window.radioMultipleTableViewSelection.checked([&]() { window.tableView1.selection_model().set_mode(ng::item_selection_mode::MultipleSelection); window.tableView2.selection_model().set_mode(ng::item_selection_mode::MultipleSelection); });
        window.radioExtendedTableViewSelection.checked([&]() { window.tableView1.selection_model().set_mode(ng::item_selection_mode::ExtendedSelection); window.tableView2.selection_model().set_mode(ng::item_selection_mode::ExtendedSelection); });

        window.radioSingleTableViewSelection.check();

        tableView1.selection_model().current_index_changed([&](const ng::optional_item_presentation_model_index& aCurrentIndex, const ng::optional_item_presentation_model_index&)
        {
            if (aCurrentIndex)
            {
                auto const modelIndex = tableView1.presentation_model().to_item_model_index(*aCurrentIndex);
                tableView2.selection_model().set_current_index(tableView2.presentation_model().from_item_model_index(modelIndex));
            }
        });

        tableView2.selection_model().current_index_changed([&](const ng::optional_item_presentation_model_index& aCurrentIndex, const ng::optional_item_presentation_model_index&)
        {
            if (aCurrentIndex)
            {
                auto const modelIndex = tableView2.presentation_model().to_item_model_index(*aCurrentIndex);
                tableView1.selection_model().set_current_index(tableView1.presentation_model().from_item_model_index(modelIndex));
            }
        });

        ng::service<ng::i_window_manager>().restore_mouse_cursor(window);

        // every way a text_widget can deal with not being given the width its text wants; the pane
        // they are in is what gives it to them, so dragging the splitter is what cuts the text off
        {
            ng::string const sampleText{ "The quick brown fox jumps over the lazy dog" };

            struct cutoff_variant { std::string flags; ng::text_widget_flags value; std::string does; };
            std::vector<cutoff_variant> const cutoffVariants
            {
                { "None", ng::text_widget_flags::None,
                    "no truncation: the widget keeps the width of its text, maximum size or not" },
                { "CutOff", ng::text_widget_flags::CutOff,
                    "the text is simply clipped at the widget's edge" },
                { "UseEllipsis", ng::text_widget_flags::UseEllipsis,
                    "the text ends with an ellipsis at the widget's edge" },
                { "UseFade", ng::text_widget_flags::UseFade,
                    "the text fades out at whichever of the widget's edges it runs past" }
            };

            struct alignment_variant { std::string name; ng::alignment value; };
            std::vector<alignment_variant> const alignmentVariants
            {
                { "left aligned, so it runs past the right edge", ng::alignment::Left },
                { "centered, so it runs past both edges", ng::alignment::Center },
                { "right aligned, so it runs past the left edge", ng::alignment::Right }
            };

            auto const sampleFormat = ng::text_format{
                ng::gradient{ ng::color::Yellow, ng::color::Blue, ng::gradient_direction::Vertical },
                ng::text_effect{ ng::text_effect_type::Outline, ng::color::Black, 2.0_dip } };
            auto const sampleFont = ng::service<ng::i_app>().current_style().font().
                with_size(16.0).with_style(ng::font_style::Bold).with_outline(ng::stroke{ 2.0_dip });

            auto& splitter = window.layoutTextWidgetCutoffs.emplace<ng::splitter>();
            auto& testPane = splitter.layout().emplace<ng::group_box>(std::string{ "Drag the splitter" });
            testPane.set_size_policy(ng::size_constraint::Expanding);
            testPane.set_stretch_content_to_title_width(true);
            auto& testLayout = testPane.item_layout();
            auto& sparePane = splitter.layout().emplace<ng::group_box>(std::string{ "Spare room" });
            sparePane.set_size_policy(ng::size_constraint::Expanding);
            sparePane.set_stretch_content_to_title_width(true);

            {
                auto& caption = testLayout.emplace<ng::text_widget>(
                    ng::string{ "The text as it is, with no flags set:" },
                    ng::text_widget_type::SingleLine, ng::text_widget_flags::CutOff);
                caption.set_alignment(ng::alignment::Left | ng::alignment::VCenter);
                caption.set_size_policy(ng::size_constraint::Expanding);
                auto& row = testLayout.emplace<ng::horizontal_layout>();
                auto& whole = row.emplace<ng::text_widget>(sampleText, ng::text_widget_type::SingleLine);
                whole.set_alignment(ng::alignment::Left | ng::alignment::VCenter);
                whole.set_font(sampleFont);
                whole.set_text_format(sampleFormat);
                row.emplace<ng::horizontal_spacer>();
            }

            for (auto const& cutoffVariant : cutoffVariants)
            {
                auto& heading = testLayout.emplace<ng::text_widget>(
                    ng::string{ "text_widget_flags::" + cutoffVariant.flags + " -- " + cutoffVariant.does },
                    ng::text_widget_type::SingleLine, ng::text_widget_flags::CutOff);
                heading.set_font(heading.font().with_style(ng::font_style::Bold));
                heading.set_alignment(ng::alignment::Left | ng::alignment::VCenter);
                heading.set_size_policy(ng::size_constraint::Expanding);

                for (auto const& alignmentVariant : alignmentVariants)
                {
                    auto& caption = testLayout.emplace<ng::text_widget>(
                        ng::string{ alignmentVariant.name + ":" },
                        ng::text_widget_type::SingleLine, ng::text_widget_flags::CutOff);
                    caption.set_alignment(ng::alignment::Left | ng::alignment::VCenter);
                    caption.set_size_policy(ng::size_constraint::Expanding);
                    auto& row = testLayout.emplace<ng::horizontal_layout>();
                    auto& truncated = row.emplace<ng::text_widget>(
                        sampleText, ng::text_widget_type::SingleLine, cutoffVariant.value);
                    truncated.set_alignment(alignmentVariant.value | ng::alignment::VCenter);
                    truncated.set_font(sampleFont);
                    // a vertical gradient with a black outline: the fade is horizontal and the outline
                    // is a color, so this is the text keeping its own ink, geometry and effects while
                    // the fade contributes nothing but alpha
                    truncated.set_text_format(sampleFormat);
                    // Expanding, otherwise the layout gives these their minimum size, which these
                    // flags deliberately make tiny, rather than the width the window has to give
                    truncated.set_size_policy(ng::size_constraint::Expanding);
                    row.emplace<ng::horizontal_spacer>();
                }
            }

            testLayout.emplace<ng::vertical_spacer>();
        }

        window.layoutLots.set_padding(ng::padding{});

        auto add_lots = [&]()
        {
#ifdef NDEBUG
            for (int i = 0; i < 200; ++i)
#else
            for (int i = 0; i < 20; ++i)
#endif
            {
                auto& layout = window.layoutLots.emplace<ng::horizontal_layout>();
                layout.set_padding(ng::padding{});
                for (int j = 1; j <= 5; ++j)
                {
                    int const buttonIndex = i * 5 + j;
                    auto& button = layout.emplace<ng::push_button>(std::to_string(buttonIndex));
                    switch (buttonIndex)
                    {
                    case 6:
                        button.set_style_sheet(
                            R"(
                            .button {
                                background-color: #04AA6D; /* Green */
                                border: none;
                                color: white;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 7:
                        button.set_style_sheet(
                            R"(
                            .button {
                                background-color: #04AA6D; /* Green */
                                border-radius: 20px;
                                border: none;
                                color: white;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 8:
                        button.set_style_sheet(
                            R"(
                            .button {
                                background-color: #04AA6D; /* Green */
                                border-radius: 20px 40px;
                                border: none;
                                color: white;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 9:
                        button.set_style_sheet(
                            R"(
                            .button {
                                background-color: #04AA6D; /* Green */
                                border-radius: 20px 40px 60px;
                                border: none;
                                color: white;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 10:
                        button.set_style_sheet(
                            R"(
                            .button {
                                background-color: #04AA6D; /* Green */
                                border-radius: 20px 40px 60px 160px;
                                border: none;
                                color: white;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 11:
                        button.set_style_sheet(
                            R"(
                            .button {
                                background-color: #04AA6D; /* Green */
                                border-radius: 70% 30% 30% 70% / 60% 40% 60% 40%;
                                border: none;
                                color: white;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 12:
                        button.set_style_sheet(
                            R"(
                            .button {
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 13:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 14:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 15:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px 60px;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 16:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px 60px 160px;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 17:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 70% 30% 30% 70% / 60% 40% 60% 40%;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 18:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border: #FFFF00 1px dotted;
                                border-style: solid;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 19:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px;
                                border: #FFFF00 8px solid;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 20:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px;
                                border: #FFFF00 8px solid;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 21:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px 60px;
                                border: #FFFF00 8px solid;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 22:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px 60px 160px;
                                border: #FFFF00 8px solid;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 23:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 70% 30% 30% 70% / 60% 40% 60% 40%;
                                border: #FFFF00 8px solid;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 24:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border: #0000FF 8px dotted;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 25:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px;
                                border: #0000FF 8px dotted;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 26:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px;
                                border: #0000FF 8px dotted;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 27:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px 60px;
                                border: #0000FF 8px dotted;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 28:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 20px 40px 60px 160px;
                                border: #0000FF 8px dotted;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    case 29:
                        button.set_style_sheet(
                            R"(
                            .button {
                                border-radius: 70% 30% 30% 70% / 60% 40% 60% 40%;
                                border: #0000FF 8px dotted;
                                padding: 50px;
                                text-align: center;
                                text-decoration: none;
                                display: inline-block;
                                font-size: 16px;
                                })"_s);
                        break;
                    }
                }
            }
        };

        auto& layoutAddLots = window.layoutLots.emplace<ng::horizontal_layout>();
        layoutAddLots.set_padding(ng::padding{});
        auto& buttonAddLots = layoutAddLots.emplace<ng::push_button>("Add lots of buttons...");
        buttonAddLots.set_size_policy(ng::size_constraint::Minimum);
        buttonAddLots.clicked([&](){ add_lots(); });
        layoutAddLots.emplace<ng::horizontal_spacer>();

        ng::image hash(":/test/resources/channel_32.png");
        for (std::uint32_t i = 0; i < 9; ++i)
        {
            auto hashWidget = ng::make_ref<ng::image_widget>(hash, ng::aspect_ratio::Keep, static_cast<ng::cardinal>(i));
            hashWidget->set_size_policy(ng::size_constraint::Expanding);
            hashWidget->set_background_color(i % 2 == 0 ? ng::color::Black : ng::color::White);
            window.gridLayoutImages.add_item_at_position(i / 3, i % 3, hashWidget);
        }
        ng::image smallHash(":/test/resources/channel.png");

        bool gameCreated = false;
        ng::game::i_ecs* gameEcs = nullptr;
        window.pageGame.VisibilityChanged([&]()
        {
            if (window.pageGame.visible() && !gameCreated)
            {
                auto& ecs = create_game(window.layoutGame);
                gameEcs = &ecs;
                auto& worldClock = ecs.shared_component<ng::game::clock>()[0];
                window.sliderBoxTimestep.ValueChanged([&]() 
                { 
                    worldClock.timestep = ng::game::chrono::to_flicks(window.sliderBoxTimestep.value()).count();
                });
                window.sliderBoxTimestepGrowth.ValueChanged([&]() 
                { 
                    worldClock.timestepGrowth = window.sliderBoxTimestepGrowth.value();
                });
                window.sliderBoxMaximumTimestep.ValueChanged([&]() 
                { 
                    worldClock.maximumTimestep = ng::game::chrono::to_flicks(window.sliderBoxMaximumTimestep.value()).count();
                });
                window.sliderBoxYieldAfter.ValueChanged([&]()
                {
                    ecs.system<ng::game::simple_physics_2d>().yield_after(std::chrono::duration<double, std::milli>{window.sliderBoxYieldAfter.value() });
                });
                window.checkCollisions.set_checked(true);
                window.checkCollisions.Toggled([&]()
                {
                    if (window.checkCollisions.is_checked())
                        ecs.system<ng::game::collision_detector_2d>().resume();
                    else
                        ecs.system<ng::game::collision_detector_2d>().pause();
                });
                gameCreated = true;
            }
        });

        // Scene Graph (3D): an orrery as a 3D glTF compatible scene graph
        struct orrery
        {
            ng::scene_graph::index sun = ng::scene_graph::invalid_index;
            ng::scene_graph::index planetOrbit = ng::scene_graph::invalid_index;
            ng::scene_graph::index planet = ng::scene_graph::invalid_index;
            ng::scene_graph::index moonOrbit = ng::scene_graph::invalid_index;
            ng::scene_graph::index moon = ng::scene_graph::invalid_index;
            ng::scene_graph::index lantern = ng::scene_graph::invalid_index;
        };
        auto sceneGraph3D = std::make_shared<ng::scene_graph_3d>();
        orrery orrery3D;
        ng::scene_graph::index orreryRoot3D = ng::scene_graph::invalid_index;
        {
            auto& g = *sceneGraph3D;
            auto const groundMesh = g.add_box(ng::vec3{ 16.0, 0.2, 16.0 }, ng::color::DarkSlateGray, "ground");
            auto const planetMesh = g.add_box(ng::vec3{ 1.0, 1.0, 1.0 }, 
                { ng::color::Red, ng::color::Green, ng::color::Blue, ng::color::Yellow, ng::color::Cyan, ng::color::Magenta }, "planet");
            auto const moonMesh = g.add_box(ng::vec3{ 0.4, 0.4, 0.4 }, ng::color::LightGray, "moon");
            // the moon is a lamp: emissive, and the canvas's point light (see orrery_lamp)
            g.material(g.mesh(moonMesh).primitive(0u).material()).set_emissive_factor(ng::vec3{ 1.0, 0.85, 0.55 });
            auto const root = g.add_node("root", ng::vec3{});
            orreryRoot3D = root;
            g.add_node("ground", ng::vec3{ 0.0, -2.0, 0.0 }, ng::vec4{ 0.0, 0.0, 0.0, 1.0 }, ng::vec3{ 1.0, 1.0, 1.0 }, root, groundMesh);
            // the sun: the neoGFX logo extruded into a solid (resources/neoGFX.glb, an embedded resource; chrome "neo", red "GFX")
            orrery3D.sun = g.add_node("sun", ng::vec3{}, ng::vec4{ 0.0, 0.0, 0.0, 1.0 }, ng::vec3{ 1.0, 1.0, 1.0 }, root);
            {
                auto const logoModel = ng::service<ng::i_resource_manager>().load_resource(std::string{ ":/test/resources/neoGFX.glb" });
                std::istringstream logoInput{ std::string{ static_cast<char const*>(logoModel->cdata()), logoModel->size() } };
                ng::file::gltf logo{ logoInput };
                g.append(logo.model(), orrery3D.sun);
            }
            orrery3D.planetOrbit = g.add_node("planet orbit", ng::vec3{}, ng::vec4{ 0.0, 0.0, 0.0, 1.0 }, ng::vec3{ 1.0, 1.0, 1.0 }, root);
            orrery3D.planet = g.add_node("planet", ng::vec3{ 5.0, 0.0, 0.0 }, ng::vec4{ 0.0, 0.0, 0.0, 1.0 }, ng::vec3{ 1.0, 1.0, 1.0 }, orrery3D.planetOrbit, planetMesh);
            orrery3D.moonOrbit = g.add_node("moon orbit", ng::vec3{}, ng::vec4{ 0.0, 0.0, 0.0, 1.0 }, ng::vec3{ 1.0, 1.0, 1.0 }, orrery3D.planet);
            orrery3D.moon = g.add_node("moon", ng::vec3{ 1.5, 0.0, 0.0 }, ng::vec4{ 0.0, 0.0, 0.0, 1.0 }, ng::vec3{ 1.0, 1.0, 1.0 }, orrery3D.moonOrbit, moonMesh);
            // a second (cool) lamp circling above the sun
            auto const lanternMesh = g.add_box(ng::vec3{ 0.3, 0.3, 0.3 }, ng::color::AliceBlue, "lantern");
            g.material(g.mesh(lanternMesh).primitive(0u).material()).set_emissive_factor(ng::vec3{ 0.55, 0.75, 1.0 });
            orrery3D.lantern = g.add_node("lantern", ng::vec3{ 3.0, 2.5, 0.0 }, ng::vec4{ 0.0, 0.0, 0.0, 1.0 }, ng::vec3{ 1.0, 1.0, 1.0 }, root, lanternMesh);
            ng::vec3 const eye{ 0.0, 8.0, 17.0 };
            auto const camera = g.add_node("camera", eye, ng::scene_graph_3d::look_at(eye, ng::vec3{}));
            g.node(camera).set_camera(g.add_perspective_camera(ng::to_rad(45.0), 0.1, 100.0, "camera"));
            g.add_scene("orrery", { root, camera });
        }

        // glTF sample models (Khronos glTF Sample Assets; not distributed with neoGFX, see each model's LICENSE.md there)
        // downloaded when the Scene Graph tab is first shown and appended around the 3D orrery as a test of
        // scene_graph_model::append: each on its own node, standing on the ground
        struct sample_model
        {
            char const* name;
            ng::vec3 position;
            ng::scalar scale;
            bool spin = false; // rotates about the y axis (like the sun) as the orrery is animated
        };
        std::vector<sample_model> const sampleModels{
            { "Duck", ng::vec3{ -5.5, -1.9 - 0.1 * 1.5, 5.5 }, 1.5 },
            { "CesiumMan", ng::vec3{ 5.5, -1.9, 5.5 }, 1.5 },
            { "BoxAnimated", ng::vec3{ -5.5, -1.9 + 0.5, -5.5 }, 1.0 },
            { "BoxTextured", ng::vec3{ 5.5, -1.9 + 0.75, -5.5 }, 1.5 },
            // all of the glTF metallic-roughness textures (base colour, metallic-roughness, normal, occlusion and emissive): see
            // the PBR check box (scene_graph_canvas::set_lighting_model); spinning, hovering at the front: at this scale it is
            // 2.5 tall and 1.66 in radius about y, so it stays above the moon (which can reach 6.85 from the sun horizontally
            // and 1.85 up) and below the default camera's line of sight to the sun
            { "DamagedHelmet", ng::vec3{ 0.0, 2.2, 8.7 }, 1.4, true } };
        std::vector<std::unique_ptr<neolib::http>> sampleDownloads;
        std::map<std::string, std::string> sampleStatus;
        auto show_sample_status = [&]()
        {
            std::string text = "Sample models:";
            for (auto const& sample : sampleModels)
                text += std::string{ " " } + sample.name + " (" + sampleStatus[sample.name] + ")";
            window.labelSceneGraphStatus.set_text(ng::string{ text });
        };
        // the appended sample models' own animations (e.g. Cesium Man walking), played as the orrery is animated
        std::vector<ng::scene_graph::animation_player> sampleAnimations;
        // the nodes of the spinning sample models
        std::vector<ng::scene_graph::index> sampleSpinners;
        auto download_sample_models = [&]()
        {
            for (auto const& sample : sampleModels)
            {
                auto& download = *sampleDownloads.emplace_back(std::make_unique<neolib::http>(app.thread()));
                sampleStatus[sample.name] = "downloading";
                download.Completed([&sceneGraph3D, &orreryRoot3D, &sampleAnimations, &sampleSpinners, &sampleStatus, &show_sample_status, &download, sample]()
                {
                    try
                    {
                        std::istringstream input{ std::string{ download.body().begin(), download.body().end() } };
                        ng::file::gltf model{ input };
                        auto& g = *sceneGraph3D;
                        auto holder = g.add_node(std::string{ sample.name }, sample.position, ng::vec4{ 0.0, 0.0, 0.0, 1.0 },
                            ng::vec3{ sample.scale, sample.scale, sample.scale }, orreryRoot3D);
                        if (sample.spin)
                        {
                            holder = g.add_node(std::string{ sample.name } + " spin", ng::vec3{}, ng::vec4{ 0.0, 0.0, 0.0, 1.0 },
                                ng::vec3{ 1.0, 1.0, 1.0 }, holder);
                            sampleSpinners.push_back(holder);
                        }
                        auto const firstAnimation = g.animation_count();
                        g.append(model.model(), holder);
                        for (auto animation = firstAnimation; animation < g.animation_count(); ++animation)
                            sampleAnimations.emplace_back(g, animation);
                        sampleStatus[sample.name] = "loaded, " + std::to_string(download.body().size()) + " bytes";
                    }
                    catch (std::exception const& e)
                    {
                        sampleStatus[sample.name] = std::string{ "load failed: " } + e.what();
                        ng::service<ng::debug::logger>() << "Failed to load sample model " << sample.name << ": " << e.what() << std::endl;
                    }
                    show_sample_status();
                });
                download.Failure([&sampleStatus, &show_sample_status, &download, sample]()
                {
                    sampleStatus[sample.name] = download.status_code() != 0 ?
                        "download failed: " + download.response_status() : std::string{ "download failed: no response" };
                    ng::service<ng::debug::logger>() << "Failed to download sample model " << sample.name << " (" << download.response_status() << ")" << std::endl;
                    show_sample_status();
                });
                download.request(std::string{ "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/" } +
                    sample.name + "/glTF-Binary/" + sample.name + ".glb");
            }
            show_sample_status();
        };

        ng::scene_graph_canvas* sceneGraphCanvas = nullptr;
        // the 3D orrery's moon and lantern light the scene (warm and cool point lights, casting shadows; their own meshes, within
        // the given sizes, don't)
        auto orrery_lamp = [&]()
        {
            if (!sceneGraphCanvas)
                return;
            sceneGraphCanvas->clear_point_lights();
            if (sceneGraphCanvas->has_graph() && &sceneGraphCanvas->graph() == sceneGraph3D.get())
            {
                sceneGraphCanvas->add_point_light(orrery3D.moon, ng::vec3{ 1.0, 0.85, 0.6 } * 25.0, 0.0, true, 0.35);
                sceneGraphCanvas->add_point_light(orrery3D.lantern, ng::vec3{ 0.55, 0.75, 1.0 } * 15.0, 0.0, true, 0.27);
            }
        };
        std::optional<ng::widget_timer> sceneGraphAnimator;
        auto const sceneGraphStart = std::chrono::steady_clock::now();
        auto animate_orrery = [&]()
        {
            if (!sceneGraphCanvas || !window.checkSceneGraphAnimate.is_checked())
                return;
            double const t = std::chrono::duration<double>(std::chrono::steady_clock::now() - sceneGraphStart).count();
            if (&sceneGraphCanvas->graph() == sceneGraph3D.get())
            {
                auto& g = *sceneGraph3D;
                ng::vec3 const yAxis{ 0.0, 1.0, 0.0 };
                g.set_transform(orrery3D.sun, ng::vec3{}, ng::scene_graph_3d::axis_angle(yAxis, t * 0.5));
                g.set_transform(orrery3D.planetOrbit, ng::vec3{}, ng::scene_graph_3d::axis_angle(yAxis, t * 0.8));
                g.set_transform(orrery3D.planet, ng::vec3{ 5.0, 0.0, 0.0 }, ng::scene_graph_3d::multiply(
                    ng::scene_graph_3d::axis_angle(yAxis, t * 2.0), ng::scene_graph_3d::axis_angle(ng::vec3{ 1.0, 0.0, 0.0 }, t)));
                g.set_transform(orrery3D.moonOrbit, ng::vec3{}, ng::scene_graph_3d::axis_angle(ng::vec3{ 0.0, 1.0, 0.3 }, t * 3.0));
                g.set_transform(orrery3D.moon, ng::vec3{ 1.5, 0.0, 0.0 });
                g.set_transform(orrery3D.lantern, ng::vec3{ 3.0 * std::cos(-t * 0.7), 2.5, 3.0 * std::sin(-t * 0.7) });
                for (auto& player : sampleAnimations)
                    player.apply(player.duration() > 0.0 ? std::fmod(t, player.duration()) : 0.0);
                for (auto spinner : sampleSpinners)
                    g.set_transform(spinner, ng::vec3{}, ng::scene_graph_3d::axis_angle(yAxis, t * 0.6));
            }
            else
                return; // a loaded scene graph: nothing to animate here (its own glTF animation is played by the canvas)
        };
        // the loaded environment (kept for the background texture)
        ng::size_u32 environmentExtents;
        std::vector<float> environmentPixels;
        auto update_scene_background = [&]()
        {
            auto& pbrShader = ng::service<ng::i_rendering_engine>().default_shader_program().pbr_shader();
            bool const ownTexture = window.checkSceneGraphBackgroundTexture.is_checked();
            if (ownTexture && !environmentPixels.empty())
            {
                if (pbrShader.background_texture() == nullptr)
                    pbrShader.set_background_texture(environmentExtents, environmentPixels.data());
            }
            else
                pbrShader.clear_background_texture();
            if (sceneGraphCanvas)
                sceneGraphCanvas->set_environment_background(window.checkSceneGraphBackground.is_checked() ?
                    std::optional<ng::pbr_background_source>{ ownTexture ? ng::pbr_background_source::Texture : ng::pbr_background_source::Prefiltered } :
                    std::nullopt, window.sliderSceneGraphBackgroundBlur.value());
        };
        window.pageSceneGraph.VisibilityChanged([&]()
        {
            if (window.pageSceneGraph.visible() && !sceneGraphCanvas)
            {
                sceneGraphCanvas = &window.layoutSceneGraph.add(ng::make_ref<ng::scene_graph_canvas>());
                sceneGraphCanvas->set_background_color(ng::color::Black);
                sceneGraphCanvas->set_graph(sceneGraph3D);
                orrery_lamp();
                download_sample_models();
                window.checkSceneGraphAnimate.check();
                window.checkSceneGraphLighting.check();
                window.checkSceneGraphShadows.check();
                sceneGraphCanvas->set_shadows(true);
                window.checkSceneGraphBackground.check();
                window.checkSceneGraphBackgroundTexture.check();
                update_scene_background();
                // the orrery is posed as each frame is rendered; the timer just requests frames
                sceneGraphCanvas->Animating([&]() { animate_orrery(); });
                sceneGraphAnimator.emplace(window.pageSceneGraph, [&](ng::widget_timer& aTimer)
                {
                    aTimer.again();
                    if (window.pageSceneGraph.visible() && window.checkSceneGraphAnimate.is_checked() && sceneGraphCanvas->has_graph() &&
                        &sceneGraphCanvas->graph() == sceneGraph3D.get())
                        sceneGraphCanvas->update();
                }, std::chrono::milliseconds{ 8 });
            }
        });
        window.checkSceneGraphAnimate.Toggled([&]()
        {
            if (sceneGraphCanvas)
                sceneGraphCanvas->set_animation_paused(!window.checkSceneGraphAnimate.is_checked());
        });
        window.checkSceneGraphLighting.Toggled([&]()
        {
            if (sceneGraphCanvas)
                sceneGraphCanvas->set_lighting(window.checkSceneGraphLighting.is_checked());
        });
        window.checkSceneGraphShadows.Toggled([&]()
        {
            if (sceneGraphCanvas)
                sceneGraphCanvas->set_shadows(window.checkSceneGraphShadows.is_checked());
        });
        window.checkSceneGraphBackground.Toggled([&]() { update_scene_background(); });
        window.checkSceneGraphBackgroundTexture.Toggled([&]() { update_scene_background(); });
        window.sliderSceneGraphBackgroundBlur.ValueChanged([&]() { update_scene_background(); });
        window.checkSceneGraphPbr.Toggled([&]()
        {
            if (sceneGraphCanvas)
                sceneGraphCanvas->set_lighting_model(window.checkSceneGraphPbr.is_checked() ?
                    ng::scene_lighting::PhysicallyBased : ng::scene_lighting::PerVertex);
        });
        window.buttonSceneGraphSave.Clicked([&]()
        {
            if (!sceneGraphCanvas || !sceneGraphCanvas->has_graph())
                return;
            auto const path = ng::save_file_dialog(window, ng::file_dialog_spec{ "Save Scene Graph", {}, { "*.gltf", "*.glb" }, "glTF Files" });
            if (!path)
                return;
            try
            {
                ng::file::gltf::write(sceneGraphCanvas->graph(), *path);
            }
            catch (std::exception const& e)
            {
                ng::message_box::error(window, "Save Scene Graph", ng::string{ e.what() });
            }
        });
        // Radiance RGBE (.hdr) panorama loading (for scene graph PBR environments): linear RGBA floats, row 0 at the top
        auto load_radiance_hdr = [](std::string const& aPath, ng::size_u32& aExtents, std::vector<float>& aPixels)
        {
            std::ifstream input{ aPath, std::ios::binary };
            if (!input)
                throw std::runtime_error{ "cannot open file" };
            std::string line;
            if (!std::getline(input, line) || line.rfind("#?", 0) != 0)
                throw std::runtime_error{ "not a Radiance HDR file" };
            while (std::getline(input, line) && !line.empty())
                if (line.rfind("FORMAT=", 0) == 0 && line != "FORMAT=32-bit_rle_rgbe")
                    throw std::runtime_error{ "unsupported format: " + line };
            std::string yAxis, xAxis;
            std::uint32_t height = 0u, width = 0u;
            if (!std::getline(input, line) || !(std::istringstream{ line } >> yAxis >> height >> xAxis >> width) ||
                yAxis != "-Y" || xAxis != "+X" || width == 0u || height == 0u)
                throw std::runtime_error{ "unsupported resolution: " + line };
            aExtents = ng::size_u32{ width, height };
            aPixels.resize(static_cast<std::size_t>(width) * height * 4u);
            std::vector<std::uint8_t> scanline(static_cast<std::size_t>(width) * 4u);
            auto const get = [&]() -> std::uint8_t
            {
                auto const c = input.get();
                if (c == std::char_traits<char>::eof())
                    throw std::runtime_error{ "truncated file" };
                return static_cast<std::uint8_t>(c);
            };
            for (std::uint32_t y = 0u; y < height; ++y)
            {
                std::uint8_t header[4] = { get(), get(), get(), get() };
                if (width >= 8u && width < 32768u && header[0] == 2u && header[1] == 2u && ((header[2] << 8u) | header[3]) == width)
                {
                    // run length encoded: each component in turn
                    for (std::uint32_t component = 0u; component < 4u; ++component)
                        for (std::uint32_t x = 0u; x < width;)
                        {
                            std::uint32_t count = get();
                            bool const run = count > 128u;
                            if (run)
                                count -= 128u;
                            if (count == 0u || x + count > width)
                                throw std::runtime_error{ "bad scanline" };
                            if (run)
                            {
                                auto const value = get();
                                for (; count != 0u; --count)
                                    scanline[(x++) * 4u + component] = value;
                            }
                            else
                                for (; count != 0u; --count)
                                    scanline[(x++) * 4u + component] = get();
                        }
                }
                else
                {
                    // flat
                    std::copy(std::begin(header), std::end(header), scanline.begin());
                    for (std::size_t i = 4u; i < scanline.size(); ++i)
                        scanline[i] = get();
                }
                for (std::uint32_t x = 0u; x < width; ++x)
                {
                    auto const* rgbe = &scanline[x * 4u];
                    float const scale = rgbe[3] != 0u ? std::ldexp(1.0f, static_cast<int>(rgbe[3]) - (128 + 8)) : 0.0f;
                    auto* pixel = &aPixels[(static_cast<std::size_t>(y) * width + x) * 4u];
                    pixel[0] = (static_cast<float>(rgbe[0]) + 0.5f) * scale;
                    pixel[1] = (static_cast<float>(rgbe[1]) + 0.5f) * scale;
                    pixel[2] = (static_cast<float>(rgbe[2]) + 0.5f) * scale;
                    pixel[3] = 1.0f;
                }
            }
        };
        window.buttonSceneGraphEnvironment.Clicked([&]()
        {
            auto const paths = ng::open_file_dialog(window, ng::file_dialog_spec{ "Load Environment", {}, { "*.hdr" }, "Radiance HDR Files" });
            if (!paths || paths->empty())
                return;
            try
            {
                ng::size_u32 extents;
                std::vector<float> pixels;
                load_radiance_hdr((*paths)[0], extents, pixels);
                // n.b. shared by all PBR drawing (the default shader program's)
                auto& pbrShader = ng::service<ng::i_rendering_engine>().default_shader_program().pbr_shader();
                pbrShader.set_environment(extents, pixels.data());
                environmentExtents = extents;
                environmentPixels = std::move(pixels);
                pbrShader.clear_background_texture();
                update_scene_background();
                window.checkSceneGraphPbr.check();
                if (sceneGraphCanvas)
                    sceneGraphCanvas->update();
            }
            catch (std::exception const& e)
            {
                ng::message_box::error(window, "Load Environment", ng::string{ e.what() });
            }
        });
        window.buttonSceneGraphLoad.Clicked([&]()
        {
            if (!sceneGraphCanvas)
                return;
            auto const paths = ng::open_file_dialog(window, ng::file_dialog_spec{ "Load Scene Graph", {}, { "*.gltf", "*.glb" }, "glTF Files" });
            if (!paths || paths->empty())
                return;
            try
            {
                ng::file::gltf loaded{ (*paths)[0] };
                sceneGraphCanvas->set_graph(loaded.shared_model());
                orrery_lamp();
                if (loaded.model().animation_count() > 0u)
                {
                    sceneGraphCanvas->play_animation(0u);
                    sceneGraphCanvas->set_animation_paused(!window.checkSceneGraphAnimate.is_checked());
                }
                if (!loaded.warnings().empty())
                {
                    std::string warnings;
                    for (auto const& w : loaded.warnings())
                        warnings += w + "\n";
                    ng::message_box::warning(window, "Load Scene Graph", ng::string{ "Some content was not loaded." }, ng::string{ warnings });
                }
            }
            catch (std::exception const& e)
            {
                ng::message_box::error(window, "Load Scene Graph", ng::string{ e.what() });
            }
        });

        // Scene Graph (2D): an electronic circuit on a grid of 48 dip square tiles, each tile a node whose mesh is a circuit symbol
        // generated from inline SVG (white on black). Clicking a switch toggles it; dragging a variable resistor (along it) changes its
        // resistance, moving its arrow (a child node). The circuit is solved (nodal analysis) for the LEDs' currents: their brightness.
        auto circuit = std::make_shared<ng::scene_graph_2d>();
        // symbols are drawn west to east (terminals at the middle of the west and east edges); tiles rotate them a quarter turn at a time.
        // Each is drawn on a black tile square: the tile's entity, so clicking anywhere on a tile picks it (see EntityClicked below)
        auto const symbol = [&](std::string const& aName, std::string const& aElements)
        {
            return circuit->add_svg_mesh(R"(<svg viewBox="0 0 32 32" fill="none" stroke="white" stroke-width="2">)"
                R"(<rect x="0" y="0" width="32" height="32" fill="black" stroke="none"/>)" + aElements + "</svg>", aName);
        };
        auto const blankSymbol = symbol("blank", {});
        auto const wireSymbol = symbol("wire", R"(<line x1="0" y1="16" x2="32" y2="16"/>)");
        auto const cornerSymbol = symbol("corner", R"(<polyline points="32,16 16,16 16,32"/>)");
        auto const teeSymbol = symbol("tee",
            R"(<line x1="0" y1="16" x2="32" y2="16"/><line x1="16" y1="16" x2="16" y2="32"/>)"
            R"(<circle cx="16" cy="16" r="3" fill="white" stroke="none"/>)");
        // negative terminal west, positive east
        auto const batterySymbol = symbol("battery",
            R"(<line x1="0" y1="16" x2="11" y2="16"/><line x1="13" y1="10" x2="13" y2="22" stroke-width="4"/>)"
            R"(<line x1="20" y1="5" x2="20" y2="27"/><line x1="20" y1="16" x2="32" y2="16"/>)"
            R"(<path d="M 25 6 H 29 M 27 4 V 8" stroke-width="1.5"/>)");
        std::string const resistorElements =
            R"(<line x1="0" y1="16" x2="6" y2="16"/><rect x="6" y="11" width="20" height="10"/><line x1="26" y1="16" x2="32" y2="16"/>)";
        auto const resistorSymbol = symbol("resistor", resistorElements);
        // a variable resistor's arrow: a child node of a resistor's tile, translated (along the resistor) by its setting
        auto const variableResistorArrow = circuit->add_svg_mesh(R"(<svg viewBox="0 0 32 32" fill="none" stroke="white" stroke-width="2">)"
            R"(<line x1="8.6" y1="26" x2="22" y2="7.8" stroke-width="1.5"/><polygon points="25.6,3 24.4,9.6 19.6,6" fill="white" stroke="none"/>)"
            "</svg>", "variable resistor arrow");
        // its travel (scene units) from setting 0 (least resistance) to 1
        ng::scalar const variableResistorTravel = 12.0 / 32.0;
        auto const variableResistorArrowPosition = [&](double aSetting)
        {
            return ng::vec2{ (aSetting - 0.5) * variableResistorTravel, 0.0 };
        };
        std::string const switchContacts =
            R"(<line x1="0" y1="16" x2="8" y2="16"/><line x1="24" y1="16" x2="32" y2="16"/>)"
            R"(<circle cx="10" cy="16" r="2.5" fill="white" stroke="none"/><circle cx="22" cy="16" r="2.5" fill="white" stroke="none"/>)";
        std::vector<ng::scene_graph::index> const switchSymbols{
            symbol("switch (open)", switchContacts + R"(<line x1="10" y1="16" x2="21" y2="8.5" stroke-linecap="round"/>)"),
            symbol("switch (closed)", switchContacts + R"(<line x1="10" y1="16" x2="23" y2="14" stroke-linecap="round"/>)") };
        // anode west, cathode east; lit: the diode filled and the light arrows in the LED's colour
        auto const ledSymbol = [&](std::string const& aName, std::string const& aFill, std::string const& aArrows)
        {
            return symbol(aName,
                R"(<line x1="0" y1="16" x2="10" y2="16"/><polygon points="10,9 10,23 21,16" fill=")" + aFill + R"("/>)"
                R"(<line x1="21" y1="9" x2="21" y2="23"/><line x1="21" y1="16" x2="32" y2="16"/>)"
                R"(<line x1="12" y1="7" x2="15.2" y2="3.8" stroke-width="1.5" stroke=")" + aArrows + R"("/>)"
                R"(<polygon points="18,1 16.6,5.2 13.8,2.4" stroke="none" fill=")" + aArrows + R"("/>)"
                R"(<line x1="16" y1="9" x2="19.2" y2="5.8" stroke-width="1.5" stroke=")" + aArrows + R"("/>)"
                R"(<polygon points="22,3 20.6,7.2 17.8,4.4" stroke="none" fill=")" + aArrows + R"("/>)");
        };
        // lit: the LED's colour is emitted at a brightness (a black base colour plus the colour as emission, so at full brightness it is
        // shown as it is), so it glows (see scene_graph_canvas::set_glow)
        auto const litLedSymbol = [&](std::string const& aName, std::string const& aColor, ng::scalar aBrightness)
        {
            auto const result = ledSymbol(aName, aColor, aColor);
            auto const linear = ng::color{ aColor }.to_linear();
            ng::vec3 const fullColor{ linear.red<ng::scalar>(), linear.green<ng::scalar>(), linear.blue<ng::scalar>() };
            for (auto const& primitive : circuit->mesh(result).primitives())
                if (primitive.has_material())
                {
                    auto& material = circuit->material(primitive.material());
                    auto const& base = material.pbr_metallic_roughness().base_color_factor();
                    if (std::abs(base.x - fullColor.x) + std::abs(base.y - fullColor.y) + std::abs(base.z - fullColor.z) < 1.0e-6)
                    {
                        material.pbr_metallic_roughness().set_base_color_factor(ng::vec4{ 0.0, 0.0, 0.0, base.w });
                        material.set_emissive_factor(fullColor * aBrightness);
                    }
                }
            return result;
        };
        // LED symbols by layout character: unlit, then lit at each brightness level (1 to ledBrightnessLevels)
        std::size_t const ledBrightnessLevels = 16u;
        auto const ledSymbolSet = [&](std::string const& aName, std::string const& aUnlitColor, std::string const& aColor)
        {
            std::vector<ng::scene_graph::index> result{ ledSymbol(aName + " LED (unlit)", aUnlitColor, "#404040") };
            for (std::size_t level = 1u; level <= ledBrightnessLevels; ++level)
                result.push_back(litLedSymbol(aName + " LED (lit " + std::to_string(level) + "/" + std::to_string(ledBrightnessLevels) + ")",
                    aColor, static_cast<ng::scalar>(level) / ledBrightnessLevels));
            return result;
        };
        std::map<char, std::vector<ng::scene_graph::index>> const ledSymbols{
            { 'r', ledSymbolSet("red", "#4C0A0A", "#FF2020") },
            { 'b', ledSymbolSet("blue", "#0C1C4C", "#3070FF") },
            { 'a', ledSymbolSet("amber", "#4C3300", "#FFB000") },
            { 'g', ledSymbolSet("green", "#0A4412", "#20E040") } };
        // the circuit, a tile per two characters (".." blank): the symbol (-: wire, c: corner, t: tee, B: battery, S: switch, R: resistor,
        // V: variable resistor, r/b/a/g: red/blue/amber/green LED) then its rotation (quarter turns anticlockwise)
        std::vector<std::string> const circuitLayout{
            ".. .. .. .. .. .. .. .. .. .. .. .. .. .. .. .. ..",
            ".. c0 -0 S0 -0 R0 V0 -0 t0 -0 -0 t0 -0 -0 c3 .. ..",
            ".. -1 .. .. .. .. .. .. S3 .. .. S3 .. .. S3 .. ..",
            ".. -1 .. .. .. .. .. .. R1 .. .. V1 .. .. R1 .. ..",
            ".. B1 .. .. .. .. .. .. -1 .. .. -1 .. c0 t2 c3 ..",
            ".. -1 .. .. .. .. .. .. r3 .. .. b3 .. a3 .. g3 ..",
            ".. -1 .. .. .. .. .. .. -1 .. .. -1 .. c1 t0 c2 ..",
            ".. c1 -0 -0 -0 -0 -0 -0 t2 -0 -0 t2 -0 -0 c2 .. ..",
            ".. .. .. .. .. .. .. .. .. .. .. .. .. .. .. .. .." };
        std::size_t const circuitRows = circuitLayout.size();
        std::size_t const circuitColumns = (circuitLayout[0].size() + 1u) / 3u;
        struct circuit_tile
        {
            char symbol;
            std::uint32_t rotation;
            std::size_t column;
            std::size_t row;
            ng::scene_graph::index node;
            std::vector<ng::scene_graph::index> meshes; // by state (switch: closed; LED: brightness level)
            std::size_t state = 0u;
            double setting = 0.5; // variable resistor: 0 (least resistance) to 1
            ng::scene_graph::index arrowNode = ng::scene_graph::invalid_index; // variable resistor
        };
        std::vector<circuit_tile> circuitTiles;
        {
            auto const root = circuit->add_node("circuit", ng::vec2{});
            for (std::size_t row = 0u; row < circuitRows; ++row)
                for (std::size_t column = 0u; column < circuitColumns; ++column)
                {
                    // a tile per scene unit, the grid centred on the origin (y up)
                    ng::vec2 const position{ column - (circuitColumns - 1u) / 2.0, (circuitRows - 1u) / 2.0 - row };
                    auto const code = circuitLayout[row].substr(column * 3u, 2u);
                    if (code == "..")
                    {
                        circuit->add_node(code, position, 0.0, ng::vec2{ 1.0, 1.0 }, root, blankSymbol);
                        continue;
                    }
                    circuit_tile tile{ code[0], static_cast<std::uint32_t>(code[1] - '0'), column, row };
                    switch (tile.symbol)
                    {
                    case '-': tile.meshes = { wireSymbol, wireSymbol }; break;
                    case 'c': tile.meshes = { cornerSymbol, cornerSymbol }; break;
                    case 't': tile.meshes = { teeSymbol, teeSymbol }; break;
                    case 'B': tile.meshes = { batterySymbol, batterySymbol }; break;
                    case 'S': tile.meshes = switchSymbols; break;
                    case 'R': tile.meshes = { resistorSymbol, resistorSymbol }; break;
                    case 'V': tile.meshes = { resistorSymbol }; break;
                    default: tile.meshes = ledSymbols.at(tile.symbol); break;
                    }
                    tile.node = circuit->add_node(code, position, ng::to_rad(90.0) * tile.rotation, ng::vec2{ 1.0, 1.0 }, root, tile.meshes[0]);
                    if (tile.symbol == 'V')
                        tile.arrowNode = circuit->add_node("arrow", variableResistorArrowPosition(tile.setting), 0.0, ng::vec2{ 1.0, 1.0 },
                            tile.node, variableResistorArrow, 0.01);
                    circuitTiles.push_back(tile);
                }
            circuit->add_scene("circuit", { root });
        }
        // a tile's terminals: the edges it shares with its neighbours; sides a quarter turn apart (anticlockwise) from east
        enum : std::uint32_t { East, North, West, South };
        auto const terminal = [&](circuit_tile const& aTile, std::uint32_t aSide) -> std::size_t
        {
            switch ((aSide + aTile.rotation) % 4u)
            {
            case East:
                return aTile.row * (circuitColumns + 1u) + aTile.column + 1u;
            case West:
                return aTile.row * (circuitColumns + 1u) + aTile.column;
            case North:
                return circuitRows * (circuitColumns + 1u) + aTile.row * circuitColumns + aTile.column;
            default:
                return circuitRows * (circuitColumns + 1u) + (aTile.row + 1u) * circuitColumns + aTile.column;
            }
        };
        // the (unrotated) sides a symbol connects: LEDs anode west, cathode east; the battery negative west, positive east
        auto const sides = [](char aSymbol) -> std::vector<std::uint32_t>
        {
            switch (aSymbol)
            {
            case 'c':
                return { East, South };
            case 't':
                return { West, East, South };
            default:
                return { West, East };
            }
        };
        ng::scene_graph_canvas* circuitCanvas = nullptr;
        // the circuit's values: the battery's voltage (volts); resistances (ohms); LEDs' forward voltages (volts) and series resistance;
        // the LED current (amps) at full brightness (brightness is its square root, as it is perceived), and below which it is unlit
        double const batteryVoltage = 9.0;
        double const resistorResistance = 68.0;
        double const variableResistorMinimum = 10.0;
        double const variableResistorMaximum = 1000.0;
        std::map<char, double> const ledForwardVoltages{ { 'r', 1.9 }, { 'b', 3.0 }, { 'a', 2.0 }, { 'g', 2.1 } };
        double const ledResistance = 15.0;
        double const ledFullCurrent = 0.02;
        double const ledMinimumCurrent = 0.0001;
        auto update_circuit = [&]()
        {
            // the nets: terminals joined by wires, corners, tees and closed switches
            std::vector<std::size_t> nets(circuitRows * (circuitColumns + 1u) + (circuitRows + 1u) * circuitColumns);
            std::iota(nets.begin(), nets.end(), std::size_t{});
            auto const net = [&](std::size_t aTerminal)
            {
                while (nets[aTerminal] != aTerminal)
                    aTerminal = nets[aTerminal] = nets[nets[aTerminal]];
                return aTerminal;
            };
            for (auto const& tile : circuitTiles)
                if (tile.symbol == '-' || tile.symbol == 'c' || tile.symbol == 't' || (tile.symbol == 'S' && tile.state == 1u))
                    for (auto const side : sides(tile.symbol))
                        nets[net(terminal(tile, side))] = net(terminal(tile, sides(tile.symbol)[0]));
            auto const battery = std::find_if(circuitTiles.begin(), circuitTiles.end(), [](circuit_tile const& aTile) { return aTile.symbol == 'B'; });
            auto const ground = net(terminal(*battery, West));
            auto const positive = net(terminal(*battery, East));
            // nodal analysis: the voltages of the nets (but the battery's, which are fixed) of the resistors and LEDs; an LED conducts (from
            // anode to cathode: its forward voltage in series with its resistance) if forward biased beyond its forward voltage, so is
            // solved for until the LEDs conducting are consistent with the voltages
            std::map<std::size_t, std::size_t> unknowns;
            for (auto const& tile : circuitTiles)
                if (tile.symbol == 'R' || tile.symbol == 'V' || ledForwardVoltages.find(tile.symbol) != ledForwardVoltages.end())
                    for (auto const side : { West, East })
                        if (net(terminal(tile, side)) != ground && net(terminal(tile, side)) != positive)
                            unknowns.emplace(net(terminal(tile, side)), unknowns.size());
            auto const n = unknowns.size();
            std::vector<double> voltages(n);
            auto const voltage = [&](std::size_t aNet)
            {
                return aNet == ground ? 0.0 : aNet == positive ? batteryVoltage : voltages[unknowns.at(aNet)];
            };
            std::map<circuit_tile const*, bool> conducting;
            for (auto const& tile : circuitTiles)
                if (ledForwardVoltages.find(tile.symbol) != ledForwardVoltages.end())
                    conducting[&tile] = true;
            for (std::size_t iteration = 0u; iteration <= conducting.size(); ++iteration)
            {
                std::vector<std::vector<double>> g(n, std::vector<double>(n + 1u)); // [G | I]
                for (std::size_t i = 0u; i < n; ++i)
                    g[i][i] = 1.0e-9; // n.b. so that nets not connected (by open switches) are at 0 V
                // a conductance (from net aFrom to net aTo) in series with a source of aSource volts
                auto const stamp = [&](std::size_t aFrom, std::size_t aTo, double aConductance, double aSource)
                {
                    auto const from = unknowns.find(aFrom);
                    auto const to = unknowns.find(aTo);
                    if (from != unknowns.end())
                    {
                        g[from->second][from->second] += aConductance;
                        if (to != unknowns.end())
                            g[from->second][to->second] -= aConductance;
                        else
                            g[from->second][n] += aConductance * voltage(aTo);
                        g[from->second][n] += aConductance * aSource;
                    }
                    if (to != unknowns.end())
                    {
                        g[to->second][to->second] += aConductance;
                        if (from != unknowns.end())
                            g[to->second][from->second] -= aConductance;
                        else
                            g[to->second][n] += aConductance * voltage(aFrom);
                        g[to->second][n] -= aConductance * aSource;
                    }
                };
                for (auto const& tile : circuitTiles)
                    if (tile.symbol == 'R')
                        stamp(net(terminal(tile, West)), net(terminal(tile, East)), 1.0 / resistorResistance, 0.0);
                    else if (tile.symbol == 'V')
                        stamp(net(terminal(tile, West)), net(terminal(tile, East)),
                            1.0 / (variableResistorMinimum * std::pow(variableResistorMaximum / variableResistorMinimum, tile.setting)), 0.0);
                    else if (conducting.find(&tile) != conducting.end() && conducting[&tile])
                        stamp(net(terminal(tile, West)), net(terminal(tile, East)), 1.0 / ledResistance, ledForwardVoltages.at(tile.symbol));
                // Gaussian elimination (partial pivoting)
                for (std::size_t column = 0u; column < n; ++column)
                {
                    auto pivot = column;
                    for (std::size_t row = column + 1u; row < n; ++row)
                        if (std::abs(g[row][column]) > std::abs(g[pivot][column]))
                            pivot = row;
                    std::swap(g[column], g[pivot]);
                    for (std::size_t row = column + 1u; row < n; ++row)
                    {
                        auto const factor = g[row][column] / g[column][column];
                        for (std::size_t k = column; k <= n; ++k)
                            g[row][k] -= factor * g[column][k];
                    }
                }
                for (std::size_t row = n; row-- > 0u;)
                {
                    auto sum = g[row][n];
                    for (std::size_t k = row + 1u; k < n; ++k)
                        sum -= g[row][k] * voltages[k];
                    voltages[row] = sum / g[row][row];
                }
                bool consistent = true;
                for (auto& [led, on] : conducting)
                {
                    bool const forward = voltage(net(terminal(*led, West))) - voltage(net(terminal(*led, East))) > ledForwardVoltages.at(led->symbol);
                    if (on != forward)
                    {
                        on = forward;
                        consistent = false;
                    }
                }
                if (consistent)
                    break;
            }
            // the LEDs' brightness levels
            for (auto& tile : circuitTiles)
                if (conducting.find(&tile) != conducting.end())
                {
                    auto const current = conducting[&tile] ? (voltage(net(terminal(tile, West))) - voltage(net(terminal(tile, East))) -
                        ledForwardVoltages.at(tile.symbol)) / ledResistance : 0.0;
                    tile.state = current < ledMinimumCurrent ? 0u : std::clamp<std::size_t>(static_cast<std::size_t>(
                        std::ceil(std::sqrt(std::min(current / ledFullCurrent, 1.0)) * ledBrightnessLevels)), 1u, ledBrightnessLevels);
                }
            // n.b. the canvas updates the entities of the nodes whose meshes change
            for (auto const& tile : circuitTiles)
            {
                circuit->node(tile.node).set_mesh(tile.meshes[tile.state]);
                if (tile.arrowNode != ng::scene_graph::invalid_index)
                    circuit->set_transform(tile.arrowNode, variableResistorArrowPosition(tile.setting));
            }
            if (circuitCanvas)
                circuitCanvas->update();
        };
        // the variable resistor being dragged (an index of circuitTiles) and the mouse position it was last dragged to
        std::optional<std::size_t> draggedResistor;
        ng::point lastDragPosition;
        window.pageSceneGraph2D.VisibilityChanged([&]()
        {
            if (window.pageSceneGraph2D.visible() && !circuitCanvas)
            {
                circuitCanvas = &window.layoutSceneGraph2D.add(ng::make_ref<ng::scene_graph_canvas>());
                circuitCanvas->set_background_color(ng::color::Black);
                // a fixed view: a tile (scene unit) per 48 dip
                circuitCanvas->set_mouse_camera_control(false);
                circuitCanvas->set_view_scale(static_cast<ng::scalar>(48.0_dip));
                circuitCanvas->set_graph(circuit);
                // n.b. also triggered by double clicks (no EntityDoubleClicked handler)
                circuitCanvas->EntityClicked([&](ng::game::entity_id aEntity)
                {
                    auto const node = circuitCanvas->entity_node(aEntity);
                    for (auto& tile : circuitTiles)
                        if (tile.node == node && tile.symbol == 'S')
                        {
                            tile.state = 1u - tile.state;
                            update_circuit();
                            break;
                        }
                        else if ((tile.node == node || tile.arrowNode == node) && tile.symbol == 'V')
                        {
                            draggedResistor = static_cast<std::size_t>(&tile - &circuitTiles[0]);
                            break;
                        }
                });
                // dragging a variable resistor: along it, its arrow following the mouse
                circuitCanvas->Mouse([&](ng::mouse_event const& aEvent)
                {
                    if (aEvent.type() == ng::mouse_event_type::ButtonClicked && aEvent.is_left_button())
                        lastDragPosition = aEvent.position();
                    else if (aEvent.type() == ng::mouse_event_type::ButtonReleased && aEvent.is_left_button())
                        draggedResistor = std::nullopt;
                    else if (aEvent.type() == ng::mouse_event_type::Moved && draggedResistor && aEvent.is_left_button())
                    {
                        auto& tile = circuitTiles[*draggedResistor];
                        auto const dx = aEvent.position().x - lastDragPosition.x;
                        auto const dy = aEvent.position().y - lastDragPosition.y;
                        lastDragPosition = aEvent.position();
                        // along the resistor (mouse positions are y down)
                        auto const angle = ng::to_rad(90.0) * tile.rotation;
                        auto const along = dx * std::cos(angle) - dy * std::sin(angle);
                        tile.setting = std::clamp(tile.setting + along / (variableResistorTravel * static_cast<ng::scalar>(48.0_dip)), 0.0, 1.0);
                        update_circuit();
                    }
                });
                update_circuit();
            }
        });

        neolib::basic_random<std::uint8_t> rngColor;
        auto random_color = [&]()
        {
            return ng::color{ rngColor(255), rngColor(255), rngColor(255) };
        };

        ng::basic_item_model<ng::easing> easingItemModel;
        for (auto i = 0; i < ng::standard_easings().size(); ++i)
            easingItemModel.insert_item(easingItemModel.end(), ng::standard_easings()[i], ng::to_string(ng::standard_easings()[i]));
        easing_item_presentation_model easingPresentationModel{ window.dropListEasing, easingItemModel };
        window.dropListEasing.set_size_policy(ng::size_constraint::Minimum);
        window.dropListEasing.set_model(easingItemModel);
        window.dropListEasing.set_presentation_model(easingPresentationModel);
        window.dropListEasing.selection_model().set_current_index(ng::item_presentation_model_index{ 0 });
        window.dropListEasing.accept_selection();
        ng::texture logo{ ng::image{ ":/test/resources/neoGFX.png" } };

        std::array<ng::texture, 4> tex = 
        {
            ng::texture{ ng::size{64.0_dip, 64.0_dip}, 1.0, ng::texture_sampling::Multisample },
            ng::texture{ ng::size{64.0_dip, 64.0_dip}, 1.0, ng::texture_sampling::Multisample },
            ng::texture{ ng::size{64.0_dip, 64.0_dip}, 1.0, ng::texture_sampling::Multisample },
            ng::texture{ ng::size{64.0_dip, 64.0_dip}, 1.0, ng::texture_sampling::Multisample }
        };
        std::array<ng::color, 4> texColor =
        {
            ng::color::Red,
            ng::color::Green,
            ng::color::Blue,
            ng::color::White
        };
        ng::font renderToTextureFont{ "Exo 2", ng::font_style::Bold, 11.0 };
        auto test_pattern = [renderToTextureFont](ng::i_graphics_context& aGc, const ng::point& aOrigin, const ng::color& aColor, std::string const& aText)
        {
            aGc.draw_circle(aOrigin + ng::point{ 32.0_dip, 32.0_dip }, 32.0_dip, ng::pen{ aColor, 2.0_dip });
            aGc.draw_rect(ng::rect{ aOrigin + ng::point{ 0.0_dip, 0.0_dip }, ng::size{ 64.0_dip, 64.0_dip } }, ng::pen{ aColor, 1.0_dip });
            aGc.draw_line(aOrigin + ng::point{ 0.0_dip, 0.0_dip }, aOrigin + ng::point{ 64.0_dip, 64.0_dip }, ng::pen{ aColor, 4.0_dip });
            aGc.draw_line(aOrigin + ng::point{ 64.0_dip, 0.0_dip }, aOrigin + ng::point{ 0.0_dip, 64.0_dip }, ng::pen{ aColor, 4.0_dip });
            aGc.draw_multiline_text(aOrigin + ng::point{ 4.0_dip, 4.0_dip }, aText, renderToTextureFont, ng::text_format{ ng::color::White, ng::text_effect{ ng::text_effect_type::Outline, ng::color::Black, 2.0 } });
            aGc.draw_pixel(aOrigin + ng::point{ 2.0_dip, 2.0_dip }, ng::color{ 0xFF, 0x01, 0x01, 0xFF });
            aGc.draw_pixel(aOrigin + ng::point{ 3.0_dip, 2.0_dip }, ng::color{ 0x02, 0xFF, 0x02, 0xFF });
            aGc.draw_pixel(aOrigin + ng::point{ 4.0_dip, 2.0_dip }, ng::color{ 0x03, 0x03, 0xFF, 0xFF });
        };

        // render to texture demo
        for (std::size_t i = 0; i < 4; ++i)
        {
            ng::graphics_context texGc{ tex[i] };
            ng::scoped_snap_to_pixel snap{ texGc };
            test_pattern(texGc, ng::point{}, texColor[i], "Render\nTo\nTexture");
        }

        auto t0 = neolib::chrono::fast_clock::now();

        ng::font glyphTextTestFont{ "SnareDrum Two NBP", "Regular", 24.0 };

        window.pageDrawing.painting([&, t0](ng::i_graphics_context& aGc)
        {
            auto const t = static_cast<ng::scalar>(std::chrono::duration_cast<std::chrono::microseconds>(neolib::chrono::fast_clock::now() - t0).count());

            bool const justAnimation = ((ng::service<ng::i_keyboard>().locks() & ng::keyboard_locks::InsertLock) != ng::keyboard_locks::InsertLock);

            // easing function demo
            auto const d = 1000000.0;
            auto const x = ng::partitioned_ease(easingItemModel.item(window.dropListEasing.selection()),
                std::fmod(t / (justAnimation ? 8.0 : 2.0), d) / d) * (window.pageDrawing.extents().cx - logo.extents().cx);
            aGc.draw_texture(ng::point{ x, (window.pageDrawing.extents().cy - logo.extents().cy) / 1.5 }, logo);

            if (justAnimation)
                return;

            aGc.draw_arc(ng::point{ 20, 70 }, 50, ng::to_rad(0 + 90.0 * 0), ng::to_rad(45.0 + 90.0 * 0), ng::pen{ ng::color::White, 3.0 }, ng::color::Chocolate);
            aGc.draw_arc(ng::point{ 20, 70 }, 40, ng::to_rad(5.0 + 90.0 * 0), ng::to_rad(50.0 + 90.0 * 0), ng::pen{ ng::color::Yellow, 3.0 });
            aGc.draw_pixel(ng::point{ 20, 70 }, ng::color::Red);
            aGc.draw_arc(ng::point{ 200, 70 }, 50, ng::to_rad(15.0 + 90.0 * 0), ng::to_rad(60.0 + 90.0 * 0), ng::pen{ ng::color::White, 3.0 }, ng::color::Chocolate);
            aGc.draw_arc(ng::point{ 200, 70 }, 40, ng::to_rad(5.0 + 90.0 * 0), ng::to_rad(50.0 + 90.0 * 0), ng::pen{ ng::color::Yellow, 3.0 });
            aGc.draw_arc(ng::point{ 400, 70 }, 50, ng::to_rad(15.0 + 90.0 * 1), ng::to_rad(60.0 + 90.0 * 1), ng::pen{ ng::color::White, 3.0 }, ng::color::Chocolate);
            aGc.draw_arc(ng::point{ 400, 70 }, 40, ng::to_rad(5.0 + 90.0 * 1), ng::to_rad(50.0 + 90.0 * 1), ng::pen{ ng::color::Yellow, 3.0 });
            aGc.draw_pie(ng::point{ 600, 70 }, 50, ng::to_rad(15.0 + 90.0 * 2), ng::to_rad(60.0 + 90.0 * 3), ng::pen{ ng::color::White, 3.0 }, ng::gradient{ ng::color::Red, ng::color::Black, ng::gradient_direction::Vertical });
            aGc.draw_arc(ng::point{ 800, 70 }, 50, ng::to_rad(15.0 + 90.0 * 3), ng::to_rad(60.0 + 90.0 * 3), ng::pen{ ng::color::White, 3.0 }, ng::color::Chocolate);
            aGc.draw_arc(ng::point{ 800, 70 }, 40, ng::to_rad(5.0 + 90.0 * 3), ng::to_rad(50.0 + 90.0 * 3), ng::pen{ ng::color::Yellow, 3.0 });
            aGc.fill_arc(ng::point{ 800, 200 }, 50, ng::to_rad(15.0 + 90.0 * 3), ng::to_rad(60.0 + 90.0 * 3), ng::color::Chocolate);

            aGc.draw_ellipse(ng::point{ 200, 250 }, 50, 25, ng::pen{ ng::color::White, 3.0_dip }, ng::gradient{ ng::color::ForestGreen, ng::color::Black, ng::gradient_direction::Vertical });

            {
                ng::scoped_snap_to_pixel snap{ aGc, false };
                ng::rect rect{ ng::point{ 150, 300 }, ng::size{ 100, 100 } };

                aGc.draw_rect(rect, ng::pen{ ng::color::White, 3.0_dip }, ng::gradient{ ng::color::ForestGreen, ng::color::Black, ng::gradient_direction::Vertical });
                aGc.draw_circle(rect.center(), rect.width() / 2.0, ng::pen{ ng::color::White, 3.0_dip }, ng::gradient{ ng::color::ForestGreen, ng::color::Black, ng::gradient_direction::Vertical });
                aGc.draw_triangle(rect.bottom_left(), rect.bottom_right(), rect.top_left() + ng::point{ rect.width() / 2.0, 0.0 }, ng::pen{ ng::color::White, 3.0_dip }, ng::gradient{ ng::color::ForestGreen, ng::color::Black, ng::gradient_direction::Vertical });
            }

            aGc.draw_rect(ng::rect{ ng::point{ 5, 5 }, ng::size{ 2, 2 } }, ng::color::White);
            aGc.draw_pixel(ng::point{ 7, 7 }, ng::color::Blue);

            aGc.draw_focus_rect(ng::rect{ ng::point{ 8, 8 }, ng::size{ 16, 16 } });
            aGc.draw_rect(ng::rect{ ng::point{ 8, 28 }, ng::size{ 16, 16 } }, ng::color::Cyan);
            aGc.draw_rect(ng::rect{ ng::point{ 8.0, 44.0 }, ng::size{ 16, 16 } }, ng::pen{ window.frame_color(), window.effective_frame_width(), false });
            aGc.fill_rect(ng::rect{ ng::point{ 8.0, 60.0 }, ng::size{ 16, 16 } }, ng::color::White);

            aGc.push_logical_operation(ng::logical_operation::Xor);
            aGc.fill_rect(ng::rect{ ng::point{ 6.0, 62.0 }, ng::size{ 20, 12 } }, ng::color::Red);
            aGc.pop_logical_operation();

            aGc.fill_rect(ng::rect{ ng::point{ 38, 8.0 }, ng::size{ 20, 17 } }, ng::color::Red);
            aGc.draw_focus_rect(ng::rect{ ng::point{ 28, 8 }, ng::size{ (ng::scalar)((int)(t / 100000) % 200), 17 } });

            ng::path path2;
            path2.move_to(ng::point{ 8.0, 60.0 });
            path2.line_to(ng::point{ 18.0, 60.0 });
            path2.line_to(ng::point{ 18.0, 70.0 });
            path2.line_to(ng::point{ 8.0, 70.0 });
            path2.line_to(ng::point{ 8.0, 60.0 });
            aGc.draw_path(path2, ng::color::Brown);
            aGc.fill_rounded_rect(ng::rect{ ng::point{ 100, 100 }, ng::size{ 100, 100 } }, 10.0, ng::color::Goldenrod);
            aGc.fill_rect(ng::rect{ ng::point{ 300, 250 }, ng::size{ 200, 100 } }, window.gradientWidget.gradient().with_direction(ng::gradient_direction::Horizontal));
            aGc.draw_rounded_rect(ng::rect{ ng::point{ 300, 400 }, ng::size{ 200, 100 } }, 10.0, ng::pen{ ng::color::Blue4, 2.0 }, 
                window.gradientWidget.gradient().with_direction(ng::gradient_direction::Horizontal));
            aGc.draw_rounded_rect(ng::rect{ ng::point{ 125, 125 }, ng::size{ 300, 300 } }, 10.0, ng::pen{ ng::color::Red4, 2.0 });
            aGc.draw_rounded_rect(ng::rect{ ng::point{ 500, 500 }, ng::size{ 200, 200 } }, 10.0, ng::pen{ ng::color::Black, 1.0 },
                window.gradientWidget.gradient().with_direction(ng::gradient_direction::Radial));
            for (int x = 0; x < 3; ++x)
                aGc.draw_rect(ng::rect{ ng::point{ 600.0 + x * 17, 600.0 }, ng::size{ 16, 16 } }, ng::pen{ ng::color::White, 1.0 }, ng::color::Green);

            for (int x = 0; x < 10; ++x)
                for (int y = 0; y < 10; ++y)
                    if ((x + y % 2) % 2 == 0)
                        aGc.draw_pixel(ng::point{ 32.0 + x, 32.0 + y }, ng::color::Black);
                    else
                        aGc.set_pixel(ng::point{ 32.0 + x, 32.0 + y }, ng::color::Goldenrod);

            auto texLocation = ng::point{ (window.pageDrawing.extents().cx - 64.0_dip) / 2.0, (window.pageDrawing.extents().cy - logo.extents().cy) / 4.0 }.ceil();
            aGc.draw_texture(texLocation + ng::point{ 0.0_dip, 0.0_dip }, tex[0]);
            aGc.draw_texture(texLocation + ng::point{ 0.0_dip, 65.0_dip }, tex[1]);
            aGc.draw_texture(texLocation + ng::point{ 65.0_dip, 0.0_dip }, tex[2]);
            aGc.draw_texture(texLocation + ng::point{ 65.0_dip, 65.0_dip }, tex[3]);

            texLocation.x += 140.0_dip;
            test_pattern(aGc, texLocation + ng::point{ 0.0_dip, 0.0_dip }, texColor[0], "Render\nTo\nScreen");
            test_pattern(aGc, texLocation + ng::point{ 0.0_dip, 65.0_dip }, texColor[1], "Render\nTo\nScreen");
            test_pattern(aGc, texLocation + ng::point{ 65.0_dip, 0.0_dip }, texColor[2], "Render\nTo\nScreen");
            test_pattern(aGc, texLocation + ng::point{ 65.0_dip, 65.0_dip }, texColor[3], "Render\nTo\nScreen");

            {
                ng::scoped_snap_to_pixel sntp{ aGc, false };
                aGc.draw_line(ng::point{ 850.0, 850.0 }, ng::point{ 860.0, 850.0 }, ng::pen{ ng::color::White });
                aGc.draw_line(ng::point{ 850.5, 860.5 }, ng::point{ 860.5, 860.5 }, ng::pen{ ng::color::Yellow });
            }

            ng::path path;
            ng::size const pixel = ng::units_converter{ window.pageDrawing }.from_device_units(ng::size(1.0, 1.0));
            ng::size const pathSize{ 32.0, 32.0 };
            ng::box_areas const pathBox{ 0.0, 0.0, pathSize.cx - pixel.cx, pathSize.cy - pixel.cy };
            path.move_to(pathBox.left + pixel.cx, pathBox.top, 12);
            path.line_to(pathBox.right - pixel.cx, pathBox.top);
            path.line_to(pathBox.right - pixel.cx, pathBox.top + pixel.cy);
            path.line_to(pathBox.right, pathBox.top + pixel.cy);
            path.line_to(pathBox.right, pathBox.bottom - pixel.cy);
            path.line_to(pathBox.right - pixel.cx, pathBox.bottom - pixel.cy);
            path.line_to(pathBox.right - pixel.cx, pathBox.bottom);
            path.line_to(pathBox.left + pixel.cx, pathBox.bottom);
            path.line_to(pathBox.left + pixel.cx, pathBox.bottom - pixel.cy);
            path.line_to(pathBox.left, pathBox.bottom - pixel.cy);
            path.line_to(pathBox.left, pathBox.top + pixel.cy);
            path.line_to(pathBox.left + pixel.cx, pathBox.top + pixel.cy);
            path.line_to(pathBox.left + pixel.cx, pathBox.top);
            path.set_position(ng::point{ 800.0, 800.0 });
            aGc.draw_path(path, ng::pen{ ng::color::White });

            // glyph text transformation and padding tests (bottom half of page)
            {
                // shape once and clone per frame; transformations are applied absolutely to a fresh clone so nothing accumulates
                thread_local std::optional<ng::glyph_text> glyphTextTestSource;
                if (!glyphTextTestSource)
                    glyphTextTestSource = aGc.to_glyph_text(std::string{ "Hello, World!" }, glyphTextTestFont);
                auto const pageExtents = window.pageDrawing.extents();
                auto const panelWidth = pageExtents.cx / 4.0;
                auto const panelTop = pageExtents.cy / 2.0 + 100.0;
                auto const panel_origin = [&](int aPanel) { return ng::point{ panelWidth * aPanel + 16.0, panelTop + 16.0 }; };
                auto const seconds = static_cast<float>(t / 1000000.0);

                // linear part about a centre point (mat33f is column-major: m[column][row])
                auto const about = [](ng::mat33f aLinear, ng::vec2f const& aCentre)
                {
                    aLinear[2][0] = aCentre.x - (aLinear[0][0] * aCentre.x + aLinear[1][0] * aCentre.y);
                    aLinear[2][1] = aCentre.y - (aLinear[0][1] * aCentre.x + aLinear[1][1] * aCentre.y);
                    aLinear[2][2] = 1.0f;
                    return aLinear;
                };
                auto const translation = [](ng::vec2f const& aOffset)
                {
                    return ng::mat33f{ { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { aOffset.x, aOffset.y, 1.0f } };
                };
                auto const rotation = [](float aAngle)
                {
                    auto const c = std::cos(aAngle);
                    auto const s = std::sin(aAngle);
                    return ng::mat33f{ { c, s, 0.0f }, { -s, c, 0.0f }, { 0.0f, 0.0f, 1.0f } };
                };
                auto const scaling = [](float aScale)
                {
                    return ng::mat33f{ { aScale, 0.0f, 0.0f }, { 0.0f, aScale, 0.0f }, { 0.0f, 0.0f, 1.0f } };
                };
                auto const range_centre = [](ng::glyph_text::const_iterator aBegin, ng::glyph_text::const_iterator aEnd)
                {
                    ng::vec2f minimum = aBegin->cell[0];
                    ng::vec2f maximum = aBegin->cell[0];
                    for (auto const& g : std::ranges::subrange(aBegin, aEnd))
                        for (auto const& v : g.cell)
                        {
                            minimum = ng::vec2f{ std::min(minimum.x, v.x), std::min(minimum.y, v.y) };
                            maximum = ng::vec2f{ std::max(maximum.x, v.x), std::max(maximum.y, v.y) };
                        }
                    return ng::vec2f{ (minimum.x + maximum.x) / 2.0f, (minimum.y + maximum.y) / 2.0f };
                };
                auto const sub_range = [](ng::glyph_text& aText, std::size_t aFirst, std::size_t aLast)
                {
                    aFirst = std::min(aFirst, aText.size());
                    aLast = std::min(aLast, aText.size());
                    return std::make_pair(std::next(aText.begin(), aFirst), std::next(aText.begin(), aLast));
                };
                auto const draw_cells = [&](ng::point const& aPosition, ng::glyph_text const& aText, ng::color const& aColor)
                {
                    for (auto const& g : aText)
                        for (std::size_t v = 0; v < 4; ++v)
                        {
                            auto const& from = g.cell[v];
                            auto const& to = g.cell[(v + 1) % 4];
                            aGc.draw_line(
                                aPosition + aGc.from_device_units(ng::point{ from.x, from.y }),
                                aPosition + aGc.from_device_units(ng::point{ to.x, to.y }),
                                ng::pen{ aColor, 1.0 });
                        }
                };
                auto const draw_test = [&](ng::point const& aPosition, ng::glyph_text const& aText, ng::color const& aCellColor)
                {
                    draw_cells(aPosition, aText, aCellColor);
                    aGc.draw_glyph_text(aPosition, aText, ng::text_format{ ng::color::White });
                };

                // translation: "World" bobs up and down (range overload)
                {
                    auto const origin = panel_origin(0);
                    aGc.draw_text(origin, "Translation", glyphTextTestFont, ng::text_format{ ng::color::Yellow });
                    auto text = glyphTextTestSource->clone();
                    auto const [first, last] = sub_range(text, 7, 12);
                    text.apply_transformation(first, last, translation(ng::vec2f{ 0.0f, 16.0f * std::sin(seconds * 3.0f) }));
                    draw_test(origin + ng::point{ 0.0, 64.0 }, text, ng::color::Cyan);
                }

                // rotation: each glyph rotates about its own centre; then whole text rotates about its centre (whole text overload)
                {
                    auto const origin = panel_origin(1);
                    aGc.draw_text(origin, "Rotation", glyphTextTestFont, ng::text_format{ ng::color::Yellow });
                    auto perGlyph = glyphTextTestSource->clone();
                    perGlyph.apply_transformation(rotation(seconds * 2.0f), true);
                    draw_test(origin + ng::point{ 0.0, 48.0 }, perGlyph, ng::color::Cyan);
                    auto text = glyphTextTestSource->clone();
                    auto const centre = range_centre(text.cbegin(), text.cend());
                    text.apply_transformation(about(rotation(seconds), centre));
                    draw_test(origin + ng::point{ 0.0, 200.0 }, text, ng::color::Cyan);
                }

                // scale: "World" pulses about its own centre (range overload)
                {
                    auto const origin = panel_origin(2);
                    aGc.draw_text(origin, "Scale", glyphTextTestFont, ng::text_format{ ng::color::Yellow });
                    auto text = glyphTextTestSource->clone();
                    auto const [first, last] = sub_range(text, 7, 12);
                    auto const centre = range_centre(first, last);
                    text.apply_transformation(first, last, about(scaling(1.25f + 0.75f * std::sin(seconds * 2.0f)), centre));
                    draw_test(origin + ng::point{ 0.0, 64.0 }, text, ng::color::Cyan);
                    // each glyph of "World" pulses about its own centre (range overload, per glyph)
                    auto perGlyph = glyphTextTestSource->clone();
                    auto const [perGlyphFirst, perGlyphLast] = sub_range(perGlyph, 7, 12);
                    perGlyph.apply_transformation(perGlyphFirst, perGlyphLast, scaling(1.25f + 0.75f * std::sin(seconds * 2.0f)), true);
                    draw_test(origin + ng::point{ 0.0, 160.0 }, perGlyph, ng::color::Cyan);
                }

                // padding: unpadded reference, padded range, padded whole text, and padding after rotation
                {
                    auto const origin = panel_origin(3);
                    aGc.draw_text(origin, "Padding", glyphTextTestFont, ng::text_format{ ng::color::Yellow });
                    ng::padding const padding{ 4.0, 6.0, 12.0, 6.0 };

                    draw_test(origin + ng::point{ 0.0, 48.0 }, *glyphTextTestSource, ng::color::Cyan);

                    auto paddedRange = glyphTextTestSource->clone();
                    auto const [first, last] = sub_range(paddedRange, 7, 12);
                    paddedRange.apply_padding(first, last, padding);
                    draw_test(origin + ng::point{ 0.0, 112.0 }, paddedRange, ng::color::Magenta);

                    auto paddedWhole = glyphTextTestSource->clone();
                    paddedWhole.apply_padding(padding);
                    draw_test(origin + ng::point{ 0.0, 176.0 }, paddedWhole, ng::color::Magenta);

                    auto paddedRotated = glyphTextTestSource->clone();
                    paddedRotated.apply_transformation(about(rotation(ng::to_rad(15.0f)), range_centre(paddedRotated.cbegin(), paddedRotated.cend())));
                    paddedRotated.apply_padding(padding);
                    draw_test(origin + ng::point{ 0.0, 272.0 }, paddedRotated, ng::color::Magenta);
                }
            }
        });

        window.buttonStyle1.clicked([&window]()
        {
            window.textEditEditor.set_default_style(ng::text_edit::character_style{ ng::optional_font(), ng::gradient(ng::color::Red, ng::color::White, ng::gradient_direction::Horizontal), ng::color_or_gradient() });
        });

        window.buttonStyle2.clicked([&window]()
        {
            window.textEditEditor.set_default_style(ng::text_edit::character_style{ ng::font("SnareDrum One NBP", "Regular", 60.0), ng::color::White });
        });

        window.canvasInstancing.set_logical_coordinate_system(ng::logical_coordinate_system::AutomaticGui);

        window.groupRenderingScheme.set_fill_opacity(0.5);
        window.groupMeshShape.set_fill_opacity(0.5);

        window.radioCircle.check();
        window.checkOutline.check();
        window.checkFill.check();
        window.radioEcsInstancing.disable();

        ng::font infoFont{ "SnareDrum Two NBP", "Regular", 40.0 };

        std::optional<ng::game::ecs> ecs;
        ng::sink sink;

        ng::rect_f32 instancingRect;

        auto entity_transformation = [&](ng::game::component<ng::game::mesh_filter>& aComponent, ng::game::component<ng::game::mesh_render_cache>& aCache, ng::game::mesh_filter& aFilter)
        {
            thread_local auto seed = ( neolib::simd_srand(std::this_thread::get_id()), 42);
            if (!aFilter.transformation)
                aFilter.transformation = ng::mat44::identity();
            (*aFilter.transformation)[3][0] = neolib::simd_rand(instancingRect.cx - 1.0f);
            (*aFilter.transformation)[3][1] = neolib::simd_rand(instancingRect.cy - 1.0f);
            ng::game::set_render_cache_dirty_no_lock(aCache, aComponent.entity(aFilter));
        };

        std::atomic<bool> useThreadPool = false;
        window.checkThreadPool.Checked([&]() { useThreadPool = true; });
        window.checkThreadPool.Unchecked([&]() { useThreadPool = false; });

        std::atomic<bool> pauseTransformations = false;
        window.checkPauseTransformations.Checked([&]() { pauseTransformations = true; });
        window.checkPauseTransformations.Unchecked([&]() { pauseTransformations = false; });

#ifdef USE_AVX_DYNAMIC
        neolib::use_simd() = false;
        window.checkUseSimd.Checked([&]() { neolib::use_simd() = true; });
        window.checkUseSimd.Unchecked([&]() { neolib::use_simd() = false; });
#else
        window.checkUseSimd.disable();
#endif

        auto update_ecs_entities = [&](ng::game::step_time aPhysicsStepTime)
        {
            if (!pauseTransformations)
            {
                auto& cache = ecs->component<ng::game::mesh_render_cache>();
                auto update_function = [&](ng::game::component<ng::game::mesh_filter>& aComponent, ng::game::mesh_filter& aFilter)
                    {
                        entity_transformation(aComponent, cache, aFilter);
                    };
                instancingRect = window.pageInstancing.client_rect().as<float>();
                if (useThreadPool)
                    ecs->component<ng::game::mesh_filter>().parallel_apply(update_function);
                else
                    ecs->component<ng::game::mesh_filter>().apply(update_function);
            }
        };

        auto configure_ecs = [&]()
        {
            bool needEcs = window.radioEcsBatching.is_checked() || window.radioEcsInstancing.is_checked();
            if (!needEcs)
            {
                sink.clear();
                window.canvasInstancing.set_ecs({});
                ecs = std::nullopt;
            }
            else
            {
                if (!ecs)
                {
                    ecs.emplace(ng::game::ecs_flags::Default | ng::game::ecs_flags::NoThreads);
                    ecs->component<ng::game::mesh_filter>(); // todo: should animator include mesh_filter?
                    ecs->system<ng::game::animator>().set_external_animation(true);
                    ecs->system<ng::game::animator>().start_thread();
                    sink += ~~~~ecs->system<ng::game::animator>().Animate(update_ecs_entities);
                    window.canvasInstancing.set_ecs(*ecs);
                }
                if (window.checkPauseAnimation.is_checked() && !ecs->system<ng::game::animator>().paused())
                {
                    ecs->system<ng::game::time>().pause();
                    ecs->system<ng::game::animator>().pause();
                }
                else if (!window.checkPauseAnimation.is_checked() && ecs->system<ng::game::animator>().paused())
                {
                    ecs->system<ng::game::time>().resume();
                    ecs->system<ng::game::animator>().resume();
                }
                auto const meshesWanted = window.sliderShapeCount.value();
                ng::game::scoped_component_data_lock<ng::game::mesh_filter> lock{ *ecs };
                auto& meshFilterComponent = ecs->component<ng::game::mesh_filter>();
                auto& meshFilters = meshFilterComponent.component_data();
                auto const& instancingRect = window.pageInstancing.client_rect().as<float>();
                while (meshFilters.size() != meshesWanted)
                {
                    if (meshFilters.size() < meshesWanted)
                    {
                        auto r = ng::basic_rect<float>{ ng::point_f32{ neolib::simd_rand(instancingRect.cx - 1.0f), neolib::simd_rand(instancingRect.cy - 1.0f) }, ng::size_i32{ window.sliderShapeSize.value() } };
                        ng::game::shape::rectangle
                        {
                            *ecs,
                            ng::vec3{},
                            ng::vec2{ r.cx, r.cy },
                            random_color().with_alpha(random_color().red())
                        }.detach();
                    }
                    else
                        ecs->destroy_entity(meshFilterComponent.entities()[0]);
                }
            }
        };

        window.radioOff.Checked([&]() { configure_ecs(); });
        window.radioImmediateBatching.Checked([&]() { configure_ecs(); });
        window.radioEcsBatching.Checked([&]() { configure_ecs(); });
        window.radioEcsInstancing.Checked([&]() { configure_ecs(); });
        window.sliderShapeCount.ValueChanged([&]() { configure_ecs(); });
        window.sliderShapeSize.ValueChanged([&]() { configure_ecs(); });
        window.checkOutline.Toggled([&]() { configure_ecs(); });
        window.checkFill.Toggled([&]() { configure_ecs(); });
        window.radioCircle.Toggled([&]() { configure_ecs(); });
        window.checkPauseAnimation.Toggled([&]() { configure_ecs(); });

        window.canvasInstancing.PaintingChildren([&](ng::i_graphics_context& aGc)
        {
            if (window.radioOff.is_checked())
            {
                aGc.draw_multiline_text(ng::point{ 32.0, 32.0 }, 
                    "WARNING\n\n\nTHIS TEST CAN POTENTIALLY TRIGGER\nSEIZURES FOR PEOPLE WITH\nPHOTOSENSITIVE EPILEPSY\n\nDISCRETION IS ADVISED", 
                    infoFont, 0.0, ng::text_format{ ng::color::Coral, ng::text_effect{ ng::text_effect_type::Outline, ng::color::Black, 2.0 } }, ng::alignment::Center);
                return;
            }
            if (!ecs)
            {
                for (std::int32_t i = 0; i < window.sliderShapeCount.value(); ++i)
                {
                    if (window.checkOutline.is_checked() && window.checkFill.is_unchecked())
                    {
                        if (window.radioCircle.is_checked())
                            aGc.draw_circle(
                                ng::point{ neolib::simd_rand(window.pageInstancing.client_rect().cx - 1), neolib::simd_rand(window.pageInstancing.client_rect().extents().cy - 1) }, window.sliderShapeSize.value(),
                                ng::pen{ random_color(), 2.0 });
                        else
                            aGc.draw_rect(
                                ng::rect{ ng::point{ neolib::simd_rand(window.pageInstancing.client_rect().cx - 1), neolib::simd_rand(window.pageInstancing.client_rect().extents().cy - 1) }, ng::size_i32{ window.sliderShapeSize.value() } },
                                ng::pen{ random_color(), 2.0 });
                    }
                    else if (window.checkOutline.is_checked() && window.checkFill.is_checked())
                    {
                        if (window.radioCircle.is_checked())
                            aGc.draw_circle(
                                ng::point{ neolib::simd_rand(window.pageInstancing.client_rect().cx - 1), neolib::simd_rand(window.pageInstancing.client_rect().cy - 1) }, window.sliderShapeSize.value(),
                                ng::pen{ random_color(), 2.0 },
                                random_color().with_alpha(random_color().red()));
                        else
                            aGc.draw_rect(
                                ng::rect{ ng::point{ neolib::simd_rand(window.pageInstancing.client_rect().cx - 1), neolib::simd_rand(window.pageInstancing.client_rect().extents().cy - 1) }, ng::size_i32{ window.sliderShapeSize.value() } },
                                ng::pen{ random_color(), 2.0 },
                                random_color().with_alpha(random_color().red()));
                    }
                    else
                    {
                        if (window.radioCircle.is_checked())
                            aGc.fill_circle(
                                ng::point{ neolib::simd_rand(window.pageInstancing.client_rect().cx - 1), neolib::simd_rand(window.pageInstancing.client_rect().cy - 1) }, window.sliderShapeSize.value(),
                                random_color().with_alpha(random_color().red()));
                        else
                            aGc.fill_rect(
                                ng::rect{ ng::point{ neolib::simd_rand(window.pageInstancing.client_rect().cx - 1), neolib::simd_rand(window.pageInstancing.client_rect().extents().cy - 1) }, ng::size_i32{ window.sliderShapeSize.value() } },
                                random_color().with_alpha(random_color().red()));
                    }
                }
            }
            thread_local std::string currentInfoText;
            thread_local std::optional<ng::glyph_text> infoGlyphText;
            bool const mouseOver = window.pageInstancing.client_rect().contains(window.pageInstancing.mouse_position());
            if (mouseOver)
            {
                std::ostringstream newInfoText;
                newInfoText << "Shape count: " << window.sliderShapeCount.value() << "  Shape size: " << window.sliderShapeSize.value() << "\nMesh vertex count: " << "???" << "  #gamedev :D";
                if (currentInfoText != newInfoText.str())
                {
                    currentInfoText = newInfoText.str();
                    infoGlyphText = aGc.to_glyph_text(currentInfoText, infoFont);
                }
                aGc.draw_multiline_glyph_text(ng::point{ 32.0, 32.0 }, *infoGlyphText, 0.0, ng::text_format{ ng::color::White, ng::text_effect{ ng::text_effect_type::Outline, ng::color::Black, 2.0 } });
            }
        });

        neolib::callback_timer animator{ app.thread(), [&](neolib::callback_timer& aTimer)
        {
            if (!window.has_native_window())
                return;
            bool canUpdateCanvas = !ecs && window.canvasInstancing.can_update() && !window.checkPauseAnimation.is_checked();
            aTimer.set_duration(window.pageDrawing.can_update() || canUpdateCanvas ? std::chrono::milliseconds{ 0 } : std::chrono::milliseconds{ 1 });
            aTimer.again();
            window.pageDrawing.update();
            if (canUpdateCanvas)
                window.canvasInstancing.update();
            bool const mouseOver = window.canvasInstancing.entered(true);
            window.groupRenderingScheme.show(mouseOver);
            window.groupMeshShape.show(mouseOver);
            if (window.groupBox.is_checkable() && window.groupBox.check_box().is_checked())
                window.update();
        }, std::chrono::milliseconds{ 1 } };

#endif

        return app.exec();
    }
    catch (std::exception& e)
    {
        app.thread().halt();
        ng::service<ng::debug::logger>() << "neogfx::app::exec: terminating with exception: " << e.what() << std::endl;
        ng::service<ng::i_surface_manager>().display_error_message(app.name().empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + app.name(), "main: terminating with exception: "_t + e.what());
        std::exit(EXIT_FAILURE);
    }
    catch (...)
    {
        app.thread().halt();
        ng::service<ng::debug::logger>() << "neogfx::app::exec: terminating with unknown exception" << std::endl;
        ng::service<ng::i_surface_manager>().display_error_message(app.name().empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + app.name(), "main: terminating with unknown exception"_t);
        std::exit(EXIT_FAILURE);
    }
}

