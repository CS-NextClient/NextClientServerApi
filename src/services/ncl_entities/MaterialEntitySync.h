#pragma once
#include <bitset>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <cssdk/common/const.h>
#include <cssdk/common/entity_state.h>
#include <kangaru/kangaru.hpp>
#include <sigslot/signal.hpp>

#include "EntitySync.h"
#include "MaterialVisibilityPolicy.h"
#include "services/StringRegistry.h"
#include "services/server_events/ServerEventsManager.h"

// What a server has dressed an entity in.
//
// A type of its own rather than a field of the weapon: wearing a material is not a property
// of being a weapon, and the client that draws them knows only entity indices. Anything with
// an edict can wear one.
//
// Nothing announces the presets. A binding names the file its material comes from, and the
// client reads that file the first time it needs it; delivering the file is ncl_upload_file's
// job and nothing else's.
class MaterialEntitySync : public sigslot::observer
{
private:
    using Binding = std::pair<uint16_t, uint16_t>;

    struct Assignment
    {
        uint16_t sync_id{};
        std::vector<Binding> materials;
        std::unordered_map<uint16_t, float> params;
        std::optional<bool> through_walls;

        bool is_empty() const;
    };

    struct Source
    {
        int serial{};
        std::unordered_map<ClientId, Assignment> assignments;

        const Assignment* Shared() const;
        bool HasBinding(ClientId recipient) const;
        bool AllowsThroughWalls(ClientId recipient) const;
        std::vector<Binding> Bindings(ClientId recipient) const;
        std::vector<std::pair<uint16_t, float>> Parameters(ClientId recipient) const;
    };

    StringRegistry& string_registry_;
    EntitySync& entity_sync_;
    INextClientInfo& next_client_info_;
    MaterialVisibilityPolicy visibility_;
    std::unordered_map<int, Source> sources_;
    std::bitset<cssdk::MAX_CLIENTS + 1> connected_;

private:
    static MaterialEntitySync* instance_;

public:
    explicit MaterialEntitySync(
        ServerEventsManager& server_events_manager,
        StringRegistry& string_registry,
        EntitySync& entity_sync,
        INextClientInfo& next_client_info
    );
    ~MaterialEntitySync();
    bool SetThroughWalls(cssdk::Edict* entity, bool enabled, ClientId recipient = 0);
    bool Bind(cssdk::Edict* entity, const std::string& preset, const std::string& material, ClientId recipient = 0);
    bool Unbind(cssdk::Edict* entity, const std::string& preset, const std::string& material, ClientId recipient = 0);
    bool Clear(cssdk::Edict* entity, ClientId recipient = 0);
    bool SetParam(cssdk::Edict* entity, const std::string& texture, const std::string& name, float value, ClientId recipient = 0);

private:
    void ServerActivatedHandler(ServerActivatedEvent event);
    void ClientConnectingHandler(ClientConnectingEvent event);
    void ClientDisconnectedHandler(ClientId client);
    bool IsValidRecipient(ClientId recipient) const;
    bool IsCurrent(const Source& source, cssdk::Edict* entity, ClientId recipient) const;
    Source* Ensure(cssdk::Edict* entity, ClientId recipient);
    void RemoveAssignment(cssdk::Edict* entity, Source& source, ClientId client);
    void ReleaseUnusedAssignments(cssdk::Edict* entity, Source& source);
    void UpdateBindings(cssdk::Edict* entity, Source& source, ClientId recipient);
    void UpdateAnchors(cssdk::Edict* entity, Source& source);
    void RefreshDestination(int index, Source& source);
    void RefreshVisibility();
    bool CheckRecipient(cssdk::Edict* host) const;
    bool AllowsThroughWalls(int index, ClientId client) const;

private:
    static cssdk::qboolean PackPre(cssdk::EntityState*, int, cssdk::Edict*, cssdk::Edict*, int, cssdk::qboolean, unsigned char*);
    static cssdk::qboolean PackPost(cssdk::EntityState*, int, cssdk::Edict*, cssdk::Edict*, int, cssdk::qboolean, unsigned char*);
    static cssdk::qboolean VisibilityPre(cssdk::Edict*, unsigned char*);
};

struct MaterialNclEntitySyncService
    : kgr::single_service<
          MaterialEntitySync,
          kgr::dependency<ServerEventsManagerService, StringRegistryService, EntitySyncService, INextClientInfoService>>
{};
