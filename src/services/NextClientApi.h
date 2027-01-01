#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

#include <kangaru/kangaru.hpp>
#include <sigslot/signal.hpp>

#include "INextClientAPI.h"
#include "INextClientInfo.h"
#include "NextClientVersion.h"
#include "PlayerData.h"
#include "services/nclm_protocol/NclmProtocol.h"
#include "services/nclm_protocol/events.h"
#include "services/server_events/ServerEventsManager.h"

class NextClientApi : public sigslot::observer, public INextClientInfo
{
    std::unordered_map<ClientId, PlayerData> players_;
    sigslot::signal<ClientId> extended_ammo_ready_;
    sigslot::signal<ClientId, int> features_removed_;
    int forward_api_ready_{};
    int forward_hwid_received_{};
    uint32_t nextclient_connect_count_{};

    ServerEventsManager& server_events_manager_;
    NclmProtocol& nclm_protocol_;

public:
    explicit NextClientApi(ServerEventsManager& server_events_manager, NclmProtocol& nclm_protocol);

    sigslot::signal<ClientId>& on_extended_ammo_ready() noexcept;
    sigslot::signal<ClientId, int>& on_features_removed() noexcept override;
    bool IsClientReady(ClientId client) override;
    NextClientUsing IsClientUsingNextClient(ClientId client);
    bool GetNextClientVersion(ClientId client, NextClientVersion& version_out) override;
    int GetSupportedFeatures(ClientId client) override;

    bool TryGetClientHwid(ClientId client, std::string& hwid_out);
    bool TryGetClientPlatform(ClientId client, NCLM_PLATFORM& platform_out);

private:
    bool ParseVersion(const std::string& in, NextClientVersion& out);
    void LogClientConnected(ClientId client, const PlayerData& player);

    void ServerActivatedHandler(ServerActivatedEvent event);
    void ClientAuthHandler(ClientAuthEvent event);
    void HwidReceivedHandler(HwidReceivedEvent event);
    void PlatformReceivedHandler(PlatformReceivedEvent event);
    void ClientFeaturesHandler(ClientFeaturesEvent event);
    void PlayerPostThinkHandler(ClientId client);
    void ClientConnectBeginHandler(ClientId client);
    void ClientDropConnectionHandler(ClientDropConnectionEvent event);
};

struct NextClientApiService : kgr::single_service<NextClientApi, kgr::dependency<ServerEventsManagerService, NclmProtocolService>>,
                              kgr::overrides<INextClientInfoService>,
                              kgr::final
{};
