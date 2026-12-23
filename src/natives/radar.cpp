#include "natives.h"

#include <optional>
#include <utility>

#include <amxx/api.h>

#include "AmxContextGuard.h"
#include "api_access.h"
#include "services/radar/Radar.h"

namespace
{
    radar::Position_t ReadPosition(const Amx* amx, cell address)
    {
        const cell* origin = amx::Address(amx, address);

        return {amx::CellToFloat(origin[0]), amx::CellToFloat(origin[1]), amx::CellToFloat(origin[2])};
    }

    cell AMX_NATIVE_CALL ncl_radar_set_policy(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetPolicy(params[1], {params[2], amx::CellToFloat(params[3]), amx::CellToFloat(params[4])});
    }

    cell AMX_NATIVE_CALL ncl_radar_set_signal(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetSignal(params[1], params[2], params[3]);
    }

    cell AMX_NATIVE_CALL ncl_radar_set_player_color(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetPlayerColor(params[1], params[2], radar::PlayerColor_t{params[3], params[4], params[5]});
    }

    cell AMX_NATIVE_CALL ncl_radar_clear_player_color(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetPlayerColor(params[1], params[2], std::nullopt);
    }

    cell AMX_NATIVE_CALL ncl_radar_set_team_color(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetTeamColor(params[1], params[2], radar::PlayerColor_t{params[3], params[4], params[5]});
    }

    cell AMX_NATIVE_CALL ncl_radar_clear_team_color(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetTeamColor(params[1], params[2], std::nullopt);
    }

    cell AMX_NATIVE_CALL ncl_radar_set_enemies(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetEnemies(params[1], params[2]);
    }

    cell AMX_NATIVE_CALL ncl_radar_set_player_visibility(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        if (!radar::IsFlag(params[3]))
        {
            return false;
        }

        radar::Visibility visibility = params[3] ? radar::Visibility::Show : radar::Visibility::Hide;

        return GetRadar().SetPlayerVisibility(params[1], params[2], visibility);
    }

    cell AMX_NATIVE_CALL ncl_radar_clear_player_visibility(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetPlayerVisibility(params[1], params[2], radar::Visibility::Inherit);
    }

    cell AMX_NATIVE_CALL ncl_radar_set_player_name_visibility(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        if (!radar::IsFlag(params[3]))
        {
            return false;
        }

        radar::Visibility visibility = params[3] ? radar::Visibility::Show : radar::Visibility::Hide;

        return GetRadar().SetPlayerNameVisibility(params[1], params[2], visibility);
    }

    cell AMX_NATIVE_CALL ncl_radar_clear_player_name_visibility(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetPlayerNameVisibility(params[1], params[2], radar::Visibility::Inherit);
    }

    cell AMX_NATIVE_CALL ncl_radar_set_site(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetSite(params[1], params[2], {ReadPosition(amx, params[3]), amx::GetString(amx, params[4])});
    }

    cell AMX_NATIVE_CALL ncl_radar_clear_sites(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return radar::IsFlag(params[2]) && GetRadar().ClearSites(params[1], params[2] != 0);
    }

    cell AMX_NATIVE_CALL ncl_radar_alloc_sprite_id(Amx* amx, cell*)
    {
        AmxContextGuard guard(amx);

        return GetRadar().AllocateSpriteId(*amx);
    }

    cell AMX_NATIVE_CALL ncl_radar_set_sprite(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        enum
        {
            arg_count,
            arg_client,
            arg_id,
            arg_asset,
            arg_origin,
            arg_units,
            arg_width,
            arg_height,
            arg_layer,
            arg_priority,
            arg_round_only,
            arg_fps,
            arg_frame,
            arg_entity,
            arg_follow,
            arg_pin_to_edge,
            arg_pin_scale,
            arg_playback
        };

        radar::Sprite sprite = {
            amx::GetString(amx, params[arg_asset]),
            ReadPosition(amx, params[arg_origin]),
            params[arg_units],
            amx::CellToFloat(params[arg_width]),
            amx::CellToFloat(params[arg_height]),
            params[arg_layer],
            params[arg_priority],
            params[arg_round_only],
            amx::CellToFloat(params[arg_fps]),
            params[arg_frame],
            params[arg_entity],
            params[arg_follow],
            params[arg_pin_to_edge],
            amx::CellToFloat(params[arg_pin_scale]),
            {params[arg_playback]}
        };

        return GetRadar().SetSprite(params[arg_client], params[arg_id], std::move(sprite), amx);
    }

    cell AMX_NATIVE_CALL ncl_radar_remove_sprite(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().RemoveSprite(params[1], params[2], amx);
    }

    cell AMX_NATIVE_CALL ncl_radar_set_cover(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        radar::Cover cover = {
            params[2],
            params[3],
            params[4],
            amx::GetString(amx, params[5]),
            params[6],
            params[7],
            params[8],
            amx::CellToFloat(params[9]),
            params[10],
            {params[11]}
        };

        return GetRadar().SetCover(params[1], std::move(cover));
    }

    cell AMX_NATIVE_CALL ncl_radar_clear_cover(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().SetCover(params[1], std::nullopt);
    }

    cell AMX_NATIVE_CALL ncl_radar_reset(Amx* amx, cell* params)
    {
        AmxContextGuard guard(amx);

        return GetRadar().Reset(params[1]);
    }

    AmxNativeInfo g_Natives[] = {
        {"ncl_radar_set_policy", ncl_radar_set_policy},
        {"ncl_radar_set_signal", ncl_radar_set_signal},
        {"ncl_radar_set_player_color", ncl_radar_set_player_color},
        {"ncl_radar_clear_player_color", ncl_radar_clear_player_color},
        {"ncl_radar_set_team_color", ncl_radar_set_team_color},
        {"ncl_radar_clear_team_color", ncl_radar_clear_team_color},
        {"ncl_radar_set_enemies", ncl_radar_set_enemies},
        {"ncl_radar_set_player_visibility", ncl_radar_set_player_visibility},
        {"ncl_radar_clear_player_visibility", ncl_radar_clear_player_visibility},
        {"ncl_radar_set_player_name_visibility", ncl_radar_set_player_name_visibility},
        {"ncl_radar_clear_player_name_visibility", ncl_radar_clear_player_name_visibility},
        {"ncl_radar_set_site", ncl_radar_set_site},
        {"ncl_radar_clear_sites", ncl_radar_clear_sites},
        {"ncl_radar_alloc_sprite_id", ncl_radar_alloc_sprite_id},
        {"ncl_radar_set_sprite", ncl_radar_set_sprite},
        {"ncl_radar_remove_sprite", ncl_radar_remove_sprite},
        {"ncl_radar_set_cover", ncl_radar_set_cover},
        {"ncl_radar_clear_cover", ncl_radar_clear_cover},
        {"ncl_radar_reset", ncl_radar_reset},
        {nullptr, nullptr}
    };
} // namespace

void AddNatives_Radar()
{
    amxx::AddNatives(g_Natives);
}
