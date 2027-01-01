#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_map>
#include <vector>

#include <cssdk/dll/player_consts.h>

#include "State.h"
#include "services/INextClientInfo.h"
#include "services/StringRegistry.h"
#include "services/mod_events/ModEventsManager.h"
#include "services/server_events/ServerEventsManager.h"
#include "utils/msg_ex.h"

struct Amx;

namespace radar
{
    class Radar : public sigslot::observer
    {
        struct Recipient
        {
            State state;
            bool connected{};
            bool in_server{};
            bool first_frame{};
            cssdk::TeamName team{};
            int mode{};
            bool request{};
            bool renew{};
            float next_request{};
            uint32_t context{};
            uint32_t revision{};
            std::optional<Change> pending;
            float next_sample{};
            bool refresh_player_positions{};
            std::unordered_map<int, int> motion_fields;
            bool positions_changed{};
            std::vector<uint8_t> transfer;
            int next_part{};
            uint32_t transfer_round{};
            bool snapshot{};

            void ClearTransfer();
        };

        msg_ex::UserMessageRegistration message_;
        INextClientInfo& clients_;
        StringRegistry& strings_;
        uint32_t sequence_{};
        uint32_t playback_sequence_{};
        uint32_t round_ = 1;
        std::vector<Recipient> recipients_;
        std::unordered_map<int, const Amx*> sprite_owners_;
        int next_sprite_id_ = std::numeric_limits<int>::max();

    public:
        Radar(ServerEventsManager& events, ModEventsManager& mod_events, INextClientInfo& clients, StringRegistry& strings);

        bool SetPolicy(ClientId client, Policy policy);
        bool SetSignal(ClientId client, int mode, int show_self);
        bool SetPlayerColor(ClientId client, int player, std::optional<PlayerColor_t> color);
        bool SetTeamColor(ClientId client, int team, std::optional<PlayerColor_t> color);
        bool SetEnemies(ClientId client, int show);
        bool SetPlayerVisibility(ClientId client, int player, Visibility visibility);
        bool SetPlayerNameVisibility(ClientId client, int player, Visibility visibility);
        bool SetSite(ClientId client, int id, const Site& site);
        bool ClearSites(ClientId client, bool local);
        int AllocateSpriteId(const Amx& plugin);
        bool SetSprite(ClientId client, int id, Sprite sprite, const Amx* plugin = nullptr);
        bool RemoveSprite(ClientId client, int id, const Amx* plugin = nullptr);
        bool SetCover(ClientId client, std::optional<Cover> cover);
        bool Reset(ClientId client);

    private:
        void ResetMap();
        void Activate(ServerActivatedEvent event);
        void HandleCommand(ClientCommandEvent& event);
        void RestartRound();
        void Connect(ClientConnectingEvent event);
        void Enter(ClientId client);
        void FirstFrame(ClientId client);
        void FeaturesRemoved(ClientId client, int removed);
        void Disconnect(ClientId client);
        void Drop(ClientDropConnectionEvent event);
        bool IsConnected(ClientId client) const;
        bool IsPlayerTarget(ClientId player) const;
        bool CanUseSpriteId(int id, const Amx* plugin) const;
        void Observe(ClientId client);
        void Update();
        bool RegisterAssets(ClientId client, const Recipient& recipient, AssetIds_t& assets, int& available);
        void Sample(ClientId client, Recipient& recipient, float now);
        PlayerPositions_t CollectPlayerPositions(ClientId client) const;
        void Send(cssdk::Edict* player, Recipient& recipient, int available) const;

        template <typename Mutate>
        bool Apply(ClientId client, Change change, Mutate mutate);
    };
} // namespace radar

struct RadarService
    : kgr::single_service<
          radar::Radar,
          kgr::dependency<ServerEventsManagerService, ModEventsManagerService, INextClientInfoService, StringRegistryService>>
{};
