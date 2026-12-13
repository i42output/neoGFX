// main.cpp
/*
neoGFX Design Studio
Copyright(C) 2020 Leigh Johnston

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

#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#ifdef NEOGFX_AUTOMATION
#include <neogfx/app/automation.hpp>
#endif
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/audio/audio_waveform.hpp>
#include <neogfx/audio/audio_instrument.hpp>
#include <neogfx/tools/DesignStudio/DesignStudio.hpp>
#include "app.hpp"

using namespace std::chrono_literals;
using namespace neogfx::string_literals;

int main(int argc, char* argv[])
{
    neolib::application_info appInfo
    {
        argc, argv,
        "neoGFX Design Studio",
        "i42 Software",
        neolib::version{ 1, 0, 0, 0, "pre-release" },
        "Copyright (c) 2020 Leigh Johnston",
        {}, {}, {}, ".nel"
    };

    std::cout << "------ " << appInfo.name() << " ------" << std::endl;
    std::cout << appInfo.copyright() << std::endl << std::endl;

    // (Design Studio's own options)
    boost::program_options::options_description appOptions{ "Design Studio options" };
#ifdef NEOGFX_AUTOMATION
    appOptions.add_options()
        ("automation", boost::program_options::value<std::string>()->implicit_value(std::string{}), 
            "accept automation requests on 127.0.0.1 (optionally =<port>; built with the CMake option NEOGFX_AUTOMATION)");
#endif

    ds::app app{ appInfo, ng::program_options{ argc, argv, appOptions } };

    ng::service<ng::debug::logger>().set_filter_severity(neolib::logger::severity::Error);

#ifdef NEOGFX_AUTOMATION
    // (--automation[=<port>]: driven and inspected from outside (e.g. by an AI agent, through an MCP bridge), on this machine only; 
    // built with the CMake option NEOGFX_AUTOMATION)
    std::unique_ptr<ng::automation> automation;
    if (app.program_options().options().count("automation") == 1)
    {
        auto const& portText = app.program_options().options()["automation"].as<std::string>();
        auto const port = !portText.empty() ? 
            static_cast<std::uint16_t>(std::strtoul(portText.c_str(), nullptr, 10)) : ng::automation::DefaultPort;
        try
        {
            automation = std::make_unique<ng::automation>(port);
            std::cout << "Automation: listening on 127.0.0.1:" << automation->port() << std::endl;
        }
        catch (std::exception const& e)
        {
            std::cerr << "Automation: couldn't listen on port " << port << ": " << e.what() << std::endl;
        }
    }
#endif

#if 0
    auto& playbackDevice = ng::service<ng::i_audio>().create_playback_device(
        ng::audio_data_format{ ng::audio_sample_format::F32, 2u, 48000u });
    playbackDevice.start();

    float const amplitude = 0.25f;

    ng::audio_waveform waveform{ playbackDevice, amplitude };
    float const componentAmplitude = 0.1f;
    waveform.create_oscillator(ng::frequency<ng::note::C4>(), componentAmplitude);
    waveform.create_oscillator(ng::frequency<ng::note::C5>(), componentAmplitude);
    waveform.create_oscillator(ng::frequency<ng::note::C8>(), componentAmplitude);

    ng::audio_instrument churchOrgan{ playbackDevice, ng::instrument::ChurchOrgan, amplitude };
    churchOrgan.set_envelope(ng::adsr_envelope{ 0.1f, 0.0f, 1.0f, 0.1f });
    churchOrgan.play_note(5s, ng::note::G4, 6s);
    churchOrgan.play_note(6s, ng::note::A4, 5s);
    churchOrgan.play_note(7s, ng::note::F4, 4s);
    churchOrgan.play_note(8s, ng::note::F3, 3s);
    churchOrgan.play_note(9s, ng::note::C4, 2s);

    playbackDevice.play(waveform, 15s);
    playbackDevice.play(churchOrgan, 15s);
#endif

    try
    {
        return app.exec();
    }
    catch (std::exception& e)
    {
        app.thread().halt();
        ng::service<ng::debug::logger>() << "neoGFX Design Studio: terminating with exception: " << e.what() << std::endl;
        ng::service<ng::i_surface_manager>().display_error_message(app.name().empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + app.name(), "main: terminating with exception: "_t + e.what());
        std::exit(EXIT_FAILURE);
    }
    catch (...)
    {
        app.thread().halt();
        ng::service<ng::debug::logger>() << "neoGFX Design Studio: terminating with unknown exception" << std::endl;
        ng::service<ng::i_surface_manager>().display_error_message(app.name().empty() ? "Abnormal Program Termination"_t : "Abnormal Program Termination - "_t + app.name(), "main: terminating with unknown exception"_t);
        std::exit(EXIT_FAILURE);
    }
}

