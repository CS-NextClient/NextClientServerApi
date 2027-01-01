#pragma once

#include <vector>

#include "extended_ammo_state.h"
#include "INextClientInfo.h"
#include "server_events/ServerEventsManager.h"
#include "utils/msg_ex.h"

class ExtendedAmmo : public sigslot::observer
{
    INextClientInfo& clients_;
    cssdk::EngineFunctions* engine_{};
    msg_ex::UserMessageRegistration message_;
    int reset_hud_{};
    int init_hud_{};
    std::vector<extended_ammo::Recipient> recipients_;

public:
    ExtendedAmmo(ServerEventsManager& events, INextClientInfo& clients);

private:
    extended_ammo::Recipient* FindRecipient(ClientId client);
    void Activate(ServerActivatedEvent event);
    bool SendSnapshot(const cssdk::SizeBuf& channel, cssdk::Edict* recipient, const extended_ammo::Packet& packet) const;
    void HudMessage(MessageBeginPostEvent event);
    void ResetClient(ClientId client);
    void ClientDropped(ClientDropConnectionEvent event);
    void ClientEntered(ClientId client);
    void Update();
    extended_ammo::Packet Sample(ClientId client, const cssdk::Edict* recipient) const;
};

struct ExtendedAmmoService : kgr::single_service<ExtendedAmmo, kgr::dependency<ServerEventsManagerService, INextClientInfoService>>
{};
