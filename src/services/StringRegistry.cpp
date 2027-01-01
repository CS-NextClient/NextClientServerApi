#include "StringRegistry.h"

#include <easylogging++.h>

#include <core/type_conversion.h>

#include "utils/UserMessageLimits.h"
#include "utils/msg_ex.h"

using namespace core;
using namespace msg_ex;

namespace
{
    constexpr size_t kRegistrationOverhead = sizeof(uint16_t) + 1;

    // ClientStringRegistry disconnects on the next distinct ID, including IDs shared with materials.
    constexpr size_t kMaxClientStrings = 2048;
} // namespace

StringRegistry::StringRegistry(ServerEventsManager& server_events_manager)
{
    server_events_manager.on_server_activated().connect(&StringRegistry::ServerActivatedHandler, this);
    server_events_manager.on_client_connecting().connect(&StringRegistry::ClientConnectingHandler, this);
    server_events_manager.on_client_disconnected().connect(&StringRegistry::ClientDisconnectedHandler, this);
}

bool StringRegistry::IsRegistrable(const std::string& str)
{
    return !str.empty() && str.size() <= msg_ex::kMaxPayload - kRegistrationOverhead;
}

uint16_t StringRegistry::FindId(const std::string& str) const
{
    auto it = string_to_id_.find(str);
    return it == string_to_id_.end() ? 0 : it->second;
}

uint16_t StringRegistry::GetOrRegister(const std::string& str)
{
    if (!IsRegistrable(str))
    {
        return 0;
    }

    if (uint16_t id = FindId(str))
    {
        return id;
    }

    if (next_id_ == 0)
    {
        LOG(ERROR) << "StringRegistry::GetOrRegister: string_id overflow";
        return 0;
    }

    uint16_t new_id = next_id_++;
    string_to_id_[str] = new_id;
    id_to_value_[new_id] = str;
    return new_id;
}

uint16_t StringRegistry::GetOrRegisterForClient(ClientId client, const std::string& str)
{
    bool full = is_full(client);

    if (!full && next_id_)
    {
        return GetOrRegister(str);
    }

    uint16_t id = FindId(str);
    if (full && !client_known_ids_.at(client).count(id))
    {
        return 0;
    }

    return id;
}

bool StringRegistry::EnsureSent(ClientId client, uint16_t string_id, int* available)
{
    if (!is_available() || string_id == 0)
    {
        return false;
    }

    auto it = id_to_value_.find(string_id);

    if (it == id_to_value_.end())
    {
        return false;
    }

    std::unordered_set<uint16_t>& known = client_known_ids_[client];

    if (known.count(string_id))
    {
        return true;
    }

    if (known.size() >= kMaxClientStrings)
    {
        return false;
    }

    if (available)
    {
        // The channel also carries the user message ID and its length.
        int size = static_cast<int>(it->second.size() + kRegistrationOverhead + 2);

        if (size > *available)
        {
            return false;
        }

        *available -= size;
    }

    known.insert(string_id);
    SendRegistration(client, string_id, it->second);

    return true;
}

bool StringRegistry::EnsureSent(ClientId client, const std::vector<uint16_t>& string_ids)
{
    for (uint16_t id : string_ids)
    {
        if (id && !EnsureSent(client, id))
        {
            return false;
        }
    }

    return true;
}

bool StringRegistry::is_available() const
{
    return message_str_reg_.id != 0;
}

bool StringRegistry::is_full(ClientId client) const
{
    auto it = client_known_ids_.find(client);

    return it != client_known_ids_.end() && it->second.size() >= kMaxClientStrings;
}

void StringRegistry::EnsureSentForAll(uint16_t string_id)
{
    for (const auto& [client, known] : client_known_ids_)
    {
        EnsureSent(client, string_id);
    }
}

void StringRegistry::ServerActivatedHandler(ServerActivatedEvent event)
{
    RegisterUserMessage("ncl_str_reg", -1, message_str_reg_);

    string_to_id_.clear();
    id_to_value_.clear();
    next_id_ = 1;
    client_known_ids_.clear();
}

void StringRegistry::ClientDisconnectedHandler(ClientId client)
{
    client_known_ids_.erase(client);
}

void StringRegistry::ClientConnectingHandler(ClientConnectingEvent event)
{
    client_known_ids_[event.client_id] = {};
}

void StringRegistry::SendRegistration(ClientId client, uint16_t string_id, const std::string& str)
{
    if (message_str_reg_.id <= 0)
    {
        return;
    }

    cssdk::Edict* player_edict = type_conversion::EdictByIndex(client);
    if (player_edict == nullptr)
    {
        return;
    }

    MessageBegin(cssdk::MessageType::One, message_str_reg_.id, nullptr, player_edict);
    WriteUShort(string_id);
    WriteString(str.c_str());
    MessageEnd();
}
