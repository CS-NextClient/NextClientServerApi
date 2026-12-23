#pragma once

#include <cssdk/public/regamedll/regamedll_api.h>

namespace mod_events
{
    void RestartRoundHook(cssdk::ReHookGameRulesRestartRound* hookchain);

    cssdk::qboolean AddPlayerItemHook(
        cssdk::ReHookPlayerAddPlayerItem* hookchain,
        cssdk::PlayerBase* player,
        cssdk::PlayerItemBase* item
    );

    cssdk::qboolean RemovePlayerItemHook(
        cssdk::ReHookPlayerRemovePlayerItem* hookchain,
        cssdk::PlayerBase* player,
        cssdk::PlayerItemBase* item
    );
} // namespace mod_events
