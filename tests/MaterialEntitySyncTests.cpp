#include <algorithm>
#include <array>
#include <climits>
#include <cstring>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <easylogging++.h>
#include <metamod/api.h>
#include <metamod/engine.h>
#include <metamod/engine_hooks.h>
#include <metamod/gamedll_hooks.h>

#include "fakes/RehldsServer.h"
#include "services/INextClientAPI.h"
#include "services/ncl_entities/MaterialEntitySync.h"
#include "utils/msg_ex.h"
#include "natives/material.cpp"

INITIALIZE_EASYLOGGINGPP

ServerEventsManager::ServerEventsManager() = default;
ServerEventsManager::~ServerEventsManager() = default;
sigslot::signal<ClientConnectingEvent>& ServerEventsManager::on_client_connecting() noexcept
{
    return client_connecting_;
}
sigslot::signal<ClientId>& ServerEventsManager::on_client_first_frame() noexcept
{
    return client_first_frame_;
}
sigslot::signal<ClientId>& ServerEventsManager::on_client_disconnected() noexcept
{
    return client_disconnected_;
}
sigslot::signal<ServerActivatedEvent>& ServerEventsManager::on_server_activated() noexcept
{
    return server_activated_;
}
sigslot::signal<>& ServerEventsManager::on_frame() noexcept
{
    return frame_;
}

namespace
{
    struct Message
    {
        int id{};
        cssdk::MessageType type{};
        cssdk::Edict* recipient{};
        std::vector<uint8_t> bytes;
    };

    std::vector<Message> g_Messages;
    std::map<std::string, int> g_MessageIds;
    std::string g_ConflictingMessage;
    MaterialEntitySync* g_Materials{};
    std::array<bool, 16> g_Visible{};

    enum class OwnershipAction
    {
        Bind,
        Param,
        Clear,
        Unbind,
        EnableVisibility,
        DisableVisibility,
        RefreshVisibility
    };

    void Require(bool condition, const char* description);

    class ClientInfo : public INextClientInfo
    {
    public:
        struct State
        {
            bool known = true;
            bool ready = true;
            NextClientVersion version{2, 6, 0};
            int features = FEATURE_MATERIALS_V1;
        };

    private:
        sigslot::signal<ClientId, int> features_removed_;

    public:
        std::array<State, 16> clients{};

        bool GetNextClientVersion(ClientId client, NextClientVersion& version) override
        {
            version = clients.at(client).version;
            return clients.at(client).known;
        }

        bool IsClientReady(ClientId client) override
        {
            return clients.at(client).ready;
        }

        sigslot::signal<ClientId, int>& on_features_removed() noexcept override
        {
            return features_removed_;
        }

        int GetSupportedFeatures(ClientId client) override
        {
            return clients.at(client).features;
        }
    };

    using IdPairs = std::vector<std::pair<uint16_t, uint16_t>>;

    struct MaterialState
    {
        uint32_t entity_index{};
        IdPairs bindings;
        std::map<uint16_t, uint32_t> params;
    };

    struct RecipientState
    {
        std::map<uint16_t, std::string> strings;
        std::map<uint16_t, MaterialState> entities;
    };

    struct TransportDecoder
    {
        std::map<int, RecipientState> clients;

        void Read()
        {
            for (const Message& message : g_Messages)
            {
                Require(message.type == cssdk::MessageType::One, "every message uses reliable per-client delivery");
                Require(message.recipient != nullptr, "every message retains its recipient");
                int client = core::type_conversion::IndexOfEntity(message.recipient);
                Require(client > 0 && client <= cssdk::g_global_vars->max_clients, "message has a valid client recipient");
                Require(message.bytes.size() <= 192, "transport payload stays within the engine limit");
                RecipientState& state = clients[client];
                size_t offset = 0;
                auto word = [&](size_t count) {
                    Require(offset + count <= message.bytes.size(), "complete transport decode");
                    uint32_t value = 0;
                    for (size_t byte = 0; byte < count; ++byte)
                    {
                        value |= static_cast<uint32_t>(message.bytes[offset++]) << (byte * 8);
                    }
                    return value;
                };
                auto registered = [&](uint16_t id) {
                    Require(state.strings.count(id) != 0, "string registered before reference for this recipient");
                };

                if (message.id == g_MessageIds.at("ncl_str_reg"))
                {
                    uint16_t id = static_cast<uint16_t>(word(2));
                    std::string text;
                    while (uint8_t byte = static_cast<uint8_t>(word(1)))
                    {
                        text.push_back(static_cast<char>(byte));
                    }
                    Require(state.strings.emplace(id, text).second, "registration occurs once per connected recipient");
                }
                else
                {
                    Require(word(1) == static_cast<uint8_t>(ncl_entity::EntityTypeId::Material), "transport material type");
                    uint16_t id = static_cast<uint16_t>(word(2));
                    if (message.id == g_MessageIds.at("nsync_destroy"))
                    {
                        Require(state.entities.erase(id) == 1, "destroy addresses a previously announced entity");
                    }
                    else
                    {
                        bool create = message.id == g_MessageIds.at("nsync_create");
                        Require(create || message.id == g_MessageIds.at("nsync_update"), "known entity message");
                        if (create)
                        {
                            Require(state.entities.emplace(id, MaterialState{}).second, "create occurs once before destroy");
                        }
                        Require(state.entities.count(id) != 0, "update follows create for this recipient");
                        MaterialState& entity = state.entities.at(id);
                        uint16_t mask = create ? 7 : static_cast<uint16_t>(word(2));
                        Require((mask & ~7) == 0, "known material fields");
                        if (mask & 1)
                        {
                            entity.entity_index = word(4);
                        }
                        for (uint16_t bit : {2, 4})
                        {
                            if (!(mask & bit))
                            {
                                continue;
                            }
                            uint32_t added = word(1);
                            if (added == 255)
                            {
                                Require(!create, "collection clear is an update");
                                if (bit == 2)
                                {
                                    entity.bindings.clear();
                                }
                                else
                                {
                                    entity.params.clear();
                                }
                                continue;
                            }
                            for (uint32_t i = 0; i < added; ++i)
                            {
                                uint16_t key = static_cast<uint16_t>(word(2));
                                uint32_t value = word(bit == 2 ? 2 : 4);
                                registered(key);
                                if (bit == 2)
                                {
                                    registered(static_cast<uint16_t>(value));
                                    std::pair<uint16_t, uint16_t> pair{key, static_cast<uint16_t>(value)};
                                    if (std::find(entity.bindings.begin(), entity.bindings.end(), pair) == entity.bindings.end())
                                    {
                                        entity.bindings.push_back(pair);
                                    }
                                }
                                else
                                {
                                    entity.params[key] = value;
                                }
                            }
                            uint32_t removed = word(1);
                            for (uint32_t i = 0; i < removed; ++i)
                            {
                                uint16_t key = static_cast<uint16_t>(word(2));
                                registered(key);
                                if (bit == 2)
                                {
                                    std::pair<uint16_t, uint16_t> pair{key, static_cast<uint16_t>(word(2))};
                                    registered(pair.second);
                                    entity.bindings.erase(
                                        std::remove(entity.bindings.begin(), entity.bindings.end(), pair), entity.bindings.end()
                                    );
                                }
                                else
                                {
                                    entity.params.erase(key);
                                }
                            }
                        }
                    }
                }
                Require(offset == message.bytes.size(), "transport decodes every payload byte");
            }
            g_Messages.clear();
        }
    };

    struct Fixture
    {
        std::array<cssdk::Edict, 16> edicts{};
        cssdk::GlobalVars globals{};
        metamod::Globals meta_globals{};
        server_test::FakeIReHldsServerStatic server_static;
        server_test::FakeIReHldsServerData server_data;
        ServerEventsManager events;
        ClientInfo client;
        StringRegistry strings{events};
        EntitySync sync{events, strings, client};
        MaterialEntitySync materials{events, strings, sync, client};

        explicit Fixture(int max_clients = 1, bool first_frame = true)
        {
            g_Messages.clear();
            g_MessageIds.clear();
            globals.max_clients = max_clients;
            server_static.max_clients = max_clients;
            g_Visible.fill(true);
            globals.max_entities = 8;
            cssdk::g_global_vars = &globals;
            metamod::g_globals = &meta_globals;
            core::type_conversion::detail::first_edict = edicts.data();
            core::rehlds_api::detail::rehlds_server_static = &server_static;
            core::rehlds_api::detail::rehlds_server_data = &server_data;
            g_Materials = &materials;
            cssdk::g_engine_funcs.set_fat_pas = [](cssdk::Vector&) -> unsigned char* {
                static unsigned char visible{};
                return &visible;
            };
            cssdk::g_engine_funcs.set_fat_pvs = cssdk::g_engine_funcs.set_fat_pas;
            cssdk::g_engine_funcs.check_visibility = [](cssdk::Edict* edict, unsigned char*) {
                return g_Visible.at(core::type_conversion::IndexOfEntity(edict)) ? 1 : 0;
            };
            events.on_server_activated()(ServerActivatedEvent{edicts.data(), 8, max_clients});
            for (int id = 1; id <= max_clients; ++id)
            {
                events.on_client_connecting()(ClientConnectingEvent{id, "client", "local"});
                if (first_frame)
                {
                    events.on_client_first_frame()(id);
                }
            }
        }

        bool Packs(int index, ClientId client)
        {
            cssdk::Edict* entity = &edicts[index];
            metamod::gamedll::detail::dll_hooks->add_to_full_pack(nullptr, index, entity, &edicts[client], 0, 0, nullptr);
            metamod::engine::detail::engine_hooks->check_visibility(entity, nullptr);
            bool result = meta_globals.result == metamod::Result::Supercede;
            metamod::gamedll::detail::dll_post_hooks->add_to_full_pack(nullptr, index, entity, &edicts[client], 0, 0, nullptr);
            return result;
        }

        void Frame()
        {
            server_data.time += 1.0;
            events.on_frame()();
        }
    };

    void Require(bool condition, const char* description)
    {
        if (!condition)
        {
            throw std::runtime_error(description);
        }
    }

    uint32_t Bits(float value)
    {
        uint32_t result;
        std::memcpy(&result, &value, sizeof(result));
        return result;
    }

    void InvalidIndex()
    {
        Fixture fixture;
        Amx amx{};
        cell params[]{2 * sizeof(cell), 7, 0};
        Require(ncl_mat_clear(&amx, params), "last valid edict index is accepted");
        for (int index : {-1, 0, 8, 9, INT_MAX})
        {
            params[1] = index;
            Require(!ncl_mat_clear(&amx, params), "material native must reject invalid index before conversion");
        }
    }

    void RegistrationBoundary()
    {
        Fixture fixture;
        uint16_t valid = fixture.strings.GetOrRegister(std::string(189, 'a'));
        Require(valid == 1, "189-byte string accepted");
        fixture.strings.EnsureSent(1, valid);
        Require(g_Messages.back().bytes.size() == 192, "registration exactly fills user message");
        Require(fixture.strings.GetOrRegister(std::string(190, 'b')) == 0, "190-byte string rejected");
        Require(fixture.strings.GetOrRegister("next") == 2, "rejection does not consume string id");
    }

    void RegistrationCapacity()
    {
        Fixture fixture(2);
        TransportDecoder decoder;
        cssdk::Edict* entity = &fixture.edicts[3];

        Require(fixture.materials.Bind(entity, "preset", "first"), "initial binding accepted");
        fixture.Frame();
        decoder.Read();

        for (int i = 3; i <= 2048; ++i)
        {
            uint16_t id = fixture.strings.GetOrRegisterForClient(1, "icon_" + std::to_string(i));

            Require(fixture.strings.EnsureSent(1, id), "register radar key for the first recipient");
        }

        decoder.Read();

        Require(fixture.materials.Bind(entity, "preset", "second"), "additional binding accepted");
        fixture.Frame();
        decoder.Read();

        const RecipientState& full = decoder.clients.at(1);
        const RecipientState& other = decoder.clients.at(2);

        Require(full.strings.size() == 2048, "no registration beyond the client limit");
        Require(full.entities.empty(), "withdraw the assignment if its new state cannot be delivered");
        Require(other.strings.at(2049) == "second", "the other recipient registers the new name");
        Require(other.entities.at(1).bindings == IdPairs{{1, 2}, {1, 2049}}, "the other recipient receives both bindings");

        Require(fixture.materials.Unbind(entity, "preset", "first"), "remove a known binding");
        fixture.Frame();
        decoder.Read();

        Require(full.entities.empty(), "the removed binding does not reappear");
        Require(other.entities.at(1).bindings == IdPairs{{1, 2049}}, "the other recipient retains the second binding");

        Require(fixture.materials.Unbind(entity, "preset", "second"), "remove the unknown name");
        Require(fixture.materials.Bind(entity, "preset", "first"), "reuse known names");
        fixture.Frame();
        decoder.Read();

        Require(full.entities.at(1).bindings == IdPairs{{1, 2}}, "restore the assignment once all names are known");
        Require(other.entities.at(1).bindings == IdPairs{{1, 2}}, "both recipients have the same assignment");
    }

    void StringRegistrationConflict()
    {
        g_ConflictingMessage = "ncl_str_reg";
        Fixture fixture;
        g_ConflictingMessage.clear();

        ncl_entity::EntityTypeDescriptor descriptor;
        descriptor.type_id = 254;
        descriptor.fields.emplace_back(1, ncl_entity::FieldType::STRING_ID, ncl_entity::FieldTracking::MANUAL, nullptr);
        fixture.sync.RegisterType(descriptor);
        auto visibility = ncl_entity::VisibilityReference::Broadcast();
        uint16_t string_id = fixture.strings.GetOrRegister("material");
        uint16_t empty = fixture.sync.Create(254, &fixture.edicts[2], {{1, uint16_t{0}}}, visibility);
        Require(empty != 0 && g_Messages.size() == 1, "entity without a string can be sent without ncl_str_reg");
        g_Messages.clear();

        fixture.sync.Update(empty, 1, string_id);
        fixture.Frame();
        Require(g_Messages.empty(), "do not send an update that references an unavailable string registration");

        uint16_t entity = fixture.sync.Create(254, &fixture.edicts[3], {{1, string_id}}, visibility);
        Require(entity != 0 && g_Messages.empty(), "do not send a create that references an unavailable string registration");
        fixture.sync.Destroy(entity);
        Require(g_Messages.empty(), "unsent entity is not recorded as visible");
    }

    void DestroyRegistrationConflict()
    {
        g_ConflictingMessage = "nsync_destroy";
        Fixture fixture(1, false);
        g_ConflictingMessage.clear();

        fixture.client.clients[1].version = NextClientVersion{0, 0, 0};
        fixture.events.on_client_first_frame()(1);

        Require(fixture.materials.Bind(&fixture.edicts[2], "preset", "material"), "server accepts the binding");
        fixture.Frame();

        Require(g_Messages.empty(), "do not publish assignments that cannot be withdrawn");
    }

    void BindingAdmission()
    {
        Fixture fixture;
        Require(!fixture.materials.Bind(&fixture.edicts[2], "preset", std::string(190, 'm')), "oversized material rejected");
        Require(!fixture.sync.Exists(1), "rejected material creates no entity");
        Require(fixture.strings.GetOrRegister("marker") == 1, "rejected material registers no preset");
        Require(!fixture.materials.Bind(&fixture.edicts[2], std::string(190, 'p'), "material"), "oversized preset rejected");
        Require(!fixture.materials.Bind(&fixture.edicts[2], "", "material"), "empty binding rejected before ownership");
        Require(!fixture.sync.Exists(1), "rejected preset creates no entity");
        Require(fixture.materials.Bind(&fixture.edicts[2], std::string(189, 'p'), std::string(189, 'm')), "boundary binding accepted");
        for (const Message& message : g_Messages)
        {
            Require(message.bytes.size() <= 192, "all binding registration messages fit");
        }
    }

    void ParameterAdmission()
    {
        Fixture fixture;
        Require(!fixture.materials.SetParam(&fixture.edicts[2], "", std::string(190, 'n'), 1.0f), "oversized global key rejected");
        Require(!fixture.sync.Exists(1), "rejected global key creates no entity");
        Require(
            !fixture.materials.SetParam(&fixture.edicts[2], std::string(100, 't'), std::string(89, 'n'), 1.0f),
            "oversized scoped key rejected"
        );
        Require(!fixture.sync.Exists(1), "rejected scoped key creates no entity");
        Require(fixture.strings.GetOrRegister("marker") == 1, "rejected keys consume no registrations");
        Require(
            fixture.materials.SetParam(&fixture.edicts[2], std::string(100, 't'), std::string(88, 'n'), 1.0f),
            "189-byte scoped key accepted"
        );
        for (const Message& message : g_Messages)
        {
            Require(message.bytes.size() <= 192, "all scoped registration messages fit");
        }
    }

    void SyncIdentity()
    {
        Fixture fixture;
        cssdk::Edict* entity = &fixture.edicts[2];
        uint8_t type = static_cast<uint8_t>(ncl_entity::EntityTypeId::Material);
        uint16_t first = fixture.sync.Create(type, entity, {}, ncl_entity::VisibilityReference::Broadcast());
        Require(
            fixture.sync.Create(type, entity, {}, ncl_entity::VisibilityReference::Broadcast()) == first, "same identity retains sync id"
        );
        ++entity->serial_number;
        uint16_t second = fixture.sync.Create(type, entity, {}, ncl_entity::VisibilityReference::Broadcast());
        Require(second != 0 && second != first, "reused edict receives fresh sync id before frame");
        Require(!fixture.sync.Exists(first), "stale sync entity destroyed immediately");
        fixture.Frame();
        Require(fixture.sync.Exists(second), "replacement survives frame");
    }

    void Reuse(bool frame_before, bool bind_first)
    {
        Fixture fixture;
        cssdk::Edict* entity = &fixture.edicts[2];
        Require(fixture.materials.Bind(entity, "old-preset", "old-material"), "old binding accepted");
        Require(fixture.materials.SetParam(entity, "", "old-param", 4.0f), "old parameter accepted");
        Require(fixture.materials.SetThroughWalls(entity, true), "old visibility enabled");
        ++entity->serial_number;
        if (frame_before)
        {
            fixture.Frame();
        }
        g_Messages.clear();
        bool accepted = bind_first ? fixture.materials.Bind(entity, "new-preset", "new-material")
                                   : fixture.materials.SetParam(entity, "", "new-param", 2.0f);
        Require(accepted, "replacement operation accepted");
        Require(!fixture.materials.SetThroughWalls(entity, true) || bind_first, "parameter-only replacement inherits no binding");
        fixture.Frame();
        Require(fixture.sync.Exists(2), "replacement has fresh live sync entity");
        fixture.events.on_client_disconnected()(1);
        g_Messages.clear();
        fixture.events.on_client_first_frame()(1);
        TransportDecoder decoder;
        decoder.Read();
        const MaterialState& snapshot = decoder.clients.at(1).entities.at(2);
        Require(snapshot.entity_index == 2, "replacement snapshot has the correct rendered entity");
        Require(
            snapshot.bindings == (bind_first ? IdPairs{{4, 5}} : IdPairs{}), "replacement snapshot contains exactly its own material pairs"
        );
        Require(
            snapshot.params == (bind_first ? std::map<uint16_t, uint32_t>{} : std::map<uint16_t, uint32_t>{{4, Bits(2.0f)}}),
            "replacement snapshot contains exactly its own parameters"
        );
    }

    void StaleUnbind()
    {
        Fixture fixture;
        cssdk::Edict* entity = &fixture.edicts[2];
        Require(fixture.materials.Bind(entity, "preset", "material"), "initial binding accepted");
        ++entity->serial_number;
        Require(!fixture.materials.Unbind(entity, "preset", "material"), "replacement cannot unbind the previous identity");
        Require(!fixture.materials.SetThroughWalls(entity, true), "replacement cannot enable previous binding visibility");
    }

    void UnbindAdmission()
    {
        Fixture fixture;
        Require(fixture.materials.Bind(&fixture.edicts[2], "preset", "material"), "initial binding accepted");
        Require(!fixture.materials.Unbind(&fixture.edicts[2], "unknown", std::string(190, 'm')), "oversized unbind rejected");
        Require(!fixture.materials.Unbind(&fixture.edicts[2], "unknown", "missing"), "unknown pair rejected");
        Require(!fixture.materials.Unbind(&fixture.edicts[2], "preset", "missing"), "unknown material rejected");
        Require(fixture.strings.GetOrRegister("marker") == 3, "rejected unbind registers neither argument");
        Require(fixture.materials.Unbind(&fixture.edicts[2], "preset", "material"), "existing pair still removable");
    }
    void RecycledId(bool new_serial, OwnershipAction action, bool other_type = false)
    {
        Fixture fixture;
        cssdk::Edict* source = &fixture.edicts[2];
        Require(fixture.materials.Bind(source, "old-preset", "old-material"), "initial material entity uses id one");
        Require(fixture.materials.SetParam(source, "", "old-param", 1.0f), "initial material parameter accepted");
        Require(fixture.materials.SetThroughWalls(source, true), "initial material visibility enabled");
        fixture.events.on_client_disconnected()(1);

        if (new_serial)
        {
            ++source->serial_number;
            fixture.Frame();
        }
        else
        {
            fixture.sync.Destroy(1);
        }
        Require(!fixture.sync.Exists(1), "original sync id released");

        uint8_t material_type = static_cast<uint8_t>(ncl_entity::EntityTypeId::Material);
        cssdk::Edict* foreign = &fixture.edicts[3];
        for (uint32_t expected = 2; expected <= 65535; ++expected)
        {
            uint16_t id = fixture.sync.Create(material_type, foreign, {}, ncl_entity::VisibilityReference::Broadcast());
            Require(id == expected, "production id allocator reaches its wire limit");
            fixture.sync.Destroy(id);
        }

        uint8_t foreign_type = material_type;
        if (other_type)
        {
            ncl_entity::EntityTypeDescriptor descriptor;
            descriptor.type_id = 254;
            fixture.sync.RegisterType(descriptor);
            foreign_type = 254;
            foreign = source;
        }
        uint16_t foreign_id = fixture.sync.Create(foreign_type, foreign, {}, ncl_entity::VisibilityReference::Broadcast());
        Require(foreign_id == 1, "wire id one reused by a different sync owner");
        g_Messages.clear();

        switch (action)
        {
            case OwnershipAction::Bind:
                Require(fixture.materials.Bind(source, "new-preset", "new-material"), "new binding accepted after id reuse");
                Require(fixture.sync.Exists(2), "binding recreates the material owner's record");
                break;
            case OwnershipAction::Param:
                Require(fixture.materials.SetParam(source, "", "new-param", 2.0f), "new parameter accepted after id reuse");
                Require(fixture.sync.Exists(2), "parameter recreates the material owner's record");
                break;
            case OwnershipAction::Clear:
                fixture.materials.Clear(source);
                break;
            case OwnershipAction::Unbind:
                Require(!fixture.materials.Unbind(source, "old-preset", "old-material"), "unbind rejects another owner's record");
                break;
            case OwnershipAction::EnableVisibility:
                Require(!fixture.materials.SetThroughWalls(source, true), "visibility enable rejects another owner's record");
                break;
            case OwnershipAction::DisableVisibility:
                Require(fixture.materials.SetThroughWalls(source, false), "local visibility disable accepted");
                cssdk::g_engine_funcs.check_visibility = [](cssdk::Edict*, unsigned char*) { return 0; };
                fixture.events.on_client_first_frame()(1);
                Require(
                    std::any_of(
                        g_Messages.begin(),
                        g_Messages.end(),
                        [](const Message& message) {
                            return message.id == g_MessageIds["nsync_create"] && message.bytes.size() >= 3 && message.bytes[1] == 1 &&
                                   message.bytes[2] == 0;
                        }
                    ),
                    "visibility disable preserves the foreign broadcast anchor"
                );
                break;
            case OwnershipAction::RefreshVisibility:
                {
                    metamod::gamedll::detail::dll_hooks->add_to_full_pack(nullptr, 2, source, &fixture.edicts[1], 0, 0, nullptr);
                    metamod::engine::detail::engine_hooks->check_visibility(source, nullptr);
                    metamod::Result result = fixture.meta_globals.result;
                    metamod::gamedll::detail::dll_post_hooks->add_to_full_pack(nullptr, 2, source, &fixture.edicts[1], 0, 0, nullptr);
                    Require(result == metamod::Result::Ignored, "pack refresh revokes visibility without its material sync owner");
                    break;
                }
        }

        Require(fixture.sync.Exists(foreign_id), "material operation preserves the foreign sync entity");
    }
    void RepeatedPresetSnapshot()
    {
        Fixture fixture(2, false);
        cssdk::Edict* entity = &fixture.edicts[3];
        IdPairs expected;
        for (uint16_t i = 0; i < 96; ++i)
        {
            Require(fixture.materials.Bind(entity, "shared-preset", "material-" + std::to_string(i)), "repeated preset binding accepted");
            expected.emplace_back(1, i + 2);
        }
        Require(fixture.materials.SetParam(entity, "", "uWear", 0.1234567f), "fractional parameter accepted");
        Require(g_Messages.empty(), "no material packet precedes a recipient's first frame");
        fixture.events.on_client_first_frame()(1);
        Require(
            std::count_if(
                g_Messages.begin(), g_Messages.end(), [](const Message& message) { return message.id == g_MessageIds.at("nsync_update"); }
            ) >= 4,
            "large production snapshot spans multiple collection chunks"
        );
        TransportDecoder decoder;
        decoder.Read();
        auto check = [&](int client) {
            const MaterialState& state = decoder.clients.at(client).entities.at(1);
            Require(
                state.entity_index == 3 && state.bindings == expected, "complete repeated-preset snapshot preserves every pair in order"
            );
            Require(state.params == std::map<uint16_t, uint32_t>{{98, Bits(0.1234567f)}}, "snapshot preserves exact parameter bits");
        };
        check(1);

        Require(fixture.materials.Unbind(entity, "shared-preset", "material-47"), "one repeated-preset material can be removed");
        expected.erase(expected.begin() + 47);
        decoder.Read();
        check(1);
        Require(
            fixture.materials.Bind(entity, "shared-preset", "replacement"), "full replacement adds another material from the same preset"
        );
        expected.emplace_back(1, 99);
        decoder.Read();
        check(1);
        fixture.events.on_client_first_frame()(2);
        decoder.Read();
        check(1);
        check(2);
        Require(
            decoder.clients.at(2).strings.size() == 98 && !decoder.clients.at(2).strings.count(49) &&
                decoder.clients.at(2).strings.at(99) == "replacement",
            "late join independently registers the current snapshot's strings"
        );
    }

    void RecipientRouting()
    {
        Fixture fixture(6, false);
        fixture.client.clients[3].ready = false;
        fixture.client.clients[4].version = NextClientVersion{2, 5, 0};
        fixture.client.clients[4].features = 0;
        fixture.client.clients[5].version = NextClientVersion{2, 4, 0};
        fixture.client.clients[5].features = 0;
        fixture.client.clients[6].known = false;
        g_Visible[2] = false;
        cssdk::Edict* entity = &fixture.edicts[7];
        Require(fixture.materials.Bind(entity, "preset", "first"), "first material accepted");
        Require(fixture.materials.Bind(entity, "preset", "second"), "second material accepted");
        Require(fixture.materials.SetParam(entity, "", "uWear", 0.5f), "initial parameter accepted");
        Require(g_Messages.empty(), "clients receive nothing before first frame");
        TransportDecoder decoder;
        for (int client = 1; client <= 6; ++client)
        {
            fixture.events.on_client_first_frame()(client);
        }
        decoder.Read();
        auto check = [&](int client, uint32_t wear, bool extra) {
            const MaterialState& state = decoder.clients.at(client).entities.at(1);
            Require(
                state.entity_index == 7 && state.bindings == IdPairs{{1, 2}, {1, 3}}, "recipient reconstructs the complete material pairs"
            );
            std::map<uint16_t, uint32_t> expected{{4, wear}};
            if (extra)
            {
                expected.emplace(5, Bits(0.25f));
            }
            Require(state.params == expected, "recipient reconstructs all current parameters");
        };
        Require(decoder.clients.size() == 3, "version 2.5 allows ordinary delivery without a materials declaration");
        check(1, Bits(0.5f), false);
        check(3, Bits(0.5f), false);
        check(4, Bits(0.5f), false);
        Require(
            !decoder.clients.count(2) && !decoder.clients.count(5) && !decoder.clients.count(6),
            "invisible and incompatible recipients remain independent"
        );
        fixture.events.on_client_first_frame()(1);
        Require(g_Messages.empty(), "repeated first frame does not duplicate an announced create");

        g_Visible[2] = true;
        fixture.Frame();
        decoder.Read();
        check(2, Bits(0.5f), false);
        fixture.client.clients[2].features = 0;

        fixture.client.on_features_removed()(2, FEATURE_MATERIALS_V1);
        Require(g_Messages.empty(), "withdrawal preserves ordinary assignments for version 2.5 and later");

        g_Visible[1] = false;
        fixture.Frame();
        Require(
            g_Messages.size() == 1 && g_Messages.front().recipient == &fixture.edicts[1] &&
                g_Messages.front().id == g_MessageIds.at("nsync_destroy"),
            "visibility exit destroys only the entity announced to the departing recipient"
        );
        decoder.Read();
        Require(decoder.clients.at(1).entities.empty(), "visibility exit removes recipient state");
        Require(fixture.materials.SetParam(entity, "", "uWear", 0.75f), "visible recipients get a parameter replacement");
        Require(fixture.materials.SetParam(entity, "", "extra", 0.25f), "new key registers independently for visible recipients");
        decoder.Read();
        check(2, Bits(0.75f), true);
        check(3, Bits(0.75f), true);
        check(4, Bits(0.75f), true);
        Require(!decoder.clients.at(1).strings.count(5), "invisible recipient does not borrow another recipient's registration");
        g_Visible[1] = true;
        fixture.Frame();
        decoder.Read();
        check(1, Bits(0.75f), true);

        fixture.events.on_client_disconnected()(2);
        decoder.clients.erase(2);
        Require(fixture.materials.SetParam(entity, "", "uWear", 1.0f), "connected recipients continue receiving updates");
        Require(
            std::none_of(
                g_Messages.begin(), g_Messages.end(), [&](const Message& message) { return message.recipient == &fixture.edicts[2]; }
            ),
            "disconnect removes the recipient from incremental delivery"
        );
        decoder.Read();
        fixture.Frame();
        Require(g_Messages.empty(), "disconnected recipient receives no frame snapshot");
        fixture.events.on_client_connecting()(ClientConnectingEvent{2, "reconnected", "local"});
        fixture.events.on_client_first_frame()(2);
        decoder.Read();
        for (int client : {1, 2, 3, 4})
        {
            check(client, Bits(1.0f), true);
        }
        Require(
            !decoder.clients.count(5) && !decoder.clients.count(6), "incompatible clients stay excluded through updates and reconnects"
        );
    }

    void MaterialsOnlyClient()
    {
        Fixture fixture(1, false);
        ClientInfo::State& client = fixture.client.clients[1];
        client.version = NextClientVersion{0, 0, 0};
        client.features = FEATURE_ADVANCED_RADAR_V1;

        cssdk::Edict* entity = &fixture.edicts[2];
        Require(fixture.materials.Bind(entity, "preset", "material"), "initial binding accepted");

        fixture.events.on_client_first_frame()(1);
        fixture.Frame();
        Require(g_Messages.empty(), "radar alone does not grant material assignments");

        client.features = FEATURE_MATERIALS_V1;
        fixture.Frame();

        TransportDecoder decoder;
        decoder.Read();

        Require(decoder.clients.count(1) == 1, "materials declaration after the first frame enables delivery");

        const std::map<uint16_t, MaterialState>& entities = decoder.clients.at(1).entities;

        Require(entities.at(1).bindings == IdPairs{{1, 2}}, "materials-only client receives the current binding");

        ncl_entity::EntityTypeDescriptor descriptor;
        descriptor.type_id = 254;
        fixture.sync.RegisterType(descriptor);
        Require(fixture.sync.Create(254, &fixture.edicts[3], {}, ncl_entity::VisibilityReference::Broadcast()), "other type created");
        fixture.Frame();
        Require(g_Messages.empty(), "materials alone do not enable other entity types");

        Require(fixture.materials.SetParam(entity, "", "wear", 0.25f), "parameter accepted");
        decoder.Read();
        Require(entities.at(1).params.at(3) == Bits(0.25f), "materials-only client receives changes");

        cssdk::Edict* pending = &fixture.edicts[4];
        Require(fixture.materials.Bind(pending, "preset", "material"), "second binding accepted");
        Require(!g_Messages.empty(), "the second create is still in transit");

        client.features = 0;
        fixture.client.on_features_removed()(1, FEATURE_MATERIALS_V1);
        size_t queued = g_Messages.size();

        fixture.materials.Clear(pending);
        Require(fixture.materials.SetParam(entity, "", "wear", 0.75f), "parameter changed during withdrawal");
        Require(g_Messages.size() == queued, "withdrawal stops incremental delivery");

        client.features = FEATURE_MATERIALS_V1;
        decoder.Read();

        Require(entities.empty(), "withdrawal retires all assignments, including creates in transit");

        fixture.Frame();
        decoder.Read();
        Require(entities.at(1).params.at(3) == Bits(0.75f), "renewed declaration restores the complete assignment");
    }

    void RecipientCompatibility()
    {
        Fixture fixture(6, false);
        fixture.client.clients[2].version = NextClientVersion{0, 0, 0};
        fixture.client.clients[3].ready = false;
        fixture.client.clients[4].features = FEATURE_ADVANCED_RADAR_V1;
        fixture.client.clients[5].version = NextClientVersion{2, 5, 0};
        fixture.client.clients[5].features = 0;
        fixture.client.clients[6].known = false;
        fixture.client.clients[6].features = 0;
        cssdk::Edict* entity = &fixture.edicts[7];
        entity->vars.model_index = 1;
        Require(fixture.materials.Bind(entity, "preset", "material"), "through-wall source has a binding");
        Require(fixture.materials.SetThroughWalls(entity, true), "through-wall source enabled");
        auto authorized = [&](int client) { return fixture.Packs(7, client); };
        for (int client = 1; client <= 6; ++client)
        {
            Require(authorized(client) == (client <= 2), "only ready recipients with materials V1 receive the visibility override");
        }
        fixture.client.clients[3].ready = true;
        Require(authorized(3), "readiness transition enables a compatible recipient");
        fixture.client.clients[2].features = 0;
        Require(!authorized(2), "withdrawing materials immediately stops the visibility override");
        fixture.client.clients[2].features = FEATURE_MATERIALS_V1;
        fixture.client.clients[2].ready = false;
        fixture.events.on_client_disconnected()(2);
        Require(!authorized(2), "disconnected unready recipient loses the visibility override");
        fixture.edicts[1].free = true;
        Require(!authorized(1), "free recipient edict cannot receive the visibility override");
        fixture.edicts[1].free = false;
        Require(authorized(1), "another valid ready recipient remains independent");
    }

    const MaterialState& OnlyMaterial(const TransportDecoder& decoder, ClientId client)
    {
        const auto& entities = decoder.clients.at(client).entities;
        Require(entities.size() == 1, "one effective assignment per source and recipient");
        return entities.begin()->second;
    }

    void PersonalEffects()
    {
        Fixture fixture(3);
        TransportDecoder decoder;
        cssdk::Edict* entity = &fixture.edicts[4];
        Require(fixture.materials.Bind(entity, "preset", "base"), "shared binding");
        Require(fixture.materials.SetParam(entity, "", "uWear", 0.1f), "shared parameter");
        Require(fixture.materials.SetParam(entity, "", "uOccludedAmount", 0.75f, 1), "private fill on shared material");
        Require(fixture.materials.SetParam(entity, "", "uWear", 0.3f, 1), "private parameter overrides shared key");
        Require(fixture.materials.Bind(entity, "preset", "outline", 2), "second private material");
        Require(fixture.materials.SetParam(entity, "", "uOutlineWidth", 2.0f, 2), "private outline");
        Require(fixture.materials.Bind(entity, "preset", "extra"), "later shared binding");
        Require(fixture.materials.SetParam(entity, "", "uWear", 0.5f), "later shared parameter");
        fixture.Frame();
        decoder.Read();

        IdPairs shared{{1, 2}, {1, 7}};
        Require(OnlyMaterial(decoder, 1).bindings == shared, "recipient inherits all shared materials");
        Require(OnlyMaterial(decoder, 2).bindings == IdPairs{{1, 2}, {1, 7}, {1, 5}}, "private material comes last");
        Require(OnlyMaterial(decoder, 3).bindings == shared, "other player keeps shared materials");
        Require(
            OnlyMaterial(decoder, 1).params == std::map<uint16_t, uint32_t>{{3, Bits(0.3f)}, {4, Bits(0.75f)}},
            "private parameter overrides survive shared updates"
        );
        Require(
            OnlyMaterial(decoder, 2).params == std::map<uint16_t, uint32_t>{{3, Bits(0.5f)}, {6, Bits(2.0f)}},
            "another player inherits shared updates and sees only their own outline"
        );
        Require(OnlyMaterial(decoder, 3).params == std::map<uint16_t, uint32_t>{{3, Bits(0.5f)}}, "no effects for third player");
        Require(
            !decoder.clients.at(3).strings.count(4) && !decoder.clients.at(3).strings.count(5) && !decoder.clients.at(3).strings.count(6),
            "private names are never registered for the third player"
        );

        Require(fixture.materials.Bind(entity, "preset", "base", 2), "duplicate shared pair can have private precedence");
        decoder.Read();
        Require(OnlyMaterial(decoder, 2).bindings == IdPairs{{1, 7}, {1, 5}, {1, 2}}, "pair keeps its personal position exactly once");
        Require(fixture.materials.Unbind(entity, "preset", "base", 2), "remove only private copy");
        Require(!fixture.materials.Unbind(entity, "preset", "base", 2), "private unbind cannot remove a shared pair");
        Require(fixture.materials.Clear(entity, 1), "clear recipient one");
        fixture.Frame();
        decoder.Read();
        Require(OnlyMaterial(decoder, 1).params == OnlyMaterial(decoder, 3).params, "clear restores current shared parameters");
        Require(OnlyMaterial(decoder, 2).bindings == IdPairs{{1, 2}, {1, 7}, {1, 5}}, "other private state survives");
        Require(fixture.materials.Clear(entity), "global clear succeeds");
        fixture.Frame();
        decoder.Read();
        for (int client : {1, 2, 3})
        {
            Require(decoder.clients.at(client).entities.empty(), "global clear removes every scope");
        }
    }

    void PersonalVisibility()
    {
        Fixture fixture(3, false);
        TransportDecoder decoder;
        cssdk::Edict* weapon = &fixture.edicts[4];
        weapon->vars.owner = &fixture.edicts[2];
        fixture.edicts[2].vars.model_index = 1;
        g_Visible.fill(false);
        Require(fixture.materials.Bind(weapon, "preset", "private", 1), "personal assignment before first frame");
        Require(fixture.materials.SetThroughWalls(weapon, true, 1), "personal outside-PVS delivery");
        Require(fixture.materials.Bind(weapon, "preset", "shared"), "shared assignment created after personal");
        Require(g_Messages.empty(), "assignments wait for the first frame");
        for (int client : {1, 2, 3})
        {
            fixture.events.on_client_first_frame()(client);
        }
        decoder.Read();
        Require(decoder.clients.size() == 1 && OnlyMaterial(decoder, 1).entity_index == 2, "only player one sees the carrier");
        Require(OnlyMaterial(decoder, 1).bindings == IdPairs{{1, 3}, {1, 2}}, "late shared binding precedes private one");
        Require(fixture.Packs(2, 1) && !fixture.Packs(2, 3), "only player one receives the carrier outside the PVS");
        fixture.client.clients[1].ready = false;
        Require(!fixture.Packs(2, 1), "personal visibility still requires readiness");
        fixture.client.clients[1].ready = true;
        fixture.client.clients[1].features = 0;
        Require(!fixture.Packs(2, 1), "personal visibility still requires materials support");
        fixture.client.clients[1].features = FEATURE_MATERIALS_V1;

        weapon->vars.owner = &fixture.edicts[5];
        fixture.edicts[5].vars.model_index = 1;
        fixture.Frame();
        decoder.Read();
        Require(!fixture.Packs(2, 1) && fixture.Packs(5, 1) && !fixture.Packs(5, 3), "personal grant follows the weapon box");
        Require(OnlyMaterial(decoder, 1).entity_index == 5, "recipient's binding follows the dropped weapon");
        Require(fixture.materials.SetThroughWalls(weapon, false, 1), "private disable");
        Require(fixture.materials.SetThroughWalls(weapon, true), "shared grant");
        fixture.Frame();
        decoder.Read();
        Require(!fixture.Packs(5, 1) && fixture.Packs(5, 3), "private disable takes precedence over shared grant");
        Require(decoder.clients.at(1).entities.empty(), "shared broadcast cannot bypass a private disable");
        Require(OnlyMaterial(decoder, 3).bindings == IdPairs{{1, 3}}, "outside-PVS shared recipient sees no private material");

        Require(fixture.materials.Clear(weapon, 1), "clear private visibility");
        fixture.Frame();
        decoder.Read();
        Require(fixture.Packs(5, 1) && OnlyMaterial(decoder, 1).bindings == IdPairs{{1, 3}}, "shared grant restored");
        ++fixture.edicts[5].serial_number;
        Require(fixture.materials.Bind(weapon, "preset", "extra", 3), "unrelated recipient changes a binding before packing");
        Require(!fixture.Packs(5, 1), "replacement box does not inherit the grant");
        fixture.Frame();
        decoder.Read();
        Require(decoder.clients.at(1).entities.empty(), "box reuse restores PAS delivery");
    }

    void PersonalGrantOnSharedBinding()
    {
        Fixture fixture(2);
        TransportDecoder decoder;
        cssdk::Edict* target = &fixture.edicts[3];
        g_Visible.fill(false);
        Require(fixture.materials.Bind(target, "preset", "shared"), "shared binding outside PAS");
        Require(fixture.materials.SetThroughWalls(target, true, 1), "grant outside-PVS delivery using just a shared binding");
        Require(fixture.materials.SetParam(target, "", "uOccludedAmount", 0.6f, 1), "personal fill");
        fixture.Frame();
        decoder.Read();
        Require(OnlyMaterial(decoder, 1).params.at(3) == Bits(0.6f) && !decoder.clients.count(2), "only selected player receives fill");
        Require(fixture.Packs(3, 1) && !fixture.Packs(3, 2), "shared material alone grants no extra visibility");

        g_Visible[2] = true;
        fixture.Frame();
        decoder.Read();
        Require(OnlyMaterial(decoder, 2).params.empty(), "ordinary visibility does not reveal the private fill");
        Require(fixture.materials.Unbind(target, "preset", "shared"), "remove last inherited binding");
        fixture.Frame();
        decoder.Read();
        Require(!fixture.Packs(3, 1) && decoder.clients.at(1).entities.empty(), "final unbind revokes a personal grant");
        Require(fixture.materials.Bind(target, "preset", "shared"), "rebind without a grant");
        Require(!fixture.Packs(3, 1), "rebind does not revive an expired grant");

        fixture.events.on_client_disconnected()(1);
        decoder.clients.erase(1);
        fixture.events.on_client_connecting()(ClientConnectingEvent{1, "new", "local"});
        g_Visible[1] = true;
        fixture.events.on_client_first_frame()(1);
        decoder.Read();
        Require(OnlyMaterial(decoder, 1).params.empty(), "replacement receives only shared settings");
        Require(!decoder.clients.at(1).strings.count(3), "personal parameter name stays in the old session");
    }

    void PersonalLifetime()
    {
        Fixture fixture(2);
        TransportDecoder decoder;
        cssdk::Edict* entity = &fixture.edicts[3];
        Require(fixture.materials.Bind(entity, "preset", "one", 1), "first recipient");
        Require(fixture.materials.Bind(entity, "preset", "two", 2), "second recipient");
        Require(fixture.materials.SetThroughWalls(entity, true, 1), "personal grant");
        decoder.Read();
        Require(fixture.Packs(3, 1) && !fixture.Packs(3, 2), "independent visibility for the same source");
        g_Visible[2] = false;
        fixture.Frame();
        decoder.Read();
        Require(decoder.clients.at(2).entities.empty(), "ordinary visibility exit removes private state");
        Require(fixture.materials.SetParam(entity, "", "uWear", 1.0f, 2), "edit while out of range");
        Require(g_Messages.empty(), "out-of-range update is private and deferred");
        g_Visible[2] = true;
        fixture.Frame();
        decoder.Read();
        Require(OnlyMaterial(decoder, 2).params.at(4) == Bits(1.0f), "reentry restores the private snapshot");

        fixture.events.on_client_disconnected()(1);
        decoder.clients.erase(1);
        Require(!fixture.materials.Bind(entity, "preset", "disconnected", 1), "disconnected recipient rejected");
        Require(!fixture.Packs(3, 1), "disconnect immediately revokes grant");
        fixture.events.on_client_connecting()(ClientConnectingEvent{1, "replacement", "local"});
        fixture.events.on_client_first_frame()(1);
        fixture.Frame();
        decoder.Read();
        Require(!decoder.clients.count(1) && !fixture.Packs(3, 1), "new occupant inherits no personal state");
        Require(OnlyMaterial(decoder, 2).bindings == IdPairs{{1, 3}}, "other recipient keeps their material");

        ++entity->serial_number;
        Require(fixture.materials.Bind(entity, "new", "replacement", 1), "entity slot reused");
        fixture.Frame();
        decoder.Read();
        Require(decoder.clients.at(2).entities.empty(), "reused entity loses every prior private assignment");
        Require(OnlyMaterial(decoder, 1).params.empty(), "reused entity starts without parameters");
    }

    void PersonalDisable()
    {
        Fixture fixture(2);
        g_Visible[1] = false;
        TransportDecoder decoder;
        cssdk::Edict* target = &fixture.edicts[3];
        Require(fixture.materials.Bind(target, "preset", "shared"), "shared binding");
        Require(fixture.materials.SetParam(target, "", "uOccludedAmount", 0.75f), "shared fill");
        Require(fixture.materials.SetThroughWalls(target, true), "shared grant");
        Require(fixture.materials.SetThroughWalls(target, false, 1), "personal disable on a shared binding");
        decoder.Read();
        Require(!decoder.clients.count(1), "personal disable must not publish the assignment outside PAS");
        g_Visible[1] = true;
        Require(fixture.materials.SetParam(target, "", "uOccludedAmount", 0.0f, 1), "personal zero overrides shared fill");
        fixture.Frame();
        decoder.Read();
        Require(OnlyMaterial(decoder, 1).bindings == OnlyMaterial(decoder, 2).bindings, "both clients keep the shared material");
        Require(OnlyMaterial(decoder, 1).params.at(3) == Bits(0.0f), "player one sees no fill in ordinary visibility");
        Require(OnlyMaterial(decoder, 2).params.at(3) == Bits(0.75f), "player two keeps the shared fill");
        Require(!fixture.Packs(3, 1) && fixture.Packs(3, 2), "only player two gets the outside-PVS grant");

        g_Visible.fill(false);
        fixture.Frame();
        decoder.Read();
        Require(decoder.clients.at(1).entities.empty() && !decoder.clients.at(2).entities.empty(), "personal disable restores PAS");
        Require(fixture.materials.Clear(target, 1), "clear personal settings");
        fixture.Frame();
        decoder.Read();
        Require(fixture.Packs(3, 1) && OnlyMaterial(decoder, 1).params.at(3) == Bits(0.75f), "shared grant and fill restored");
    }

    void PersonalNatives()
    {
        Fixture fixture(2);
        TransportDecoder decoder;
        std::array<cell, 64> memory{};
        AmxHeader header{};
        header.dat = sizeof(header);
        std::memcpy(memory.data(), &header, sizeof(header));
        Amx amx{};
        amx.base = reinterpret_cast<unsigned char*>(memory.data());
        cell strings[]{'p', 0, 'm', 0, 'u', 'W', 'e', 'a', 'r', 0};
        std::memcpy(amx.base + header.dat, strings, sizeof(strings));

        cell bind[]{4 * sizeof(cell), 3, 0, 2 * sizeof(cell), 1};
        Require(ncl_mat_bind(&amx, bind), "personal binding accepted");
        decoder.Read();
        Require(!decoder.clients.count(2), "another client receives no private entity or string registration");
        Require(decoder.clients.at(1).entities.at(1).bindings == IdPairs{{1, 2}}, "recipient gets private binding");

        cell param[]{5 * sizeof(cell), 3, 2 * sizeof(cell), 4 * sizeof(cell), amx::FloatToCell(0.5f), 1};
        cell all[]{4 * sizeof(cell), 3, 4 * sizeof(cell), amx::FloatToCell(0.25f), 1};
        cell walls[]{3 * sizeof(cell), 3, 1, 1};
        Require(ncl_mat_param(&amx, param) && ncl_mat_param_all(&amx, all), "personal parameters accepted");
        Require(ncl_mat_through_walls(&amx, walls), "personal visibility accepted");
        fixture.Frame();
        decoder.Read();
        const RecipientState& player = decoder.clients.at(1);
        Require(player.strings.at(3) == "m/uWear" && player.strings.at(4) == "uWear", "scoped and unscoped names received");
        Require(
            player.entities.at(1).params == std::map<uint16_t, uint32_t>{{3, Bits(0.5f)}, {4, Bits(0.25f)}},
            "personal Float cells retain their bits"
        );
        Require(!decoder.clients.count(2), "private parameters and packing leave other clients unchanged");

        Require(ncl_mat_unbind(&amx, bind), "personal binding removed");
        Require(!ncl_mat_unbind(&amx, bind), "missing personal binding rejected");
        Require(!ncl_mat_through_walls(&amx, walls), "final unbind revokes visibility");
        cell clear[]{2 * sizeof(cell), 3, 1};
        Require(ncl_mat_clear(&amx, clear), "personal clear accepted");
        decoder.Read();
        Require(player.entities.empty() && !decoder.clients.count(2), "only the recipient receives a destroy");

        for (int invalid : {INT_MIN, -3, -2, -1, 3, INT_MAX})
        {
            bind[4] = invalid;
            Require(!ncl_mat_bind(&amx, bind), "invalid recipient never becomes a broadcast");
        }
        Require(g_Messages.empty(), "invalid recipients do not publish state");

        cell incomplete_bind[]{3 * sizeof(cell), 3, 0, 2 * sizeof(cell)};
        Require(!ncl_mat_bind(&amx, incomplete_bind), "a missing recipient cell cannot turn into a broadcast");
        Require(g_Messages.empty(), "invalid argument count leaves both clients unchanged");

        bind[4] = 0;
        Require(ncl_mat_bind(&amx, bind), "zero selects a shared binding");
        decoder.Read();
        Require(player.entities.size() == 1 && decoder.clients.at(2).entities.size() == 1, "shared binding reaches both players");

        bind[4] = -1;
        param[5] = -1;
        all[4] = -1;
        walls[3] = -1;
        clear[2] = -1;
        Require(!ncl_mat_bind(&amx, bind), "negative recipient cannot replace a shared binding");
        Require(!ncl_mat_param(&amx, param), "negative recipient rejected for a scoped parameter");
        Require(!ncl_mat_param_all(&amx, all), "negative recipient rejected for a global parameter");
        Require(!ncl_mat_through_walls(&amx, walls), "negative recipient cannot enable outside-PVS delivery");
        Require(!ncl_mat_unbind(&amx, bind), "negative recipient cannot unbind a shared material");
        Require(!ncl_mat_clear(&amx, clear), "negative recipient cannot clear existing assignments");
        fixture.Frame();
        Require(g_Messages.empty(), "invalid recipients leave both players' bindings and parameters unchanged");
        Require(!fixture.Packs(3, 1) && !fixture.Packs(3, 2), "invalid recipients do not grant visibility");

        cell incomplete_clear[]{sizeof(cell), 3};
        Require(!ncl_mat_clear(&amx, incomplete_clear), "a missing recipient cannot clear every assignment");
        Require(g_Messages.empty(), "invalid clear preserves the shared assignment");
        clear[2] = 0;
        Require(ncl_mat_clear(&amx, clear), "shared clear accepted");
        decoder.Read();
        Require(player.entities.empty() && decoder.clients.at(2).entities.empty(), "shared clear reaches both players");
    }

    void NativeFloatCells()
    {
        Fixture fixture;
        std::array<cell, 64> memory{};
        AmxHeader header{};
        header.dat = sizeof(header);
        std::memcpy(memory.data(), &header, sizeof(header));
        std::array<cell, 6> name{'u', 'W', 'e', 'a', 'r', 0};
        std::memcpy(reinterpret_cast<unsigned char*>(memory.data()) + header.dat, name.data(), sizeof(name));
        Amx amx{};
        amx.base = reinterpret_cast<unsigned char*>(memory.data());
        TransportDecoder decoder;
        for (float value : {0.5f, 0.1234567f, -0.1257f, 0.0f, 1.0f})
        {
            cell params[]{4 * sizeof(cell), 2, 0, amx::FloatToCell(value), 0};
            Require(ncl_mat_param_all(&amx, params) == TRUE, "native accepts a Float-tagged material value");
            decoder.Read();
            Require(
                decoder.clients.at(1).entities.at(1).params == std::map<uint16_t, uint32_t>{{1, Bits(value)}},
                "native Float cells reach the production serializer without numeric conversion or quantization"
            );
        }
        cell integer_params[]{4 * sizeof(cell), 2, 0, 32, 0};
        Require(ncl_mat_param_all(&amx, integer_params) == TRUE, "raw integer cell is a finite denormal to the native");
        decoder.Read();
        Require(
            decoder.clients.at(1).entities.at(1).params.at(1) == 32 && Bits(1.0f) != 32,
            "integer-cell tag mismatch cannot represent full wear"
        );
    }

    void SameIdentity()
    {
        Fixture fixture;
        cssdk::Edict* entity = &fixture.edicts[2];
        Require(fixture.materials.Bind(entity, "preset", "material"), "binding accepted");
        Require(fixture.materials.SetParam(entity, "", "wear", 2.0f), "parameter accepted");
        fixture.Frame();
        Require(fixture.sync.Exists(1) && !fixture.sync.Exists(2), "same identity keeps one sync entity");
        Require(fixture.materials.Unbind(entity, "preset", "material"), "same identity retains binding");
    }
} // namespace

MaterialEntitySync& GetMaterialNclEntitySync()
{
    return *g_Materials;
}

namespace msg_ex
{
    void RegisterUserMessage(const char* name, int, UserMessageRegistration& registration)
    {
        if (g_ConflictingMessage == name)
        {
            registration = {0, true};
            return;
        }

        int id = static_cast<int>(g_MessageIds.size()) + 1;
        registration.id = g_MessageIds.emplace(name, id).first->second;
    }

    void MessageBegin(cssdk::MessageType type, int id, const float*, cssdk::Edict* recipient)
    {
        g_Messages.push_back({id, type, recipient, {}});
    }
    void MessageEnd() {}
    void WriteByte(uint8_t value)
    {
        g_Messages.back().bytes.push_back(value);
    }
    void WriteUShort(uint16_t value)
    {
        WriteByte(value & 255);
        WriteByte(value >> 8);
    }
    void WriteString(const char* value)
    {
        do
        {
            WriteByte(static_cast<uint8_t>(*value));
        } while (*value++);
    }
} // namespace msg_ex

int main(int argc, char** argv)
{
    std::map<std::string, void (*)()> scenarios{
        {"ownership-new-bind", [] { RecycledId(true, OwnershipAction::Bind); }},
        {"ownership-new-param", [] { RecycledId(true, OwnershipAction::Param); }},
        {"ownership-new-clear", [] { RecycledId(true, OwnershipAction::Clear); }},
        {"ownership-new-unbind", [] { RecycledId(true, OwnershipAction::Unbind); }},
        {"ownership-new-enable", [] { RecycledId(true, OwnershipAction::EnableVisibility); }},
        {"ownership-new-disable", [] { RecycledId(true, OwnershipAction::DisableVisibility); }},
        {"ownership-new-refresh", [] { RecycledId(true, OwnershipAction::RefreshVisibility); }},
        {"ownership-same-bind", [] { RecycledId(false, OwnershipAction::Bind); }},
        {"ownership-same-param", [] { RecycledId(false, OwnershipAction::Param); }},
        {"ownership-same-clear", [] { RecycledId(false, OwnershipAction::Clear); }},
        {"ownership-same-unbind", [] { RecycledId(false, OwnershipAction::Unbind); }},
        {"ownership-same-enable", [] { RecycledId(false, OwnershipAction::EnableVisibility); }},
        {"ownership-same-disable", [] { RecycledId(false, OwnershipAction::DisableVisibility); }},
        {"ownership-same-refresh", [] { RecycledId(false, OwnershipAction::RefreshVisibility); }},
        {"ownership-other-type", [] { RecycledId(false, OwnershipAction::Bind, true); }},
        {"repeated-preset-snapshot", RepeatedPresetSnapshot},
        {"recipient-routing", RecipientRouting},
        {"materials-only-client", MaterialsOnlyClient},
        {"recipient-compatibility", RecipientCompatibility},
        {"personal-effects", PersonalEffects},
        {"personal-visibility", PersonalVisibility},
        {"personal-shared-grant", PersonalGrantOnSharedBinding},
        {"personal-lifetime", PersonalLifetime},
        {"personal-disable", PersonalDisable},
        {"personal-natives", PersonalNatives},
        {"native-float-cells", NativeFloatCells},
        {"invalid-index", InvalidIndex},
        {"registration-boundary", RegistrationBoundary},
        {"registration-capacity", RegistrationCapacity},
        {"string-registration-conflict", StringRegistrationConflict},
        {"destroy-registration-conflict", DestroyRegistrationConflict},
        {"binding-admission", BindingAdmission},
        {"parameter-admission", ParameterAdmission},
        {"stale-unbind", StaleUnbind},
        {"unbind-admission", UnbindAdmission},
        {"sync-identity", SyncIdentity},
        {"same-identity", SameIdentity},
        {"reuse-before-bind", [] { Reuse(false, true); }},
        {"reuse-before-param", [] { Reuse(false, false); }},
        {"reuse-after-bind", [] { Reuse(true, true); }},
        {"reuse-after-param", [] { Reuse(true, false); }}
    };
    if (argc != 2 || !scenarios.count(argv[1]))
    {
        return 2;
    }
    try
    {
        scenarios.at(argv[1])();
        std::cout << "PASSED: " << argv[1] << '\n';
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAILED: " << argv[1] << ": " << error.what() << '\n';
        return 1;
    }
}
