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

#include <game_net/transport.hpp>

#include <algorithm>
#include <cctype>

namespace neogames::net
{
    std::unique_ptr<i_server_transport> create_custom_server_transport(neolib::i_async_task& aIoTask, server_config const& aConfig, i_server_events& aEvents);
    std::unique_ptr<i_client_transport> create_custom_client_transport(neolib::i_async_task& aIoTask, client_config const& aConfig, i_client_events& aEvents);
#ifdef NEOGAMES_NET_STEAM
    std::unique_ptr<i_server_transport> create_steam_server_transport(server_config const& aConfig, i_server_events& aEvents);
    std::unique_ptr<i_client_transport> create_steam_client_transport(client_config const& aConfig, i_client_events& aEvents);
#endif

    std::string_view to_string(backend aBackend)
    {
        switch (aBackend)
        {
        case backend::Custom:
            return "custom";
        case backend::Steam:
            return "steam";
        default:
            return "unknown";
        }
    }

    std::optional<backend> backend_from_string(std::string_view aName)
    {
        std::string name{ aName };
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name == "custom" || name == "neolib")
            return backend::Custom;
        if (name == "steam")
            return backend::Steam;
        return {};
    }

    bool backend_available(backend aBackend)
    {
        switch (aBackend)
        {
        case backend::Custom:
            return true;
        case backend::Steam:
#ifdef NEOGAMES_NET_STEAM
            return true;
#else
            return false;
#endif
        default:
            return false;
        }
    }

    std::vector<backend> available_backends()
    {
        std::vector<backend> result;
        for (auto b : { backend::Custom, backend::Steam })
            if (backend_available(b))
                result.push_back(b);
        return result;
    }

    void i_server_transport::send(std::span<connection_id const> aConnections, channel_id aChannel, payload aMessage, delivery aDelivery)
    {
        for (auto connection : aConnections)
            send(connection, aChannel, aMessage, aDelivery);
    }

    std::unique_ptr<i_server_transport> create_server_transport(backend aBackend, neolib::i_async_task& aIoTask, server_config const& aConfig, i_server_events& aEvents)
    {
        if (aConfig.channels == 0u || aConfig.channels > MaxChannels)
            throw transport_error{ "neogames::net: channels must be 1 to " + std::to_string(MaxChannels) };
        switch (aBackend)
        {
        case backend::Custom:
            return create_custom_server_transport(aIoTask, aConfig, aEvents);
#ifdef NEOGAMES_NET_STEAM
        case backend::Steam:
            return create_steam_server_transport(aConfig, aEvents);
#endif
        default:
            throw backend_unavailable{ aBackend };
        }
    }

    std::unique_ptr<i_client_transport> create_client_transport(backend aBackend, neolib::i_async_task& aIoTask, client_config const& aConfig, i_client_events& aEvents)
    {
        if (aConfig.channels == 0u || aConfig.channels > MaxChannels)
            throw transport_error{ "neogames::net: channels must be 1 to " + std::to_string(MaxChannels) };
        switch (aBackend)
        {
        case backend::Custom:
            return create_custom_client_transport(aIoTask, aConfig, aEvents);
#ifdef NEOGAMES_NET_STEAM
        case backend::Steam:
            return create_steam_client_transport(aConfig, aEvents);
#endif
        default:
            throw backend_unavailable{ aBackend };
        }
    }
}
