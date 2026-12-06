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

// Implementation details shared by the backends: byte encoding, per channel sequencing (and the loss
// estimate it gives) and round trip measurement.

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <array>
#include <chrono>
#include <span>
#include <vector>
#include <optional>

#include <game_net/transport.hpp>

namespace neogames::net::detail
{
    using clock = std::chrono::steady_clock;

    inline std::uint64_t now_us()
    {
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(clock::now().time_since_epoch()).count());
    }

    class byte_writer
    {
    public:
        byte_writer& u8(std::uint8_t aValue)
        {
            iBytes.push_back(static_cast<std::byte>(aValue));
            return *this;
        }
        byte_writer& u16(std::uint16_t aValue)
        {
            return u8(static_cast<std::uint8_t>(aValue)).u8(static_cast<std::uint8_t>(aValue >> 8));
        }
        byte_writer& u64(std::uint64_t aValue)
        {
            for (int i = 0; i < 8; ++i)
                u8(static_cast<std::uint8_t>(aValue >> (8 * i)));
            return *this;
        }
        byte_writer& bytes(std::span<std::byte const> aBytes)
        {
            iBytes.insert(iBytes.end(), aBytes.begin(), aBytes.end());
            return *this;
        }
        std::span<std::byte const> view() const
        {
            return iBytes;
        }
        std::vector<std::byte>& buffer()
        {
            return iBytes;
        }
    private:
        std::vector<std::byte> iBytes;
    };

    class byte_reader
    {
    public:
        explicit byte_reader(std::span<std::byte const> aBytes) : iBytes{ aBytes } {}
    public:
        bool u8(std::uint8_t& aValue)
        {
            if (iBytes.empty())
                return false;
            aValue = static_cast<std::uint8_t>(iBytes.front());
            iBytes = iBytes.subspan(1);
            return true;
        }
        bool u16(std::uint16_t& aValue)
        {
            std::uint8_t lo = 0u, hi = 0u;
            if (!u8(lo) || !u8(hi))
                return false;
            aValue = static_cast<std::uint16_t>(lo | (hi << 8));
            return true;
        }
        bool u64(std::uint64_t& aValue)
        {
            if (iBytes.size() < 8u)
                return false;
            aValue = 0u;
            for (int i = 0; i < 8; ++i)
                aValue |= static_cast<std::uint64_t>(static_cast<std::uint8_t>(iBytes[static_cast<std::size_t>(i)])) << (8 * i);
            iBytes = iBytes.subspan(8);
            return true;
        }
        std::span<std::byte const> rest() const
        {
            return iBytes;
        }
    private:
        std::span<std::byte const> iBytes;
    };

    // a is newer than b (16-bit sequence numbers that wrap)
    inline bool sequence_newer(std::uint16_t a, std::uint16_t b)
    {
        return a != b && static_cast<std::uint16_t>(a - b) < 0x8000u;
    }

    // Numbers the unreliable messages sent on each channel and, receiving, drops the stale ones (sequenced
    // delivery) and estimates loss from the gaps.
    class sequencer
    {
    public:
        std::uint16_t next(channel_id aChannel)
        {
            return iNext[aChannel % MaxChannels]++;
        }
        // should a message with this sequence number be delivered?
        bool receive(channel_id aChannel, std::uint16_t aSequence, bool aSequenced)
        {
            auto& latest = iLatest[aChannel % MaxChannels];
            if (!latest)
            {
                latest = aSequence;
                record(0u);
                return true;
            }
            if (sequence_newer(aSequence, *latest))
            {
                record(static_cast<std::uint16_t>(aSequence - *latest - 1u));
                latest = aSequence;
                return true;
            }
            // late (or duplicated): counted as arriving (it was guessed lost when the gap appeared)
            if (iLossEstimate > 0.0f)
                iLossEstimate = std::max(0.0f, iLossEstimate - Smoothing);
            return !aSequenced;
        }
        float loss() const
        {
            return iLossEstimate;
        }
    private:
        static constexpr float Smoothing = 0.02f;
        void record(std::uint16_t aLost)
        {
            // each message received, and each one missing before it, nudges the estimate
            for (std::uint16_t i = 0; i < std::min<std::uint16_t>(aLost, 64u); ++i)
                iLossEstimate += (1.0f - iLossEstimate) * Smoothing;
            iLossEstimate += (0.0f - iLossEstimate) * Smoothing;
        }
    private:
        std::array<std::uint16_t, MaxChannels> iNext{};
        std::array<std::optional<std::uint16_t>, MaxChannels> iLatest{};
        float iLossEstimate = 0.0f;
    };

    // smoothed round trip and jitter (RFC 6298 style)
    class latency
    {
    public:
        void sample(float aRoundTripMs)
        {
            if (!iPrimed)
            {
                iPing = aRoundTripMs;
                iJitter = aRoundTripMs / 2.0f;
                iPrimed = true;
                return;
            }
            iJitter += (std::abs(aRoundTripMs - iPing) - iJitter) * 0.25f;
            iPing += (aRoundTripMs - iPing) * 0.125f;
        }
        float ping() const { return iPing; }
        float jitter() const { return iJitter; }
    private:
        bool iPrimed = false;
        float iPing = 0.0f;
        float iJitter = 0.0f;
    };
}
