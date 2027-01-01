#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <sigslot/signal.hpp>

#include "services/server_events/ServerEventsManager.h"
#include "utils/msg_ex.h"

class StringRegistry : public sigslot::observer
{
    std::unordered_map<std::string, uint16_t> string_to_id_;
    std::unordered_map<uint16_t, std::string> id_to_value_;
    uint16_t next_id_ = 1;
    std::unordered_map<ClientId, std::unordered_set<uint16_t>> client_known_ids_;
    msg_ex::UserMessageRegistration message_str_reg_;

public:
    explicit StringRegistry(ServerEventsManager& server_events_manager);

    uint16_t FindId(const std::string& str) const;
    uint16_t GetOrRegister(const std::string& str);
    uint16_t GetOrRegisterForClient(ClientId client, const std::string& str);
    bool EnsureSent(ClientId client, uint16_t string_id, int* available = nullptr);
    bool EnsureSent(ClientId client, const std::vector<uint16_t>& string_ids);
    bool is_available() const;
    bool is_full(ClientId client) const;
    void EnsureSentForAll(uint16_t string_id);

private:
    void ServerActivatedHandler(ServerActivatedEvent event);
    void ClientConnectingHandler(ClientConnectingEvent event);
    void ClientDisconnectedHandler(ClientId client);
    void SendRegistration(ClientId client, uint16_t string_id, const std::string& str);

public:
    static bool IsRegistrable(const std::string& str);
};

struct StringRegistryService : kgr::single_service<StringRegistry, kgr::dependency<ServerEventsManagerService>>
{};
