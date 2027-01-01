#include "Radar.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>

#include <core/rehlds_api.h>
#include <core/type_conversion.h>
#include <cssdk/public/utils.h>
#include <metamod/engine.h>

#include "services/INextClientAPI.h"
#include "services/hud_messages.h"
#include "utils/UserMessageLimits.h"

namespace radar
{
    namespace
    {
        // Entity sync and other frame subscribers write to the same reliable channel in group zero.
        constexpr sigslot::group_id kAfterEntitySync = 1;
        constexpr int kHeaderBytes = 23;
        constexpr int kPartBytes = static_cast<int>(msg_ex::kMaxPayload) - kHeaderBytes;

        enum class MarkerAccess
        {
            Hidden,
            Local,
            Enemy,
            All
        };

        struct PlayerAccess
        {
            MarkerAccess marker{};
            Visibility name{};

            bool Restricts(const PlayerAccess& previous) const
            {
                return marker < previous.marker ||
                       (name != previous.name && (name == Visibility::Hide || previous.name == Visibility::Show));
            }
        };

        bool ParseCounter(std::string_view text, uint32_t& value)
        {
            const char* end = text.data() + text.size();
            std::from_chars_result result = std::from_chars(text.data(), end, value);

            return result.ec == std::errc{} && result.ptr == end;
        }

        int PartCount(int size)
        {
            return (size + kPartBytes - 1) / kPartBytes;
        }

        bool IsValidColor(const std::optional<PlayerColor_t>& color)
        {
            return !color || std::all_of(color->begin(), color->end(), [](int channel) { return channel >= 0 && channel <= 255; });
        }

        bool CanSendPlayerPositions(const State& state)
        {
            return !state.signal && (!state.cover || state.cover->alpha < 255);
        }

        PlayerAccess GetPlayerAccess(const State& state, int player)
        {
            const PlayerVisibility& visibility = state.player_visibility[player];
            Visibility name = visibility.name == Visibility::Inherit ? static_cast<Visibility>(state.policy.names) : visibility.name;

            if (!CanSendPlayerPositions(state) || visibility.marker == Visibility::Hide)
            {
                return {MarkerAccess::Hidden, name};
            }

            if (visibility.marker == Visibility::Show)
            {
                return {MarkerAccess::All, name};
            }

            return {state.show_enemies ? MarkerAccess::Enemy : MarkerAccess::Local, name};
        }

        bool ReadTransform(Sprite& sprite, bool attach)
        {
            if (!cssdk::IsValidEntityIndex(sprite.entity))
            {
                return false;
            }

            const cssdk::Edict* entity = core::type_conversion::EdictByIndex(sprite.entity);

            if (entity->vars.containing_entity != entity || entity->free || (cssdk::IsClient(sprite.entity) && !entity->private_data) ||
                (entity->vars.flags & (cssdk::FL_KILL_ME | cssdk::FL_DORMANT)) || (!attach && entity->serial_number != sprite.serial))
            {
                return false;
            }

            sprite.serial = entity->serial_number;

            if (sprite.follow & FollowPosition)
            {
                const cssdk::Vector& origin = entity->vars.origin;
                sprite.position = {origin.x, origin.y, origin.z};
            }

            if (sprite.follow & FollowAngles)
            {
                sprite.yaw = entity->vars.angles.y;
            }

            return std::isfinite(sprite.yaw) && sprite.IsValid();
        }

        bool IsHumanPlayer(const cssdk::Edict* player)
        {
            return cssdk::IsValidEntity(player) && !(player->vars.flags & (cssdk::FL_FAKE_CLIENT | cssdk::FL_PROXY | cssdk::FL_DORMANT));
        }
    } // namespace

    void Radar::Recipient::ClearTransfer()
    {
        motion_fields.clear();
        positions_changed = false;
        transfer.clear();
        next_part = 0;
    }

    Radar::Radar(ServerEventsManager& events, ModEventsManager& mod_events, INextClientInfo& clients, StringRegistry& strings) :
        clients_(clients),
        strings_(strings),
        recipients_(1)
    {
        events.on_amxx_plugins_loaded().connect(&Radar::ResetMap, this);
        events.on_server_activated().connect(&Radar::Activate, this);
        events.on_client_connect_begin().connect(&Radar::Disconnect, this);
        events.on_client_connecting().connect(&Radar::Connect, this);
        events.on_client_command().connect(&Radar::HandleCommand, this);
        events.on_client_putinserver().connect(&Radar::Enter, this);
        events.on_client_first_frame().connect(&Radar::FirstFrame, this);
        events.on_client_disconnected().connect(&Radar::Disconnect, this);
        events.on_client_drop_connection().connect(&Radar::Drop, this);
        events.on_frame().connect(&Radar::Update, this, kAfterEntitySync);
        mod_events.on_restart_round().connect(&Radar::RestartRound, this);
        clients.on_features_removed().connect(&Radar::FeaturesRemoved, this);
    }

    void Radar::ResetMap()
    {
        round_ = 1;
        recipients_.assign(1, {});
        sprite_owners_.clear();
        next_sprite_id_ = std::numeric_limits<int>::max();
    }

    void Radar::Activate(ServerActivatedEvent event)
    {
        // AMXX loads plugins before plugin_precache. Keep defaults set by plugins before ServerActivate.
        recipients_.resize(event.client_max + 1);
        msg_ex::RegisterUserMessage("ncl_radar_v1", -1, message_);
    }

    void Radar::Connect(ClientConnectingEvent event)
    {
        if (event.client_id <= 0 || static_cast<size_t>(event.client_id) >= recipients_.size())
        {
            return;
        }

        Recipient& recipient = recipients_[event.client_id];
        recipient = Recipient{};
        recipient.connected = true;
        recipient.state = recipients_[0].state;
    }

    void Radar::Enter(ClientId client)
    {
        if (!IsConnected(client))
        {
            return;
        }

        Recipient& recipient = recipients_[client];
        const cssdk::Edict* player = core::type_conversion::EdictByIndex(client);

        if (IsHumanPlayer(player))
        {
            recipient.in_server = true;
            recipient.team = hud_messages::GetTeam(player);
            recipient.mode = player->vars.i_user1;
        }
        else
        {
            Disconnect(client);
        }
    }

    void Radar::FirstFrame(ClientId client)
    {
        if (IsConnected(client))
        {
            recipients_[client].first_frame = true;
        }
    }

    void Radar::FeaturesRemoved(ClientId client, int removed)
    {
        if ((removed & FEATURE_ADVANCED_RADAR_V1) && IsConnected(client))
        {
            // A client can withdraw and advertise radar again between two server frames.
            Recipient& recipient = recipients_[client];
            recipient.renew = true;
            recipient.request = true;
        }
    }

    void Radar::Disconnect(ClientId client)
    {
        if (client < 1 || client > cssdk::MAX_CLIENTS)
        {
            return;
        }

        if (IsConnected(client))
        {
            recipients_[client] = Recipient{};
        }

        // Release all references before the slot can be reused.
        for (Recipient& recipient : recipients_)
        {
            State& state = recipient.state;
            bool removed = false;

            for (auto it = state.sprites.begin(); it != state.sprites.end();)
            {
                if (it->second.entity == client)
                {
                    it = state.sprites.erase(it);
                    removed = true;
                }
                else
                {
                    ++it;
                }
            }

            bool changed = state.player_positions[client] || state.colors[client] || state.player_visibility[client].is_set();

            state.player_positions[client].reset();
            state.colors[client].reset();
            state.player_visibility[client] = PlayerVisibility{};

            if (recipient.context && (removed || changed))
            {
                recipient.pending = removed || recipient.pending || !recipient.transfer.empty() ? Change{} : Change{Operation::Policy};
                recipient.ClearTransfer();
            }
        }
    }

    void Radar::Drop(ClientDropConnectionEvent event)
    {
        Disconnect(event.client_id);
    }

    bool Radar::IsConnected(ClientId client) const
    {
        return client > 0 && static_cast<size_t>(client) < recipients_.size() && recipients_[client].connected;
    }

    bool Radar::IsPlayerTarget(ClientId player) const
    {
        if (player <= 0 || static_cast<size_t>(player) >= recipients_.size())
        {
            return false;
        }

        const cssdk::Edict* target = core::type_conversion::EdictByIndex(player);

        return cssdk::IsValidEntity(target) && !(target->vars.flags & (cssdk::FL_PROXY | cssdk::FL_DORMANT)) &&
               (IsConnected(player) || (target->vars.flags & cssdk::FL_FAKE_CLIENT));
    }

    void Radar::HandleCommand(ClientCommandEvent& event)
    {
        using namespace metamod::engine;

        if (!message_.id || CmdArgc() != 4 || std::string_view(CmdArgv(0)) != "radar_req" || std::string_view(CmdArgv(1)) != "resync")
        {
            return;
        }

        event.handled = true;
        ClientId client = core::type_conversion::IndexOfEntity(event.player);

        if (!IsConnected(client) || !recipients_[client].context || !IsHumanPlayer(event.player))
        {
            return;
        }

        Recipient& recipient = recipients_[client];
        uint32_t context = 0;
        uint32_t revision = 0;

        if (!ParseCounter(CmdArgv(2), context) || !ParseCounter(CmdArgv(3), revision) || (context == 0) != (revision == 0))
        {
            return;
        }

        recipient.request = true;
        recipient.renew |= context == 0;
    }

    void Radar::Observe(ClientId client)
    {
        Recipient& recipient = recipients_[client];

        if (!recipient.in_server)
        {
            return;
        }

        const cssdk::Edict* player = core::type_conversion::EdictByIndex(client);

        if (!IsHumanPlayer(player))
        {
            return;
        }

        cssdk::TeamName team = hud_messages::GetTeam(player);

        if (team != recipient.team || player->vars.i_user1 != recipient.mode)
        {
            recipient.state = recipients_[0].state;
            recipient.team = team;
            recipient.mode = player->vars.i_user1;
            recipient.renew = true;
            recipient.request = true;
            recipient.next_request = 0;
        }
    }

    template <typename Mutate>
    bool Radar::Apply(ClientId client, Change change, Mutate mutate)
    {
        if (client && !IsConnected(client))
        {
            return false;
        }

        // Slot zero owns the defaults. Check all recipients before committing a broadcast.
        int end = client ? client + 1 : static_cast<int>(recipients_.size());

        for (ClientId id = client; id < end; ++id)
        {
            if (id && !IsConnected(id))
            {
                continue;
            }

            Observe(id);

            if (!recipients_[id].state.CanApply(change))
            {
                return false;
            }
        }

        for (ClientId id = client; id < end; ++id)
        {
            if (id && !IsConnected(id))
            {
                continue;
            }

            Recipient& recipient = recipients_[id];
            bool check_access = recipient.context && (change.operation == Operation::Policy || change.operation == Operation::Cover ||
                                                      change.operation == Operation::Snapshot || change.operation == Operation::NewRound);
            std::array<PlayerAccess, cssdk::MAX_CLIENTS + 1> old_access = {};

            if (check_access)
            {
                for (int player = 1; player <= cssdk::MAX_CLIENTS; ++player)
                {
                    old_access[player] = GetPlayerAccess(recipient.state, player);
                }
            }

            mutate(recipient.state);

            if (!recipient.context)
            {
                continue;
            }

            bool revoked = false;

            if (check_access)
            {
                for (int player = 1; player <= cssdk::MAX_CLIENTS; ++player)
                {
                    PlayerAccess access = GetPlayerAccess(recipient.state, player);
                    recipient.refresh_player_positions |= access.marker != old_access[player].marker;
                    revoked |= access.Restricts(old_access[player]);
                }
            }

            // Finish a started revision before sending later edits, unless visibility was revoked.
            if (!recipient.transfer.empty() && (!recipient.next_part || revoked))
            {
                recipient.ClearTransfer();
                recipient.pending = Change{};
            }
            else
            {
                // Coalesce a burst of edits into one atomic snapshot.
                recipient.pending = recipient.pending ? Change{} : change;
            }
        }

        return true;
    }

    bool Radar::SetPolicy(ClientId client, Policy policy)
    {
        return policy.IsValid() && Apply(client, {Operation::Policy}, [&](State& state) { state.policy = policy; });
    }

    bool Radar::SetSignal(ClientId client, int mode, int show_self)
    {
        if (mode < 0 || mode > 2 || !IsFlag(show_self))
        {
            return false;
        }

        return Apply(client, {Operation::Policy}, [mode, show_self](State& state) {
            state.signal = mode;
            state.show_self = mode != 0 && show_self != 0;
        });
    }

    bool Radar::SetPlayerColor(ClientId client, int player, std::optional<PlayerColor_t> color)
    {
        if (player < 1 || player > cssdk::MAX_CLIENTS || static_cast<size_t>(player) >= recipients_.size() || !IsValidColor(color))
        {
            return false;
        }

        return Apply(client, {Operation::Policy}, [&](State& state) { state.colors[player] = color; });
    }

    bool Radar::SetTeamColor(ClientId client, int team, std::optional<PlayerColor_t> color)
    {
        if (team < 0 || team > 2 || !IsValidColor(color))
        {
            return false;
        }

        return Apply(client, {Operation::Policy}, [&](State& state) { state.team_colors[team] = color; });
    }

    bool Radar::SetEnemies(ClientId client, int show)
    {
        if (!IsFlag(show))
        {
            return false;
        }

        return Apply(client, {Operation::Policy}, [show](State& state) { state.show_enemies = show != 0; });
    }

    bool Radar::SetPlayerVisibility(ClientId client, int player, Visibility visibility)
    {
        return IsPlayerTarget(player) &&
               Apply(client, {Operation::Policy}, [&](State& state) { state.player_visibility[player].marker = visibility; });
    }

    bool Radar::SetPlayerNameVisibility(ClientId client, int player, Visibility visibility)
    {
        return IsPlayerTarget(player) &&
               Apply(client, {Operation::Policy}, [&](State& state) { state.player_visibility[player].name = visibility; });
    }

    bool Radar::SetSite(ClientId client, int id, const Site& site)
    {
        if (id <= 0 || !site.IsValid())
        {
            return false;
        }

        return Apply(client, {Operation::Sites, id}, [&](State& state) {
            state.server_sites = true;
            state.sites[id] = site;
        });
    }

    bool Radar::ClearSites(ClientId client, bool local)
    {
        return Apply(client, {Operation::Sites}, [local](State& state) {
            state.server_sites = !local;
            state.sites.clear();
        });
    }

    int Radar::AllocateSpriteId(const Amx& plugin)
    {
        // Count down to leave small manual IDs available. Include defaults and per-player overrides.
        while (next_sprite_id_ > 0)
        {
            int id = next_sprite_id_--;

            bool in_use = std::any_of(recipients_.begin(), recipients_.end(), [id](const Recipient& recipient) {
                return recipient.state.sprites.count(id) != 0;
            });

            if (!in_use)
            {
                sprite_owners_.emplace(id, &plugin);

                return id;
            }
        }

        return 0;
    }

    bool Radar::CanUseSpriteId(int id, const Amx* plugin) const
    {
        auto owner = sprite_owners_.find(id);

        return id > 0 && (owner == sprite_owners_.end() || owner->second == plugin);
    }

    bool Radar::SetSprite(ClientId client, int id, Sprite sprite, const Amx* plugin)
    {
        if (!CanUseSpriteId(id, plugin) || !sprite.IsValid() || (sprite.follow && !ReadTransform(sprite, true)))
        {
            return false;
        }

        if (sprite.playback.mode)
        {
            sprite.playback.sequence = ++playback_sequence_;
        }

        return Apply(client, {Operation::Sprite, id}, [&](State& state) { state.sprites[id] = sprite; });
    }

    bool Radar::RemoveSprite(ClientId client, int id, const Amx* plugin)
    {
        return CanUseSpriteId(id, plugin) && Apply(client, {Operation::RemoveSprite, id}, [id](State& state) { state.sprites.erase(id); });
    }

    bool Radar::SetCover(ClientId client, std::optional<Cover> cover)
    {
        if (cover && !cover->IsValid())
        {
            return false;
        }

        if (cover && cover->playback.mode)
        {
            cover->playback.sequence = ++playback_sequence_;
        }

        return Apply(client, {Operation::Cover}, [&](State& state) { state.cover = cover; });
    }

    bool Radar::Reset(ClientId client)
    {
        return Apply(client, {}, [](State& state) { state = State{}; });
    }

    void Radar::RestartRound()
    {
        ++round_;
        Apply(0, {Operation::NewRound}, [](State& state) { state.RestartRound(); });
    }

    void Radar::Sample(ClientId client, Recipient& recipient, float now)
    {
        State& state = recipient.state;
        bool sample_bindings = now >= recipient.next_sample;

        if (sample_bindings)
        {
            recipient.next_sample = now + 0.1f;
        }

        recipient.refresh_player_positions = false;

        bool sprites_changed = false;

        for (auto it = state.sprites.begin(); sample_bindings && it != state.sprites.end();)
        {
            Sprite& sprite = it->second;

            if (sprite.follow)
            {
                Position_t position = sprite.position;
                float yaw = sprite.yaw;

                if (!ReadTransform(sprite, false))
                {
                    it = state.sprites.erase(it);
                    sprites_changed = true;
                    recipient.pending = Change{};
                    continue;
                }

                int fields = (position != sprite.position ? FollowPosition : 0) | (yaw != sprite.yaw ? FollowAngles : 0);

                if (fields && recipient.context)
                {
                    sprites_changed = true;
                    recipient.motion_fields[it->first] |= fields;
                }
            }

            ++it;
        }

        if (!recipient.context)
        {
            return;
        }

        PlayerPositions_t player_positions = CollectPlayerPositions(client);
        bool positions_changed = state.player_positions != player_positions;

        if (positions_changed)
        {
            state.player_positions = player_positions;
        }

        if (!sprites_changed && !positions_changed)
        {
            return;
        }

        // Until the first part is sent, rebuild from the latest values of all queued fields.
        if (recipient.pending)
        {
            recipient.ClearTransfer();
            if (sprites_changed || recipient.pending->operation != Operation::Policy)
            {
                recipient.pending = Change{};
            }

            return;
        }

        recipient.positions_changed |= positions_changed;
        recipient.transfer = state.EncodeMotion(recipient.motion_fields, recipient.positions_changed);
        recipient.snapshot = false;
    }

    PlayerPositions_t Radar::CollectPlayerPositions(ClientId client) const
    {
        const Recipient& recipient = recipients_[client];
        const State& state = recipient.state;
        PlayerPositions_t positions = {};

        if (!CanSendPlayerPositions(state))
        {
            return positions;
        }

        cssdk::TeamName team = recipient.team;
        int observed = 0;

        if (recipient.mode && recipient.mode != static_cast<int>(cssdk::ObserverMode::Roaming))
        {
            int target = core::type_conversion::EdictByIndex(client)->vars.i_user2;

            if (target > 0 && static_cast<size_t>(target) < recipients_.size())
            {
                const cssdk::Edict* player = core::type_conversion::EdictByIndex(target);

                if (cssdk::IsValidEntity(player))
                {
                    observed = target;
                    team = hud_messages::GetTeam(player);
                }
            }
        }

        for (ClientId slot = 1; static_cast<size_t>(slot) < recipients_.size(); ++slot)
        {
            MarkerAccess access = GetPlayerAccess(state, slot).marker;

            if (access <= MarkerAccess::Local || slot == client || slot == observed)
            {
                continue;
            }

            const cssdk::Edict* player = core::type_conversion::EdictByIndex(slot);

            if (!cssdk::IsValidEntity(player) || (!recipients_[slot].in_server && !(player->vars.flags & cssdk::FL_FAKE_CLIENT)) ||
                (player->vars.flags & (cssdk::FL_DORMANT | cssdk::FL_PROXY)) || !cssdk::IsPlayerAlive(player))
            {
                continue;
            }

            cssdk::TeamName side = hud_messages::GetTeam(player);

            if ((side != cssdk::TeamName::Terrorist && side != cssdk::TeamName::Ct) || (side == team && access != MarkerAccess::All))
            {
                continue;
            }

            const cssdk::Vector& origin = player->vars.origin;

            if (std::isfinite(origin.x) && std::isfinite(origin.y) && std::isfinite(origin.z))
            {
                positions[slot] = Position_t{origin.x, origin.y, origin.z};
            }
        }

        return positions;
    }

    bool Radar::RegisterAssets(ClientId client, const Recipient& recipient, AssetIds_t& assets, int& available)
    {
        auto add = [&](const std::string& asset) {
            if (asset.empty() || assets.count(asset))
            {
                return true;
            }

            uint16_t id = strings_.GetOrRegisterForClient(client, asset);

            if (id && !strings_.EnsureSent(client, id, &available))
            {
                return false;
            }

            assets.emplace(asset, id);

            return true;
        };

        Change change = *recipient.pending;
        const State& state = recipient.state;

        if (change.operation == Operation::Snapshot)
        {
            for (const auto& [id, sprite] : state.sprites)
            {
                if (!add(sprite.asset))
                {
                    return false;
                }
            }
        }
        else if (change.operation == Operation::Sprite)
        {
            return add(state.sprites.at(change.id).asset);
        }

        return (change.operation != Operation::Snapshot && change.operation != Operation::Cover) || !state.cover || add(state.cover->asset);
    }

    void Radar::Update()
    {
        if (!message_.id || !strings_.is_available() || !core::rehlds_api::ServerData()->IsActive())
        {
            return;
        }

        float now = cssdk::g_global_vars->time;
        bool registrations_checked = false;

        for (ClientId client = 0; static_cast<size_t>(client) < recipients_.size(); ++client)
        {
            Recipient& recipient = recipients_[client];

            if (client && !recipient.connected)
            {
                continue;
            }

            Observe(client);

            if (!recipient.in_server || !recipient.first_frame || !clients_.IsClientReady(client) ||
                !(clients_.GetSupportedFeatures(client) & FEATURE_ADVANCED_RADAR_V1))
            {
                if (recipient.context)
                {
                    // A restored renderer needs a complete snapshot, even after a partial transfer.
                    recipient.context = 0;
                    recipient.ClearTransfer();
                    recipient.pending.reset();
                }

                // Defaults and clients without radar support still count toward the sprite limit.
                if (now >= recipient.next_sample && !recipient.state.sprites.empty())
                {
                    Sample(client, recipient, now);
                }

                continue;
            }

            if (!recipient.context || (recipient.request && now >= recipient.next_request))
            {
                if (!recipient.context || recipient.renew)
                {
                    recipient.context = ++sequence_;
                    recipient.revision = 0;
                    recipient.renew = false;
                }

                recipient.ClearTransfer();
                recipient.request = false;
                recipient.refresh_player_positions = true;
                recipient.next_request = now + 0.5f;
                recipient.pending = Change{};
            }

            if (recipient.renew)
            {
                continue;
            }

            if (recipient.next_part == 0 && (now >= recipient.next_sample || recipient.refresh_player_positions))
            {
                Sample(client, recipient, now);
            }

            if (!recipient.pending && recipient.transfer.empty())
            {
                continue;
            }

            cssdk::Edict* player = core::type_conversion::EdictByIndex(client);
            const cssdk::SizeBuf* channel = hud_messages::GetChannel(client);

            if (!IsHumanPlayer(player) || !channel || !channel->data || (channel->flags & cssdk::SIZEBUF_OVERFLOWED))
            {
                continue;
            }

            if (!registrations_checked && msg_ex::HasPendingUserMessageRegistrations())
            {
                return;
            }

            registrations_checked = true;

            int available = channel->max_size - channel->cur_size;

            if (recipient.pending && recipient.transfer.empty())
            {
                AssetIds_t assets;

                if (!RegisterAssets(client, recipient, assets, available))
                {
                    continue;
                }

                recipient.transfer = recipient.state.Encode(*recipient.pending, assets);
                recipient.snapshot = recipient.pending->operation == Operation::Snapshot;
            }

            int size = static_cast<int>(recipient.transfer.size());
            int required = size + PartCount(size) * (kHeaderBytes + 2);

            if (recipient.next_part == 0 && required <= channel->max_size && required > available)
            {
                continue;
            }

            Send(player, recipient, available);
        }
    }

    void Radar::Send(cssdk::Edict* player, Recipient& recipient, int available) const
    {
        const std::vector<uint8_t>& body = recipient.transfer;
        int size = static_cast<int>(body.size());
        int parts = PartCount(size);
        bool snapshot = recipient.snapshot;

        for (int part = recipient.next_part; part < parts; ++part)
        {
            int end = std::min(size, (part + 1) * kPartBytes);

            // Variable-size MSG_ONE also needs the message ID and length in the reliable buffer.
            available -= end - part * kPartBytes + kHeaderBytes + 2;

            if (available < 0)
            {
                recipient.next_part = part;
                return;
            }

            if (part == 0)
            {
                recipient.pending.reset();
                ++recipient.revision;
                recipient.transfer_round = round_;
            }

            msg_ex::MessageBegin(cssdk::MessageType::One, message_.id, nullptr, player);
            msg_ex::WriteByte(snapshot ? 1 : 2);
            msg_ex::WriteUInt(recipient.context);
            msg_ex::WriteUInt(recipient.transfer_round);
            msg_ex::WriteUInt(snapshot ? 0 : recipient.revision - 1);
            msg_ex::WriteUInt(recipient.revision);
            msg_ex::WriteUShort(static_cast<uint16_t>(part));
            msg_ex::WriteUShort(static_cast<uint16_t>(parts));
            msg_ex::WriteUShort(static_cast<uint16_t>(size));

            for (int offset = part * kPartBytes; offset < end; ++offset)
            {
                msg_ex::WriteByte(body[offset]);
            }

            msg_ex::MessageEnd();
        }

        recipient.ClearTransfer();
    }
} // namespace radar
