#pragma once
#include <bitset>
#include <unordered_map>

#include <cssdk/common/const.h>

#include "VisibilityReference.h"
#include "FieldValue.h"
#include "../type_resolver.h"

namespace ncl_entity
{
    struct SyncedEntity
    {
        uint8_t type_id{};
        uint16_t entity_id{};
        edict_t* bound_edict{};
        VisibilityReference visibility_ref{};
        std::unordered_map<uint16_t, FieldValue> field_cache{};
        int last_serialnumber{};
        int visibility_ref_serial{};
        std::unordered_map<uint16_t, FieldValue> pending_deltas{};

        // A private record replaces the shared record for its recipient, including outside the PAS.
        int recipient{};
        std::bitset<cssdk::MAX_CLIENTS + 1> private_recipients;
    };
} // namespace ncl_entity
