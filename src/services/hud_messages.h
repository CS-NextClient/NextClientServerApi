#pragma once

#include <cssdk/engine/edict.h>
#include <cssdk/public/rehlds/common_rehlds.h>

#include "module_types.h"

namespace hud_messages
{
    cssdk::SizeBuf* GetChannel(ClientId client);
    bool HasHelmet(const cssdk::Edict* player);
}
