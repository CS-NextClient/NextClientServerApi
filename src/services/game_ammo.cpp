#include "game_ammo.h"

#include <cssdk/dll/player.h>
#include <cssdk/dll/weapons.h>
#include <cssdk/public/utils.h>

namespace extended_ammo
{
    const cssdk::Edict* GetObserverTarget(const cssdk::Edict* recipient)
    {
        return cssdk::EntityPrivateData<cssdk::PlayerBase>(recipient)->observer_target.Get();
    }

    uint32_t GetLargeClipMask(const cssdk::Edict* edict)
    {
        const auto* player = cssdk::EntityPrivateData<cssdk::PlayerBase>(edict);
        uint32_t mask = 0;
        player->ForEachItem([&](cssdk::PlayerItemBase* item) {
            const auto* weapon = static_cast<cssdk::PlayerWeaponBase*>(item->GetWeaponPtr());
            if (weapon)
            {
                mask |= LargeClipBit(static_cast<int>(weapon->id), weapon->clip);
            }
            return false;
        });
        return mask;
    }

    Packet ReadActiveWeapon(ClientId source, const cssdk::Edict* edict)
    {
        const auto* player = cssdk::EntityPrivateData<cssdk::PlayerBase>(edict);
        const auto* weapon = player->active_item ? static_cast<cssdk::PlayerWeaponBase*>(player->active_item->GetWeaponPtr()) : nullptr;
        if (!weapon)
        {
            return {};
        }

        return BuildPacket(
            source, static_cast<int>(weapon->id), weapon->clip, weapon->primary_ammo_type, weapon->secondary_ammo_type, player->ammo
        );
    }
} // namespace extended_ammo
