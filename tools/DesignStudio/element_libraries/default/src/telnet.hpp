// telnet.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2022 Leigh Johnston
  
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

#include <neolib/io/packet_stream.hpp>

#include <neogfx/tools/DesignStudio/console_client.hpp>

#include <neolib/secure/secure_string.hpp>

namespace neogfx::DesignStudio
{
    // a binary packet whose contents are held in memory that is zeroed before being freed, so that
    // anything typed into the session (e.g. passwords) is erased from every copy of every packet
    class secure_binary_packet : public neolib::i_packet
    {
    public:
        typedef std::vector<char, neolib::secure_allocator<char>> contents_type;
    public:
        secure_binary_packet(contents_type const& aContents = contents_type{});
        secure_binary_packet(void const* aPointer, size_type aLength);
        secure_binary_packet(secure_binary_packet const& aOther);
        ~secure_binary_packet();
        secure_binary_packet& operator=(secure_binary_packet const& aOther);
    public:
        const_pointer data() const final;
        pointer data() final;
        size_type length() const final;
        bool has_max_length() const final;
        size_type max_length() const final;
        void clear() final;
        bool take_some(const_pointer& aFirst, const_pointer aLast) final;
        clone_pointer clone() const final;
        void copy_from(neolib::i_packet const& aSource) final;
    public:
        contents_type const& contents() const;
        contents_type& contents();
    private:
        contents_type iContents;
    };

    class telnet : public console_client
    {
    private:
        typedef secure_binary_packet packet_type;
        typedef neolib::packet_stream<packet_type, neolib::tcp_protocol> stream_type;
    public:
        define_event(ConnectionFailure, connection_failure, const boost::system::error_code&)
        define_event(Disconnected, disconnected)
    private:
        enum class code : std::uint8_t
        {
            SE                  = 240,
            NOP                 = 241,
            DataMark            = 242,
            Break               = 243,
            InterruptProcess    = 244,
            AbortOutput         = 245,
            AreYouThere         = 246,
            EraseCharacter      = 247,
            EraseLine           = 248,
            GoAhead             = 249,
            SB                  = 250,
            WILL                = 251,
            WONT                = 252,
            DO                  = 253,
            DONT                = 254,
            IAC                 = 255
        };
        enum class sub_command : std::uint8_t
        {   
            Echo                        = 0x01,
            TerminalType                = 0x18,
            NegotiateAboutWindowSize    = 0x1F,
        };
        enum class command : std::uint8_t 
        {
            SuboptionEnd    = 240,
            Suboption       = 250
        };
    public:
        telnet();
    public:
        void start() final;
        void resize_window(std::uint16_t aWidth, std::uint16_t aHeight) final;
        void input(std::string const& aText) final;
        void connect(std::string const& aHost);
    private:
        stream_type& connection();
        void process_buffer();
    private:
        std::optional<stream_type> iConnection;
        std::uint16_t iWindowWidth = 80;
        std::uint16_t iWindowHeight = 25;
        std::vector<std::uint8_t> iBuffer;
    };
}
