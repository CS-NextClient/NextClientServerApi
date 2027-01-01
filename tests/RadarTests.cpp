#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

#include <amxx/api.h>
#include <core/rehlds_api.h>
#include <core/type_conversion.h>
#include <easylogging++.h>
#include <metamod/utils.h>

#include "fakes/RehldsServer.h"
#include "natives/natives.h"
#include "services/INextClientAPI.h"
#include "services/hud_messages.h"
#include "services/radar/Radar.h"

INITIALIZE_EASYLOGGINGPP

namespace
{
    using Bytes_t = std::vector<uint8_t>;

    constexpr char kRadarMessageName[] = "ncl_radar_v1";

    struct Packet
    {
        int client;
        Bytes_t bytes;
    };

    class GameServer : public server_test::FakeIReHldsServerData
    {
    public:
        bool IsActive() override
        {
            return true;
        }
    };

    class ClientInfo : public INextClientInfo
    {
    public:
        struct Client
        {
            bool ready{};
            int features{};
        };

    private:
        sigslot::signal<ClientId, int> features_removed_;

    public:
        std::array<Client, 4> slots{};

        bool GetNextClientVersion(ClientId, NextClientVersion&) override
        {
            return false;
        }

        bool IsClientReady(ClientId client) override
        {
            return slots.at(client).ready;
        }

        sigslot::signal<ClientId, int>& on_features_removed() noexcept override
        {
            return features_removed_;
        }

        int GetSupportedFeatures(ClientId client) override
        {
            return slots.at(client).features;
        }
    };

    ClientInfo g_Clients;
    std::array<cssdk::Edict, 5> g_Edicts{};
    std::array<cssdk::TeamName, 4> g_Teams{};
    std::array<uint8_t, 4096> g_Buffer{};
    cssdk::SizeBuf g_Channel = {"reliable", 0, g_Buffer.data(), static_cast<int>(g_Buffer.size()), 0};
    std::vector<Packet> g_Packets;
    std::vector<const char*> g_Args;
    radar::Radar* g_Radar{};
    std::unordered_map<std::string, AmxNative> g_Natives;
    bool g_Registered{};
    bool g_Strings{};
    bool g_Registering{};
    std::vector<Packet> g_Registrations;
    bool g_Pending{};
    bool g_PendingStrings{};

    void Require(bool ok, const char* description)
    {
        if (!ok)
        {
            std::cerr << description << '\n';
            std::exit(EXIT_FAILURE);
        }
    }

    void Write(uint32_t value, int width)
    {
        for (int i = 0; i < width; ++i)
        {
            g_Packets.back().bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
        }
    }

    void SetupEngine()
    {
        static metamod::utils::detail::Funcs registry = {};
        static cssdk::ReHldsFuncs engine = {};
        static GameServer server;
        static cssdk::GlobalVars globals = {};

        globals.max_clients = 3;
        globals.max_entities = static_cast<int>(g_Edicts.size());
        cssdk::g_global_vars = &globals;
        core::type_conversion::detail::first_edict = g_Edicts.data();
        core::rehlds_api::detail::rehlds_server_data = &server;
        core::rehlds_api::detail::rehlds_funcs = &engine;
        metamod::utils::detail::funcs = &registry;

        registry.get_user_msg_id = [](metamod::PluginInfo*, const char* name, int* size) {
            *size = -1;

            if (std::string(name) == "ncl_str_reg")
            {
                return g_Strings ? 91 : 0;
            }

            return g_Registered && std::strcmp(name, kRadarMessageName) == 0 ? 90 : 0;
        };

        registry.get_user_msg_name = [](metamod::PluginInfo*, int id, int* size) -> const char* {
            *size = -1;

            if (g_Strings && id == 91)
            {
                return "ncl_str_reg";
            }

            return g_Registered && id == 90 ? kRadarMessageName : nullptr;
        };

        registry.get_hook_tables =
            [](metamod::PluginInfo*, cssdk::EngineFunctions** funcs, cssdk::DllFunctions**, cssdk::DllNewFunctions**) {
                *funcs = &cssdk::g_engine_funcs;
            };

        engine.send_user_reg = [](cssdk::SizeBuf* buffer) {
            if (g_PendingStrings)
            {
                uint8_t bytes[19] = {39, 91, 255, 'n', 'c', 'l', '_', 's', 't', 'r', '_', 'r', 'e', 'g'};
                std::memcpy(buffer->data + buffer->cur_size, bytes, sizeof(bytes));
                buffer->cur_size += sizeof(bytes);
            }

            if (g_Pending)
            {
                uint8_t bytes[19] = {39, 90, 255};
                std::memcpy(bytes + 3, kRadarMessageName, sizeof(kRadarMessageName));
                std::memcpy(buffer->data + buffer->cur_size, bytes, sizeof(bytes));
                buffer->cur_size += sizeof(bytes);
            }
        };

        cssdk::EngineFunctions& funcs = cssdk::g_engine_funcs;
        funcs.reg_user_message = [](const char* name, int size) {
            if (std::string(name) == "ncl_str_reg")
            {
                g_Strings = g_PendingStrings = true;
                return 91;
            }

            Require(std::strcmp(name, kRadarMessageName) == 0 && size == -1, "register variable-length ncl_radar_v1");

            g_Registered = g_Pending = true;

            return 90;
        };

        funcs.cmd_argc = [] { return static_cast<int>(g_Args.size()); };
        funcs.cmd_argv = [](int index) { return g_Args.at(index); };

        funcs.message_begin = [](cssdk::MessageType dest, int id, const float*, cssdk::Edict* player) {
            g_Registering = id == 91;
            Require(dest == cssdk::MessageType::One && (id == 90 || g_Registering), "reliable unicast with registered ID");
            g_Packets.push_back({core::type_conversion::IndexOfEntity(player), {}});
        };

        funcs.write_byte = [](int value) { Write(value, 1); };
        funcs.write_short = [](int value) { Write(value, 2); };
        funcs.write_long = [](int value) { Write(value, 4); };
        funcs.write_string = [](const char* value) {
            do
            {
                Write(*value, 1);
            } while (*value++);
        };

        funcs.message_end = [] {
            if (g_Registering)
            {
                g_Registrations.push_back(g_Packets.back());
                g_Packets.pop_back();
                return;
            }

            size_t size = g_Packets.back().bytes.size();
            Require(size > 23 && size <= 192, "non-empty bounded part");
        };

        amxx::detail::api_funcs.add_natives = [](const AmxNativeInfo* list) {
            for (; list->name; ++list)
            {
                g_Natives.emplace(list->name, list->func);
            }

            return 1;
        };

        AddNatives_Radar();
        Require(g_Natives.size() == 19 && g_Natives.count("ncl_radar_alloc_sprite_id"), "register all radar natives");
    }

    cell CallNative(Amx& amx, const char* name, std::initializer_list<cell> args, const std::string& text = "")
    {
        AmxHeader header = {};
        header.dat = sizeof(header);

        std::array<cell, 160> memory = {};
        amx.base = reinterpret_cast<unsigned char*>(memory.data());
        std::memcpy(memory.data(), &header, sizeof(header));

        cell* data = amx::Address(&amx, 0);
        data[0] = amx::FloatToCell(1.0f);
        data[1] = amx::FloatToCell(-0.5f);
        data[2] = amx::FloatToCell(2.0f);
        std::copy(text.begin(), text.end(), data + 3);

        std::vector<cell> params = {static_cast<cell>(args.size() * sizeof(cell))};
        params.insert(params.end(), args);

        cell result = g_Natives.at(name)(&amx, params.data());
        amx.base = nullptr;

        return result;
    }

    bool Native(const char* name, std::initializer_list<cell> args, const std::string& text = "")
    {
        Amx amx = {};

        return CallNative(amx, name, args, text) != 0;
    }

    bool Command(ServerEventsManager& events, int client, std::initializer_list<const char*> args)
    {
        g_Args = args;

        ClientCommandEvent event = {&g_Edicts.at(client)};
        events.on_client_command()(event);

        return event.handled;
    }

    void Join(ServerEventsManager& events, int client)
    {
        g_Clients.slots.at(client) = ClientInfo::Client{};
        g_Edicts[client].vars.containing_entity = &g_Edicts[client];
        g_Edicts[client].private_data = &g_Teams[client];

        events.on_client_connect_begin()(client);
        events.on_client_connecting()(ClientConnectingEvent{client, "name", "local"});
        events.on_client_putinserver()(client);
    }

    uint32_t Read(const Bytes_t& data, size_t offset, int width = 4)
    {
        uint32_t value = 0;

        for (int i = 0; i < width; ++i)
        {
            value |= static_cast<uint32_t>(data.at(offset + i)) << (8 * i);
        }

        return value;
    }

    Bytes_t Transfer(int client, int type, uint32_t context, uint32_t round, uint32_t revision)
    {
        Bytes_t body;
        size_t parts = 0;
        size_t size = 0;

        for (size_t i = 0; i == 0 || i < parts; ++i)
        {
            Require(!g_Packets.empty() && g_Packets.front().client == client, "correct recipient");

            const Bytes_t& part = g_Packets.front().bytes;
            Require(part[0] == type && Read(part, 1) == context && Read(part, 5) == round, "type, context and round");
            Require(Read(part, 9) == (type == 1 ? 0 : revision - 1) && Read(part, 13) == revision, "revision chain");

            if (i == 0)
            {
                parts = Read(part, 19, 2);
                size = Read(part, 21, 2);
            }

            Require(Read(part, 17, 2) == i && Read(part, 19, 2) == parts && Read(part, 21, 2) == size, "part framing");
            body.insert(body.end(), part.begin() + 23, part.end());
            g_Packets.erase(g_Packets.begin());
        }

        Require(parts && body.size() == size, "complete transfer");

        return body;
    }

    void CheckDelivery(ServerEventsManager& events, ModEventsManager& mod_events)
    {
        auto frame = [&] { events.on_frame()(); };
        auto activate = [&] { events.on_server_activated()(ServerActivatedEvent{g_Edicts.data(), 4, 3}); };
        auto first = [&](int client) { events.on_client_first_frame()(client); };
        auto ready = [](int client) { g_Clients.slots.at(client) = {true, FEATURE_ADVANCED_RADAR_V1}; };

        Bytes_t local = {0, 0, 0, 0, 0, 0, 0};
        Bytes_t defaults = {1, 2, 0, 0, 0, 69, 0, 0, 0, 0, 0};

        events.on_amxx_plugins_loaded()();
        events.on_client_connecting()(ClientConnectingEvent{3, "early", "local"});
        Require(!g_Radar->Reset(3), "ignore connections before activation");
        Require(Native("ncl_radar_set_policy", {0, 1, 0, amx::FloatToCell(2048.0f)}), "accept map defaults before activation");
        activate();
        Join(events, 1);
        Join(events, 2);

        for (int flag : {cssdk::FL_FAKE_CLIENT, cssdk::FL_PROXY})
        {
            g_Edicts[3].vars.flags = flag;
            Join(events, 3);
            first(3);
            ready(3);
            Require(!g_Radar->Reset(3), "ignore bots and proxies");
        }

        first(2);
        Require(!Command(events, 1, {"say", "hello"}), "leave other commands alone");

        g_Clients.slots[2] = {true, FEATURE_MATERIALS_V1 | FEATURE_EXTENDED_AMMO};
        Require(!Command(events, 2, {"radar_req", "hello", "1"}), "no radar-specific capability command");
        Require(Command(events, 2, {"radar_req", "resync", "0", "0"}), "consume a recognized request even without a radar context");

        ready(1);
        frame();
        Require(g_Packets.empty(), "wait for first frame");

        first(1);
        frame();
        Require(g_Packets.empty(), "wait for message registration");

        g_Pending = g_PendingStrings = false;
        g_Channel.flags = cssdk::SIZEBUF_OVERFLOWED;
        frame();
        Require(g_Packets.empty(), "do not append to overflowed channel");

        g_Channel.flags = 0;
        g_Channel.cur_size = g_Channel.max_size - 35;
        frame();
        Require(g_Packets.empty(), "wait for header and variable-length envelope");

        g_Channel.cur_size = g_Channel.max_size - 36;
        sigslot::connection entity_update = events.on_frame().connect([] { g_Channel.cur_size += 5; });
        frame();
        entity_update.disconnect();
        Require(g_Packets.empty(), "leave reliable channel space for entity messages registered after radar");

        g_Channel.cur_size = 0;
        frame();
        Require(Transfer(1, 1, 1, 1, 1) == defaults && g_Packets.empty(), "first snapshot and no traffic to stock client");

        Require(Native("ncl_radar_set_site", {1, 7, 0, 12}, "B"), "site native");
        frame();
        Bytes_t site = {1, 0, 2, 1, 0, 1, 1, 0, 7, 0, 0, 0, 0, 0, 128, 63, 0, 0, 0, 191, 0, 0, 0, 64, 1, 'B'};
        Require(Transfer(1, 2, 1, 1, 2) == site, "site ID, Float array and label");

        Require(Native("ncl_radar_clear_sites", {1, 0}), "hide sites");
        frame();
        Require(Transfer(1, 2, 1, 1, 3) == Bytes_t{1, 0, 2, 1, 0, 1, 0, 0}, "empty group");

        Require(Native("ncl_radar_clear_sites", {1, 1}), "restore sites");
        frame();
        Require(Transfer(1, 2, 1, 1, 4) == Bytes_t{1, 0, 2, 1, 0, 0}, "local source");

        cell half = amx::FloatToCell(0.5f);
        Require(
            Native("ncl_radar_set_sprite", {1, 9, 12, 0, 1, half, half, 1, -3, 1, 0, 0, 0, 0, 0, amx::FloatToCell(1.0f), 0}, "dot"),
            "sprite native"
        );
        frame();
        Require(
            g_Registrations.size() == 1 && g_Registrations.front().client == 1 &&
                g_Registrations.front().bytes == Bytes_t{1, 0, 'd', 'o', 't', 0},
            "register only for recipient"
        );

        Bytes_t sprite = {1, 0, 3, 9,  0, 0, 0, 255, 1,  0, 0, 0, 128, 63, 0,   0,   0, 191,
                          0, 0, 0, 64, 1, 0, 0, 0,   63, 0, 0, 0, 63,  1,  253, 255, 1};
        Require(Transfer(1, 2, 1, 1, 5) == sprite, "sprite dimensions, signed priority and lifetime");

        Require(Native("ncl_radar_remove_sprite", {1, 9}), "remove sprite");
        frame();
        Require(Transfer(1, 2, 1, 1, 6) == Bytes_t{1, 0, 4, 9, 0, 0, 0}, "sprite removal");

        Require(Native("ncl_radar_set_cover", {0, 1, 2, 3, 12, 1, 0, 255, 0, 0, 0}, "dot"), "global cover");
        frame();
        Require(Transfer(1, 2, 1, 1, 7) == Bytes_t{1, 0, 5, 1, 1, 2, 3, 255, 1, 0, 1}, "cover RGB");
        Require(g_Packets.empty() && g_Registrations.size() == 1, "other feature bits cannot enable radar or register assets");
        ready(2);
        frame();
        Bytes_t covered = {1, 2, 0, 0, 0, 69, 0, 0, 0, 0, 1, 1, 2, 3, 255, 1, 0, 1};
        Require(Transfer(2, 1, 2, 1, 1) == covered, "late API readiness inherits defaults");

        Require(Native("ncl_radar_clear_cover", {1}), "remove cover");
        frame();
        Require(Transfer(1, 2, 1, 1, 8) == Bytes_t{1, 0, 5, 0}, "private cover removal");

        Require(
            Native("ncl_radar_set_sprite", {1, 9, 12, 0, 1, half, half, 1, -3, 1, 0, 0, 0, 0, 0, amx::FloatToCell(1.0f), 0}, "dot"),
            "round sprite"
        );
        frame();
        Require(Transfer(1, 2, 1, 1, 9) == sprite, "round sprite reaches recipient");

        mod_events.on_restart_round()();
        frame();
        Require(Transfer(1, 2, 1, 2, 10) == Bytes_t{0, 0} && Transfer(2, 2, 2, 2, 2) == Bytes_t{0, 0}, "round transition");

        cssdk::g_global_vars->time = 1.0f;
        Command(events, 1, {"radar_req", "resync", "0", "3"});
        Require(Command(events, 1, {"radar_req", "resync", "1", "-1"}), "consume a malformed revision without requesting a snapshot");
        Command(events, 1, {"radar_req", "resync", "1", "4294967296"});
        frame();
        Require(g_Packets.empty(), "reject malformed recovery");

        Require(Command(events, 1, {"radar_req", "resync", "1", "9"}), "consume a radar resync request");
        Command(events, 2, {"radar_req", "resync", "2", "1"});
        frame();
        Require(Transfer(1, 1, 1, 2, 11) == defaults && Transfer(2, 1, 2, 2, 3) == defaults, "round state expired in snapshots");

        Command(events, 2, {"radar_req", "resync", "0", "0"});
        frame();
        Require(g_Packets.empty(), "limit repeated requests");

        cssdk::g_global_vars->time = 2.0f;
        frame();
        Require(Transfer(2, 1, 3, 2, 1) == defaults, "renew a retired context after cooldown");

        Require(Native("ncl_radar_set_policy", {1, 2, half, half}), "recipient policy");
        frame();
        Require(Transfer(1, 2, 1, 2, 12) == Bytes_t{1, 0, 1, 2, 3, 0, 0, 0, 63, 0, 0, 0, 63}, "equal span limits");

        g_Teams[1] = cssdk::TeamName::Ct;
        frame();
        Require(Transfer(1, 1, 4, 2, 1) == defaults, "team change discards private data");

        g_Edicts[1].vars.i_user1 = 4;
        Require(Native("ncl_radar_reset", {1}), "reset on new view");
        frame();
        Require(Transfer(1, 1, 5, 2, 1) == local, "observer change before native preserves new settings");

        for (int id = 1; id <= 8; ++id)
        {
            Require(g_Radar->SetSite(1, id, {{}, std::string(96, 'a')}), "site limit inclusive");
        }

        Require(!g_Radar->SetSite(0, 9, {{}, "extra"}), "reject entire broadcast on private limit");
        g_Channel.cur_size = g_Channel.max_size - 192;
        frame();
        Require(g_Packets.empty(), "defer complete multipart transfer");

        g_Channel.cur_size = 0;
        frame();
        Require(g_Packets.size() == 6, "six contiguous parts");
        Bytes_t full = Transfer(1, 1, 5, 2, 2);
        Require(full.size() == 916 && Read(full, 7, 2) == 8 && full[25] == 96, "eight sites in one snapshot");

        Require(g_Radar->SetSite(1, 1, {{}, "A"}), "replace a site at the limit");

        for (int id = 1; id <= 64; ++id)
        {
            Require(g_Radar->SetSprite(1, id, {"dot", {}, 0, 1, 2}), "sprite limit inclusive");
        }

        Require(!g_Radar->SetSprite(0, 65, {"dot", {}, 0, 1, 2}), "reject sprite overflow");
        frame();
        Bytes_t icons = Transfer(1, 1, 5, 2, 3);
        Require(Read(icons, 818, 2) == 64 && g_Packets.empty(), "no partial broadcast to second recipient");

        events.on_client_drop_connection()(ClientDropConnectionEvent{1, false, ""});
        Require(!g_Radar->Reset(1), "drop clears slot");

        Join(events, 1);
        first(1);
        frame();
        Require(g_Packets.empty(), "slot reuse does not retain feature support");

        g_Clients.slots[1] = {false, FEATURE_ADVANCED_RADAR_V1};
        frame();
        Require(g_Packets.empty(), "wait for API readiness even with a known version");

        ready(1);
        frame();
        Require(Transfer(1, 1, 6, 2, 1) == defaults, "late join has neither private data nor rejected broadcasts");

        events.on_client_disconnected()(1);
        Require(!g_Radar->Reset(1), "disconnect clears slot");

        g_Registrations.clear();
        events.on_amxx_plugins_loaded()();
        activate();
        Join(events, 1);
        first(1);
        ready(1);
        frame();
        Require(Transfer(1, 1, 7, 1, 1) == local && g_Packets.empty(), "new map resets defaults and keeps increasing context IDs");

        Require(!Native("ncl_radar_set_signal", {1, -1, 0}) && !Native("ncl_radar_set_signal", {1, 3, 0}), "invalid signal");
        Require(!Native("ncl_radar_set_cover", {1, 10, 20, 30, 12, 0, 2, 255, 0, 0, 0}), "invalid border");
        Require(Native("ncl_radar_set_signal", {0, 1, 0}), "hide players globally");

        Join(events, 2);
        first(2);
        ready(2);
        frame();
        Require(Transfer(1, 2, 7, 1, 2) == Bytes_t{1, 0, 1, 0, 4}, "connected player gets hidden players");
        Require(Transfer(2, 1, 8, 1, 1) == Bytes_t{0, 4, 0, 0, 0, 0, 0}, "late join gets hidden players");

        Require(Native("ncl_radar_set_signal", {2, 2, 0}), "personal interference");
        frame();
        Require(Transfer(2, 2, 8, 1, 2) == Bytes_t{1, 0, 1, 0, 8}, "interference policy");

        Require(Native("ncl_radar_set_policy", {2, 2, 0, 0}), "change names without clearing signal");
        frame();
        Require(Transfer(2, 2, 8, 1, 3) == Bytes_t{1, 0, 1, 2, 8}, "policy preserves signal");

        Require(Native("ncl_radar_set_cover", {0, 10, 20, 30, 12, 1, 1, 128, 0, 0, 0}, "dot"), "round cover with border");
        frame();
        Require(Transfer(1, 2, 7, 1, 3) == Bytes_t{1, 0, 5, 4, 10, 20, 30, 128, 255, 1, 0, 1}, "same bordered cover for first recipient");
        Require(Transfer(2, 2, 8, 1, 4) == Bytes_t{1, 0, 5, 4, 10, 20, 30, 128, 255, 1, 0, 1}, "bordered cover");

        mod_events.on_restart_round()();
        frame();
        Require(Transfer(1, 2, 7, 2, 4) == Bytes_t{0, 0}, "expire first cover only");
        Require(Transfer(2, 2, 8, 2, 5) == Bytes_t{0, 0}, "expire the cover only");

        Require(Native("ncl_radar_set_signal", {0, 0, 0}), "restore all");
        frame();
        Require(Transfer(1, 2, 7, 2, 5) == Bytes_t{1, 0, 1, 0, 0}, "restore signal");
        Require(Transfer(2, 2, 8, 2, 6) == Bytes_t{1, 0, 1, 2, 0}, "restore signal and preserve names");

        cssdk::g_global_vars->time += 1.0f;
        Command(events, 2, {"radar_req", "resync", "0", "0"});

        Require(!Native("ncl_radar_set_signal", {2, 1, 2}), "reject invalid self flag");
        Require(!Native("ncl_radar_set_player_color", {2, 0, 1, 2, 3}), "reject invalid slot");
        Require(!Native("ncl_radar_set_player_color", {2, 1, -1, 2, 3}), "reject invalid channel");
        Require(!Native("ncl_radar_set_cover", {2, 1, 2, 3, 12, 0, 1, 256, 0, 0, 0}), "reject invalid opacity");
        Require(!Native("ncl_radar_set_cover", {2, 1, 2, 3, 12, 0, 1, 0, amx::FloatToCell(-1.0f), 0, 0}, "dot"), "reject negative fps");

        Require(Native("ncl_radar_set_signal", {2, 2, 1}), "personal interference with self");
        Require(Native("ncl_radar_set_player_color", {2, 1, 0, 87, 255}), "color a visible player");
        cell fps = amx::FloatToCell(10.0f);
        Require(Native("ncl_radar_set_cover", {2, 1, 2, 3, 12, 0, 1, 128, fps, 0, 0}, "dot"), "animated translucent cover");
        frame();
        Bytes_t animated_cover = {2, 56, 1, 1, 0, 87, 255, 0, 0, 0, 0, 4, 1, 2, 3, 128, 255, 1, 0, 2, 0, 0, 32, 65};
        Require(Transfer(2, 1, 9, 2, 1) == animated_cover, "extended snapshot");

        Require(Native("ncl_radar_clear_player_color", {2, 1}), "clear color");
        frame();
        Require(Transfer(2, 2, 9, 2, 2) == Bytes_t{1, 0, 1, 2, 24}, "retain self after clearing color");

        Require(Native("ncl_radar_set_player_color", {2, 1, 100, 25, 80}), "restore color");
        frame();
        Require(Transfer(2, 2, 9, 2, 3) == Bytes_t{1, 0, 1, 2, 56, 1, 1, 100, 25, 80}, "personal RGB");

        events.on_client_disconnected()(1);
        frame();
        Require(Transfer(2, 2, 9, 2, 4) == Bytes_t{1, 0, 1, 2, 24}, "release color on disconnect");

        Require(
            Native("ncl_radar_set_sprite", {2, 9, 12, 0, 1, half, half, 1, -3, 1, fps, 0, 0, 0, 0, amx::FloatToCell(1.0f), 0}, "dot"),
            "animated position sprite"
        );
        frame();

        Bytes_t animated = sprite;
        animated.back() = 3;
        animated.insert(animated.end(), {0, 0, 32, 65});

        Require(Transfer(2, 2, 9, 2, 5) == animated && g_Packets.empty(), "round animation");

        auto tick = [&] {
            cssdk::g_global_vars->time += 1.0f;
            frame();
        };

        Join(events, 1);
        g_Edicts[1].vars.i_user1 = 0;
        g_Edicts[1].vars.health = 100;
        g_Edicts[1].vars.origin = cssdk::Vector3D(12, 0, 0);
        g_Edicts[1].vars.angles.y = 90;
        g_Teams[1] = cssdk::TeamName::Ct;
        g_Teams[2] = cssdk::TeamName::Terrorist;

        Command(events, 2, {"radar_req", "resync", "0", "0"});
        Require(Native("ncl_radar_reset", {2}), "start clean");
        tick();
        Require(Transfer(2, 1, 10, 2, 1) == local, "renew context for tracking");

        Require(!Native("ncl_radar_set_team_color", {2, 3, 1, 2, 3}) && !Native("ncl_radar_set_enemies", {2, 2}), "invalid mode");
        Require(Native("ncl_radar_set_team_color", {2, 0, 20, 10, 5}), "self color");
        frame();
        Require(Transfer(2, 2, 10, 2, 2) == Bytes_t{1, 0, 1, 0, 64, 1, 0, 20, 10, 5}, "self RGB");

        Require(Native("ncl_radar_clear_team_color", {2, 0}), "clear color");
        frame();
        Require(Transfer(2, 2, 10, 2, 3) == Bytes_t{1, 0, 1, 0, 0}, "color cleared");

        Require(Native("ncl_radar_set_enemies", {2, 1}), "enable opponents");
        g_Channel.cur_size = g_Channel.max_size - 43;
        frame();
        Require(g_Packets.empty(), "one byte short of sending the enemy policy");

        g_Edicts[1].vars.health = 0;
        g_Channel.cur_size = 0;
        tick();
        Require(Transfer(2, 2, 10, 2, 4) == Bytes_t{1, 0, 1, 0, 0}, "omit an enemy who died before the first part could be sent");

        g_Edicts[1].vars.health = 100;
        tick();
        Bytes_t enemy = Transfer(2, 2, 10, 2, 5);
        Require(
            enemy.size() == 17 && enemy[2] == 7 && enemy[3] == 1 && enemy[4] == 1 && Read(enemy, 5) == amx::FloatToCell(12),
            "only living enemy slot and origin"
        );

        g_Teams[1] = cssdk::TeamName::Terrorist;
        tick();
        Require(Transfer(2, 2, 10, 2, 6) == Bytes_t{1, 0, 7, 0}, "teammate removed");

        g_Teams[1] = cssdk::TeamName::Ct;
        g_Edicts[1].vars.health = 0;
        tick();
        Require(g_Packets.empty(), "dead enemy excluded");

        g_Edicts[1].vars.health = 100;
        Require(Native("ncl_radar_set_enemies", {2, 0}), "disable opponents");
        frame();
        Require(Transfer(2, 2, 10, 2, 7) == Bytes_t{1, 0, 1, 0, 0}, "enemy list cleared");

        Require(Native("ncl_radar_set_sprite", {2, 9, 12, 0, 1, half, half, 1, -3, 1, 0, 7, 1, 2, 1, half, 0}, "dot"), "manual origin");
        frame();

        Bytes_t fixed = sprite;
        Require(g_Registrations.size() == 2, "one registration per recipient");
        fixed.back() = 29 | 32;
        fixed.insert(fixed.end(), {7, 0, 0, 0, 180, 66, 0, 0, 0, 63});
        Require(Transfer(2, 2, 10, 2, 8) == fixed, "fixed frame, scaled edge pin, manual position and entity yaw");

        g_Edicts[1].vars.origin.x = 14;
        tick();
        Require(g_Packets.empty(), "do not reveal position in angles mode");

        g_Edicts[1].vars.angles.y = 180;
        tick();
        Require(Transfer(2, 2, 10, 2, 9) == Bytes_t{1, 0, 6, 9, 0, 0, 0, 2, 0, 0, 52, 67}, "only yaw changed");

        Require(
            Native("ncl_radar_set_sprite", {2, 9, 12, 0, 1, half, half, 1, -3, 1, 0, 0, 1, 1, 0, amx::FloatToCell(1.0f), 0}, "dot"),
            "position only"
        );
        frame();
        Require(Read(Transfer(2, 2, 10, 2, 10), 10) == amx::FloatToCell(14), "follow entity position");

        g_Edicts[1].vars.angles.y = 45;
        tick();
        Require(g_Packets.empty(), "no yaw in position mode");

        g_Edicts[1].vars.origin.x = 15;
        tick();
        Bytes_t moved = Transfer(2, 2, 10, 2, 11);
        Require(moved.size() == 20 && moved[7] == 1 && Read(moved, 8) == amx::FloatToCell(15), "position only");

        Require(
            Native("ncl_radar_set_sprite", {2, 9, 12, 0, 1, half, half, 1, -3, 1, 0, 0, 1, 3, 0, amx::FloatToCell(1.0f), 0}, "dot"),
            "follow both"
        );
        frame();
        Transfer(2, 2, 10, 2, 12);

        g_Channel.cur_size = g_Channel.max_size;
        g_Edicts[1].vars.angles.y = 30;
        tick();
        g_Edicts[1].vars.origin.x = 15.5f;
        tick();
        Require(g_Packets.empty(), "hold motion updates while the reliable channel is full");

        g_Channel.cur_size = 0;
        g_Edicts[1].vars.origin.x = 16;
        tick();
        Bytes_t both = Transfer(2, 2, 10, 2, 13);
        Require(
            both.size() == 24 && both[7] == 3 && Read(both, 8) == amx::FloatToCell(16) && Read(both, 20) == amx::FloatToCell(30),
            "keep the queued yaw and send only the latest position"
        );

        g_Edicts[1].vars.origin.x = 17;
        cssdk::g_global_vars->time += 0.02f;
        Require(g_Radar->SetPolicy(2, {}), "unrelated edit between transform samples");
        frame();
        Require(Transfer(2, 2, 10, 2, 14) == Bytes_t{1, 0, 1, 0, 0}, "a policy edit does not resample the entity");

        cssdk::g_global_vars->time += 0.09f;
        frame();
        Require(Read(Transfer(2, 2, 10, 2, 15), 8) == amx::FloatToCell(17), "policy edits do not delay the next sample");

        g_Channel.cur_size = g_Channel.max_size;
        g_Edicts[1].vars.origin.x = 18;
        tick();
        Require(g_Packets.empty(), "hold a transform until the channel can send it");

        ++g_Edicts[1].serial_number;
        g_Channel.cur_size = 0;
        tick();
        Require(Transfer(2, 1, 10, 2, 16) == local, "entity reuse removes sprite");

        Require(!Native("ncl_radar_set_cover", {2, 1, 2, 3, 12, 0, 0, 255, fps, 1, 0}, "dot"), "reject fps with fixed frame");
        Require(Native("ncl_radar_set_cover", {2, 1, 2, 3, 12, 0, 0, 255, 0, 1, 0}, "dot"), "select cover frame");
        frame();
        Require(Transfer(2, 2, 10, 2, 17) == Bytes_t{1, 0, 5, 1, 1, 2, 3, 255, 1, 0, 4, 1, 0}, "cover frame");
        Require(g_Registrations.size() == 2, "cover, updates and sprites share one string");
        g_Channel.max_size = 1560;

        for (int id = 1; id <= 64; ++id)
        {
            Require(g_Radar->SetSprite(2, id, {std::string(38, 'x') + std::to_string(id), {}, 0, 1, 2}), "large sprite set");
        }

        frame();
        Require(g_Packets.empty() && g_Registrations.size() > 2 && g_Registrations.size() < 66, "defer registrations to fit capacity");
        frame();
        Require(g_Registrations.size() == 66 && g_Packets.size() < 13, "registration precedes snapshot");
        frame();
        Require(!g_Packets.empty() && g_Packets.size() < Read(g_Packets.front().bytes, 19, 2), "reliable capacity");

        Require(g_Radar->SetPolicy(2, {2}), "edit while a multipart snapshot is in flight");
        tick();
        Require(Read(Transfer(2, 1, 10, 2, 18), 4, 2) == 64 && g_Packets.empty(), "finish 64 sprites despite edits");
        frame();
        Require(Transfer(2, 2, 10, 2, 19) == Bytes_t{1, 0, 1, 2, 0}, "deliver the queued edit after the snapshot");

        g_Channel.max_size = static_cast<int>(g_Buffer.size());
        Require(g_Radar->SetSprite(2, 1, {"icon", {}, 0, 1, 2}), "replace at limit");
        frame();
        Bytes_t indexed = Transfer(2, 2, 10, 2, 20);
        Require(indexed.size() == 35 && indexed[7] == 255 && indexed[8] == 66 && indexed[9] == 0, "registered string ID 66");

        Require(!g_Radar->SetSprite(2, 1, {"icon", {}, 0, 1, 2, 0, 0, 0, 0, 0, 5, 1}), "invalid entity index");
        Require(!g_Radar->SetSprite(2, 1, {"icon", {}, 0, 1, 2, 0, 0, 0, 0, 0, 1, 4}), "invalid follow mode");

        Require(g_Radar->Reset(0) && g_Radar->SetEnemies(0, 1), "reset and reveal by default");
        g_Edicts[3].vars.flags = cssdk::FL_FAKE_CLIENT;
        g_Edicts[3].vars.health = 100;
        g_Teams[3] = cssdk::TeamName::Terrorist;
        g_Teams[2] = cssdk::TeamName::Spectator;
        g_Edicts[2].vars.i_user1 = static_cast<int>(cssdk::ObserverMode::InEye);
        g_Edicts[2].vars.i_user2 = 1;
        tick();
        Bytes_t spectator = Transfer(2, 1, 11, 2, 1);
        Require(spectator[1] == 128 && spectator[2] == 1 && spectator[3] == 3, "observer sees followed player's opponent");

        g_Edicts[2].vars.i_user2 = 3;
        tick();
        Bytes_t switched = Transfer(2, 2, 11, 2, 2);
        Require(switched[2] == 7 && switched[3] == 1 && switched[4] == 1, "switching targets switches enemy list");

        Require(g_Radar->SetSignal(2, 2, 0), "jam spectator");
        frame();
        Require(Transfer(2, 2, 11, 2, 3) == Bytes_t{1, 0, 1, 0, 8}, "jam clears positions");

        g_Edicts[1].vars.origin.y = 56;
        tick();
        Require(g_Packets.empty(), "no opponent data during interference");

        g_Edicts[2].vars.i_user1 = static_cast<int>(cssdk::ObserverMode::Roaming);
        tick();
        Bytes_t roaming = Transfer(2, 1, 12, 2, 1);
        Require(roaming[2] == 2 && roaming[3] == 1 && roaming[16] == 3, "free spectator sees both sides");

        Require(g_Radar->SetSprite(2, 8, {"radar/sample", {}, 0, 1, 2, 0, 0, 0, 0, 0, 1, 3}), "client-only asset");
        frame();
        Transfer(2, 2, 12, 2, 2);

        events.on_client_disconnected()(1);
        tick();
        Bytes_t disconnected = Transfer(2, 1, 12, 2, 3);
        Require(disconnected[2] == 1 && disconnected[3] == 3 && Read(disconnected, 18, 2) == 0, "forget enemy and attachment");

        Command(events, 2, {"radar_req", "resync", "0", "0"});
        Require(g_Radar->Reset(2), "clear before playback test");
        tick();
        Require(Transfer(2, 1, 13, 2, 1) == local, "tracking without pin scale");

        Require(
            Native("ncl_radar_set_sprite", {2, 9, 12, 0, 1, half, half, 1, -3, 1, 0, 7, 0, 0, 1, amx::FloatToCell(1.0f), 0}, "dot"),
            "unscaled pin"
        );
        frame();
        Bytes_t pinned = Transfer(2, 2, 13, 2, 2);
        Require(pinned.size() == 37 && pinned[34] == 13 && pinned[35] == 7, "omit default pin scale");

        Require(!Native("ncl_radar_set_cover", {2, 1, 2, 3, 12, 0, 0, 255, fps, 0, 3}, "dot"), "invalid playback mode");
        Require(!Native("ncl_radar_set_cover", {2, 1, 2, 3, 12, 0, 0, 255, fps, 0, 1}), "no playback without a sprite");
        Require(
            !Native("ncl_radar_set_sprite", {2, 9, 12, 0, 1, half, half, 1, -3, 1, 0, 0, 0, 0, 1, half, 1}, "dot"),
            "no playback for fixed frames"
        );

        Require(
            Native("ncl_radar_set_sprite", {2, 9, 12, 0, 1, half, half, 1, -3, 1, fps, 0, 0, 0, 1, half, 1}, "dot"),
            "play once with scaled pin"
        );
        frame();
        Bytes_t once = Transfer(2, 2, 13, 2, 3);
        Require(
            once.size() == 47 && once[34] == (1 | 2 | 8 | 32 | 64) && Read(once, 39) == half && Read(once, 43),
            "hold last frame with playback ID"
        );

        Require(Native("ncl_radar_set_cover", {2, 1, 2, 3, 12, 0, 0, 255, fps, 0, 2}, "dot"), "play cover once and hide");
        frame();
        Bytes_t hide = Transfer(2, 2, 13, 2, 4);
        Require(hide.size() == 19 && hide[10] == (2 | 128) && Read(hide, 15) != Read(once, 43), "cover playback ID");

        for (float scale : {0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
        {
            Require(
                !Native("ncl_radar_set_sprite", {2, 9, 12, 0, 1, half, half, 1, -3, 1, 0, 7, 0, 0, 1, amx::FloatToCell(scale), 0}, "dot"),
                "reject invalid pin scale"
            );
        }

        g_Clients.slots[2].features = FEATURE_EXTENDED_AMMO;
        Require(g_Radar->Reset(2), "retain settings while the renderer is unavailable");
        tick();
        Require(g_Packets.empty(), "loss of shader support stops delivery");

        ready(2);
        tick();
        Require(Transfer(2, 1, 14, 2, 1) == local, "renderer recovery starts a new snapshot");
        frame();
        Require(g_Packets.empty(), "an unchanged renderer does not restart delivery");

        g_Clients.on_features_removed()(2, FEATURE_MATERIALS_V1);
        tick();
        Require(g_Packets.empty(), "an unrelated withdrawal preserves the radar context");

        g_Clients.slots[2].features = 0;
        g_Clients.on_features_removed()(2, FEATURE_ADVANCED_RADAR_V1);
        ready(2);
        tick();
        Require(Transfer(2, 1, 15, 2, 1) == local, "a withdrawal and new declaration in one frame start a fresh snapshot");
    }

    void CheckBindingLifetime(ServerEventsManager& events)
    {
        Require(g_Radar->Reset(0), "reset before binding");
        Join(events, 1);
        events.on_client_first_frame()(1);
        g_Clients.slots[1] = {true, FEATURE_MATERIALS_V1};

        radar::Sprite marker = {"dot", {}, 1, 1, 1};
        marker.entity = 4;
        marker.follow = radar::FollowPosition;
        Require(!g_Radar->SetSprite(0, 1, marker), "do not bind an edict before its first allocation");

        g_Edicts[4].vars.containing_entity = &g_Edicts[4];
        Require(g_Radar->SetSprite(0, 1, marker), "bind an allocated non-player edict without private data");

        for (int id = 2; id <= 64; ++id)
        {
            Require(g_Radar->SetSprite(0, id, {"dot", {}, 1, 1, 1}), "fill all radars");
        }

        g_Edicts[4].free = true;
        cssdk::g_global_vars->time += 0.2f;
        events.on_frame()();
        Require(g_Radar->SetSprite(0, 65, {"dot", {}, 1, 1, 1}), "release removed bindings for clients without radar support");
        Require(!g_Radar->SetSprite(0, 66, {"dot", {}, 1, 1, 1}), "only one slot was released");
    }

    void CheckSpriteIds(ServerEventsManager& events, ModEventsManager& mod_events)
    {
        Amx first = {};
        Amx second = {};

        auto allocate = [](Amx& plugin) { return CallNative(plugin, "ncl_radar_alloc_sprite_id", {}); };
        auto set = [](Amx& plugin, int client, int id) {
            cell one = amx::FloatToCell(1.0f);

            return CallNative(plugin, "ncl_radar_set_sprite", {client, id, 12, 0, 1, one, one, 1, 0, 0, 0, 0, 0, 0, 0, one, 0}, "dot");
        };

        Require(g_Radar->Reset(0), "clear sprites for allocation");
        Join(events, 2);

        int manual = std::numeric_limits<int>::max();
        Require(set(first, 0, manual) && set(first, 2, manual - 1), "manual global and personal IDs");
        Require(CallNative(first, "ncl_radar_remove_sprite", {2, manual}), "global ID remains in defaults");

        int a = allocate(first);
        int b = allocate(second);

        Require(a > 0 && b > 0 && a != b && a < manual - 1 && b < manual - 1, "reserve distinct IDs before either plugin draws");
        Require(!set(second, 2, a) && !set(first, 0, b), "reserved IDs reject foreign writes");
        Require(set(first, 0, a) && set(second, 2, b) && set(first, 2, a), "owners can draw and update on the same radar");
        Require(!CallNative(second, "ncl_radar_remove_sprite", {0, a}), "reject foreign removal");
        Require(CallNative(first, "ncl_radar_remove_sprite", {0, a}), "owner can remove its sprite");

        mod_events.on_restart_round()();
        Require(g_Radar->Reset(0) && !set(second, 2, a) && set(first, 2, a), "reservation survives removal, round and radar reset");

        for (int id = 1; id < 64; ++id)
        {
            Require(set(first, 2, id), "unused reservations do not consume visible slots");
        }

        Require(!set(second, 2, b) && set(first, 2, a), "allocated IDs respect the limit and allow updates");
        Require(CallNative(first, "ncl_radar_remove_sprite", {2, a}) && set(second, 2, b), "reuse a visible slot");

        events.on_amxx_plugins_loaded()();
        Require(set(second, 0, a), "map change clears reservations");
        int fresh = allocate(second);
        Require(fresh > 0 && fresh != a && !set(first, 0, fresh), "reserve before server activation");
    }

    void CheckPlayerVisibility(ServerEventsManager& events, ModEventsManager& mod_events)
    {
        auto frame = [&] { events.on_frame()(); };
        auto tick = [&] {
            cssdk::g_global_vars->time += 0.2f;
            frame();
        };

        events.on_amxx_plugins_loaded()();
        events.on_server_activated()(ServerActivatedEvent{g_Edicts.data(), 4, 3});
        g_Packets.clear();
        g_Channel.max_size = static_cast<int>(g_Buffer.size());
        g_Channel.cur_size = 0;

        for (int player = 1; player <= 3; ++player)
        {
            g_Edicts[player] = cssdk::Edict{};
            g_Edicts[player].vars.flags = player == 3 ? cssdk::FL_FAKE_CLIENT : 0;
            g_Edicts[player].vars.health = 100;
            g_Edicts[player].vars.origin.x = player * 10.0f;
            g_Teams[player] = player == 3 ? cssdk::TeamName::Ct : cssdk::TeamName::Terrorist;
            Join(events, player);
        }

        for (int client : {1, 2})
        {
            events.on_client_first_frame()(client);
            g_Clients.slots[client] = {true, FEATURE_ADVANCED_RADAR_V1};
        }

        Require(
            !Native("ncl_radar_set_player_visibility", {1, 0, 1}) && !Native("ncl_radar_set_player_visibility", {1, 4, 1}) &&
                !Native("ncl_radar_set_player_visibility", {3, 2, 1}) && !Native("ncl_radar_set_player_visibility", {1, 2, 2}) &&
                !Native("ncl_radar_set_player_name_visibility", {1, 2, -1}),
            "reject invalid recipient, target or boolean"
        );
        Require(
            Native("ncl_radar_set_enemies", {0, 1}) && Native("ncl_radar_set_player_name_visibility", {0, 3, 1}) &&
                Native("ncl_radar_set_player_visibility", {1, 2, 1}) && Native("ncl_radar_set_player_visibility", {1, 3, 0}),
            "different marker policies with a common name override"
        );
        tick();

        Bytes_t ally_position = {2, 0, 0, 160, 65, 0, 0, 0, 0, 0, 0, 0, 0};
        Bytes_t enemy_position = {3, 0, 0, 240, 65, 0, 0, 0, 0, 0, 0, 0, 0};

        auto policy = [](int signal, const Bytes_t& position, const Bytes_t& overrides) {
            Bytes_t bytes = {128, static_cast<uint8_t>(signal << 2 | (position.empty() ? 0 : 128))};

            if (!position.empty())
            {
                bytes.push_back(1);
                bytes.insert(bytes.end(), position.begin(), position.end());
            }

            bytes.push_back(static_cast<uint8_t>(overrides.size() / 2));
            bytes.insert(bytes.end(), overrides.begin(), overrides.end());

            return bytes;
        };

        auto snapshot = [](Bytes_t body) {
            body.insert(body.end(), 5, 0);

            return body;
        };

        auto update = [](Bytes_t body) {
            body.insert(body.begin(), {1, 0, 1});

            return body;
        };

        uint32_t context = Read(g_Packets.front().bytes, 1);
        uint32_t revision = 1;
        auto consume = [&](int type) { return Transfer(1, type, context, 1, revision++); };

        Require(
            consume(1) == snapshot(policy(0, ally_position, {2, 2, 3, 9})), "selected ally and hidden enemy, combining marker and name"
        );

        uint32_t other_context = Read(g_Packets.front().bytes, 1);
        Require(
            Transfer(2, 1, other_context, 1, 1) == snapshot(policy(0, enemy_position, {3, 8})) && g_Packets.empty(),
            "other recipient keeps the default enemy list and bot name override"
        );

        g_Clients.slots[2].ready = false;
        Require(Native("ncl_radar_set_enemies", {1, 0}), "disable global enemy positions");
        frame();
        Require(consume(2) == update(policy(0, ally_position, {2, 2, 3, 9})), "explicit ally survives general policy");

        Require(
            Native("ncl_radar_clear_player_visibility", {1, 2}) && Native("ncl_radar_set_player_name_visibility", {1, 2, 0}),
            "clear marker override independently of name"
        );
        frame();
        Require(consume(1) == snapshot(policy(0, {}, {2, 4, 3, 9})), "name-only override reveals no coordinates");

        Require(Native("ncl_radar_set_player_visibility", {1, 3, 1}), "show a specific enemy while general reveal is disabled");
        frame();
        Require(consume(2) == update(policy(0, enemy_position, {2, 4, 3, 10})), "enemy revealed only to requested recipient");

        Require(Native("ncl_radar_clear_player_name_visibility", {1, 3}), "clear name independently of marker");
        frame();
        Require(consume(2) == update(policy(0, enemy_position, {2, 4, 3, 2})), "clearing name preserves position");

        Require(Native("ncl_radar_set_signal", {1, 1, 0}), "suppress positions during signal loss");
        frame();
        Require(consume(2) == update(policy(1, {}, {2, 4, 3, 2})), "signal loss clears targeted positions");

        g_Edicts[3].vars.origin.y = 25.0f;
        tick();
        Require(g_Packets.empty(), "no targeted coordinates during signal loss");

        g_Edicts[3].vars.origin.y = 0.0f;
        Require(Native("ncl_radar_set_signal", {1, 0, 0}), "restore signal");
        frame();
        Require(consume(2) == update(policy(0, enemy_position, {2, 4, 3, 2})), "targeted positions resume");

        Require(g_Radar->SetCover(1, radar::Cover{1, 2, 3}), "opaque cover");
        frame();
        Bytes_t covered = consume(1);
        Bytes_t expected_policy = policy(0, {}, {2, 4, 3, 2});
        Require(std::equal(expected_policy.begin(), expected_policy.end(), covered.begin()), "cover suppresses targeted positions");

        Require(g_Radar->SetCover(1, std::nullopt), "restore after opaque cover");
        frame();
        Require(consume(1) == snapshot(policy(0, enemy_position, {2, 4, 3, 2})), "positions resume after cover removal");

        g_Edicts[3].vars.health = 0;
        tick();
        Require(consume(2) == Bytes_t{1, 0, 7, 0}, "dead target is removed");

        g_Edicts[3].vars.health = 100;
        tick();
        Bytes_t reappeared = {1, 0, 7, 1};
        reappeared.insert(reappeared.end(), enemy_position.begin(), enemy_position.end());
        Require(consume(2) == reappeared, "live target reappears");

        auto start_partial_snapshot = [&] {
            g_Channel.max_size = 250;
            frame();
            Require(
                g_Packets.size() == 1 && Read(g_Packets.front().bytes, 13) == revision && Read(g_Packets.front().bytes, 19, 2) > 1,
                "partial snapshot began"
            );
            ++revision;
            g_Packets.clear();
            g_Channel.max_size = static_cast<int>(g_Buffer.size());
        };

        for (int id = 1; id <= 16; ++id)
        {
            Require(g_Radar->SetSprite(1, id, {"dot", {}, 1, 1, 1}), "fill multipart snapshot");
        }

        start_partial_snapshot();
        Require(Native("ncl_radar_set_player_visibility", {1, 3, 0}), "revoke an explicit target");
        frame();
        Bytes_t replacement = consume(1);
        expected_policy = policy(0, {}, {2, 4, 3, 1});
        Require(
            std::equal(expected_policy.begin(), expected_policy.end(), replacement.begin()) && g_Packets.empty(),
            "replace partial snapshot without revoked coordinates"
        );

        for (bool name : {false, true})
        {
            const char* clear = name ? "ncl_radar_clear_player_name_visibility" : "ncl_radar_clear_player_visibility";
            const char* hide = name ? "ncl_radar_set_player_name_visibility" : "ncl_radar_set_player_visibility";
            int target = name ? 2 : 3;

            Require(Native(clear, {1, target}) && g_Radar->SetPolicy(1, {}), "start a snapshot without the local restriction");
            start_partial_snapshot();
            Require(Native(hide, {1, target, 0}), "restore marker or name restriction without changing server positions");
            frame();
            Require(consume(1) == replacement, "discard the intermediate snapshot that would restore a marker or name");
        }

        g_Teams[1] = cssdk::TeamName::Ct;
        tick();
        uint32_t new_context = Read(g_Packets.front().bytes, 1);
        Require(new_context != context, "team change creates a new context");

        context = new_context;
        revision = 1;
        Require(consume(1) == snapshot(policy(0, ally_position, {3, 8})), "restore common overrides on team change");

        Require(Native("ncl_radar_set_player_visibility", {1, 3, 1}), "reveal connected bot");
        frame();
        consume(2);

        g_Edicts[3].free = true;
        events.on_client_disconnected()(3);
        tick();
        Bytes_t expected = {1, 0, 1, 0, 128, 1};
        expected.insert(expected.end(), ally_position.begin(), ally_position.end());
        Require(consume(2) == expected, "disconnect clears both overrides and coordinates");
        Require(!Native("ncl_radar_set_player_visibility", {1, 3, 1}), "reject a disconnected target");

        g_Edicts[3].free = false;
        g_Edicts[3].vars.flags = 0;
        Join(events, 3);
        tick();
        Require(g_Packets.empty(), "slot reuse does not restore old reveal or name");

        g_Edicts[1].vars.i_user1 = static_cast<int>(cssdk::ObserverMode::InEye);
        g_Edicts[1].vars.i_user2 = 2;
        Require(
            Native("ncl_radar_set_enemies", {1, 0}) && Native("ncl_radar_set_player_visibility", {1, 2, 1}) &&
                Native("ncl_radar_set_player_name_visibility", {1, 2, 1}) && Native("ncl_radar_set_player_visibility", {1, 3, 0}),
            "set individual rules for an observer"
        );
        tick();
        context = Read(g_Packets.front().bytes, 1);
        revision = 1;
        Require(consume(1) == snapshot(policy(0, {}, {2, 10, 3, 1})), "no duplicate marker for the observed player");

        g_Edicts[1].vars.i_user2 = 3;
        tick();
        Bytes_t switched = {1, 0, 7, 1};
        switched.insert(switched.end(), ally_position.begin(), ally_position.end());
        Require(consume(2) == switched, "switching targets preserves individual rules");

        g_Edicts[1].vars.i_user2 = 2;
        tick();
        Require(consume(2) == Bytes_t{1, 0, 7, 0}, "returning to the observed player removes the extra position");

        g_Edicts[1].vars.i_user2 = 3;
        tick();
        Require(consume(2) == switched, "observe a target with extra positions");

        Require(g_Radar->SetCover(1, radar::Cover{1, 2, 3, {}, 1}), "cover for one round");
        frame();
        consume(1);

        mod_events.on_restart_round()();
        frame();
        Require(
            Transfer(1, 1, context, 2, revision) == snapshot(policy(0, ally_position, {2, 10, 3, 1})),
            "restore individual positions as soon as the round cover expires"
        );
    }

    void CheckStringCapacity(ServerEventsManager& events, StringRegistry& strings)
    {
        events.on_amxx_plugins_loaded()();
        events.on_server_activated()(ServerActivatedEvent{g_Edicts.data(), 4, 3});
        g_Packets.clear();
        g_Registrations.clear();

        for (int client : {1, 2})
        {
            g_Edicts[client] = cssdk::Edict{};
            Join(events, client);
            events.on_client_first_frame()(client);
            g_Clients.slots[client] = {true, FEATURE_ADVANCED_RADAR_V1};
        }

        events.on_frame()();
        Require(g_Packets.size() == 2, "initial snapshots for both recipients");
        uint32_t context = Read(g_Packets.front().bytes, 1);
        g_Packets.clear();

        for (int i = 1; i <= 2048; ++i)
        {
            Require(g_Radar->SetCover(1, radar::Cover{1, 2, 3, "icon_" + std::to_string(i)}), "replace one image");
            events.on_frame()();
            Require(g_Packets.size() == 1 && g_Registrations.size() == 1 && g_Registrations.front().client == 1, "fill one cache");
            g_Packets.clear();
            g_Registrations.clear();
        }

        Require(g_Radar->SetCover(0, radar::Cover{1, 2, 3, "extra"}), "one new image for both recipients");
        events.on_frame()();
        Require(g_Registrations.size() == 1 && g_Registrations.front().client == 2, "never send a 2049th registration to client 1");
        Require(Transfer(1, 2, context, 1, 2050) == Bytes_t{1, 0, 5, 1, 1, 2, 3, 5, 'e', 'x', 't', 'r', 'a', 0}, "inline image");
        Require(g_Packets.size() == 1 && g_Packets.front().client == 2, "second recipient gets the same image");
        uint16_t id = strings.GetOrRegister("extra");
        Require(g_Packets.front().bytes.at(30) == 255 && Read(g_Packets.front().bytes, 31, 2) == id, "registered image");

        g_Packets.clear();
        g_Registrations.clear();

        Require(g_Radar->SetCover(1, radar::Cover{1, 2, 3, "icon_1"}), "reuse a known image");
        events.on_frame()();
        Require(Transfer(1, 2, context, 1, 2051) == Bytes_t{1, 0, 5, 1, 1, 2, 3, 255, 1, 0, 0}, "reuse original ID");
        Require(!strings.EnsureSent(1, std::vector<uint16_t>{0, 1, id}), "entities cannot reference an unregistered ID");
        strings.EnsureSentForAll(id);
        Require(g_Registrations.empty(), "shared registration paths respect the same capacity");

        for (int i = id + 1; i <= std::numeric_limits<uint16_t>::max(); ++i)
        {
            Require(strings.GetOrRegister("global_" + std::to_string(i)) == i, "fill map registry");
        }

        Require(g_Radar->SetCover(2, radar::Cover{1, 2, 3, "new"}), "image after the map registry fills");
        events.on_frame()();
        Require(g_Registrations.empty() && g_Packets.size() == 1, "map ID exhaustion does not block delivery");
        Require(g_Packets.front().client == 2 && g_Packets.front().bytes.at(30) == 3, "inline image after ID exhaustion");
        g_Packets.clear();

        Require(g_Radar->SetCover(2, radar::Cover{1, 2, 3, "icon_1"}), "existing map ID for a different client");
        events.on_frame()();
        Require(g_Registrations.size() == 1 && g_Registrations.front().client == 2, "register existing ID on a non-full client");
        Require(g_Packets.size() == 1 && Read(g_Packets.front().bytes, 31, 2) == 1, "existing map IDs remain valid");

        g_Packets.clear();
        g_Registrations.clear();
    }

    void CheckRegistryLifetime()
    {
        ServerEventsManager events;

        {
            StringRegistry strings(events);

            Require(events.on_server_activated().slot_count() == 1, "subscribe to map changes");
            Require(events.on_client_connecting().slot_count() == 1, "subscribe to new clients");
            Require(events.on_client_disconnected().slot_count() == 1, "subscribe to disconnects");
        }

        Require(events.on_server_activated().slot_count() == 0, "release the map subscription with the registry");
        Require(events.on_client_connecting().slot_count() == 0, "release the connection subscription with the registry");
        Require(events.on_client_disconnected().slot_count() == 0, "release the disconnect subscription with the registry");
    }

    void CheckValidation()
    {
        float nan = std::numeric_limits<float>::quiet_NaN();

        Require(!g_Radar->Reset(-1) && !g_Radar->Reset(4), "invalid targets");
        Require(!g_Radar->SetPolicy(0, {3}) && !g_Radar->SetPolicy(0, {0, 2, 1}) && !g_Radar->SetPolicy(0, {0, nan}), "invalid policy");
        Require(!g_Radar->SetSite(0, 0, {}) && !g_Radar->SetSite(0, 1, {{nan}}), "site ID and coordinates");

        for (const std::string& text : std::vector<std::string>{
                 std::string(97, 'a'),
                 "\xc0\x80",
                 "\xed\xa0\x80",
                 "\xf4\x90\x80\x80",
                 "\xe2",
                 "\xef\xbf\xbf",
                 "\xef\xb7\x90",
                 "\xef\xb7\xaf",
                 "\xf0\x9f\xbf\xbe"
             })
        {
            Require(!g_Radar->SetSite(0, 1, {{}, text}), "invalid label");
        }

        Require(radar::Site{{}, "\xd0\x91\xf0\x9f\x93\x8d"}.IsValid(), "valid multi-byte label");

        radar::Sprite sprite = {std::string(51, 'a'), {}, 1, 1, 1};
        Require(sprite.IsValid(), "longest sprite path");
        sprite.asset += 'a';
        Require(!sprite.IsValid(), "sprite path exceeds the model name limit");
        Require(!g_Radar->SetSprite(0, 1, {"../a", {}, 1, 1, 1}) && !g_Radar->SetSprite(0, 1, {"a", {}, 1, 0, 1}), "sprite asset and size");
        Require(!g_Radar->SetSprite(0, 1, {"a", {}, 1, 1, 1, 1, 32768}) && !g_Radar->RemoveSprite(0, -1), "priority and removal ID");

        Require(
            !Native("ncl_radar_set_cover", {0, 256, 1, 2, 12, 0, 0, 255, 0, 0, 0}) &&
                !Native("ncl_radar_set_cover", {0, 0, 1, 2, 12, 2, 0, 255, 0, 0, 0}),
            "cover fields"
        );
    }
} // namespace

namespace hud_messages
{
    cssdk::SizeBuf* GetChannel(ClientId)
    {
        return &g_Channel;
    }

    cssdk::TeamName GetTeam(const cssdk::Edict* player)
    {
        return *static_cast<const cssdk::TeamName*>(player->private_data);
    }
} // namespace hud_messages

radar::Radar& GetRadar()
{
    return *g_Radar;
}

ModEventsManager::ModEventsManager() = default;
ModEventsManager::~ModEventsManager() = default;

sigslot::signal<>& ModEventsManager::on_restart_round() noexcept
{
    return restart_round_;
}

ServerEventsManager::ServerEventsManager() = default;
ServerEventsManager::~ServerEventsManager() = default;

sigslot::signal<ClientId>& ServerEventsManager::on_client_connect_begin() noexcept
{
    return client_connect_begin_;
}

sigslot::signal<ClientConnectingEvent>& ServerEventsManager::on_client_connecting() noexcept
{
    return client_connecting_;
}

sigslot::signal<ClientCommandEvent&>& ServerEventsManager::on_client_command() noexcept
{
    return client_command_;
}

sigslot::signal<ClientId>& ServerEventsManager::on_client_putinserver() noexcept
{
    return client_putinserver_;
}

sigslot::signal<ClientId>& ServerEventsManager::on_client_first_frame() noexcept
{
    return client_first_frame_;
}

sigslot::signal<ClientId>& ServerEventsManager::on_client_disconnected() noexcept
{
    return client_disconnected_;
}

sigslot::signal<ClientDropConnectionEvent>& ServerEventsManager::on_client_drop_connection() noexcept
{
    return client_drop_connection_;
}

sigslot::signal<ServerActivatedEvent>& ServerEventsManager::on_server_activated() noexcept
{
    return server_activated_;
}

sigslot::signal<>& ServerEventsManager::on_amxx_plugins_loaded() noexcept
{
    return amxx_plugins_loaded_;
}

sigslot::signal<>& ServerEventsManager::on_frame() noexcept
{
    return frame_;
}

int main()
{
    SetupEngine();
    CheckRegistryLifetime();

    ServerEventsManager events;
    ModEventsManager mod_events;
    StringRegistry strings(events);

    {
        radar::Radar radar(events, mod_events, g_Clients, strings);
        g_Radar = &radar;

        CheckValidation();
        CheckDelivery(events, mod_events);
        CheckBindingLifetime(events);
        CheckSpriteIds(events, mod_events);
        CheckPlayerVisibility(events, mod_events);
        CheckStringCapacity(events, strings);

        g_Radar = nullptr;
    }

    Require(events.on_client_command().slot_count() == 0, "release the command subscription with the radar");
    Require(mod_events.on_restart_round().slot_count() == 0, "release the round subscription with the radar");
    Require(!Command(events, 1, {"radar_req", "resync", "0", "0"}), "leave requests alone after radar shutdown");
    Require(events.on_frame().slot_count() == 0, "release the frame subscription with the radar");
    Require(g_Clients.on_features_removed().slot_count() == 0, "release the feature subscription with the radar");

    {
        radar::Radar conflict(events, mod_events, g_Clients, strings);

        events.on_server_activated()(ServerActivatedEvent{g_Edicts.data(), 4, 3});
        Join(events, 2);
        g_Clients.slots[2] = {true, FEATURE_ADVANCED_RADAR_V1};
        events.on_client_first_frame()(2);
        g_Packets.clear();
        events.on_frame()();

        Require(g_Packets.empty(), "do not send a foreign user message");
    }
}
