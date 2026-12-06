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

// The Custom backend: neolib's TCP packet streams for reliable messages, a UDP socket (same port, same
// io_context) for unreliable ones.
//
// TCP frame body:  [u8 frame] ...
//     Data     [channel] [message]
//     UdpToken [u64 token]                  server -> client, once, on connecting
//     Ping     [u64 sender's clock us]
//     Pong     [u64 the ping's clock us]
//     Bye      [reason text]                before the sender closes
//
// UDP datagram:    [u8 0xA7] [u8 type] [u64 token] ...
//     Data     [channel] [u8 sequenced] [u16 sequence] [message]
//     Bind                                  client -> server until BindAck: "this endpoint is me"
//     BindAck                               server -> client: the UDP path works both ways
//     Ping / Pong [u64 clock us]

#include <game_net/transport.hpp>
#include <game_net/framed_packet.hpp>

#include <array>
#include <functional>
#include <map>
#include <random>
#include <unordered_map>

#include <boost/asio.hpp>

#include <neolib/task/i_async_task.hpp>
#include <neolib/io/packet_stream.hpp>
#include <neolib/io/tcp_packet_stream_server.hpp>

#include "wire.hpp"

namespace neogames::net
{
    std::unique_ptr<i_server_transport> create_custom_server_transport(neolib::i_async_task& aIoTask, server_config const& aConfig, i_server_events& aEvents);
    std::unique_ptr<i_client_transport> create_custom_client_transport(neolib::i_async_task& aIoTask, client_config const& aConfig, i_client_events& aEvents);

    namespace
    {
        using namespace detail;
        using udp = boost::asio::ip::udp;

        enum class tcp_frame : std::uint8_t
        {
            Data,
            UdpToken,
            Ping,
            Pong,
            Bye
        };

        enum class udp_type : std::uint8_t
        {
            Data,
            Bind,
            BindAck,
            Ping,
            Pong
        };

        constexpr std::uint8_t UdpMagic = 0xA7u;
        constexpr std::size_t MaxDatagram = 1200u;
        constexpr std::size_t UdpDataHeader = 1u + 1u + 8u + 1u + 1u + 2u;
        constexpr std::size_t MaxUnreliablePayload = MaxDatagram - UdpDataHeader;
        constexpr auto PingInterval = std::chrono::milliseconds{ 1000 };
        constexpr auto BindInterval = std::chrono::milliseconds{ 250 };
        constexpr int MaxBindAttempts = 40;
        constexpr auto CloseDrainLimit = std::chrono::milliseconds{ 2000 };

        boost::asio::io_context& io_context_of(neolib::i_async_task& aTask)
        {
            return aTask.io_context().native_object<boost::asio::io_context>();
        }

        std::uint64_t random_token()
        {
            static std::mt19937_64 sGenerator{ (static_cast<std::uint64_t>(std::random_device{}()) << 32) ^ std::random_device{}() ^ now_us() };
            std::uint64_t token = 0u;
            while (token == 0u)
                token = sGenerator();
            return token;
        }

        // A UDP socket whose pending receive keeps it (and its buffer) alive: the owner closes it and forgets
        // it; the aborted receive's handler is the last thing to touch it.
        struct udp_channel : std::enable_shared_from_this<udp_channel>
        {
            udp::socket socket;
            std::array<std::byte, 2048> buffer;
            udp::endpoint sender;
            std::function<void(std::span<std::byte const>, udp::endpoint const&)> datagram;

            explicit udp_channel(boost::asio::io_context& aIoContext) :
                socket{ aIoContext }
            {
            }
            void receive()
            {
                socket.async_receive_from(boost::asio::buffer(buffer.data(), buffer.size()), sender,
                    [self = shared_from_this()](boost::system::error_code const& aError, std::size_t aBytes)
                    {
                        if (aError == boost::asio::error::operation_aborted || !self->socket.is_open())
                            return;
                        // (other errors, e.g. Windows reporting an ICMP port unreachable as a reset: keep listening)
                        if (!aError && self->datagram)
                            self->datagram(std::span<std::byte const>{ self->buffer.data(), aBytes }, self->sender);
                        if (self->socket.is_open())
                            self->receive();
                    });
            }
            // unreliable: if the socket's buffer is full the datagram is dropped rather than waited for
            bool send_to(std::span<std::byte const> aBytes, udp::endpoint const& aTo)
            {
                boost::system::error_code ec;
                socket.send_to(boost::asio::buffer(aBytes.data(), aBytes.size()), aTo, 0, ec);
                return !ec;
            }
            void close()
            {
                datagram = nullptr;
                boost::system::error_code ec;
                socket.close(ec);
            }
        };

        byte_writer tcp_data(channel_id aChannel, payload aMessage)
        {
            byte_writer w;
            w.u8(static_cast<std::uint8_t>(tcp_frame::Data)).u8(aChannel).bytes(aMessage);
            return w;
        }

        byte_writer tcp_control(tcp_frame aFrame, std::uint64_t aValue)
        {
            byte_writer w;
            w.u8(static_cast<std::uint8_t>(aFrame)).u64(aValue);
            return w;
        }

        byte_writer tcp_bye(std::string_view aReason)
        {
            byte_writer w;
            w.u8(static_cast<std::uint8_t>(tcp_frame::Bye)).bytes(as_payload(aReason));
            return w;
        }

        byte_writer udp_header(udp_type aType, std::uint64_t aToken)
        {
            byte_writer w;
            w.u8(UdpMagic).u8(static_cast<std::uint8_t>(aType)).u64(aToken);
            return w;
        }

        struct parsed_datagram
        {
            udp_type type;
            std::uint64_t token;
            byte_reader body;
        };

        std::optional<parsed_datagram> parse_datagram(std::span<std::byte const> aBytes)
        {
            byte_reader r{ aBytes };
            std::uint8_t magic = 0u, type = 0u;
            std::uint64_t token = 0u;
            if (!r.u8(magic) || magic != UdpMagic || !r.u8(type) || type > static_cast<std::uint8_t>(udp_type::Pong) || !r.u64(token))
                return {};
            return parsed_datagram{ static_cast<udp_type>(type), token, r };
        }

        float round_trip_ms(std::uint64_t aSentUs)
        {
            auto const now = now_us();
            return now >= aSentUs ? static_cast<float>(now - aSentUs) / 1000.0f : 0.0f;
        }

        ///////////////////////////////////////////////////////////////////////
        // server
        ///////////////////////////////////////////////////////////////////////

        class custom_server_transport final : public i_server_transport
        {
            using stream_server = neolib::tcp_packet_stream_server<framed_packet>;
            using stream_type = stream_server::packet_stream_type;
            struct session
            {
                connection_id id = 0u;
                stream_type* stream = nullptr;
                neolib::sink sink;
                std::uint64_t token = 0u;
                bool announced = false;
                std::optional<udp::endpoint> udpEndpoint;
                sequencer sequence;
                latency lag;
                clock::time_point lastHeard;
                clock::time_point lastPing;
                std::optional<std::string> closing;
                clock::time_point closingSince;
                std::uint64_t bytesSent = 0u;
                std::uint64_t bytesReceived = 0u;
            };
        public:
            custom_server_transport(neolib::i_async_task& aIoTask, server_config const& aConfig, i_server_events& aEvents) :
                iConfig{ aConfig },
                iEvents{ aEvents },
                iTcp{ aIoTask, check_port(aConfig.port) },
                iUdp{ std::make_shared<udp_channel>(io_context_of(aIoTask)) }
            {
                boost::system::error_code ec;
                iUdp->socket.open(udp::v4(), ec);
                if (!ec)
                    iUdp->socket.bind(udp::endpoint{ udp::v4(), aConfig.port }, ec);
                if (!ec)
                    iUdp->socket.non_blocking(true, ec);
                if (ec)
                    throw transport_error{ "neogames::net: cannot bind UDP port " + std::to_string(aConfig.port) + ": " + ec.message() };
                iUdp->datagram = [this](std::span<std::byte const> aBytes, udp::endpoint const& aFrom) { on_datagram(aBytes, aFrom); };
                iUdp->receive();
                iSink += iTcp.packet_stream_added([this](stream_type& aStream) { on_added(aStream); });
                iSink += iTcp.packet_stream_removed([this](stream_type& aStream) { on_removed(aStream); });
            }
            ~custom_server_transport()
            {
                iUdp->close();
                iSink.clear();
                for (auto& s : iSessions)
                    s.second.sink.clear();
                iSessions.clear();
            }
        public:
            backend type() const final
            {
                return backend::Custom;
            }
            std::uint16_t port() const final
            {
                return iConfig.port;
            }
            server_config const& config() const final
            {
                return iConfig;
            }
            void poll() final
            {
                auto const now = clock::now();
                std::vector<connection_id> toClose;
                for (auto& [id, s] : iSessions)
                {
                    if (s.closing)
                    {
                        if (s.stream->underflow() || now - s.closingSince > CloseDrainLimit)
                            toClose.push_back(id);
                        continue;
                    }
                    if (now - s.lastHeard > iConfig.timeout)
                    {
                        begin_close(s, "timed out");
                        toClose.push_back(id);
                        continue;
                    }
                    if (now - s.lastPing >= PingInterval)
                    {
                        s.lastPing = now;
                        if (s.udpEndpoint)
                            send_datagram(s, udp_header(udp_type::Ping, s.token).u64(now_us()));
                        else
                            send_frame(s, tcp_control(tcp_frame::Ping, now_us()));
                    }
                }
                for (auto id : toClose)
                    close_now(id);
            }
            void send(connection_id aConnection, channel_id aChannel, payload aMessage, delivery aDelivery) final
            {
                auto s = find(aConnection);
                if (s == nullptr || s->closing)
                    return;
                if (aDelivery == delivery::Reliable || !s->udpEndpoint || aMessage.size() > MaxUnreliablePayload)
                    send_frame(*s, tcp_data(aChannel, aMessage));
                else
                {
                    auto datagram = udp_header(udp_type::Data, s->token);
                    datagram.u8(aChannel).u8(aDelivery == delivery::UnreliableSequenced ? 1u : 0u).u16(s->sequence.next(aChannel)).bytes(aMessage);
                    send_datagram(*s, datagram);
                }
            }
            using i_server_transport::send;
            void disconnect(connection_id aConnection, std::string_view aReason) final
            {
                auto s = find(aConnection);
                if (s == nullptr || s->closing)
                    return;
                send_frame(*s, tcp_bye(aReason));
                begin_close(*s, aReason);
            }
            std::size_t connection_count() const final
            {
                std::size_t count = 0u;
                for (auto const& s : iSessions)
                    if (s.second.announced && !s.second.closing)
                        ++count;
                return count;
            }
            std::optional<connection_stats> stats(connection_id aConnection) const final
            {
                auto existing = iSessions.find(aConnection);
                if (existing == iSessions.end())
                    return {};
                auto const& s = existing->second;
                return connection_stats{ s.lag.ping(), s.lag.jitter(), s.sequence.loss(), s.udpEndpoint.has_value(), s.bytesSent, s.bytesReceived };
            }
            std::size_t max_unreliable_payload() const final
            {
                return MaxUnreliablePayload;
            }
        private:
            static std::uint16_t check_port(std::uint16_t aPort)
            {
                if (aPort == 0u)
                    throw transport_error{ "neogames::net: the Custom backend needs a port (its UDP socket shares the TCP port)" };
                return aPort;
            }
            session* find(connection_id aConnection)
            {
                auto existing = iSessions.find(aConnection);
                return existing != iSessions.end() ? &existing->second : nullptr;
            }
            void begin_close(session& aSession, std::string_view aReason)
            {
                aSession.closing = std::string{ aReason };
                aSession.closingSince = clock::now();
            }
            void close_now(connection_id aConnection)
            {
                auto s = find(aConnection);
                if (s == nullptr)
                    return;
                auto stream = s->stream;
                // closing raises packet_stream_removed (on_removed forgets the session)...
                stream->close();
                // ...unless the stream wasn't connected
                if (find(aConnection) != nullptr)
                    on_removed(*stream);
            }
            void send_frame(session& aSession, byte_writer const& aFrame)
            {
                aSession.stream->send_packet(framed_packet{ aFrame.view() });
                aSession.bytesSent += framed_packet::HeaderSize + aFrame.view().size();
            }
            void send_datagram(session& aSession, byte_writer const& aDatagram)
            {
                if (aSession.udpEndpoint && iUdp->send_to(aDatagram.view(), *aSession.udpEndpoint))
                    aSession.bytesSent += aDatagram.view().size();
            }
            void on_added(stream_type& aStream)
            {
                auto const id = ++iNextId;
                auto& s = iSessions[id];
                s.id = id;
                s.stream = &aStream;
                s.token = random_token();
                s.lastHeard = s.lastPing = clock::now();
                iByStream[&aStream] = id;
                iByToken[s.token] = id;
                s.sink += aStream.packet_arrived([this, id](framed_packet const& aPacket) { on_frame(id, aPacket.body()); });
                if (connection_count() >= iConfig.maxConnections)
                {
                    send_frame(s, tcp_bye("server full"));
                    begin_close(s, "server full");
                    return;
                }
                send_frame(s, tcp_control(tcp_frame::UdpToken, s.token));
                s.announced = true;
                iEvents.client_connected(id);
            }
            void on_removed(stream_type& aStream)
            {
                auto byStream = iByStream.find(&aStream);
                if (byStream == iByStream.end())
                    return;
                auto const id = byStream->second;
                iByStream.erase(byStream);
                auto existing = iSessions.find(id);
                if (existing == iSessions.end())
                    return;
                bool const announced = existing->second.announced;
                std::string const reason = existing->second.closing.value_or("connection closed");
                iByToken.erase(existing->second.token);
                existing->second.sink.clear();
                iSessions.erase(existing);
                if (announced)
                    iEvents.client_disconnected(id, reason);
            }
            void on_frame(connection_id aConnection, payload aBody)
            {
                auto s = find(aConnection);
                if (s == nullptr)
                    return;
                s->lastHeard = clock::now();
                s->bytesReceived += framed_packet::HeaderSize + aBody.size();
                byte_reader r{ aBody };
                std::uint8_t frame = 0u;
                if (!r.u8(frame))
                    return;
                switch (static_cast<tcp_frame>(frame))
                {
                case tcp_frame::Data:
                    {
                        std::uint8_t channel = 0u;
                        if (r.u8(channel) && !s->closing && s->announced)
                            iEvents.client_message(aConnection, channel, r.rest());
                    }
                    break;
                case tcp_frame::Ping:
                    {
                        std::uint64_t t = 0u;
                        if (r.u64(t))
                            send_frame(*s, tcp_control(tcp_frame::Pong, t));
                    }
                    break;
                case tcp_frame::Pong:
                    {
                        std::uint64_t t = 0u;
                        if (r.u64(t))
                            s->lag.sample(round_trip_ms(t));
                    }
                    break;
                default:
                    // (a client's Bye: its connection closing follows)
                    break;
                }
            }
            void on_datagram(std::span<std::byte const> aBytes, udp::endpoint const& aFrom)
            {
                auto datagram = parse_datagram(aBytes);
                if (!datagram)
                    return;
                auto byToken = iByToken.find(datagram->token);
                if (byToken == iByToken.end())
                    return;
                auto const id = byToken->second;
                auto s = find(id);
                if (s == nullptr || s->closing)
                    return;
                // (a client's NAT may move its endpoint: the token says who it is)
                s->udpEndpoint = aFrom;
                s->lastHeard = clock::now();
                s->bytesReceived += aBytes.size();
                auto& r = datagram->body;
                switch (datagram->type)
                {
                case udp_type::Bind:
                    send_datagram(*s, udp_header(udp_type::BindAck, s->token));
                    break;
                case udp_type::Data:
                    {
                        std::uint8_t channel = 0u, sequenced = 0u;
                        std::uint16_t sequence = 0u;
                        if (r.u8(channel) && r.u8(sequenced) && r.u16(sequence) && s->sequence.receive(channel, sequence, sequenced != 0u))
                            iEvents.client_message(id, channel, r.rest());
                    }
                    break;
                case udp_type::Ping:
                    {
                        std::uint64_t t = 0u;
                        if (r.u64(t))
                            send_datagram(*s, udp_header(udp_type::Pong, s->token).u64(t));
                    }
                    break;
                case udp_type::Pong:
                    {
                        std::uint64_t t = 0u;
                        if (r.u64(t))
                            s->lag.sample(round_trip_ms(t));
                    }
                    break;
                default:
                    break;
                }
            }
        private:
            server_config iConfig;
            i_server_events& iEvents;
            stream_server iTcp;
            std::shared_ptr<udp_channel> iUdp;
            neolib::sink iSink;
            connection_id iNextId = 0u;
            std::map<connection_id, session> iSessions;
            std::unordered_map<stream_type const*, connection_id> iByStream;
            std::unordered_map<std::uint64_t, connection_id> iByToken;
        };

        ///////////////////////////////////////////////////////////////////////
        // client
        ///////////////////////////////////////////////////////////////////////

        class custom_client_transport final : public i_client_transport
        {
            using stream_type = neolib::packet_stream<framed_packet, neolib::tcp_protocol>;
            enum class state
            {
                Idle,
                Connecting,
                Connected
            };
        public:
            custom_client_transport(neolib::i_async_task& aIoTask, client_config const& aConfig, i_client_events& aEvents) :
                iIoTask{ aIoTask },
                iConfig{ aConfig },
                iEvents{ aEvents },
                iTcp{ aIoTask }
            {
                iSink += iTcp.connection_established([this]() { on_connected(); });
                iSink += iTcp.connection_failure([this](boost::system::error_code const& aError) { on_failure(aError.message()); });
                iSink += iTcp.packet_arrived([this](framed_packet const& aPacket) { on_frame(aPacket.body()); });
                iSink += iTcp.connection_closed([this]() { on_closed(); });
            }
            ~custom_client_transport()
            {
                iState = state::Idle;
                iSink.clear();
                close_udp();
            }
        public:
            backend type() const final
            {
                return backend::Custom;
            }
            void connect(std::string_view aHost, std::uint16_t aPort) final
            {
                close();
                iState = state::Connecting;
                iByeReason.reset();
                iToken = 0u;
                iUdpConfirmed = false;
                iBindAttempts = 0;
                iSequence = {};
                iLag = {};
                iBytesSent = iBytesReceived = 0u;
                iPort = aPort;
                iLastHeard = clock::now();
                iTcp.open(std::string{ aHost }, aPort);
            }
            bool is_connected() const final
            {
                return iState == state::Connected;
            }
            void poll() final
            {
                if (iState != state::Connected)
                    return;
                auto const now = clock::now();
                if (now - iLastHeard > iConfig.timeout)
                {
                    lost("timed out");
                    return;
                }
                if (iUdp && !iUdpConfirmed && iBindAttempts < MaxBindAttempts && now - iLastBind >= BindInterval)
                {
                    iLastBind = now;
                    ++iBindAttempts;
                    send_datagram(udp_header(udp_type::Bind, iToken));
                }
                if (now - iLastPing >= PingInterval)
                {
                    iLastPing = now;
                    if (iUdpConfirmed)
                        send_datagram(udp_header(udp_type::Ping, iToken).u64(now_us()));
                    else
                        send_frame(tcp_control(tcp_frame::Ping, now_us()));
                }
            }
            void send(channel_id aChannel, payload aMessage, delivery aDelivery) final
            {
                if (iState != state::Connected)
                    return;
                if (aDelivery == delivery::Reliable || !iUdpConfirmed || aMessage.size() > MaxUnreliablePayload)
                    send_frame(tcp_data(aChannel, aMessage));
                else
                {
                    auto datagram = udp_header(udp_type::Data, iToken);
                    datagram.u8(aChannel).u8(aDelivery == delivery::UnreliableSequenced ? 1u : 0u).u16(iSequence.next(aChannel)).bytes(aMessage);
                    send_datagram(datagram);
                }
            }
            void close() final
            {
                auto const previous = iState;
                iState = state::Idle;
                close_udp();
                if (previous != state::Idle || iTcp.opened())
                    iTcp.close();
            }
            connection_stats stats() const final
            {
                return connection_stats{ iLag.ping(), iLag.jitter(), iSequence.loss(), iUdpConfirmed, iBytesSent, iBytesReceived };
            }
            std::size_t max_unreliable_payload() const final
            {
                return MaxUnreliablePayload;
            }
        private:
            void on_connected()
            {
                if (iState != state::Connecting)
                    return;
                iState = state::Connected;
                iLastHeard = iLastPing = clock::now();
                iEvents.connected();
            }
            void on_failure(std::string const& aReason)
            {
                if (iState != state::Connecting)
                    return;
                iState = state::Idle;
                iEvents.connection_failed(aReason.empty() ? std::string{ "connection failed" } : aReason);
            }
            void on_closed()
            {
                if (iState != state::Connected)
                    return;
                iState = state::Idle;
                close_udp();
                iEvents.disconnected(iByeReason.value_or("connection closed"));
            }
            void lost(std::string_view aReason)
            {
                iState = state::Idle;
                close_udp();
                iTcp.close();
                iEvents.disconnected(aReason);
            }
            void on_frame(payload aBody)
            {
                if (iState != state::Connected)
                    return;
                iLastHeard = clock::now();
                iBytesReceived += framed_packet::HeaderSize + aBody.size();
                byte_reader r{ aBody };
                std::uint8_t frame = 0u;
                if (!r.u8(frame))
                    return;
                switch (static_cast<tcp_frame>(frame))
                {
                case tcp_frame::Data:
                    {
                        std::uint8_t channel = 0u;
                        if (r.u8(channel))
                            iEvents.message(channel, r.rest());
                    }
                    break;
                case tcp_frame::UdpToken:
                    if (r.u64(iToken))
                        open_udp();
                    break;
                case tcp_frame::Ping:
                    {
                        std::uint64_t t = 0u;
                        if (r.u64(t))
                            send_frame(tcp_control(tcp_frame::Pong, t));
                    }
                    break;
                case tcp_frame::Pong:
                    {
                        std::uint64_t t = 0u;
                        if (r.u64(t))
                            iLag.sample(round_trip_ms(t));
                    }
                    break;
                case tcp_frame::Bye:
                    iByeReason = std::string{ as_string_view(r.rest()) };
                    break;
                default:
                    break;
                }
            }
            void open_udp()
            {
                close_udp();
                boost::system::error_code ec;
                auto const serverAddress = iTcp.connection().remote_end_point().address();
                iServerUdp = udp::endpoint{ serverAddress, iPort };
                iUdp = std::make_shared<udp_channel>(io_context_of(iIoTask));
                iUdp->socket.open(serverAddress.is_v4() ? udp::v4() : udp::v6(), ec);
                if (!ec)
                    iUdp->socket.non_blocking(true, ec);
                if (ec)
                {
                    // no UDP: everything goes over TCP
                    iUdp.reset();
                    return;
                }
                iUdp->datagram = [this](std::span<std::byte const> aBytes, udp::endpoint const& aFrom) { on_datagram(aBytes, aFrom); };
                iUdp->receive();
                iLastBind = clock::now();
                iBindAttempts = 1;
                send_datagram(udp_header(udp_type::Bind, iToken));
            }
            void close_udp()
            {
                if (iUdp)
                    iUdp->close();
                iUdp.reset();
                iUdpConfirmed = false;
            }
            void on_datagram(std::span<std::byte const> aBytes, udp::endpoint const& aFrom)
            {
                if (iState != state::Connected || aFrom != iServerUdp)
                    return;
                auto datagram = parse_datagram(aBytes);
                if (!datagram || datagram->token != iToken)
                    return;
                iLastHeard = clock::now();
                iBytesReceived += aBytes.size();
                auto& r = datagram->body;
                switch (datagram->type)
                {
                case udp_type::BindAck:
                    iUdpConfirmed = true;
                    break;
                case udp_type::Data:
                    {
                        std::uint8_t channel = 0u, sequenced = 0u;
                        std::uint16_t sequence = 0u;
                        if (r.u8(channel) && r.u8(sequenced) && r.u16(sequence) && iSequence.receive(channel, sequence, sequenced != 0u))
                            iEvents.message(channel, r.rest());
                    }
                    break;
                case udp_type::Ping:
                    {
                        std::uint64_t t = 0u;
                        if (r.u64(t))
                            send_datagram(udp_header(udp_type::Pong, iToken).u64(t));
                    }
                    break;
                case udp_type::Pong:
                    {
                        std::uint64_t t = 0u;
                        if (r.u64(t))
                            iLag.sample(round_trip_ms(t));
                    }
                    break;
                default:
                    break;
                }
            }
            void send_frame(byte_writer const& aFrame)
            {
                iTcp.send_packet(framed_packet{ aFrame.view() });
                iBytesSent += framed_packet::HeaderSize + aFrame.view().size();
            }
            void send_datagram(byte_writer const& aDatagram)
            {
                if (iUdp && iUdp->send_to(aDatagram.view(), iServerUdp))
                    iBytesSent += aDatagram.view().size();
            }
        private:
            neolib::i_async_task& iIoTask;
            client_config iConfig;
            i_client_events& iEvents;
            stream_type iTcp;
            neolib::sink iSink;
            state iState = state::Idle;
            std::uint16_t iPort = 0u;
            std::optional<std::string> iByeReason;
            std::uint64_t iToken = 0u;
            std::shared_ptr<udp_channel> iUdp;
            udp::endpoint iServerUdp;
            bool iUdpConfirmed = false;
            int iBindAttempts = 0;
            clock::time_point iLastBind;
            clock::time_point iLastPing;
            clock::time_point iLastHeard;
            sequencer iSequence;
            latency iLag;
            std::uint64_t iBytesSent = 0u;
            std::uint64_t iBytesReceived = 0u;
        };
    }

    std::unique_ptr<i_server_transport> create_custom_server_transport(neolib::i_async_task& aIoTask, server_config const& aConfig, i_server_events& aEvents)
    {
        return std::make_unique<custom_server_transport>(aIoTask, aConfig, aEvents);
    }

    std::unique_ptr<i_client_transport> create_custom_client_transport(neolib::i_async_task& aIoTask, client_config const& aConfig, i_client_events& aEvents)
    {
        return std::make_unique<custom_client_transport>(aIoTask, aConfig, aEvents);
    }
}
