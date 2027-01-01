#include "hud_messages.h"

#include <core/rehlds_api.h>
#include <cssdk/dll/player.h>
#include <cssdk/public/utils.h>

namespace hud_messages
{
    cssdk::SizeBuf* GetChannel(ClientId client)
    {
        cssdk::IGameClient* player = core::rehlds_api::ServerStatic()->GetGameClient(client - 1);
        if (!player || player->IsFakeClient() || (!player->IsActive() && !player->IsSpawned()) || !player->IsHasUserMessages())
        {
            return nullptr;
        }

        cssdk::INetChan* channel = player->GetNetChannel();
        return channel ? channel->GetMessageBuf() : nullptr;
    }

    cssdk::TeamName GetTeam(const cssdk::Edict* player)
    {
        return cssdk::EntityPrivateData<cssdk::PlayerBase>(player)->team;
    }

    bool HasHelmet(const cssdk::Edict* player)
    {
        return cssdk::EntityPrivateData<cssdk::PlayerBase>(player)->kevlar == cssdk::ArmorType::VestHelm;
    }
} // namespace hud_messages
