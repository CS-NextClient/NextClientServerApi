#include "mod_events.h"

#include "ModEventsManager.h"

namespace mod_events
{
    void RestartRoundHook(cssdk::ReHookGameRulesRestartRound* hookchain)
    {
        if (ModEventsManager::instance_)
        {
            // Expire the previous round before plugins configure the next one.
            ModEventsManager::instance_->restart_round_();
        }

        hookchain->CallNext();
    }

    cssdk::qboolean AddPlayerItemHook(
        cssdk::ReHookPlayerAddPlayerItem* hookchain,
        cssdk::PlayerBase* player,
        cssdk::PlayerItemBase* item
    )
    {
        cssdk::qboolean result = hookchain->CallNext(player, item);

        if (ModEventsManager::instance_)
        {
            ModEventsManager::instance_->add_player_item_(AddPlayerItemEvent{result != FALSE, player, item});
        }

        return result;
    }

    cssdk::qboolean RemovePlayerItemHook(
        cssdk::ReHookPlayerRemovePlayerItem* hookchain,
        cssdk::PlayerBase* player,
        cssdk::PlayerItemBase* item
    )
    {
        cssdk::qboolean result = hookchain->CallNext(player, item);

        if (ModEventsManager::instance_)
        {
            ModEventsManager::instance_->remove_player_item_(RemovePlayerItemEvent{result != FALSE, player, item});
        }

        return result;
    }
} // namespace mod_events
