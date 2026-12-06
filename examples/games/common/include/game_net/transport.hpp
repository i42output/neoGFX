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

// Game networking transports: one interface, several backends.
//
// A game sends binary messages on channels, choosing per message how each is delivered:
//
//   Reliable             arrives, in order with every other reliable message on its channel (an RPC, chat,
//                        an entity spawning, a kill)
//   Unreliable           may be lost; arrives as soon as possible (a sound, a hit marker)
//   UnreliableSequenced  may be lost, and one older than the newest already delivered on its channel is
//                        dropped (world snapshots, player input streams: only the latest matters)
//
// which covers an MMO (mostly reliable, modest rates) as well as a fast shooter or a battle royale (20-128 Hz
// unreliable snapshots and input, server side lag compensation needing each connection's latency, up to ~100
// players a server).
//
// Backends:
//
//   Custom  neolib: reliable messages over TCP (neolib::tcp_packet_stream_server/packet_stream with a length
//           framed binary packet); unreliable messages over UDP (on the same port, the io_context of the same
//           neolib task), each client's UDP endpoint bound to its TCP connection by a token sent over TCP.
//           Until the UDP path is confirmed (or if it never is: UDP blocked), unreliable messages go over TCP.
//           TCP orders everything, so the Custom backend's channels share one reliable stream.
//   Steam   ISteamNetworkingSockets (Valve's open source GameNetworkingSockets, or the Steamworks SDK):
//           reliable and unreliable messages over its UDP protocol (encrypted, with congestion control);
//           each channel is a lane, so a large reliable message on one channel doesn't hold up another.
//           Built when NEOGAMES_NET_STEAM is defined (CMake option NEOGAMES_NET_STEAM).
//
// Threading: every event is raised on the thread that owns the transport. Custom: from the handlers of the
// neolib task's io_context (which the owner polls: a neoGFX app polls its app thread's), and from poll().
// Steam: from poll(). An event handler may send() and disconnect(); it must not destroy the transport.
// Nothing here blocks (connect() included).

#include <neolib/neolib.hpp>

#include <cstdint>
#include <cstddef>
#include <chrono>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace neolib
{
    class i_async_task;
}

namespace neogames::net
{
    using connection_id = std::uint32_t;
    using channel_id = std::uint8_t;
    using payload = std::span<std::byte const>;

    inline constexpr channel_id MaxChannels = 16u;

    inline payload as_payload(std::string_view aText)
    {
        return std::as_bytes(std::span<char const>{ aText.data(), aText.size() });
    }

    inline std::string_view as_string_view(payload aPayload)
    {
        return std::string_view{ reinterpret_cast<char const*>(aPayload.data()), aPayload.size() };
    }

    enum class delivery : std::uint8_t
    {
        Reliable,
        Unreliable,
        UnreliableSequenced
    };

    enum class backend
    {
        Custom,
        Steam
    };

    std::string_view to_string(backend aBackend);
    std::optional<backend> backend_from_string(std::string_view aName);
    bool backend_available(backend aBackend);
    std::vector<backend> available_backends();

    struct connection_stats
    {
        float pingMs = 0.0f;            // round trip
        float jitterMs = 0.0f;          // mean deviation of the round trip
        float incomingLoss = 0.0f;      // fraction (0-1) of unreliable messages from the peer lost
        bool unreliablePath = false;    // unreliable messages really are unreliable (not falling back to a reliable stream)
        std::uint64_t bytesSent = 0u;
        std::uint64_t bytesReceived = 0u;
    };

    struct server_config
    {
        std::uint16_t port = 0u;
        std::size_t maxConnections = 64u;
        channel_id channels = 4u;
        std::chrono::milliseconds timeout{ 10000 };
    };

    struct client_config
    {
        channel_id channels = 4u;
        std::chrono::milliseconds timeout{ 10000 };
    };

    class i_server_events
    {
    public:
        virtual ~i_server_events() = default;
    public:
        virtual void client_connected(connection_id aConnection) = 0;
        virtual void client_message(connection_id aConnection, channel_id aChannel, payload aMessage) = 0;
        // raised once for every connection that was connected: when the client goes, times out, or after the
        // server disconnect()s it
        virtual void client_disconnected(connection_id aConnection, std::string_view aReason) = 0;
    };

    class i_server_transport
    {
    public:
        virtual ~i_server_transport() = default;
    public:
        virtual backend type() const = 0;
        virtual std::uint16_t port() const = 0;
        virtual server_config const& config() const = 0;
        // drive the transport: timeouts, keep-alives and latency probes (both backends); messages and
        // connection changes (Steam). Call it every frame or tick.
        virtual void poll() = 0;
        virtual void send(connection_id aConnection, channel_id aChannel, payload aMessage, delivery aDelivery = delivery::Reliable) = 0;
        virtual void send(std::span<connection_id const> aConnections, channel_id aChannel, payload aMessage, delivery aDelivery = delivery::Reliable);
        // reliable messages already sent are delivered first (as far as the backend can)
        virtual void disconnect(connection_id aConnection, std::string_view aReason) = 0;
        virtual std::size_t connection_count() const = 0;
        virtual std::optional<connection_stats> stats(connection_id aConnection) const = 0;
        // the largest unreliable message sent as one datagram (larger ones are sent reliably (Custom) or
        // fragmented (Steam, where losing a fragment loses the message))
        virtual std::size_t max_unreliable_payload() const = 0;
    };

    class i_client_events
    {
    public:
        virtual ~i_client_events() = default;
    public:
        virtual void connected() = 0;
        virtual void connection_failed(std::string_view aReason) = 0;
        virtual void message(channel_id aChannel, payload aMessage) = 0;
        virtual void disconnected(std::string_view aReason) = 0;
    };

    class i_client_transport
    {
    public:
        virtual ~i_client_transport() = default;
    public:
        virtual backend type() const = 0;
        // asynchronous: connected() or connection_failed() follows. The Steam backend takes an IP address
        // (or "localhost"): it has no asynchronous name lookup.
        virtual void connect(std::string_view aHost, std::uint16_t aPort) = 0;
        virtual bool is_connected() const = 0;
        virtual void poll() = 0;
        virtual void send(channel_id aChannel, payload aMessage, delivery aDelivery = delivery::Reliable) = 0;
        // no event is raised for a close the client asks for
        virtual void close() = 0;
        virtual connection_stats stats() const = 0;
        virtual std::size_t max_unreliable_payload() const = 0;
    };

    struct backend_unavailable : std::runtime_error
    {
        explicit backend_unavailable(backend aBackend) :
            std::runtime_error{ "neogames::net: backend not available in this build: " + std::string{ to_string(aBackend) } } {}
    };

    struct transport_error : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    // aIoTask: the neolib task whose io_context the Custom backend uses (the Steam backend ignores it)
    std::unique_ptr<i_server_transport> create_server_transport(backend aBackend, neolib::i_async_task& aIoTask, server_config const& aConfig, i_server_events& aEvents);
    std::unique_ptr<i_client_transport> create_client_transport(backend aBackend, neolib::i_async_task& aIoTask, client_config const& aConfig, i_client_events& aEvents);
}
