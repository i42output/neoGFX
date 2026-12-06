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

// The Steam backend: ISteamNetworkingSockets. Two flavours:
//
//   NEOGAMES_NET_STEAM                       Valve's open source GameNetworkingSockets (the library is
//                                            initialised here, callbacks run by ISteamNetworkingSockets::RunCallbacks)
//   NEOGAMES_NET_STEAM + NEOGAMES_NET_STEAMWORKS  the Steamworks SDK: the application initialises Steam
//                                            (SteamAPI_Init() in a client, SteamGameServer_Init() in a dedicated
//                                            server) and callbacks run by SteamAPI_RunCallbacks()/SteamGameServer_RunCallbacks();
//                                            a server uses SteamGameServerNetworkingSockets()
//
// Each message: [u8 channel] [u8 mode] ([u16 sequence] if unreliable) [message]; mode 0 reliable, 1 unreliable,
// 2 unreliable sequenced. Each channel is a lane (open source library: SendMessages() with m_idxLane).

#ifdef NEOGAMES_NET_STEAM

#include <game_net/transport.hpp>

#include <algorithm>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>

#ifdef NEOGAMES_NET_STEAMWORKS
#include <steam/steam_api.h>
#include <steam/steam_gameserver.h>
#else
#include <steam/steamnetworkingsockets.h>
#endif
#include <steam/isteamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>

#include "wire.hpp"

namespace neogames::net
{
    std::unique_ptr<i_server_transport> create_steam_server_transport(server_config const& aConfig, i_server_events& aEvents);
    std::unique_ptr<i_client_transport> create_steam_client_transport(client_config const& aConfig, i_client_events& aEvents);

    namespace
    {
        using namespace detail;

        constexpr std::size_t MaxUnreliablePayload = 1200u - 4u;
        constexpr auto JitterSampleInterval = std::chrono::milliseconds{ 500 };

        enum class mode : std::uint8_t
        {
            Reliable,
            Unreliable,
            UnreliableSequenced
        };

        // the open source library is initialised while any transport exists
        class steam_library
        {
        public:
            steam_library()
            {
#ifndef NEOGAMES_NET_STEAMWORKS
                if (count()++ == 0)
                {
                    SteamNetworkingErrMsg error;
                    if (!GameNetworkingSockets_Init(nullptr, error))
                    {
                        --count();
                        throw transport_error{ std::string{ "neogames::net: GameNetworkingSockets_Init failed: " } + error };
                    }
                }
#endif
            }
            ~steam_library()
            {
#ifndef NEOGAMES_NET_STEAMWORKS
                if (--count() == 0)
                    GameNetworkingSockets_Kill();
#endif
            }
            steam_library(steam_library const&) = delete;
        private:
            static int& count()
            {
                static int sCount = 0;
                return sCount;
            }
        };

        ISteamNetworkingSockets& client_sockets()
        {
            return *SteamNetworkingSockets();
        }

        ISteamNetworkingSockets& server_sockets()
        {
#ifdef NEOGAMES_NET_STEAMWORKS
            return *SteamGameServerNetworkingSockets();
#else
            return *SteamNetworkingSockets();
#endif
        }

        void run_callbacks(ISteamNetworkingSockets& aSockets, bool aServer)
        {
#ifdef NEOGAMES_NET_STEAMWORKS
            (void)aSockets;
            if (aServer)
                SteamGameServer_RunCallbacks();
            else
                SteamAPI_RunCallbacks();
#else
            (void)aServer;
            aSockets.RunCallbacks();
#endif
        }

        std::vector<SteamNetworkingConfigValue_t> connection_options(FnSteamNetConnectionStatusChanged aCallback, std::chrono::milliseconds aTimeout)
        {
            std::vector<SteamNetworkingConfigValue_t> options(3);
            options[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, reinterpret_cast<void*>(aCallback));
            options[1].SetInt32(k_ESteamNetworkingConfig_TimeoutInitial, static_cast<std::int32_t>(aTimeout.count()));
            options[2].SetInt32(k_ESteamNetworkingConfig_TimeoutConnected, static_cast<std::int32_t>(aTimeout.count()));
            return options;
        }

        void configure_lanes(ISteamNetworkingSockets& aSockets, HSteamNetConnection aConnection, channel_id aChannels)
        {
            if (aChannels <= 1u)
                return;
            std::vector<int> priorities(aChannels, 0);
            std::vector<std::uint16_t> weights(aChannels, 1u);
            aSockets.ConfigureConnectionLanes(aConnection, aChannels, priorities.data(), weights.data());
        }

        void send_message(ISteamNetworkingSockets& aSockets, HSteamNetConnection aConnection, channel_id aChannels, channel_id aChannel,
            std::span<std::byte const> aMessage, bool aReliable)
        {
            int const flags = aReliable ? k_nSteamNetworkingSend_ReliableNoNagle : k_nSteamNetworkingSend_UnreliableNoNagle;
#ifdef NEOGAMES_NET_STEAMWORKS
            (void)aChannels;
            (void)aChannel;
            aSockets.SendMessageToConnection(aConnection, aMessage.data(), static_cast<uint32>(aMessage.size()), flags, nullptr);
#else
            auto message = SteamNetworkingUtils()->AllocateMessage(static_cast<int>(aMessage.size()));
            if (message == nullptr)
                return;
            std::memcpy(message->m_pData, aMessage.data(), aMessage.size());
            message->m_conn = aConnection;
            message->m_nFlags = flags;
            message->m_idxLane = static_cast<uint16>(aChannel < aChannels ? aChannel : 0u);
            int64 result = 0;
            aSockets.SendMessages(1, &message, &result, true);
#endif
        }

        byte_writer frame(channel_id aChannel, delivery aDelivery, sequencer& aSequencer, std::span<std::byte const> aMessage)
        {
            byte_writer w;
            w.u8(aChannel);
            switch (aDelivery)
            {
            case delivery::Reliable:
                w.u8(static_cast<std::uint8_t>(mode::Reliable));
                break;
            case delivery::Unreliable:
                w.u8(static_cast<std::uint8_t>(mode::Unreliable)).u16(aSequencer.next(aChannel));
                break;
            case delivery::UnreliableSequenced:
                w.u8(static_cast<std::uint8_t>(mode::UnreliableSequenced)).u16(aSequencer.next(aChannel));
                break;
            }
            w.bytes(aMessage);
            return w;
        }

        // the message to deliver (if any) from what arrived
        std::optional<std::pair<channel_id, std::span<std::byte const>>> unframe(std::span<std::byte const> aBytes, sequencer& aSequencer)
        {
            byte_reader r{ aBytes };
            std::uint8_t channel = 0u, m = 0u;
            if (!r.u8(channel) || !r.u8(m) || m > static_cast<std::uint8_t>(mode::UnreliableSequenced))
                return {};
            if (static_cast<mode>(m) != mode::Reliable)
            {
                std::uint16_t sequence = 0u;
                if (!r.u16(sequence) || !aSequencer.receive(channel, sequence, static_cast<mode>(m) == mode::UnreliableSequenced))
                    return {};
            }
            return std::make_pair(channel, r.rest());
        }

        connection_stats real_time_stats(ISteamNetworkingSockets& aSockets, HSteamNetConnection aConnection)
        {
            connection_stats result;
            SteamNetConnectionRealTimeStatus_t status{};
            if (aSockets.GetConnectionRealTimeStatus(aConnection, &status, 0, nullptr) == k_EResultOK)
            {
                result.pingMs = static_cast<float>(std::max(status.m_nPing, 0));
                if (status.m_flConnectionQualityLocal >= 0.0f)
                    result.incomingLoss = std::clamp(1.0f - status.m_flConnectionQualityLocal, 0.0f, 1.0f);
            }
            result.unreliablePath = true;
            return result;
        }

        ///////////////////////////////////////////////////////////////////////
        // server
        ///////////////////////////////////////////////////////////////////////

        class steam_server_transport final : public i_server_transport
        {
            struct session
            {
                HSteamNetConnection handle = k_HSteamNetConnection_Invalid;
                sequencer sequence;
                latency lag;
                clock::time_point lastSample;
                std::uint64_t bytesSent = 0u;
                std::uint64_t bytesReceived = 0u;
            };
        public:
            steam_server_transport(server_config const& aConfig, i_server_events& aEvents) :
                iConfig{ aConfig },
                iEvents{ aEvents },
                iSockets{ server_sockets() }
            {
                SteamNetworkingIPAddr address;
                address.Clear();
                address.m_port = aConfig.port;
                auto const options = connection_options(&steam_server_transport::status_changed, aConfig.timeout);
                iListenSocket = iSockets.CreateListenSocketIP(address, static_cast<int>(options.size()), options.data());
                if (iListenSocket == k_HSteamListenSocket_Invalid)
                    throw transport_error{ "neogames::net: Steam: cannot listen on port " + std::to_string(aConfig.port) };
                iPollGroup = iSockets.CreatePollGroup();
                registry()[iListenSocket] = this;
            }
            ~steam_server_transport()
            {
                registry().erase(iListenSocket);
                for (auto const& s : iSessions)
                    iSockets.CloseConnection(s.second.handle, k_ESteamNetConnectionEnd_App_Generic, "server shutting down", true);
                iSockets.CloseListenSocket(iListenSocket);
                iSockets.DestroyPollGroup(iPollGroup);
            }
        public:
            backend type() const final
            {
                return backend::Steam;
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
                run_callbacks(iSockets, true);
                for (;;)
                {
                    std::array<SteamNetworkingMessage_t*, 64> messages{};
                    auto const count = iSockets.ReceiveMessagesOnPollGroup(iPollGroup, messages.data(), static_cast<int>(messages.size()));
                    for (int i = 0; i < count; ++i)
                    {
                        auto message = messages[static_cast<std::size_t>(i)];
                        auto byHandle = iByHandle.find(message->m_conn);
                        if (byHandle != iByHandle.end())
                        {
                            auto const id = byHandle->second;
                            auto& s = iSessions.at(id);
                            s.bytesReceived += static_cast<std::uint64_t>(message->m_cbSize);
                            auto const delivered = unframe(std::span<std::byte const>{ static_cast<std::byte const*>(message->m_pData), static_cast<std::size_t>(message->m_cbSize) }, s.sequence);
                            if (delivered)
                                iEvents.client_message(id, delivered->first, delivered->second);
                        }
                        message->Release();
                    }
                    if (count < static_cast<int>(messages.size()))
                        break;
                }
                auto const now = clock::now();
                for (auto& [id, s] : iSessions)
                    if (now - s.lastSample >= JitterSampleInterval)
                    {
                        s.lastSample = now;
                        s.lag.sample(real_time_stats(iSockets, s.handle).pingMs);
                    }
                auto closed = std::move(iClosedLocally);
                iClosedLocally.clear();
                for (auto const& c : closed)
                    iEvents.client_disconnected(c.first, c.second);
            }
            void send(connection_id aConnection, channel_id aChannel, payload aMessage, delivery aDelivery) final
            {
                auto existing = iSessions.find(aConnection);
                if (existing == iSessions.end())
                    return;
                auto& s = existing->second;
                auto const framed = frame(aChannel, aDelivery, s.sequence, aMessage);
                send_message(iSockets, s.handle, iConfig.channels, aChannel, framed.view(), aDelivery == delivery::Reliable);
                s.bytesSent += framed.view().size();
            }
            using i_server_transport::send;
            void disconnect(connection_id aConnection, std::string_view aReason) final
            {
                auto existing = iSessions.find(aConnection);
                if (existing == iSessions.end())
                    return;
                std::string const reason{ aReason.substr(0, k_cchSteamNetworkingMaxConnectionCloseReason - 1) };
                // linger: reliable messages already queued are still delivered
                iSockets.CloseConnection(existing->second.handle, k_ESteamNetConnectionEnd_App_Generic, reason.c_str(), true);
                iByHandle.erase(existing->second.handle);
                iSessions.erase(existing);
                // (Steam raises nothing for a connection closed locally: the event is raised by the next poll())
                iClosedLocally.emplace_back(aConnection, std::string{ aReason });
            }
            std::size_t connection_count() const final
            {
                return iSessions.size();
            }
            std::optional<connection_stats> stats(connection_id aConnection) const final
            {
                auto existing = iSessions.find(aConnection);
                if (existing == iSessions.end())
                    return {};
                auto const& s = existing->second;
                auto result = real_time_stats(iSockets, s.handle);
                result.jitterMs = s.lag.jitter();
                result.bytesSent = s.bytesSent;
                result.bytesReceived = s.bytesReceived;
                return result;
            }
            std::size_t max_unreliable_payload() const final
            {
                return MaxUnreliablePayload;
            }
        private:
            static std::unordered_map<HSteamListenSocket, steam_server_transport*>& registry()
            {
                static std::unordered_map<HSteamListenSocket, steam_server_transport*> sRegistry;
                return sRegistry;
            }
            static void status_changed(SteamNetConnectionStatusChangedCallback_t* aInfo)
            {
                auto existing = registry().find(aInfo->m_info.m_hListenSocket);
                if (existing != registry().end())
                    existing->second->on_status(*aInfo);
            }
            void on_status(SteamNetConnectionStatusChangedCallback_t const& aInfo)
            {
                auto const handle = aInfo.m_hConn;
                switch (aInfo.m_info.m_eState)
                {
                case k_ESteamNetworkingConnectionState_Connecting:
                    if (iSessions.size() >= iConfig.maxConnections)
                    {
                        iSockets.CloseConnection(handle, k_ESteamNetConnectionEnd_App_Generic, "server full", false);
                        break;
                    }
                    if (iSockets.AcceptConnection(handle) != k_EResultOK)
                    {
                        iSockets.CloseConnection(handle, 0, nullptr, false);
                        break;
                    }
                    iSockets.SetConnectionPollGroup(handle, iPollGroup);
                    break;
                case k_ESteamNetworkingConnectionState_Connected:
                    {
                        configure_lanes(iSockets, handle, iConfig.channels);
                        auto const id = ++iNextId;
                        iSessions[id].handle = handle;
                        iSessions[id].lastSample = clock::now();
                        iByHandle[handle] = id;
                        iEvents.client_connected(id);
                    }
                    break;
                case k_ESteamNetworkingConnectionState_ClosedByPeer:
                case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
                    {
                        auto byHandle = iByHandle.find(handle);
                        iSockets.CloseConnection(handle, 0, nullptr, false);
                        if (byHandle != iByHandle.end())
                        {
                            auto const id = byHandle->second;
                            iByHandle.erase(byHandle);
                            iSessions.erase(id);
                            iEvents.client_disconnected(id, aInfo.m_info.m_szEndDebug[0] != '\0' ? aInfo.m_info.m_szEndDebug :
                                (aInfo.m_info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer ? "connection closed" : "connection lost"));
                        }
                    }
                    break;
                default:
                    break;
                }
            }
        private:
            steam_library iLibrary;
            server_config iConfig;
            i_server_events& iEvents;
            ISteamNetworkingSockets& iSockets;
            HSteamListenSocket iListenSocket = k_HSteamListenSocket_Invalid;
            HSteamNetPollGroup iPollGroup = k_HSteamNetPollGroup_Invalid;
            connection_id iNextId = 0u;
            std::map<connection_id, session> iSessions;
            std::unordered_map<HSteamNetConnection, connection_id> iByHandle;
            std::vector<std::pair<connection_id, std::string>> iClosedLocally;
        };

        ///////////////////////////////////////////////////////////////////////
        // client
        ///////////////////////////////////////////////////////////////////////

        class steam_client_transport final : public i_client_transport
        {
        public:
            steam_client_transport(client_config const& aConfig, i_client_events& aEvents) :
                iConfig{ aConfig },
                iEvents{ aEvents },
                iSockets{ client_sockets() }
            {
            }
            ~steam_client_transport()
            {
                close();
            }
        public:
            backend type() const final
            {
                return backend::Steam;
            }
            void connect(std::string_view aHost, std::uint16_t aPort) final
            {
                close();
                iSequence = {};
                iLag = {};
                iBytesSent = iBytesReceived = 0u;
                std::string const host = aHost == "localhost" ? std::string{ "127.0.0.1" } : std::string{ aHost };
                SteamNetworkingIPAddr address;
                address.Clear();
                if (!address.ParseString(host.c_str()))
                {
                    iPendingFailure = "the Steam backend needs an IP address (no name lookup): " + host;
                    return;
                }
                address.m_port = aPort;
                auto const options = connection_options(&steam_client_transport::status_changed, iConfig.timeout);
                iConnection = iSockets.ConnectByIPAddress(address, static_cast<int>(options.size()), options.data());
                if (iConnection == k_HSteamNetConnection_Invalid)
                {
                    iPendingFailure = "cannot connect to " + host;
                    return;
                }
                registry()[iConnection] = this;
            }
            bool is_connected() const final
            {
                return iConnected;
            }
            void poll() final
            {
                if (iPendingFailure)
                {
                    auto const reason = std::move(*iPendingFailure);
                    iPendingFailure.reset();
                    iEvents.connection_failed(reason);
                    return;
                }
                if (iConnection == k_HSteamNetConnection_Invalid)
                    return;
                run_callbacks(iSockets, false);
                while (iConnection != k_HSteamNetConnection_Invalid)
                {
                    std::array<SteamNetworkingMessage_t*, 64> messages{};
                    auto const count = iSockets.ReceiveMessagesOnConnection(iConnection, messages.data(), static_cast<int>(messages.size()));
                    for (int i = 0; i < count; ++i)
                    {
                        auto message = messages[static_cast<std::size_t>(i)];
                        iBytesReceived += static_cast<std::uint64_t>(message->m_cbSize);
                        auto const delivered = unframe(std::span<std::byte const>{ static_cast<std::byte const*>(message->m_pData), static_cast<std::size_t>(message->m_cbSize) }, iSequence);
                        // (an event handler may close the connection: the rest are just released)
                        if (delivered && iConnection != k_HSteamNetConnection_Invalid)
                            iEvents.message(delivered->first, delivered->second);
                        message->Release();
                    }
                    if (count < static_cast<int>(messages.size()))
                        break;
                }
                auto const now = clock::now();
                if (iConnected && now - iLastSample >= JitterSampleInterval)
                {
                    iLastSample = now;
                    iLag.sample(real_time_stats(iSockets, iConnection).pingMs);
                }
            }
            void send(channel_id aChannel, payload aMessage, delivery aDelivery) final
            {
                if (!iConnected)
                    return;
                auto const framed = frame(aChannel, aDelivery, iSequence, aMessage);
                send_message(iSockets, iConnection, iConfig.channels, aChannel, framed.view(), aDelivery == delivery::Reliable);
                iBytesSent += framed.view().size();
            }
            void close() final
            {
                iPendingFailure.reset();
                iConnected = false;
                if (iConnection == k_HSteamNetConnection_Invalid)
                    return;
                registry().erase(iConnection);
                iSockets.CloseConnection(iConnection, k_ESteamNetConnectionEnd_App_Generic, "client closed", true);
                iConnection = k_HSteamNetConnection_Invalid;
            }
            connection_stats stats() const final
            {
                if (iConnection == k_HSteamNetConnection_Invalid)
                    return {};
                auto result = real_time_stats(iSockets, iConnection);
                result.jitterMs = iLag.jitter();
                result.bytesSent = iBytesSent;
                result.bytesReceived = iBytesReceived;
                return result;
            }
            std::size_t max_unreliable_payload() const final
            {
                return MaxUnreliablePayload;
            }
        private:
            static std::unordered_map<HSteamNetConnection, steam_client_transport*>& registry()
            {
                static std::unordered_map<HSteamNetConnection, steam_client_transport*> sRegistry;
                return sRegistry;
            }
            static void status_changed(SteamNetConnectionStatusChangedCallback_t* aInfo)
            {
                auto existing = registry().find(aInfo->m_hConn);
                if (existing != registry().end())
                    existing->second->on_status(*aInfo);
            }
            void on_status(SteamNetConnectionStatusChangedCallback_t const& aInfo)
            {
                switch (aInfo.m_info.m_eState)
                {
                case k_ESteamNetworkingConnectionState_Connected:
                    configure_lanes(iSockets, iConnection, iConfig.channels);
                    iConnected = true;
                    iLastSample = clock::now();
                    iEvents.connected();
                    break;
                case k_ESteamNetworkingConnectionState_ClosedByPeer:
                case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
                    {
                        bool const wasConnected = iConnected;
                        std::string const reason = aInfo.m_info.m_szEndDebug[0] != '\0' ? aInfo.m_info.m_szEndDebug :
                            (aInfo.m_info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer ? "connection closed" : "connection lost");
                        registry().erase(iConnection);
                        iSockets.CloseConnection(iConnection, 0, nullptr, false);
                        iConnection = k_HSteamNetConnection_Invalid;
                        iConnected = false;
                        if (wasConnected)
                            iEvents.disconnected(reason);
                        else
                            iEvents.connection_failed(reason);
                    }
                    break;
                default:
                    break;
                }
            }
        private:
            steam_library iLibrary;
            client_config iConfig;
            i_client_events& iEvents;
            ISteamNetworkingSockets& iSockets;
            HSteamNetConnection iConnection = k_HSteamNetConnection_Invalid;
            bool iConnected = false;
            std::optional<std::string> iPendingFailure;
            sequencer iSequence;
            latency iLag;
            clock::time_point iLastSample;
            std::uint64_t iBytesSent = 0u;
            std::uint64_t iBytesReceived = 0u;
        };
    }

    std::unique_ptr<i_server_transport> create_steam_server_transport(server_config const& aConfig, i_server_events& aEvents)
    {
        return std::make_unique<steam_server_transport>(aConfig, aEvents);
    }

    std::unique_ptr<i_client_transport> create_steam_client_transport(client_config const& aConfig, i_client_events& aEvents)
    {
        return std::make_unique<steam_client_transport>(aConfig, aEvents);
    }
}

#endif // NEOGAMES_NET_STEAM
