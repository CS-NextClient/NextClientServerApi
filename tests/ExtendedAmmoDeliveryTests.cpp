#include <array>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <amxx/api.h>
#include <core/rehlds_api.h>
#include <core/type_conversion.h>
#include <easylogging++.h>
#include <metamod/utils.h>

#include "fakes/RehldsServer.h"
#include "services/CvarSandbox.h"
#include "services/ExtendedAmmo.h"
#include "services/ExtendedArmor.h"
#include "services/Miscellaneous.h"
#include "services/NextClientApi.h"
#include "services/game_ammo.h"
#include "services/hud_messages.h"

INITIALIZE_EASYLOGGINGPP

ServerEventsManager::ServerEventsManager() = default;
ServerEventsManager::~ServerEventsManager() = default;
sigslot::signal<ClientId>& ServerEventsManager::on_client_connect_begin() noexcept
{
    return client_connect_begin_;
}
sigslot::signal<ClientId>& ServerEventsManager::on_client_disconnected() noexcept
{
    return client_disconnected_;
}
sigslot::signal<ClientDropConnectionEvent>& ServerEventsManager::on_client_drop_connection() noexcept
{
    return client_drop_connection_;
}
sigslot::signal<ClientId>& ServerEventsManager::on_client_putinserver() noexcept
{
    return client_putinserver_;
}
sigslot::signal<ServerActivatedEvent>& ServerEventsManager::on_server_activated() noexcept
{
    return server_activated_;
}
sigslot::signal<MessageBeginPostEvent>& ServerEventsManager::on_message_begin_post() noexcept
{
    return message_begin_post_;
}

sigslot::signal<>& ServerEventsManager::on_message_end_post() noexcept
{
    return message_end_post_;
}

sigslot::signal<>& ServerEventsManager::on_frame() noexcept
{
    return frame_;
}
sigslot::signal<ClientId>& ServerEventsManager::on_player_think_post() noexcept
{
    return player_think_post_;
}

Verifier::Verifier() = default;
Verifier::~Verifier() = default;
NclmProtocol::NclmProtocol(ServerEventsManager&) {}
NclmProtocol::~NclmProtocol() = default;
sigslot::signal<ClientAuthEvent>& NclmProtocol::on_client_auth()
{
    return on_client_auth_;
}
sigslot::signal<HwidReceivedEvent>& NclmProtocol::on_hwid_received()
{
    return on_hwid_received_;
}
sigslot::signal<PlatformReceivedEvent>& NclmProtocol::on_platform_received()
{
    return on_platform_received_;
}

sigslot::signal<ClientFeaturesEvent>& NclmProtocol::on_client_features()
{
    return on_client_features_;
}

namespace
{
    constexpr char kHudSpriteName[] = "HudSprite";

    struct Message
    {
        cssdk::Edict* recipient;
        std::vector<uint8_t> bytes;
    };

    struct Registration
    {
        std::string name;
        int id;
        int size;
        const char* borrowed_name{};
    };

    struct GamePlayer
    {
        cssdk::Edict* target{};
        int clip = 999999;
        int reserves[32]{};
        int pistol_clip = 7;
        int active_weapon = 28;
        int inventory_reads{};
    };

    class ClientApiProbe : public NextClientApi
    {
    public:
        using NextClientApi::NextClientApi;
        std::array<int, cssdk::MAX_CLIENTS + 1> readiness_checks{};

        bool IsClientReady(ClientId client) override
        {
            ++readiness_checks.at(client);
            return NextClientApi::IsClientReady(client);
        }
    };

    class GameServer : public server_test::FakeIReHldsServerData
    {
    public:
        bool active = true;

        bool IsActive() override
        {
            return active;
        }
    };

    std::vector<Registration> g_RegistryMessages;
    std::vector<Registration> g_PendingMessages;
    cssdk::EngineFunctions g_HookedEngine{};
    bool g_RegistrationFull{};
    bool g_DirectlyRegistered{};
    bool g_DiscardMessage{};
    int g_Dispatches{};
    int g_PayloadFields{};

    std::vector<Message> g_Messages;
    std::array<std::vector<uint8_t>, 5> g_Opcodes;
    std::array<cssdk::SizeBuf, 5> g_Channels{};
    std::array<std::array<uint8_t, 4096>, 5> g_ChannelBytes{};

    bool g_HasUserMessages = true;

    int RegisterForward(const char*, amxx::ForwardExecType, ...)
    {
        return 1;
    }

    int ExecuteForward(int, ...)
    {
        return 0;
    }

    void Require(bool condition, const char* description)
    {
        if (!condition)
        {
            std::cerr << description << '\n';
            std::exit(EXIT_FAILURE);
        }
    }

    void SetupMessages(metamod::utils::detail::Funcs& registry, cssdk::ReHldsFuncs& engine)
    {
        registry.get_user_msg_name = [](metamod::PluginInfo*, int id, int* size) -> const char* {
            for (const Registration& entry : g_RegistryMessages)
            {
                if (entry.id == id)
                {
                    if (size)
                    {
                        *size = entry.size;
                    }
                    return entry.borrowed_name ? entry.borrowed_name : entry.name.c_str();
                }
            }
            return nullptr;
        };
        registry.get_user_msg_id = [](metamod::PluginInfo*, const char* name, int* size) {
            if (std::strcmp(name, "Battery") == 0)
            {
                return 73;
            }
            if (std::strcmp(name, "ResetHUD") == 0 || std::strcmp(name, "InitHUD") == 0)
            {
                return name[0] == 'R' ? 71 : 72;
            }
            for (const Registration& entry : g_RegistryMessages)
            {
                if (entry.borrowed_name ? std::strcmp(entry.borrowed_name, name) == 0 : entry.name == name)
                {
                    if (size)
                    {
                        *size = entry.size;
                    }
                    return entry.id;
                }
            }
            return 0;
        };
        registry.get_hook_tables =
            [](metamod::PluginInfo*, cssdk::EngineFunctions** funcs, cssdk::DllFunctions**, cssdk::DllNewFunctions**) {
                *funcs = &g_HookedEngine;
            };
        g_HookedEngine.reg_user_message = [](const char* name, int size) {
            if (std::strcmp(name, "ncl_keep_name") == 0)
            {
                Require(g_RegistryMessages.empty(), "Metamod retains one name across map changes");
                g_RegistryMessages.push_back({{}, 94, size, name});
                g_PendingMessages.push_back({name, 94, size});
                return 94;
            }
            if (std::strcmp(name, "ncl_armor_v1") == 0)
            {
                Require(size == 5, "fixed-size armor message registration");
                g_RegistryMessages.push_back({name, 91, size});
                g_PendingMessages.push_back({name, 91, size});
                return 91;
            }
            if (std::strcmp(name, "HudSprite") == 0)
            {
                Require(size == -1, "variable length is passed to the engine as -1");
                g_RegistryMessages.push_back({name, 92, size});
                if (g_PendingMessages.empty())
                {
                    g_PendingMessages.push_back({name, 92, size});
                }
                return 92;
            }
            if (std::strcmp(name, "InvertMouse") == 0)
            {
                Require(size == -1, "register InvertMouse as a variable-length message");
                g_RegistryMessages.push_back({name, 93, size});
                g_PendingMessages.push_back({name, 93, size});
                return 93;
            }
            Require(std::strcmp(name, "ncl_ammo_v1") == 0 && size == 20, "fixed-size ammo message registration");
            if (g_RegistrationFull)
            {
                return 0;
            }
            g_RegistryMessages.push_back({name, 90, size});
            if (!g_DirectlyRegistered)
            {
                g_PendingMessages.push_back({name, 90, size});
            }
            return 90;
        };
        engine.send_user_reg = [](cssdk::SizeBuf* buffer) {
            for (const Registration& entry : g_PendingMessages)
            {
                uint8_t* bytes = buffer->data + buffer->cur_size;
                bytes[0] = static_cast<uint8_t>(cssdk::SvcMessage::NewUserMsg);
                bytes[1] = static_cast<uint8_t>(entry.id);
                bytes[2] = static_cast<uint8_t>(entry.size);
                std::memset(bytes + 3, 0, 16);
                std::memcpy(bytes + 3, entry.name.data(), entry.name.size());
                buffer->cur_size += 19;
            }
        };

        g_HookedEngine.message_begin = [](cssdk::MessageType dest, int id, const float*, cssdk::Edict* recipient) {
            Require(dest == cssdk::MessageType::One && id == 90 && recipient, "registered MSG_ONE to the intended recipient");
            g_Messages.push_back({recipient, {}});
            ++g_Dispatches;
            g_PayloadFields = 0;
        };
        g_HookedEngine.write_byte = [](int value) {
            Require(g_PayloadFields++ < 4, "player, weapon and ammo types are four byte arguments");
            g_Messages.back().bytes.push_back(static_cast<uint8_t>(value));
        };
        g_HookedEngine.write_long = [](int value) {
            Require(g_PayloadFields >= 4 && g_PayloadFields++ < 8, "clip, reserves and inventory mask are four long arguments");
            for (int shift = 0; shift < 32; shift += 8)
            {
                g_Messages.back().bytes.push_back(static_cast<uint8_t>(static_cast<uint32_t>(value) >> shift));
            }
        };
        g_HookedEngine.message_end = [] {
            const Message& message = g_Messages.back();
            int client = core::type_conversion::IndexOfEntity(message.recipient);
            cssdk::SizeBuf& channel = g_Channels[client];
            Require(g_PayloadFields == 8 && message.bytes.size() == 20, "complete fixed-size user message");
            Require(channel.max_size - channel.cur_size >= 21 && !(channel.flags & cssdk::SIZEBUF_OVERFLOWED), "room for ID and payload");
            if (g_DiscardMessage)
            {
                g_Messages.pop_back();
                return;
            }
            g_Opcodes[client].push_back(90);
            channel.data[channel.cur_size++] = 90;
            std::memcpy(channel.data + channel.cur_size, message.bytes.data(), 20);
            channel.cur_size += 20;
        };
    }

    void TestBorrowedMessageName()
    {
        msg_ex::UserMessageRegistration registration;
        char module_name[] = "ncl_keep_name";
        msg_ex::RegisterUserMessage(module_name, -1, registration);
        Require(registration.id == 94 && g_PendingMessages.size() == 1, "publish one borrowed message name");

        const char* borrowed = metamod::utils::GetUserMsgName(registration.id);
        Require(borrowed && borrowed != module_name, "Metamod must not retain an address in the module");

        // The fake registry can release this allocation once its last entry is removed.
        std::unique_ptr<const char[]> retained_name(borrowed);
        module_name[0] = 'X';
        Require(metamod::utils::GetUserMsgId("ncl_keep_name") == 94, "the name survives removal of the module's string");

        g_PendingMessages.clear();
        msg_ex::RegisterUserMessage("ncl_keep_name", -1, registration);
        Require(registration.id == 94 && g_PendingMessages.empty(), "the next map reuses the same registration");
        Require(metamod::utils::GetUserMsgName(94) == borrowed, "the registry keeps the original allocation");
        g_RegistryMessages.clear();
    }

    void TestVariableMessageRegistration()
    {
        using namespace msg_ex;

        UserMessageRegistration owned;
        RegisterUserMessage(kHudSpriteName, -1, owned);
        Require(owned.id == 92 && g_PendingMessages.size() == 1, "register a variable-length message");
        RegisterUserMessage(kHudSpriteName, -1, owned);
        Require(owned.id == 92 && g_PendingMessages.size() == 1, "a pending 0xFF size matches an owned variable-length message");

        g_RegistryMessages.clear();
        RegisterUserMessage(kHudSpriteName, -1, owned);
        Require(owned.id == 92 && g_PendingMessages.size() == 1, "recover the Metamod entry for an owned pending registration");
        g_PendingMessages.clear();
        RegisterUserMessage(kHudSpriteName, -1, owned);
        Require(owned.id == 92 && g_PendingMessages.empty(), "keep the owned variable-length ID after publication");
        g_RegistryMessages.clear();

        for (bool pending : {false, true})
        {
            std::vector<Registration>& registrations = pending ? g_PendingMessages : g_RegistryMessages;
            for (const Registration& existing :
                 {Registration{kHudSpriteName, 89, -1}, Registration{kHudSpriteName, 89, 8}, Registration{"hudsprite", 89, -1}})
            {
                registrations.push_back(existing);
                UserMessageRegistration conflicting;
                RegisterUserMessage(kHudSpriteName, -1, conflicting);
                Require(
                    conflicting.id == 0 && conflicting.name_conflict,
                    "reject a foreign HudSprite registration even when the size and name match"
                );
                Require(registrations.size() == 1, "a conflict does not allocate another ID");
                registrations.clear();
                RegisterUserMessage(kHudSpriteName, -1, conflicting);
                Require(conflicting.id == 0 && g_RegistryMessages.empty() && g_PendingMessages.empty(), "a name conflict stays disabled");
            }
        }
    }

    void TestConflictingMessagesAreNotSent()
    {
        g_RegistryMessages.push_back({"SandboxCvar", 88, -1});
        g_RegistryMessages.push_back({"SetFOVEx", 89, -1});
        ServerEventsManager events;
        CvarSandbox sandbox(events);
        Miscellaneous miscellaneous(events);
        events.on_server_activated()(ServerActivatedEvent{});

        cssdk::g_engine_funcs.message_begin = [](cssdk::MessageType, int, const float*, cssdk::Edict*) {
            Require(false, "do not send messages with conflicting registrations");
        };
        miscellaneous.ClientSetFOV(1, 90, 0.0F);

        std::ostringstream log;
        std::streambuf* previous_output = std::cout.rdbuf(log.rdbuf());
        sandbox.Begin(1);
        sandbox.WriteCvar(SandboxCvar::sensitivity, "2");
        sandbox.End();
        std::cout.rdbuf(previous_output);
        Require(log.str().empty(), "a disabled SandboxCvar accepts a complete sequence without logging errors");

        cssdk::g_engine_funcs.message_begin = nullptr;
        g_RegistryMessages.clear();
        g_PendingMessages.clear();
    }
} // namespace

namespace hud_messages
{
    bool HasHelmet(const cssdk::Edict* player)
    {
        return player->vars.body == 1;
    }

    cssdk::SizeBuf* GetChannel(ClientId client)
    {
        return g_HasUserMessages && g_Channels.at(client).data ? &g_Channels[client] : nullptr;
    }

} // namespace hud_messages

namespace extended_ammo
{
    const cssdk::Edict* GetObserverTarget(const cssdk::Edict* recipient)
    {
        return static_cast<const GamePlayer*>(recipient->private_data)->target;
    }

    uint32_t GetLargeClipMask(const cssdk::Edict* edict)
    {
        GamePlayer* player = static_cast<GamePlayer*>(edict->private_data);
        ++player->inventory_reads;
        return LargeClipBit(1, player->pistol_clip) | LargeClipBit(28, player->clip);
    }

    Packet ReadActiveWeapon(ClientId source, const cssdk::Edict* edict)
    {
        const GamePlayer* player = static_cast<const GamePlayer*>(edict->private_data);
        return BuildPacket(source, player->active_weapon, player->clip, 3, 0, player->reserves);
    }
} // namespace extended_ammo

int main()
{
    std::array<cssdk::Edict, 5> edicts = {};
    std::array<GamePlayer, 5> game_players = {};
    for (int index = 1; index <= 4; ++index)
    {
        game_players[index].reserves[3] = 654321;
        edicts[index].private_data = &game_players[index];
        edicts[index].vars.health = 100;
    }
    cssdk::GlobalVars globals = {};
    globals.max_clients = 4;
    globals.max_entities = 5;
    cssdk::g_global_vars = &globals;
    core::type_conversion::detail::first_edict = edicts.data();

    metamod::utils::detail::Funcs registry = {};
    metamod::utils::detail::funcs = &registry;
    cssdk::ReHldsFuncs engine = {};
    SetupMessages(registry, engine);
    core::rehlds_api::detail::rehlds_funcs = &engine;
    TestBorrowedMessageName();
    TestVariableMessageRegistration();
    TestConflictingMessagesAreNotSent();
    for (ClientId client = 1; client < static_cast<int>(g_Channels.size()); ++client)
    {
        g_Channels[client] = {"reliable", 0, g_ChannelBytes[client].data(), static_cast<int>(g_ChannelBytes[client].size()), 0};
    }
    GameServer server;
    core::rehlds_api::detail::rehlds_server_data = &server;
    ServerEventsManager events;
    amxx::detail::api_funcs.register_forward = RegisterForward;
    amxx::detail::api_funcs.execute_forward = ExecuteForward;
    amxx::detail::api_funcs.get_player_name = [](int) { return "test"; };
    amxx::detail::api_funcs.get_player_ip = [](int) { return "localhost"; };
    cssdk::g_engine_funcs.get_player_auth_id = [](cssdk::Edict*) { return "test"; };
    NclmProtocol protocol(events);
    ClientApiProbe clients(events, protocol);
    auto declare = [&](ClientId id, const char* version) { protocol.on_client_auth()(ClientAuthEvent{id, version, false}); };
    auto frame = [&] { events.on_frame()(); };
    declare(1, "2.6.1");
    Require(clients.GetSupportedFeatures(1) & FEATURE_EXTENDED_AMMO, "later versions do not need a feature list for ammo");
    events.on_player_think_post()(1);
    auto try_delivery = [&] {
        events.on_client_putinserver()(1);
        frame();
    };
    auto activate = [&] { events.on_server_activated()(ServerActivatedEvent{edicts.data(), 5, 4}); };
    for (const char* name : {"ncl_ammo_v1", "NCL_Ammo_v1"})
    {
        for (bool pending : {false, true})
        {
            std::vector<Registration>& registrations = pending ? g_PendingMessages : g_RegistryMessages;
            registrations.push_back({name, 89, pending ? -1 : 20});
            ExtendedAmmo conflicting(events, clients);
            activate();
            try_delivery();
            Require(
                g_Messages.empty() && g_RegistryMessages.size() + g_PendingMessages.size() == 1,
                "foreign message name suppresses delivery without allocating an alias"
            );
            registrations.clear();
            activate();
            try_delivery();
            Require(g_Messages.empty() && g_RegistryMessages.empty(), "a known collision remains reserved after ReHLDS publishes it");
        }
    }
    {
        g_DirectlyRegistered = true;
        ExtendedAmmo conflicting(events, clients);
        activate();
        try_delivery();
        Require(g_Messages.empty(), "direct engine registration cannot be adopted after it leaves the pending list");
        g_RegistryMessages.clear();
        g_DirectlyRegistered = false;
    }
    {
        g_RegistrationFull = true;
        ExtendedAmmo retry(events, clients);
        activate();
        try_delivery();
        Require(g_Messages.empty() && g_RegistryMessages.empty(), "registration failure disables delivery");
        g_RegistrationFull = false;
        activate();
        g_PendingMessages.clear();
        try_delivery();
        Require(g_Messages.size() == 1, "registration retries when another map becomes active");
        g_Messages.clear();
        g_Opcodes[1].clear();
        g_Channels[1].cur_size = 0;
        g_RegistryMessages.clear();
        g_PendingMessages.clear();
    }
    ExtendedAmmo ammo(events, clients);
    int registered_size = 0;
    Require(
        metamod::utils::GetUserMsgId("ncl_ammo_v1", &registered_size) == 90 && registered_size == 20,
        "AMXX can resolve the name before the first ServerActivate"
    );
    g_PendingMessages.clear();
    activate();
    for (int client : {1, 2, 3, 4})
    {
        events.on_client_connect_begin()(client);
        if (client == 4)
        {
            edicts[client].vars.flags |= cssdk::FL_FAKE_CLIENT;
        }
        else
        {
            events.on_client_putinserver()(client);
        }
    }
    Require(clients.GetSupportedFeatures(1) == 0 && clients.GetSupportedFeatures(4) == 0, "ordinary clients have no features");
    declare(1, "2.6.0");

    using namespace std::string_view_literals;
    auto report = [&](ClientId id, std::string_view payload) {
        std::optional<ClientFeatures> features = ClientFeatures::Parse(payload);

        Require(features.has_value(), "valid NCLM feature list");
        protocol.on_client_features()(ClientFeaturesEvent{id, *features});
    };

    Require(!(clients.GetSupportedFeatures(1) & FEATURE_EXTENDED_AMMO), "2.6.0 previews have no extended HUD handlers");
    report(1, {});
    report(2, "materials_v1\0advanced_radar_v1\0"sv);
    Require(!clients.GetSupportedFeatures(2), "feature names alone do not authenticate the client");

    protocol.on_client_auth()(ClientAuthEvent{2, "2.7.0", true});
    declare(3, "2.5.99");
    events.on_player_think_post()(3);
    Require(
        (clients.GetSupportedFeatures(1) & (1 << 11)) && (clients.GetSupportedFeatures(2) & (1 << 11)),
        "stable 2.6.0 and newer versions publish extended ammo in the Pawn feature mask"
    );
    Require(!(clients.GetSupportedFeatures(3) & (1 << 11)), "older clients do not support extended ammo");

    int reported_features = FEATURE_ADVANCED_RADAR_V1 | FEATURE_MATERIALS_V1;
    Require((clients.GetSupportedFeatures(2) & reported_features) == reported_features, "authentication preserves an early feature list");
    Require(!(clients.GetSupportedFeatures(1) & reported_features), "a version alone grants no reported features");

    std::vector<int> removed;

    sigslot::connection subscription = clients.on_features_removed().connect([&](ClientId id, int mask) {
        if (id == 1)
        {
            removed.push_back(mask);
        }
    });

    report(1, "materials_v1\0"sv);
    Require((clients.GetSupportedFeatures(1) & reported_features) == FEATURE_MATERIALS_V1, "materials alone do not imply radar");

    report(1, "advanced_radar_v1\0"sv);
    Require((clients.GetSupportedFeatures(1) & reported_features) == (1 << 10), "a replacement list can advertise only radar");

    report(1, "advanced_radar_v2\0shader_renderer\0unknown\0"sv);
    Require(!(clients.GetSupportedFeatures(1) & reported_features), "unrecognized names do not enable features");

    report(1, "materials_v1\0advanced_radar_v1\0"sv);
    report(1, "advanced_radar_v1\0materials_v1\0"sv);

    subscription.disconnect();
    Require(removed == std::vector<int>{FEATURE_MATERIALS_V1, FEATURE_ADVANCED_RADAR_V1}, "record withdrawals before the next frame");

    report(3, "unknown\0advanced_radar_v1\0advanced_radar_v1\0materials_v1\0"sv);
    Require((clients.GetSupportedFeatures(3) & reported_features) == reported_features, "compatible client can declare both features");
    Require(!(clients.GetSupportedFeatures(3) & FEATURE_EXTENDED_AMMO), "named features do not bypass other version checks");

    Require(!ClientFeatures::Parse("materials_v1\0advanced_radar_v1"sv), "a truncated list is rejected as a whole");
    Require(!ClientFeatures::Parse("advanced_radar_v1\0\0"sv), "empty feature names are invalid");

    report(2, {});
    Require(!(clients.GetSupportedFeatures(2) & reported_features), "an empty list withdraws reported features");
    Require(clients.GetSupportedFeatures(2) & FEATURE_EXTENDED_AMMO, "ammo is independent of reported features");
    frame();
    Require(g_Messages.empty(), "even a supported version must wait for readiness");
    events.on_player_think_post()(1);
    g_Channels[1].data = nullptr;
    frame();
    Require(g_Messages.empty(), "a missing reliable channel defers the snapshot");
    g_Channels[1].data = g_ChannelBytes[1].data();
    g_Channels[1].max_size = 8;
    g_Channels[1].cur_size = 1;
    g_ChannelBytes[1][0] = 42;
    frame();
    Require(
        g_Messages.empty() && g_Channels[1].cur_size == 1 && g_ChannelBytes[1][0] == 42,
        "a full reliable channel retains existing data and defers the snapshot"
    );
    g_Channels[1].max_size = 21;
    frame();
    Require(g_Messages.empty() && g_Channels[1].cur_size == 1, "one missing byte defers the full MSG_ONE");
    g_Channels[1].max_size = 22;
    g_Channels[1].flags = cssdk::SIZEBUF_OVERFLOWED;
    frame();
    Require(g_Messages.empty() && g_Channels[1].cur_size == 1, "overflowed reliable channel defers the snapshot");
    g_Channels[1].flags = 0;
    g_PendingMessages.push_back({"Other", 91, 0});
    frame();
    Require(g_Messages.empty() && g_Channels[1].cur_size == 1, "wait for ReHLDS to flush pending registrations on its own frame");
    g_PendingMessages.clear();
    g_HasUserMessages = false;
    frame();
    Require(g_Messages.empty() && g_Channels[1].cur_size == 1, "wait until ReHLDS allows user messages for this client");
    g_HasUserMessages = true;
    frame();
    Require(g_Channels[1].cur_size == 22 && g_ChannelBytes[1][1] == 90, "retry commits exactly one ID and 20 payload bytes");
    g_Channels[1].max_size = static_cast<int>(g_ChannelBytes[1].size());
    frame();
    Require(g_Opcodes[1] == std::vector<uint8_t>{90}, "unchanged snapshot is dispatched once");
    Require(g_Messages.size() == 1 && g_Messages.back().recipient == &edicts[1], "only the ready client receives a snapshot");
    events.on_player_think_post()(2);
    frame();
    Require(g_Messages.size() == 2 && g_Messages.back().recipient == &edicts[2], "each recipient has independent state");
    Require(
        g_Messages[0].bytes == std::vector<uint8_t>{1, 28, 3, 0, 0x3f, 0x42, 0x0f, 0, 0xf1, 0xfb, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0x10},
        "own active weapon and six-digit reserve arrive together"
    );
    auto observe = [&](int observer, int target) {
        game_players[observer].target = &edicts[target];
        edicts[observer].vars.i_user1 = static_cast<int>(cssdk::ObserverMode::InEye);
        edicts[observer].vars.i_user2 = target;
    };
    observe(1, 3);
    observe(2, 4);
    frame();
    Require(
        g_Messages.size() == 4 && g_Messages[2].bytes[0] == 3 && g_Messages[2].recipient == &edicts[1] && g_Messages[3].bytes[0] == 4 &&
            g_Messages[3].recipient == &edicts[2],
        "simultaneous observers receive their selected players, including a bot without ClientPutInServer post"
    );
    Require(
        g_Messages[2].bytes[16] == 0 && g_Messages[2].bytes[19] == 0 && g_Messages[3].bytes[19] == 0 && !game_players[3].inventory_reads &&
            !game_players[4].inventory_reads,
        "observation clears the entire inventory mask without scanning either target's inventory"
    );
    observe(1, 4);
    frame();
    Require(g_Messages.size() == 5 && g_Messages.back().bytes[0] == 4, "same weapon and counts follow a changed observer target");
    g_Channels[1].max_size = g_Channels[1].cur_size + 20;
    game_players[4].clip = 511;
    frame();
    Require(
        g_Messages.size() == 6 && g_Messages.back().recipient == &edicts[2], "an interrupted change leaves another recipient independent"
    );
    g_Channels[1].max_size = static_cast<int>(g_ChannelBytes[1].size());
    frame();
    Require(
        g_Messages.size() == 7 && g_Messages.back().bytes[4] == 255 && g_Messages.back().bytes[5] == 1,
        "changed snapshot retries with its original full count"
    );
    game_players[4].clip = 512;
    frame();
    Require(g_Messages.size() == 9 && g_Messages[7].bytes[4] == 0 && g_Messages[7].bytes[5] == 2, "weapon change reaches both observers");
    edicts[4].vars.health = 0;
    frame();
    Require(
        g_Messages.size() == 11 && g_Messages[9].bytes == std::vector<uint8_t>(20) && g_Messages[10].bytes == std::vector<uint8_t>(20),
        "observers receive a reset when the target dies"
    );
    edicts[4].vars.health = 100;
    frame();
    Require(g_Messages.size() == 13 && g_Messages.back().bytes[0] == 4, "same active weapon restored after respawn");
    server.active = false;
    game_players[4].clip = 511;
    frame();
    Require(g_Messages.size() == 13, "inactive map does not sample stale entities");
    server.active = true;
    frame();
    Require(g_Messages.size() == 15, "active map sends changed weapon data");
    for (int hud_message : {71, 72})
    {
        size_t count = g_Messages.size();
        events.on_message_begin_post()(MessageBeginPostEvent{cssdk::MessageType::One, hud_message, nullptr, &edicts[1]});
        frame();
        Require(
            g_Messages.size() == count + 1 && g_Messages.back().recipient == &edicts[1],
            "HUD reset resends unchanged state only to its recipient"
        );
    }
    events.on_client_drop_connection()(ClientDropConnectionEvent{1, false, ""});
    events.on_client_connect_begin()(1);
    events.on_client_putinserver()(1);
    g_Messages.clear();
    frame();
    Require(g_Messages.empty() && !clients.GetSupportedFeatures(1), "the stock client reusing a slot receives no snapshot");
    declare(1, "2.6.0");
    events.on_player_think_post()(1);
    frame();
    Require(!(clients.GetSupportedFeatures(1) & (reported_features | FEATURE_EXTENDED_AMMO)), "slot reuse drops the feature report");
    Require(g_Messages.empty(), "2.6.0 previews receive no ammo snapshot");
    report(1, {});
    frame();
    Require(g_Messages.size() == 1 && g_Messages.back().recipient == &edicts[1], "the first feature list enables ammo after readiness");
    g_Messages.clear();

    events.on_client_connect_begin()(1);
    declare(1, "0.0.0");
    report(1, "advanced_radar_v1\0"sv);
    events.on_player_think_post()(1);
    Require(clients.IsClientReady(1) && clients.GetSupportedFeatures(1) == FEATURE_ADVANCED_RADAR_V1, "radar-only compatible client");

    report(1, "materials_v1\0"sv);
    Require(clients.GetSupportedFeatures(1) == (1 << 9), "materials-only compatible client");

    report(1, {});
    Require(!clients.GetSupportedFeatures(1), "withdrawal clears the last reported feature");

    events.on_client_connect_begin()(1);
    declare(1, "unknown");
    events.on_player_think_post()(1);
    frame();
    Require(g_Messages.empty() && !clients.GetSupportedFeatures(1), "unknown version receives no snapshot or feature bit");
    activate();
    events.on_client_disconnected()(2);
    frame();
    Require(g_Messages.empty(), "delivery waits for reentry on map change");
    events.on_client_putinserver()(2);
    frame();
    Require(g_Messages.size() == 1 && g_Messages.back().recipient == &edicts[2], "first frame on new map resends unchanged state");

    edicts[2].vars.i_user1 = static_cast<int>(cssdk::ObserverMode::None);
    game_players[2].clip = 256;
    frame();
    Require(g_Messages.back().bytes[19] == 0x10, "own rifle remains selectable at 256");
    int read_count = game_players[2].inventory_reads;
    game_players[2].pistol_clip = 255;
    size_t before_inventory = g_Messages.size();
    frame();
    Require(
        g_Messages.size() == before_inventory + 1 && g_Messages.back().bytes[16] == 2 && g_Messages.back().bytes[19] == 0x10,
        "inactive pistol alone changes the owner's snapshot"
    );
    Require(
        game_players[2].inventory_reads == read_count + 1 && game_players[3].inventory_reads == 0,
        "only the eligible owner needs one inventory scan"
    );
    game_players[2].active_weapon = 0;
    frame();
    Require(
        g_Messages.back().bytes == std::vector<uint8_t>{2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0x10},
        "alive owner without an active weapon retains the inventory mask"
    );
    game_players[2].active_weapon = 28;
    frame();
    ++game_players[2].clip;
    int before_block = g_Dispatches;
    g_DiscardMessage = true;
    frame();
    g_DiscardMessage = false;
    frame();
    Require(g_Dispatches == before_block + 1, "an AMXX hook can block the snapshot without repeated dispatch");
    ++game_players[2].clip;
    frame();
    Require(g_Dispatches == before_block + 2, "a new value after a blocked snapshot reaches the hook");

    Require(g_Channels[3].cur_size == 0 && g_Channels[4].cur_size == 0, "legacy clients receive no ammo bytes");
    edicts[4].vars.flags &= ~cssdk::FL_FAKE_CLIENT;
    ServerEventsManager armor_events;
    ExtendedArmor armor(armor_events, clients);
    int registered_armor_size;
    Require(
        metamod::utils::GetUserMsgId("ncl_armor_v1", &registered_armor_size) == 91 && registered_armor_size == 5,
        "extended armor is registered before the map starts"
    );
    g_PendingMessages.clear();
    armor_events.on_server_activated()(ServerActivatedEvent{edicts.data(), 5, 4});
    g_Messages.clear();
    g_HookedEngine.message_begin = [](cssdk::MessageType dest, int id, const float*, cssdk::Edict* edict) {
        Require(id == 91 && dest == cssdk::MessageType::One, "armor is a reliable message to its owner");
        g_Messages.push_back({edict, {}});
    };
    g_HookedEngine.write_long = [](int value) {
        std::vector<uint8_t>& bytes = g_Messages.back().bytes;
        Require(bytes.empty(), "armor starts with a long");
        bytes.resize(4);
        std::memcpy(bytes.data(), &value, 4);
    };
    g_HookedEngine.write_byte = [](int value) {
        std::vector<uint8_t>& bytes = g_Messages.back().bytes;
        Require(bytes.size() == 4, "armor ends with the equipment type");
        bytes.push_back(static_cast<uint8_t>(value));
    };
    g_HookedEngine.message_end = [] { Require(g_Messages.back().bytes.size() == 5, "complete armor payload"); };

    auto battery = [&](int id,
                       int full,
                       int stock,
                       bool delivered = true,
                       bool after_event = false,
                       std::initializer_list<uint8_t> prefix = std::initializer_list<uint8_t>()) {
        cssdk::SizeBuf& channel = g_Channels[id];
        edicts[id].vars.armor_value = static_cast<float>(full);
        armor_events.on_message_begin_post()(MessageBeginPostEvent{cssdk::MessageType::One, 73, nullptr, &edicts[id]});

        for (uint8_t byte : prefix)
        {
            channel.data[channel.cur_size++] = byte;
        }

        if (delivered)
        {
            channel.data[channel.cur_size++] = 73;
            channel.data[channel.cur_size++] = static_cast<uint8_t>(stock);
            channel.data[channel.cur_size++] = static_cast<uint8_t>(static_cast<unsigned>(stock) >> 8);
        }

        if (after_event)
        {
            // A register_event callback writes another reliable message after observing Battery.
            armor_events.on_message_begin_post()(MessageBeginPostEvent{cssdk::MessageType::One, 90, nullptr, &edicts[id]});
            channel.data[channel.cur_size++] = 90;
            std::memset(channel.data + channel.cur_size, 0, 20);
            channel.cur_size += 20;
            armor_events.on_message_end_post()();
        }

        armor_events.on_message_end_post()();
    };
    auto check_armor = [&](int id, int amount, int helmet) {
        Require(!g_Messages.empty() && g_Messages.back().recipient == &edicts[id], "owner receives extended armor");
        int actual;
        std::memcpy(&actual, g_Messages.back().bytes.data(), 4);
        Require(actual == amount && g_Messages.back().bytes[4] == helmet, "exact armor value and armor type");
    };

    edicts[4].vars.body = 1;
    battery(4, 65536, 0);
    Require(g_Messages.empty(), "defer armor until the client is ready");
    int checks = clients.readiness_checks[4];
    for (int tick = 0; tick < 3; ++tick)
    {
        events.on_player_think_post()(4);
        armor_events.on_frame()();
    }
    Require(clients.readiness_checks[4] == checks, "a stock client with extended armor must not be polled every frame");
    declare(4, "2.6.0");
    events.on_player_think_post()(4);
    armor_events.on_frame()();
    Require(g_Messages.empty(), "2.6.0 previews receive no extended armor");
    report(4, {});
    armor_events.on_frame()();
    check_armor(4, 65536, 1);
    std::initializer_list<uint8_t> engine_text_messages = {
        static_cast<uint8_t>(cssdk::SvcMessage::Print),
        'x',
        0,
        static_cast<uint8_t>(cssdk::SvcMessage::CenterPrint),
        'y',
        0,
        static_cast<uint8_t>(cssdk::SvcMessage::StuffText),
        'z',
        0
    };
    battery(4, 131072, 0, true, true, engine_text_messages);
    check_armor(4, 131072, 1);

    size_t before_view = g_Messages.size();
    battery(4, 65536, 0, true, true, {static_cast<uint8_t>(cssdk::SvcMessage::SetView), 4, 0});
    Require(g_Messages.size() == before_view + 1, "a camera change before Battery and a nested event preserve one armor update");
    check_armor(4, 65536, 1);

    std::initializer_list<uint8_t> engine_effects = {
        static_cast<uint8_t>(cssdk::SvcMessage::CrosshairAngle),
        73,
        0x70,
        static_cast<uint8_t>(cssdk::SvcMessage::SoundFade),
        73,
        0x70,
        0x11,
        0
    };
    battery(4, 70000, 70000, false, false, engine_effects);
    Require(g_Messages.size() == before_view + 1, "engine effect data cannot imitate a blocked Battery");
    battery(4, 140000, 140000, true, true, engine_effects);
    check_armor(4, 140000, 1);

    edicts[4].vars.armor_value = 131072;
    armor_events.on_message_begin_post()(MessageBeginPostEvent{cssdk::MessageType::One, 73, nullptr, &edicts[4]});
    battery(4, 131072, 35);
    cssdk::SizeBuf& nested_channel = g_Channels[4];
    nested_channel.data[nested_channel.cur_size++] = 73;
    nested_channel.data[nested_channel.cur_size++] = 0;
    nested_channel.data[nested_channel.cur_size++] = 0;
    armor_events.on_message_end_post()();
    check_armor(4, 131072, 1);
    edicts[4].vars.body = 0;
    battery(4, 32768, 32768);
    check_armor(4, 32768, 0);
    battery(4, 100000000, 100000000);
    check_armor(4, 99999999, 0);

    size_t before_stock = g_Messages.size();
    battery(4, 32767, 32767);
    battery(4, 1100, 1100);
    battery(4, 0, 0);
    battery(4, 70000, 750);
    std::initializer_list<uint8_t> text_with_battery_bytes = {static_cast<uint8_t>(cssdk::SvcMessage::Print), 73, 0x70, 0x11, 0};
    battery(4, 70000, 70000, false, false, text_with_battery_bytes);
    battery(4, 70000, 70000, false, false, {static_cast<uint8_t>(cssdk::SvcMessage::SetView), 73});
    battery(3, 70000, 70000);
    Require(g_Messages.size() == before_stock, "stock range, plugin overrides, blocked Battery and older clients stay stock");

    cssdk::SizeBuf& armor_channel = g_Channels[4];
    armor_channel.max_size = armor_channel.cur_size + 3 + 5;
    battery(4, 98765, 98765);
    Require(g_Messages.size() == before_stock, "armor waits for room for its ID and all five data bytes");
    armor_channel.max_size = armor_channel.cur_size + 6;
    armor_events.on_frame()();
    check_armor(4, 98765, 0);
    armor_channel.max_size = armor_channel.cur_size + 3;
    battery(4, 90000, 90000);
    armor_channel.max_size = g_ChannelBytes[4].size();
    battery(4, 35, 35);
    armor_events.on_frame()();
    Require(g_Messages.size() == before_stock + 1, "an ordinary Battery supersedes a queued extension");
}
