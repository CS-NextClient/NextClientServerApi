#include "NextClientApi.h"

#include <easylogging++.h>

#include <amxx/api.h>
#include <metamod/engine.h>
#include <core/type_conversion.h>

using namespace core;
using namespace metamod;

NextClientApi::NextClientApi(ServerEventsManager& server_events_manager, NclmProtocol& nclm_protocol) :
    server_events_manager_(server_events_manager),
    nclm_protocol_(nclm_protocol)
{
    server_events_manager_.on_server_activated().connect(&NextClientApi::ServerActivatedHandler, this);
    server_events_manager_.on_player_think_post().connect(&NextClientApi::PlayerPostThinkHandler, this);
    server_events_manager_.on_client_connect_begin().connect(&NextClientApi::ClientConnectBeginHandler, this);
    server_events_manager_.on_client_drop_connection().connect(&NextClientApi::ClientDropConnectionHandler, this);
    nclm_protocol_.on_client_auth().connect(&NextClientApi::ClientAuthHandler, this);
    nclm_protocol_.on_hwid_received().connect(&NextClientApi::HwidReceivedHandler, this);
    nclm_protocol_.on_platform_received().connect(&NextClientApi::PlatformReceivedHandler, this);
    nclm_protocol_.on_client_features().connect(&NextClientApi::ClientFeaturesHandler, this);
}

sigslot::signal<ClientId>& NextClientApi::on_extended_ammo_ready() noexcept
{
    return extended_ammo_ready_;
}

sigslot::signal<ClientId, int>& NextClientApi::on_features_removed() noexcept
{
    return features_removed_;
}

bool NextClientApi::IsClientReady(ClientId client)
{
    auto it = players_.find(client);
    if (it == players_.end())
    {
        return false;
    }

    return it->second.is_api_ready;
}

NextClientUsing NextClientApi::IsClientUsingNextClient(ClientId client)
{
    auto it = players_.find(client);
    if (it == players_.end())
    {
        return NextClientUsing::NOT_USING;
    }

    const PlayerData& player = it->second;

    if (player.is_verified)
    {
        return NextClientUsing::USING_VERIFIED;
    }

    if (player.is_using_nextclient)
    {
        return NextClientUsing::DECLARE_USING;
    }

    return NextClientUsing::NOT_USING;
}

bool NextClientApi::GetNextClientVersion(ClientId client, NextClientVersion& version_out)
{
    auto it = players_.find(client);
    if (it == players_.end())
    {
        return false;
    }

    const PlayerData& player_data = it->second;

    version_out = it->second.client_version;

    if (!player_data.is_using_nextclient)
    {
        return false;
    }

    return true;
}

int NextClientApi::GetSupportedFeatures(ClientId client)
{
    auto it = players_.find(client);
    if (it == players_.end())
    {
        return 0;
    }

    const PlayerData& player_data = it->second;
    const NextClientVersion& version = it->second.client_version;

    if (!player_data.is_using_nextclient)
    {
        return 0;
    }

    int features = 0;

    if (version >= NextClientVersion{2, 1, 6})
    {
        features |= (FEATURE_CVARS_SANDBOX | FEATURE_VIEWMODEL_FX);
    }

    if (version >= NextClientVersion{2, 1, 9})
    {
        features |= FEATURE_HUD_SPRITE;
    }

    if (version >= NextClientVersion{2, 2, 0})
    {
        features |= FEATURE_HUD_SPRITE_RENDERMODE;
    }

    if (version >= NextClientVersion{2, 3, 0})
    {
        features |= (FEATURE_VERIFICATION | FEATURE_DEATHMSG_WPN_ICON);
    }

    if (version >= NextClientVersion{2, 4, 0})
    {
        features |= FEATURE_PRIVATE_PRECACHE;
    }

    if (version >= NextClientVersion{2, 5, 0})
    {
        features |= (FEATURE_WEAPON_SOUND_OVERRIDE | FEATURE_INVERT_MOUSE);
    }

    // The 2.6.0 previews use the release version number but never send a feature list.
    NextClientVersion extended_ammo_version{2, 6, 0};
    if (version > extended_ammo_version || (version == extended_ammo_version && player_data.reported_features))
    {
        features |= FEATURE_EXTENDED_AMMO;
    }

    if (player_data.reported_features && player_data.reported_features->materials_v1)
    {
        features |= FEATURE_MATERIALS_V1;
    }

    if (player_data.reported_features && player_data.reported_features->advanced_radar_v1)
    {
        features |= FEATURE_ADVANCED_RADAR_V1;
    }

    return features;
}

bool NextClientApi::TryGetClientHwid(ClientId client, std::string& hwid_out)
{
    auto it = players_.find(client);
    if (it == players_.end())
    {
        return false;
    }

    const std::string& hwid = it->second.hwid;
    if (hwid.empty())
    {
        return false;
    }

    hwid_out = hwid;
    return true;
}

bool NextClientApi::TryGetClientPlatform(ClientId client, NCLM_PLATFORM& platform_out)
{
    auto it = players_.find(client);
    if (it == players_.end())
    {
        return false;
    }

    const PlayerData& player = it->second;
    if (!player.is_using_nextclient || !player.platform.has_value())
    {
        return false;
    }

    platform_out = *player.platform;
    return true;
}

bool NextClientApi::ParseVersion(const std::string& in, NextClientVersion& out)
{
    if (in.size() > 10)
    {
        return false;
    }

    int major, minor, patch;
    int num = sscanf(in.c_str(), "%d.%d.%d", &major, &minor, &patch);

    if (num != 3)
    {
        return false;
    }

    if (major < 0 || minor < 0 || patch < 0)
    {
        return false;
    }

    out = {(size_t)major, (size_t)minor, (size_t)patch};
    return true;
}

void NextClientApi::ServerActivatedHandler(ServerActivatedEvent event)
{
    forward_api_ready_ =
        amxx::RegisterForward("ncl_client_api_ready", amxx::ForwardExecType::Ignore, amxx::ForwardParam::Cell, amxx::ForwardParam::Done);

    forward_hwid_received_ = amxx::RegisterForward(
        "ncl_hwid_received", amxx::ForwardExecType::Ignore, amxx::ForwardParam::Cell, amxx::ForwardParam::String, amxx::ForwardParam::Done
    );
}

void NextClientApi::LogClientConnected(ClientId client, const PlayerData& player)
{
    const char* name = amxx::GetPlayerName(client);

    const char* auth_id = "";
    if (cssdk::Edict* entity = type_conversion::EdictByIndex(client))
    {
        auth_id = engine::GetPlayerAuthId(entity);
    }

    const char* address = amxx::GetPlayerIp(client);
    uint32_t connection_number = ++nextclient_connect_count_;

    const char* state = player.is_verified ? "verified" : "compatible";

    LOG(INFO) << '"' << name
              << '<' << connection_number << '>'
              << '<' << auth_id << '>'
              << '<' << player.hwid << '>'
              << "\" connected, address \"" << address
              << "\", version \"<" << player.client_version.major << '.' << player.client_version.minor << '.'
              << player.client_version.patch << ">\""
              << ", state \"<" << state << ">\"";
}

void NextClientApi::ClientAuthHandler(ClientAuthEvent event)
{
    PlayerData& player = players_[event.client_id];
    player.is_verified = event.is_verified;
    player.is_using_nextclient = true;

    const char* name = amxx::GetPlayerName(event.client_id);

    if (!ParseVersion(event.client_version, player.client_version))
    {
        LOG(INFO) << name << " has a bogus version of NextClient (" << event.client_version << ")";
    }
}

void NextClientApi::HwidReceivedHandler(HwidReceivedEvent event)
{
    auto it = players_.find(event.client_id);
    if (it == players_.end())
        return;

    PlayerData& player = it->second;

    if (!player.is_verified)
    {
        LOG(WARNING) << "HWID from non-verified client " << amxx::GetPlayerName(event.client_id) << ", ignored";
        return;
    }

    if (!event.valid)
    {
        return;
    }

    if (!player.hwid.empty())
    {
        LOG(WARNING) << "Duplicate HWID from " << amxx::GetPlayerName(event.client_id) << ", ignored";
        return;
    }

    for (const auto& [other_id, other] : players_)
    {
        if (other_id != event.client_id && other.hwid == event.hwid)
        {
            LOG(WARNING) << "HWID of " << amxx::GetPlayerName(event.client_id) << " matches "
                         << amxx::GetPlayerName(other_id) << " [" << event.hwid << "]";
            break;
        }
    }

    player.hwid = event.hwid;

    amxx::ExecuteForward(forward_hwid_received_, event.client_id, player.hwid.c_str());
}

void NextClientApi::PlatformReceivedHandler(PlatformReceivedEvent event)
{
    auto it = players_.find(event.client_id);
    if (it == players_.end())
        return;

    PlayerData& player = it->second;

    if (player.platform.has_value())
    {
        LOG(WARNING) << "Duplicate platform from " << amxx::GetPlayerName(event.client_id) << ", ignored";
        return;
    }

    player.platform = event.platform;
}

void NextClientApi::ClientFeaturesHandler(ClientFeaturesEvent event)
{
    auto it = players_.find(event.client_id);

    if (it == players_.end())
    {
        return;
    }

    int previous = GetSupportedFeatures(event.client_id);
    it->second.reported_features = event.features;
    int current = GetSupportedFeatures(event.client_id);
    int removed = previous & ~current;

    if (it->second.is_api_ready && (current & ~previous & FEATURE_EXTENDED_AMMO))
    {
        extended_ammo_ready_(event.client_id);
    }

    if (removed)
    {
        features_removed_(event.client_id, removed);
    }
}

void NextClientApi::PlayerPostThinkHandler(ClientId client)
{
    auto it = players_.find(client);
    if (it == players_.end())
        return;

    PlayerData& data = it->second;
    if (!data.is_api_ready && data.is_using_nextclient)
    {
        data.is_api_ready = true;
        if (GetSupportedFeatures(client) & FEATURE_EXTENDED_AMMO)
        {
            extended_ammo_ready_(client);
        }

        amxx::ExecuteForward(forward_api_ready_, client);
    }

    if (data.is_using_nextclient && !data.connection_logged)
    {
        data.connection_logged = true;
        LogClientConnected(client, data);
    }
}

void NextClientApi::ClientConnectBeginHandler(ClientId client)
{
    players_[client] = PlayerData{};
}

void NextClientApi::ClientDropConnectionHandler(ClientDropConnectionEvent event)
{
    players_.erase(event.client_id);
}
