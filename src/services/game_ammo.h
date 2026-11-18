#pragma once

#include <cssdk/engine/edict.h>
#include <cssdk/public/rehlds/common_rehlds.h>

#include "services/extended_ammo_state.h"
#include "module_types.h"

namespace extended_ammo
{
    const cssdk::Edict* GetObserverTarget(const cssdk::Edict* recipient);
    uint32_t GetLargeClipMask(const cssdk::Edict* edict);
    Packet ReadActiveWeapon(ClientId source, const cssdk::Edict* edict);
} // namespace extended_ammo
