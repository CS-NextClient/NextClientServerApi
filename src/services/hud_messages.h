#pragma once

#include <cssdk/dll/player_consts.h>
#include <cssdk/engine/edict.h>
#include <cssdk/public/rehlds/common_rehlds.h>

#include "module_types.h"

namespace hud_messages
{
    cssdk::SizeBuf* GetChannel(ClientId client);
    cssdk::TeamName GetTeam(const cssdk::Edict* player);
    bool HasHelmet(const cssdk::Edict* player);
} // namespace hud_messages
