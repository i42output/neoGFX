/*
neogfx C++ App/Game Engine - Examples - Games - Common - Networking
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

#pragma once

// A length framed binary packet for neolib's packet streams: a 32-bit little endian body length, then the
// body. (neolib::binary_packet has no framing: it takes whatever arrives as one packet.)

#include <neolib/neolib.hpp>

#include <cstdint>
#include <cstddef>
#include <span>
#include <vector>

#include <neolib/io/i_packet.hpp>

namespace neogames::net
{
    class framed_packet : public neolib::i_basic_packet<char>
    {
        using base_type = neolib::i_basic_packet<char>;
    public:
        using character_type = base_type::character_type;
        using const_pointer = base_type::const_pointer;
        using pointer = base_type::pointer;
        using size_type = base_type::size_type;
        using clone_pointer = base_type::clone_pointer;
    public:
        static constexpr size_type HeaderSize = 4u;
        static constexpr size_type MaxBodySize = 4u * 1024u * 1024u;
    public:
        framed_packet() = default;
        explicit framed_packet(std::span<std::byte const> aBody)
        {
            auto const length = static_cast<std::uint32_t>(aBody.size());
            iContents.reserve(HeaderSize + aBody.size());
            for (int i = 0; i < 4; ++i)
                iContents.push_back(static_cast<char>((length >> (8 * i)) & 0xFFu));
            for (auto b : aBody)
                iContents.push_back(static_cast<char>(b));
        }
        framed_packet(framed_packet const& aOther) = default;
        framed_packet& operator=(framed_packet const& aOther) = default;
    public:
        const_pointer data() const final
        {
            if (empty())
                throw base_type::packet_empty();
            return iContents.data();
        }
        pointer data() final
        {
            if (empty())
                throw base_type::packet_empty();
            return iContents.data();
        }
        size_type length() const final
        {
            return iContents.size();
        }
        bool has_max_length() const final
        {
            return false;
        }
        size_type max_length() const final
        {
            return HeaderSize + MaxBodySize;
        }
        void clear() final
        {
            iContents.clear();
        }
        // Takes what it can of a packet from [aFirst, aLast): true (with aFirst after it) once it is complete.
        // A length over MaxBodySize is a protocol violation: the packet then swallows everything after it and
        // never completes (the peer is left to time out) rather than throwing out of an io handler.
        bool take_some(const_pointer& aFirst, const_pointer aLast) final
        {
            if (iPoisoned)
            {
                aFirst = aLast;
                return false;
            }
            while (aFirst != aLast)
            {
                if (iContents.size() < HeaderSize)
                {
                    iContents.push_back(*aFirst++);
                    if (iContents.size() == HeaderSize && body_length() > MaxBodySize)
                    {
                        iPoisoned = true;
                        iContents.clear();
                        aFirst = aLast;
                        return false;
                    }
                }
                else
                {
                    auto const wanted = HeaderSize + body_length() - iContents.size();
                    auto const available = static_cast<size_type>(aLast - aFirst);
                    auto const take = wanted < available ? wanted : available;
                    iContents.insert(iContents.end(), aFirst, aFirst + take);
                    aFirst += take;
                }
                if (complete())
                    return true;
            }
            return complete();
        }
        clone_pointer clone() const final
        {
            return clone_pointer{ new framed_packet{ *this } };
        }
        void copy_from(neolib::i_basic_packet<char> const& aSource) final
        {
            iContents.assign(aSource.begin(), aSource.end());
        }
    public:
        bool complete() const
        {
            return iContents.size() >= HeaderSize && iContents.size() == HeaderSize + body_length();
        }
        std::span<std::byte const> body() const
        {
            if (!complete())
                return {};
            return std::as_bytes(std::span<char const>{ iContents.data() + HeaderSize, iContents.size() - HeaderSize });
        }
    private:
        size_type body_length() const
        {
            std::uint32_t length = 0u;
            for (int i = 0; i < 4; ++i)
                length |= static_cast<std::uint32_t>(static_cast<unsigned char>(iContents[static_cast<std::size_t>(i)])) << (8 * i);
            return length;
        }
    private:
        std::vector<char> iContents;
        bool iPoisoned = false;
    };
}
