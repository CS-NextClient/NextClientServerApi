#include "MaterialEntitySync.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

#include <easylogging++.h>
#include <metamod/api.h>
#include <metamod/gamedll_hooks.h>
#include <metamod/engine_hooks.h>

#include <core/type_conversion.h>

#include "services/INextClientAPI.h"

using namespace ncl_entity;
using namespace core;

namespace
{
    constexpr uint8_t kMaterialTypeId = static_cast<uint8_t>(EntityTypeId::Material);

    // The order of this list is the order the fields are written when an entity is created,
    // so it has to match the client's declaration exactly.
    constexpr uint16_t kFieldEntityIndex = 1u << 0;
    constexpr uint16_t kFieldMaterials = 1u << 1;
    constexpr uint16_t kFieldParams = 1u << 2;

    // Separates the texture from the parameter in an instance key. Safe because a studio
    // texture name is a file name without a path.
    constexpr char kParamScopeSeparator = '/';

    template <class T>
    bool Contains(const std::vector<T>& values, const T& value)
    {
        return std::find(values.begin(), values.end(), value) != values.end();
    }

    // How far an owner chain is followed. A carried weapon is one hop from the player and a
    // packed one is one hop from the box; a longer chain is a mod doing something this cannot
    // guess at, and a cycle must not be walked forever.
    constexpr int kMaxOwnerHops = 4;

    // The client keys a binding on the entity whose model the engine is drawing, and an edict
    // the engine never sends is drawn by nobody: a carried weapon is EF_NO_DRAW with no model
    // index, and what the player sees is the owner's own model - the view model and the
    // attached p_ model both come out under the player's index, and a dropped weapon is drawn
    // by the box that packed it. So the index reported is the nearest owner that is actually
    // drawn, which is the edict itself for everything else.
    //
    // Read every frame through BOUND_EDICT tracking, so picking a weapon up and dropping it
    // moves the binding across with no plugin involved.
    edict_t* ResolveDrawnEntity(edict_t* edict)
    {
        edict_t* drawn = edict;

        for (int hop = 0; hop < kMaxOwnerHops; hop++)
        {
            if (drawn == nullptr || drawn->free)
            {
                return nullptr;
            }

            bool invisible = (drawn->vars.effects & cssdk::EF_NO_DRAW) != 0 || drawn->vars.model_index == 0;

            if (!invisible || drawn->vars.owner == nullptr || drawn->vars.owner == drawn)
            {
                break;
            }

            drawn = drawn->vars.owner;
        }

        return drawn != nullptr && !drawn->free ? drawn : nullptr;
    }

    uint32_t EntityIndexGetter(edict_t* edict)
    {
        edict_t* drawn = ResolveDrawnEntity(edict);
        return type_conversion::IndexOfEntity(drawn != nullptr ? drawn : edict);
    }
} // namespace

MaterialEntitySync::MaterialEntitySync(
    ServerEventsManager& server_events_manager,
    StringRegistry& string_registry,
    EntitySync& entity_sync,
    INextClientInfo& next_client_info
) :
    string_registry_(string_registry),
    entity_sync_(entity_sync),
    next_client_info_(next_client_info)
{
    server_events_manager.on_client_connecting().connect(&MaterialEntitySync::ClientConnectingHandler, this);
    server_events_manager.on_client_disconnected().connect(&MaterialEntitySync::ClientDisconnectedHandler, this);
    server_events_manager.on_server_activated().connect(&MaterialEntitySync::ServerActivatedHandler, this);
    server_events_manager.on_frame().connect(&MaterialEntitySync::RefreshVisibility, this);
    assert(instance_ == nullptr);
    instance_ = this;
    metamod::gamedll::HookAddToFullPack(PackPre, false);
    metamod::gamedll::HookAddToFullPack(PackPost, true);
    metamod::engine::HookCheckVisibility(VisibilityPre, false);
}

bool MaterialEntitySync::Assignment::is_empty() const
{
    return materials.empty() && params.empty() && !through_walls.has_value();
}

const MaterialEntitySync::Assignment* MaterialEntitySync::Source::Shared() const
{
    auto shared = assignments.find(0);
    return shared == assignments.end() ? nullptr : &shared->second;
}

bool MaterialEntitySync::Source::HasBinding(ClientId recipient) const
{
    const Assignment& current = assignments.at(recipient);
    if (!current.materials.empty())
    {
        return true;
    }

    const Assignment* shared = Shared();
    return recipient && shared && !shared->materials.empty();
}

bool MaterialEntitySync::Source::AllowsThroughWalls(ClientId recipient) const
{
    const Assignment& current = assignments.at(recipient);
    if (current.through_walls.has_value())
    {
        return *current.through_walls;
    }

    const Assignment* shared = Shared();
    return shared && shared->through_walls.value_or(false);
}

std::vector<MaterialEntitySync::Binding> MaterialEntitySync::Source::Bindings(ClientId recipient) const
{
    const Assignment& current = assignments.at(recipient);
    const Assignment* shared = Shared();
    if (!recipient || !shared)
    {
        return current.materials;
    }

    // Later bindings win on the same texture. Keep a repeated pair at its personal position.
    std::vector<Binding> result;
    for (const auto& pair : shared->materials)
    {
        if (!Contains(current.materials, pair))
        {
            result.push_back(pair);
        }
    }
    result.insert(result.end(), current.materials.begin(), current.materials.end());
    return result;
}

std::vector<std::pair<uint16_t, float>> MaterialEntitySync::Source::Parameters(ClientId recipient) const
{
    const Assignment& current = assignments.at(recipient);
    std::vector<std::pair<uint16_t, float>> result(current.params.begin(), current.params.end());
    const Assignment* shared = Shared();
    if (recipient && shared)
    {
        for (const auto& pair : shared->params)
        {
            if (!current.params.count(pair.first))
            {
                result.push_back(pair);
            }
        }
    }

    return result;
}

void MaterialEntitySync::ClientConnectingHandler(ClientConnectingEvent event)
{
    if (connected_[event.client_id])
    {
        ClientDisconnectedHandler(event.client_id);
    }
    connected_[event.client_id] = true;
}

void MaterialEntitySync::ClientDisconnectedHandler(ClientId client)
{
    for (auto it = sources_.begin(); it != sources_.end();)
    {
        auto current = it++;
        cssdk::Edict* entity = type_conversion::EdictByIndex(current->first);
        if (current->first == client)
        {
            Clear(entity);
        }
        else if (current->second.assignments.count(client))
        {
            Clear(entity, client);
        }
    }
    connected_[client] = false;
}

bool MaterialEntitySync::IsValidRecipient(ClientId recipient) const
{
    if (recipient == 0 || (recipient > 0 && recipient <= cssdk::MAX_CLIENTS && connected_[recipient]))
    {
        return true;
    }

    LOG(ERROR) << "invalid or disconnected material recipient " << recipient;
    return false;
}

bool MaterialEntitySync::IsCurrent(const Source& source, cssdk::Edict* entity, ClientId recipient) const
{
    auto it = source.assignments.find(recipient);
    return it != source.assignments.end() && source.serial == entity->serial_number &&
           entity_sync_.IsBoundTo(it->second.sync_id, kMaterialTypeId, entity, source.serial, recipient);
}

MaterialEntitySync::Source* MaterialEntitySync::Ensure(cssdk::Edict* entity, ClientId recipient, std::optional<bool> through_walls)
{
    int index = type_conversion::IndexOfEntity(entity);
    Source& source = sources_[index];
    RefreshDestination(index, source);
    if (IsCurrent(source, entity, recipient))
    {
        return &source;
    }

    if (source.serial != entity->serial_number)
    {
        visibility_.Disable(index);
        source = Source{};
        source.serial = entity->serial_number;
    }

    Assignment& assignment = source.assignments[recipient];
    // Create can deliver immediately, so the first anchor must include the personal override.
    assignment.through_walls = through_walls;
    std::unordered_map<uint16_t, FieldValue> fields;
    fields.emplace(kFieldMaterials, source.Bindings(recipient));
    fields.emplace(kFieldParams, source.Parameters(recipient));
    VisibilityReference anchor =
        source.AllowsThroughWalls(recipient) ? VisibilityReference::Broadcast() : VisibilityReference::BindEdictPAS(entity);
    assignment.sync_id = entity_sync_.Create(kMaterialTypeId, entity, std::move(fields), anchor, recipient);
    if (!assignment.sync_id)
    {
        source.assignments.erase(recipient);
        return nullptr;
    }

    return &source;
}

void MaterialEntitySync::UpdateBindings(cssdk::Edict* entity, Source& source, ClientId recipient)
{
    for (auto& [client, assignment] : source.assignments)
    {
        if ((recipient && client != recipient) || !IsCurrent(source, entity, client))
        {
            continue;
        }

        if (!source.HasBinding(client))
        {
            assignment.through_walls.reset();
        }

        entity_sync_.Update(assignment.sync_id, kFieldMaterials, source.Bindings(client));
    }

    ReleaseUnusedAssignments(entity, source);
    UpdateAnchors(entity, source);
}

bool MaterialEntitySync::Bind(cssdk::Edict* entity, const std::string& preset, const std::string& material, ClientId recipient)
{
    if (!entity || entity->free || !IsValidRecipient(recipient) || !StringRegistry::IsRegistrable(preset) ||
        !StringRegistry::IsRegistrable(material))
    {
        return false;
    }

    Binding pair{string_registry_.GetOrRegister(preset), string_registry_.GetOrRegister(material)};
    if (!pair.first || !pair.second)
    {
        return false;
    }

    Source* source = Ensure(entity, recipient);
    if (!source)
    {
        return false;
    }

    std::vector<Binding>& materials = source->assignments.at(recipient).materials;
    if (!Contains(materials, pair))
    {
        materials.push_back(pair);
        UpdateBindings(entity, *source, recipient);
    }
    return true;
}

bool MaterialEntitySync::Unbind(cssdk::Edict* entity, const std::string& preset, const std::string& material, ClientId recipient)
{
    if (!entity || entity->free || !IsValidRecipient(recipient) || !StringRegistry::IsRegistrable(preset) ||
        !StringRegistry::IsRegistrable(material))
    {
        return false;
    }

    auto it = sources_.find(type_conversion::IndexOfEntity(entity));
    if (it == sources_.end() || !IsCurrent(it->second, entity, recipient))
    {
        return false;
    }

    Source& source = it->second;
    Binding pair{string_registry_.FindId(preset), string_registry_.FindId(material)};
    std::vector<Binding>& materials = source.assignments.at(recipient).materials;
    auto found = std::find(materials.begin(), materials.end(), pair);
    if (found == materials.end())
    {
        return false;
    }

    materials.erase(found);
    UpdateBindings(entity, source, recipient);
    return true;
}

void MaterialEntitySync::RemoveAssignment(cssdk::Edict* entity, Source& source, ClientId client)
{
    uint16_t id = source.assignments.at(client).sync_id;
    if (entity_sync_.IsBoundTo(id, kMaterialTypeId, entity, source.serial, client))
    {
        entity_sync_.Destroy(id);
    }
    source.assignments.erase(client);
}

void MaterialEntitySync::ReleaseUnusedAssignments(cssdk::Edict* entity, Source& source)
{
    for (auto it = source.assignments.begin(); it != source.assignments.end();)
    {
        auto current = it++;
        if (current->first && current->second.is_empty())
        {
            RemoveAssignment(entity, source, current->first);
        }
    }
}

bool MaterialEntitySync::Clear(cssdk::Edict* entity, ClientId recipient)
{
    if (!entity || !IsValidRecipient(recipient))
    {
        return false;
    }

    int index = type_conversion::IndexOfEntity(entity);
    auto it = sources_.find(index);
    if (it == sources_.end())
    {
        return true;
    }

    Source& source = it->second;
    if (recipient)
    {
        if (!source.assignments.count(recipient))
        {
            return true;
        }
        RemoveAssignment(entity, source, recipient);
    }
    else
    {
        while (!source.assignments.empty())
        {
            RemoveAssignment(entity, source, source.assignments.begin()->first);
        }
    }

    if (source.assignments.empty())
    {
        visibility_.Disable(index);
        sources_.erase(it);
    }
    else if (source.serial == entity->serial_number && !entity->free)
    {
        UpdateAnchors(entity, source);
    }
    return true;
}

bool MaterialEntitySync::SetParam(
    cssdk::Edict* entity,
    const std::string& texture,
    const std::string& name,
    float value,
    ClientId recipient
)
{
    if (!entity || entity->free || !IsValidRecipient(recipient) || !std::isfinite(value) || name.empty())
    {
        return false;
    }

    std::string key = texture.empty() ? name : texture + kParamScopeSeparator + name;
    if (!StringRegistry::IsRegistrable(key))
    {
        return false;
    }

    uint16_t key_id = string_registry_.GetOrRegister(key);
    if (!key_id)
    {
        return false;
    }

    Source* source = Ensure(entity, recipient);
    if (!source)
    {
        return false;
    }

    Assignment& assignment = source->assignments.at(recipient);
    auto previous = assignment.params.find(key_id);
    if (previous != assignment.params.end() && std::memcmp(&previous->second, &value, sizeof(value)) == 0)
    {
        return true;
    }

    assignment.params[key_id] = value;
    ArrayStringIdFloatPairsDelta delta;
    delta.added.emplace_back(key_id, value);
    if (!recipient)
    {
        for (const auto& [client, personal] : source->assignments)
        {
            if (client && !personal.params.count(key_id) && IsCurrent(*source, entity, client))
            {
                entity_sync_.Update(personal.sync_id, kFieldParams, delta);
            }
        }
    }

    entity_sync_.Update(assignment.sync_id, kFieldParams, std::move(delta));
    return true;
}

void MaterialEntitySync::ServerActivatedHandler(ServerActivatedEvent event)
{
    visibility_.Clear();
    sources_.clear();
    connected_.reset();

    static EntityTypeDescriptor material_type;

    material_type.type_id = kMaterialTypeId;
    material_type.fields = {
        {kFieldEntityIndex, FieldType::UINT, FieldTracking::BOUND_EDICT, EntityIndexGetter},
        {kFieldMaterials, FieldType::ARRAY_STRING_ID_PAIRS_DELTA, FieldTracking::MANUAL, nullptr},
        {kFieldParams, FieldType::ARRAY_STRING_ID_FLOAT_PAIRS_DELTA, FieldTracking::MANUAL, nullptr},
    };

    entity_sync_.RegisterType(material_type);
}

MaterialEntitySync* MaterialEntitySync::instance_{};

MaterialEntitySync::~MaterialEntitySync()
{
    metamod::gamedll::HookAddToFullPack(nullptr, false);
    metamod::gamedll::HookAddToFullPack(nullptr, true);
    metamod::engine::HookCheckVisibility(nullptr, false);
    instance_ = nullptr;
    visibility_.Clear();
}

bool MaterialEntitySync::SetThroughWalls(cssdk::Edict* entity, bool enabled, ClientId recipient)
{
    if (!entity || entity->free || !IsValidRecipient(recipient))
    {
        return false;
    }

    int index = type_conversion::IndexOfEntity(entity);
    auto it = sources_.find(index);
    if (it == sources_.end())
    {
        return !enabled;
    }

    Source& source = it->second;
    RefreshDestination(index, source);
    ClientId existing = source.assignments.count(recipient) ? recipient : 0;
    if (!IsCurrent(source, entity, existing) || !source.HasBinding(existing))
    {
        return !enabled;
    }

    cssdk::Edict* drawn = enabled ? ResolveDrawnEntity(entity) : nullptr;
    if (enabled && !drawn)
    {
        return false;
    }

    if (existing == recipient)
    {
        source.assignments.at(recipient).through_walls = enabled;
    }
    else if (!Ensure(entity, recipient, enabled))
    {
        return false;
    }

    if (enabled)
    {
        visibility_.Enable({index, source.serial}, {type_conversion::IndexOfEntity(drawn), drawn->serial_number}, true);
    }

    UpdateAnchors(entity, source);
    return true;
}

void MaterialEntitySync::UpdateAnchors(cssdk::Edict* entity, Source& source)
{
    bool active = false;
    for (const auto& [client, assignment] : source.assignments)
    {
        if (!IsCurrent(source, entity, client))
        {
            continue;
        }

        bool enabled = source.AllowsThroughWalls(client);
        active |= enabled;
        entity_sync_.SetAnchor(assignment.sync_id, enabled ? VisibilityReference::Broadcast() : VisibilityReference::BindEdictPAS(entity));
    }

    if (!active)
    {
        visibility_.Disable(type_conversion::IndexOfEntity(entity));
    }
}

void MaterialEntitySync::RefreshDestination(int index, Source& source)
{
    if (!visibility_.ContainsSource(index))
    {
        return;
    }

    cssdk::Edict* entity = type_conversion::EdictByIndex(index);
    if (entity->free || source.serial != entity->serial_number)
    {
        visibility_.Disable(index);
        return;
    }

    cssdk::Edict* drawn = ResolveDrawnEntity(entity);
    MaterialEntityIdentity destination =
        drawn ? MaterialEntityIdentity{type_conversion::IndexOfEntity(drawn), drawn->serial_number} : MaterialEntityIdentity{};
    if (!visibility_.Update({index, source.serial}, destination, drawn != nullptr))
    {
        for (auto& [client, assignment] : source.assignments)
        {
            assignment.through_walls.reset();
        }
        UpdateAnchors(entity, source);
    }
}

void MaterialEntitySync::RefreshVisibility()
{
    if (visibility_.is_empty())
    {
        return;
    }

    for (auto& [index, source] : sources_)
    {
        RefreshDestination(index, source);
    }
}

bool MaterialEntitySync::AllowsThroughWalls(int index, ClientId client) const
{
    const Source& source = sources_.at(index);
    ClientId scope = source.assignments.count(client) ? client : 0;
    cssdk::Edict* entity = type_conversion::EdictByIndex(index);
    return IsCurrent(source, entity, scope) && source.AllowsThroughWalls(scope);
}

bool MaterialEntitySync::CheckRecipient(cssdk::Edict* host) const
{
    if (host == nullptr || host->free)
    {
        return false;
    }
    int client = type_conversion::IndexOfEntity(host);

    return connected_[client] && next_client_info_.IsClientReady(client) &&
           (next_client_info_.GetSupportedFeatures(client) & FEATURE_MATERIALS_V1);
}

cssdk::qboolean MaterialEntitySync::PackPre(
    cssdk::EntityState* /*state*/,
    int /*index*/,
    cssdk::Edict* entity,
    cssdk::Edict* host,
    int /*host_flags*/,
    cssdk::qboolean /*player*/,
    unsigned char* /*visibility_set*/
)
{
    instance_->RefreshVisibility();
    instance_->visibility_.BeginPack(
        {type_conversion::IndexOfEntity(entity), entity->serial_number},
        {type_conversion::IndexOfEntity(host), host->serial_number},
        !instance_->visibility_.is_empty() && instance_->CheckRecipient(host)
    );
    RETURN_META_VALUE(metamod::Result::Ignored, 0);
}

cssdk::qboolean MaterialEntitySync::PackPost(cssdk::EntityState*, int, cssdk::Edict*, cssdk::Edict*, int, cssdk::qboolean, unsigned char*)
{
    instance_->visibility_.EndPack();
    RETURN_META_VALUE(metamod::Result::Ignored, 0);
}

cssdk::qboolean MaterialEntitySync::VisibilityPre(cssdk::Edict* entity, unsigned char*)
{
    instance_->RefreshVisibility();
    MaterialEntityIdentity identity = instance_->visibility_.get_host();
    if (identity.index > 0)
    {
        cssdk::Edict* host = type_conversion::EdictByIndex(identity.index);
        if (instance_->CheckRecipient(host) && !entity->free &&
            instance_->visibility_.Check(
                {type_conversion::IndexOfEntity(entity), entity->serial_number},
                {identity.index, host->serial_number},
                [client = identity.index](int index) { return instance_->AllowsThroughWalls(index, client); }
            ))
        {
            RETURN_META_VALUE(metamod::Result::Supercede, 1);
        }
    }
    RETURN_META_VALUE(metamod::Result::Ignored, 0);
}
