#include "ModEventsManager.h"

#include <stdexcept>
#include <utility>

#include <core/regamedll_api.h>

using namespace core;

ModEventsManager::ModEventsManager()
{
    if (instance_)
    {
        throw std::runtime_error("ModEventsManager instance already exists");
    }

    instance_ = this;

    regamedll_api::HookChains()->PlayerAddPlayerItem()->RegisterHook(mod_events::AddPlayerItemHook);
    regamedll_api::HookChains()->PlayerRemovePlayerItem()->RegisterHook(mod_events::RemovePlayerItemHook);
    regamedll_api::HookChains()->GameRulesRestartRound()->RegisterHook(mod_events::RestartRoundHook);
}

ModEventsManager::ModEventsManager(ModEventsManager&& other) noexcept :
    add_player_item_(std::move(other.add_player_item_)),
    remove_player_item_(std::move(other.remove_player_item_)),
    restart_round_(std::move(other.restart_round_))
{
    other.moved_ = true;
    instance_ = this;
}

ModEventsManager::~ModEventsManager()
{
    if (moved_)
    {
        return;
    }

    regamedll_api::HookChains()->PlayerAddPlayerItem()->UnregisterHook(mod_events::AddPlayerItemHook);
    regamedll_api::HookChains()->PlayerRemovePlayerItem()->UnregisterHook(mod_events::RemovePlayerItemHook);
    regamedll_api::HookChains()->GameRulesRestartRound()->UnregisterHook(mod_events::RestartRoundHook);

    instance_ = nullptr;
}

sigslot::signal<AddPlayerItemEvent>& ModEventsManager::on_add_player_item() noexcept
{
    return add_player_item_;
}

sigslot::signal<RemovePlayerItemEvent>& ModEventsManager::on_remove_player_item() noexcept
{
    return remove_player_item_;
}

sigslot::signal<>& ModEventsManager::on_restart_round() noexcept
{
    return restart_round_;
}

ModEventsManager* ModEventsManager::instance_ = nullptr;
