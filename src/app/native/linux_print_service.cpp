// linux_print_service.cpp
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

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>

#include <dlfcn.h>
#include <unistd.h>

#include "linux_print_service.hpp"
#include "pdf_print_job.hpp"

namespace neogfx::native::linux
{
    namespace
    {
        // (from cups/cups.h: CUPS is found when it's used so that neoGFX can be built, and used, without it)
        struct cups_option
        {
            char* name;
            char* value;
        };
        struct cups_destination
        {
            char* name;
            char* instance;
            int isDefault;
            int optionCount;
            cups_option* options;
        };

        struct cups
        {
            int (*getDests)(cups_destination**) = nullptr;
            void (*freeDests)(int, cups_destination*) = nullptr;
            char const* (*getOption)(char const*, int, cups_option*) = nullptr;
            int (*addOption)(char const*, char const*, int, cups_option**) = nullptr;
            void (*freeOptions)(int, cups_option*) = nullptr;
            int (*printFile)(char const*, char const*, char const*, int, cups_option*) = nullptr;
            char const* (*lastErrorString)() = nullptr;

            cups()
            {
                auto const library = ::dlopen("libcups.so.2", RTLD_NOW | RTLD_LOCAL);
                if (library == nullptr)
                    return;
                auto const find = [&](auto& aFunction, char const* aName) { aFunction = reinterpret_cast<std::remove_reference_t<decltype(aFunction)>>(::dlsym(library, aName)); };
                find(getDests, "cupsGetDests");
                find(freeDests, "cupsFreeDests");
                find(getOption, "cupsGetOption");
                find(addOption, "cupsAddOption");
                find(freeOptions, "cupsFreeOptions");
                find(printFile, "cupsPrintFile");
                find(lastErrorString, "cupsLastErrorString");
            }
            bool available() const
            {
                return getDests && freeDests && getOption && addOption && freeOptions && printFile && lastErrorString;
            }
            static cups const& instance()
            {
                static cups const sInstance;
                return sInstance;
            }
        };

        std::string temporary_file()
        {
            auto name = (std::filesystem::temp_directory_path() / "neogfx-print-XXXXXX").string();
            auto const file = ::mkstemp(name.data()); // (readable by the user alone)
            if (file == -1)
                throw i_print_service::print_error{ "can't make a temporary file" };
            ::close(file);
            return name;
        }

        class print_job : public pdf_print_job
        {
        public:
            print_job(print_settings const& aSettings, std::string const& aFile) :
                pdf_print_job{ aSettings, aFile }, iSettings{ aSettings }, iFile{ aFile }
            {
            }
            ~print_job()
            {
                std::error_code ec;
                std::filesystem::remove(iFile, ec);
            }
        public:
            void end() override
            {
                pdf_print_job::end();
                auto const& lib = cups::instance();
                cups_option* options = nullptr;
                int count = 0;
                auto const add = [&](char const* aName, std::string const& aValue) { count = lib.addOption(aName, aValue.c_str(), count, &options); };
                // (the PDF's pages are already turned if they are landscape)
                auto const& paper = iSettings.paper.extents;
                add("media", std::format("Custom.{}x{}mm", std::round(paper.cx * 100.0) / 100.0, std::round(paper.cy * 100.0) / 100.0));
                for (auto const& [name, media] : { std::pair{ "A3", "iso_a3_297x420mm" }, { "A4", "iso_a4_210x297mm" }, { "A5", "iso_a5_148x210mm" }, { "B4", "iso_b4_250x353mm" }, 
                    { "B5", "iso_b5_176x250mm" }, { "Letter", "na_letter_8.5x11in" }, { "Legal", "na_legal_8.5x14in" }, { "Tabloid", "na_ledger_11x17in" }, { "Executive", "na_executive_7.25x10.5in" } })
                    if (iSettings.paper.name == name)
                        add("media", media);
                add("copies", std::to_string(iSettings.copies));
                add("print-color-mode", iSettings.color ? "color" : "monochrome");
                // (which edge depends on how the page is read)
                add("sides", iSettings.sides == print_sides::One ? "one-sided" : iSettings.sides == print_sides::TwoLongEdge ? "two-sided-long-edge" : "two-sided-short-edge");
                add("print-scaling", "none");
                auto const id = lib.printFile(iSettings.printer.c_str(), iFile.c_str(), iSettings.title.c_str(), count, options);
                lib.freeOptions(count, options);
                if (id == 0)
                    throw i_print_service::print_error{ lib.lastErrorString() };
            }
        private:
            print_settings iSettings;
            std::string iFile;
        };
    }

    std::vector<printer_info> print_service::printers() const
    {
        std::vector<printer_info> result;
        auto const& lib = cups::instance();
        if (!lib.available())
            return result;
        cups_destination* destinations = nullptr;
        auto const count = lib.getDests(&destinations);
        for (int i = 0; i < count; ++i)
        {
            auto const& d = destinations[i];
            if (d.instance != nullptr) // (a user's saved options for a printer)
                continue;
            auto const option = [&](char const* aName) -> std::string
            {
                auto const value = lib.getOption(aName, d.optionCount, d.options);
                return value != nullptr ? value : "";
            };
            printer_info info;
            info.id = d.name;
            info.name = option("printer-info");
            if (info.name.empty())
                info.name = info.id;
            info.isDefault = d.isDefault != 0;
            // (cups_ptype_t: CUPS_PRINTER_COLOR, CUPS_PRINTER_DUPLEX)
            auto const type = std::strtoul(option("printer-type").c_str(), nullptr, 10);
            info.color = (type & 0x8u) != 0u;
            info.duplex = (type & 0x10u) != 0u;
            info.papers = standard_papers();
            result.push_back(std::move(info));
        }
        lib.freeDests(count, destinations);
        return result;
    }

    std::unique_ptr<i_print_job> print_service::start_job(print_settings const& aSettings)
    {
        if (!cups::instance().available())
            throw print_error{ "CUPS isn't installed" };
        auto settings = aSettings;
        if (settings.printer.empty())
            for (auto const& printer : printers())
                if (printer.isDefault || settings.printer.empty())
                    settings.printer = printer.id;
        if (settings.printer.empty())
            throw print_error{ "there are no printers" };
        return std::make_unique<print_job>(settings, temporary_file());
    }
}

template<> neogfx::i_print_service& services::start_service<neogfx::i_print_service>()
{
    static neogfx::native::linux::print_service sPrintService;
    return sPrintService;
}
