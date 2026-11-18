#pragma once

#include <array>
#include <bitset>
#include <vector>

#include "NextClientApi.h"
#include "server_events/ServerEventsManager.h"
#include "utils/msg_ex.h"

class ExtendedArmor : public sigslot::observer
{
    struct BatteryWrite
    {
        ClientId client{};
        int offset{};
    };

    INextClientInfo& clients_;
    cssdk::EngineFunctions* engine_{};
    msg_ex::UserMessageRegistration message_;
    int battery_id_{};
    std::vector<BatteryWrite> writes_;
    std::array<int, cssdk::MAX_CLIENTS + 1> pending_{};
    std::bitset<cssdk::MAX_CLIENTS + 1> retries_;

public:
    ExtendedArmor(ServerEventsManager& events, NextClientApi& clients);

private:
    void Activate(ServerActivatedEvent);
    void ResetClient(ClientId client);
    void DropClient(ClientDropConnectionEvent event);
    void Begin(MessageBeginPostEvent event);
    void End();
    void Retry();
    void ClientReady(ClientId client);
    void Send(ClientId client);
};

struct ExtendedArmorService : kgr::single_service<ExtendedArmor, kgr::dependency<ServerEventsManagerService, NextClientApiService>>
{};
