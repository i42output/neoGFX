/*
neogfx C++ App/Game Engine - Examples - Games - Common - Networking - loopback tests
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

// Runs every backend in this build through the same loopback scenarios.

#include <game_net/transport.hpp>

#include <chrono>
#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <neolib/core/service.hpp>
#include <neolib/task/async_task.hpp>

using namespace std::chrono_literals;
namespace net = neogames::net;

namespace
{
    int sFailures = 0;

    void check(bool aCondition, std::string const& aWhat)
    {
        std::cout << (aCondition ? "  pass: " : "  FAIL: ") << aWhat << std::endl;
        if (!aCondition)
            ++sFailures;
    }

    struct server_log : net::i_server_events
    {
        std::vector<net::connection_id> connected;
        std::vector<std::pair<net::connection_id, std::string>> disconnected;
        std::vector<std::tuple<net::connection_id, net::channel_id, std::string>> messages;
        std::function<void(net::connection_id, net::channel_id, std::string const&)> onMessage;

        void client_connected(net::connection_id aConnection) override
        {
            connected.push_back(aConnection);
        }
        void client_message(net::connection_id aConnection, net::channel_id aChannel, net::payload aMessage) override
        {
            messages.emplace_back(aConnection, aChannel, std::string{ net::as_string_view(aMessage) });
            if (onMessage)
                onMessage(aConnection, aChannel, std::get<2>(messages.back()));
        }
        void client_disconnected(net::connection_id aConnection, std::string_view aReason) override
        {
            disconnected.emplace_back(aConnection, std::string{ aReason });
        }
    };

    struct client_log : net::i_client_events
    {
        bool isConnected = false;
        std::optional<std::string> failed;
        std::optional<std::string> disconnectReason;
        std::vector<std::pair<net::channel_id, std::string>> messages;

        void connected() override
        {
            isConnected = true;
        }
        void connection_failed(std::string_view aReason) override
        {
            failed = std::string{ aReason };
        }
        void message(net::channel_id aChannel, net::payload aMessage) override
        {
            messages.emplace_back(aChannel, std::string{ net::as_string_view(aMessage) });
        }
        void disconnected(std::string_view aReason) override
        {
            isConnected = false;
            disconnectReason = std::string{ aReason };
        }
    };

    class fixture
    {
    public:
        fixture() : iTask{ "game_net tests" } {}
        ~fixture()
        {
            auto const deadline = std::chrono::steady_clock::now() + 500ms;
            while (iTask.io_context().poll(false) && std::chrono::steady_clock::now() < deadline)
                std::this_thread::yield();
        }
        neolib::async_task& task() { return iTask; }
        void add(net::i_server_transport& aServer) { iServers.push_back(&aServer); }
        void add(net::i_client_transport& aClient) { iClients.push_back(&aClient); }
        void remove(net::i_client_transport& aClient) { std::erase(iClients, &aClient); }
        void step()
        {
            iTask.io_context().poll(false);
            for (auto s : iServers)
                s->poll();
            for (auto c : iClients)
                c->poll();
            std::this_thread::sleep_for(1ms);
        }
        bool pump(std::function<bool()> const& aDone, std::chrono::milliseconds aTimeout = 5000ms)
        {
            auto const deadline = std::chrono::steady_clock::now() + aTimeout;
            while (!aDone())
            {
                if (std::chrono::steady_clock::now() >= deadline)
                    return aDone();
                step();
            }
            return true;
        }
        void settle(std::chrono::milliseconds aFor)
        {
            auto const deadline = std::chrono::steady_clock::now() + aFor;
            while (std::chrono::steady_clock::now() < deadline)
                step();
        }
    private:
        neolib::async_task iTask;
        std::vector<net::i_server_transport*> iServers;
        std::vector<net::i_client_transport*> iClients;
    };

    void run(net::backend aBackend, std::uint16_t aPort)
    {
        std::cout << "backend: " << net::to_string(aBackend) << std::endl;
        fixture fix;
        server_log serverEvents;
        net::server_config serverConfig;
        serverConfig.port = aPort;
        serverConfig.maxConnections = 2u;
        serverConfig.channels = 4u;
        auto server = net::create_server_transport(aBackend, fix.task(), serverConfig, serverEvents);
        fix.add(*server);
        // echo: reliable on the channel it came in on
        serverEvents.onMessage = [&](net::connection_id aConnection, net::channel_id aChannel, std::string const& aText)
        {
            if (aText.rfind("echo:", 0) == 0)
                server->send(aConnection, aChannel, net::as_payload(aText), net::delivery::Reliable);
        };

        client_log clientEvents;
        auto client = net::create_client_transport(aBackend, fix.task(), net::client_config{}, clientEvents);
        fix.add(*client);
        client->connect("127.0.0.1", aPort);
        check(fix.pump([&]() { return clientEvents.isConnected && serverEvents.connected.size() == 1u; }), "client and server see the connection");
        auto const id = serverEvents.connected.empty() ? 0u : serverEvents.connected.front();

        // reliable, in order, binary safe, on its channel
        std::string binary{ "echo:\0\x01\xFF tail", 13 };
        client->send(2u, net::as_payload(binary), net::delivery::Reliable);
        for (int i = 0; i < 100; ++i)
            client->send(1u, net::as_payload("echo:" + std::to_string(i)), net::delivery::Reliable);
        check(fix.pump([&]() { return clientEvents.messages.size() >= 101u; }), "101 reliable echoes arrive");
        // (ordered within a channel: Steam's lanes are independent, so channel 2's message needn't come first)
        std::vector<std::string> channel1;
        bool binaryIntact = false;
        for (auto const& m : clientEvents.messages)
        {
            if (m.first == 1u)
                channel1.push_back(m.second);
            else if (m.first == 2u)
                binaryIntact = m.second == binary;
        }
        bool inOrder = channel1.size() == 100u;
        for (std::size_t i = 0; inOrder && i < channel1.size(); ++i)
            inOrder = channel1[i] == "echo:" + std::to_string(i);
        check(inOrder && binaryIntact, "reliable messages in order per channel, binary payload intact");

        // a large reliable message
        std::string big(200000u, 'x');
        big.replace(0, 5, "echo:");
        clientEvents.messages.clear();
        client->send(0u, net::as_payload(big), net::delivery::Reliable);
        check(fix.pump([&]() { return !clientEvents.messages.empty(); }) && clientEvents.messages.front().second == big, "200KB reliable message");

        // the unreliable path comes up and latency is measured
        // (Steam reports whole milliseconds: 0 on loopback)
        bool const subMillisecond = aBackend == net::backend::Custom;
        check(fix.pump([&]() { return client->stats().unreliablePath && (!subMillisecond || client->stats().pingMs > 0.0f); }, 6000ms), "client: unreliable path and ping");
        check(fix.pump([&]() { auto s = server->stats(id); return s && (!subMillisecond || s->pingMs > 0.0f); }, 6000ms), "server: ping measured");

        // unreliable sequenced: (no loss on loopback) everything sent in order arrives, nothing out of order
        serverEvents.messages.clear();
        for (int i = 0; i < 50; ++i)
            client->send(3u, net::as_payload("snap:" + std::to_string(i)), net::delivery::UnreliableSequenced);
        fix.pump([&]() { return serverEvents.messages.size() >= 50u; }, 1000ms);
        int last = -1;
        bool ordered = !serverEvents.messages.empty();
        for (auto const& m : serverEvents.messages)
        {
            auto const n = std::stoi(std::get<2>(m).substr(5));
            ordered = ordered && n > last && std::get<1>(m) == 3u;
            last = n;
        }
        check(ordered && serverEvents.messages.size() >= 45u, "unreliable sequenced snapshots arrive in order (" + std::to_string(serverEvents.messages.size()) + "/50)");

        // server to many (one here) unreliable
        clientEvents.messages.clear();
        std::vector<net::connection_id> everyone{ id };
        server->send(std::span<net::connection_id const>{ everyone }, 2u, net::as_payload("state"), net::delivery::Unreliable);
        check(fix.pump([&]() { return !clientEvents.messages.empty(); }, 1000ms) && clientEvents.messages.front().second == "state", "server multicast unreliable");

        // max connections
        client_log secondEvents, thirdEvents;
        auto second = net::create_client_transport(aBackend, fix.task(), net::client_config{}, secondEvents);
        auto third = net::create_client_transport(aBackend, fix.task(), net::client_config{}, thirdEvents);
        fix.add(*second);
        fix.add(*third);
        second->connect("127.0.0.1", aPort);
        check(fix.pump([&]() { return secondEvents.isConnected; }), "second client connects");
        third->connect("127.0.0.1", aPort);
        check(fix.pump([&]() { return thirdEvents.failed || thirdEvents.disconnectReason; }), "third client turned away (server full)");
        check(server->connection_count() == 2u, "server has two connections");

        // server disconnects a client, with a reason, after a reliable message
        clientEvents.messages.clear();
        server->send(id, 0u, net::as_payload("goodbye message"), net::delivery::Reliable);
        server->disconnect(id, "kicked for testing");
        bool const told = fix.pump([&]() { return clientEvents.disconnectReason.has_value(); });
        check(told, "client told it was disconnected");
        check(!clientEvents.messages.empty() && clientEvents.messages.back().second == "goodbye message", "reliable message before disconnect delivered");
        check(clientEvents.disconnectReason.value_or("") == "kicked for testing", "disconnect reason delivered (" + clientEvents.disconnectReason.value_or("") + ")");
        check(fix.pump([&]() { return !serverEvents.disconnected.empty(); }), "server raises client_disconnected for it");

        // a client leaving
        auto const before = serverEvents.disconnected.size();
        second->close();
        check(fix.pump([&]() { return serverEvents.disconnected.size() > before; }), "server sees a client close");

        // connection refused
        client_log refusedEvents;
        auto refused = net::create_client_transport(aBackend, fix.task(), net::client_config{ 4u, 2000ms }, refusedEvents);
        fix.add(*refused);
        refused->connect("127.0.0.1", static_cast<std::uint16_t>(aPort + 1u));
        bool const refusedFailed = fix.pump([&]() { return refusedEvents.failed.has_value(); }, 8000ms);
        check(refusedFailed, "connecting to nothing fails (" + refusedEvents.failed.value_or("") + ")");

        fix.remove(*refused);
        fix.remove(*third);
        fix.remove(*second);
        fix.remove(*client);
    }
}

int main()
{
    // (a neoGFX app does this; a console program has to)
    neolib::allocate_service_provider();
    std::uint16_t port = 47310u;
    for (auto backend : net::available_backends())
    {
        run(backend, port);
        port += 10u;
    }
    std::cout << (sFailures == 0 ? "all passed" : std::to_string(sFailures) + " failed") << std::endl;
    return sFailures == 0 ? 0 : 1;
}
