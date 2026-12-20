// telnet.cpp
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

#include <neogfx/neogfx.hpp>

#include "telnet.hpp"

namespace neogfx::DesignStudio
{
    secure_binary_packet::secure_binary_packet(contents_type const& aContents) :
        iContents(aContents)
    {
    }

    secure_binary_packet::secure_binary_packet(void const* aPointer, size_type aLength) :
        iContents(static_cast<const_pointer>(aPointer), static_cast<const_pointer>(aPointer) + aLength)
    {
    }

    secure_binary_packet::secure_binary_packet(secure_binary_packet const& aOther) :
        iContents(aOther.iContents)
    {
    }

    secure_binary_packet::~secure_binary_packet()
    {
        clear();
    }

    secure_binary_packet& secure_binary_packet::operator=(secure_binary_packet const& aOther)
    {
        if (this != &aOther)
        {
            clear();
            iContents = aOther.iContents;
        }
        return *this;
    }

    secure_binary_packet::const_pointer secure_binary_packet::data() const
    {
        if (empty())
            throw packet_empty();
        return &iContents[0];
    }

    secure_binary_packet::pointer secure_binary_packet::data()
    {
        if (empty())
            throw packet_empty();
        return &iContents[0];
    }

    secure_binary_packet::size_type secure_binary_packet::length() const
    {
        return iContents.size();
    }

    bool secure_binary_packet::has_max_length() const
    {
        return false;
    }

    secure_binary_packet::size_type secure_binary_packet::max_length() const
    {
        return iContents.max_size();
    }

    void secure_binary_packet::clear()
    {
        // zero the whole capacity as clear() keeps the allocation
        iContents.resize(iContents.capacity());
        neolib::secure_erase(iContents.data(), iContents.size());
        iContents.clear();
    }

    bool secure_binary_packet::take_some(const_pointer& aFirst, const_pointer aLast)
    {
        if (aFirst == aLast)
            return false;
        iContents.insert(iContents.end(), aFirst, aLast);
        aFirst = aLast;
        return true;
    }

    secure_binary_packet::clone_pointer secure_binary_packet::clone() const
    {
        return clone_pointer(new secure_binary_packet(*this));
    }

    void secure_binary_packet::copy_from(neolib::i_packet const& aSource)
    {
        clear();
        if (aSource.length() != 0)
            iContents.assign(aSource.data(), aSource.data() + aSource.length());
    }

    secure_binary_packet::contents_type const& secure_binary_packet::contents() const
    {
        return iContents;
    }

    secure_binary_packet::contents_type& secure_binary_packet::contents()
    {
        return iContents;
    }

    telnet::telnet()
    {
    }

    void telnet::start()
    {
    }

    void telnet::resize_window(std::uint16_t aWidth, std::uint16_t aHeight)
    {
        iWindowWidth = aWidth;
        iWindowHeight = aHeight;
        connection().send_packet(packet_type::contents_type{
            static_cast<char>(code::IAC),
            static_cast<char>(command::Suboption),
            static_cast<char>(sub_command::NegotiateAboutWindowSize),
            static_cast<char>(iWindowWidth >> 8u), static_cast<char>(iWindowWidth),
            static_cast<char>(iWindowHeight >> 8u), static_cast<char>(iWindowHeight),
            static_cast<char>(code::IAC),
            static_cast<char>(command::SuboptionEnd) });
    }

    void telnet::input(std::string const& aText)
    {
        connection().send_packet(packet_type{ aText.data(), aText.length() });
    }

    void telnet::connect(std::string const& aHost)
    {
        iConnection.emplace(neolib::service<neolib::i_async_task>(), aHost, 23);
        connection().PacketArrived([&](packet_type const& aData)
        {
            iBuffer.insert(iBuffer.end(), aData.data(), aData.data() + aData.length());
            process_buffer();
        });
        connection().ConnectionFailure([&](const boost::system::error_code& aError)
        {
            ConnectionFailure(aError);
        });
        connection().ConnectionClosed([&]()
        {
            Disconnected();
        });
    }

    telnet::stream_type& telnet::connection()
    {
        return iConnection.value();
    }

    void telnet::process_buffer()
    {
        thread_local std::vector<std::uint8_t> temp;
        temp = iBuffer;
        iBuffer.clear();
        thread_local std::string someText;
        someText.clear();
        for (auto i = temp.begin(); i != temp.end();)
        {
            bool needMore = false;
            auto next = *i++;

            if (static_cast<code>(next) == code::IAC)
            {
                if (i == temp.end())
                    needMore = true;
                else
                {
                    next = *i++;
                    switch (static_cast<code>(next))
                    {
                    case code::SE:
                        break;
                    case code::NOP:
                        break;
                    case code::DataMark:
                        break;
                    case code::Break:
                        break;
                    case code::InterruptProcess:
                        break;
                    case code::AbortOutput:
                        break;
                    case code::AreYouThere:
                        break;
                    case code::EraseCharacter:
                        break;
                    case code::EraseLine:
                        break;
                    case code::GoAhead:
                        break;
                    case code::SB:
                        break;
                    case code::WILL:
                        if (i == temp.end())
                            needMore = true;
                        else
                            next = *i++;
                        break;
                    case code::WONT:
                        if (i == temp.end())
                            needMore = true;
                        else
                            ++i;
                        break;
                    case code::DO:
                        if (i == temp.end())
                            needMore = true;
                        else
                        {
                            next = *i++;
                            switch (static_cast<sub_command>(next))
                            {
                            case sub_command::Echo:
                                connection().send_packet(packet_type::contents_type{
                                    static_cast<char>(code::IAC),
                                    static_cast<char>(code::WILL),
                                    static_cast<char>(sub_command::Echo) });
                                break;
                            case sub_command::TerminalType:
                                connection().send_packet(packet_type::contents_type{ 
                                    static_cast<char>(code::IAC), static_cast<char>(code::WILL), 
                                    static_cast<char>(sub_command::TerminalType) });
                                connection().send_packet(packet_type::contents_type{
                                    static_cast<char>(code::IAC), 
                                    static_cast<char>(command::Suboption), 
                                    static_cast<char>(sub_command::TerminalType),
                                    '\0', 'X', 'T', 'E', 'R', 'M',
                                    static_cast<char>(code::IAC),
                                    static_cast<char>(command::SuboptionEnd) });
                                break;
                            case sub_command::NegotiateAboutWindowSize:
                                connection().send_packet(packet_type::contents_type{
                                    static_cast<char>(code::IAC), static_cast<char>(code::WILL),
                                    static_cast<char>(sub_command::NegotiateAboutWindowSize) });
                                connection().send_packet(packet_type::contents_type{
                                    static_cast<char>(code::IAC),
                                    static_cast<char>(command::Suboption),
                                    static_cast<char>(sub_command::NegotiateAboutWindowSize),
                                    static_cast<char>(iWindowWidth >> 8u), static_cast<char>(iWindowWidth),
                                    static_cast<char>(iWindowHeight >> 8u), static_cast<char>(iWindowHeight),
                                    static_cast<char>(code::IAC),
                                    static_cast<char>(command::SuboptionEnd) });
                                break;
                            default:
                                connection().send_packet(packet_type::contents_type{
                                    static_cast<char>(code::IAC),
                                    static_cast<char>(code::WONT),
                                    static_cast<char>(next) });
                                break;
                            }
                        }
                        break;
                    case code::DONT:
                        if (i == temp.end())
                            needMore = true;
                        else
                        {
                            next = *i++;
                            switch (static_cast<sub_command>(next))
                            {
                            case sub_command::Echo:
                                connection().send_packet(packet_type::contents_type{
                                    static_cast<char>(code::IAC),
                                    static_cast<char>(code::WONT),
                                    static_cast<char>(sub_command::Echo) });
                                break;
                            default:
                                connection().send_packet(packet_type::contents_type{
                                    static_cast<char>(code::IAC),
                                    static_cast<char>(code::WONT),
                                    static_cast<char>(next) });
                                break;
                            }
                        }
                        break;
                    case code::IAC:
                        someText.push_back(next);
                        i = temp.erase(temp.begin(), i);
                        break;
                    }
                }
            }
            else
                someText.push_back(next);

            if (needMore)
                break;

            i = temp.erase(temp.begin(), i);
        }
        if (!temp.empty())
            iBuffer = temp;
        if (!someText.empty())
            Output(someText);
    }
}
