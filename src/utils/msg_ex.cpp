#include "msg_ex.h"

#include <array>
#include <cstring>
#include <memory>

#include <core/rehlds_api.h>
#include <core/strings/compare.h>
#include <easylogging++.h>

#include <metamod/engine.h>
#include <metamod/utils.h>

using namespace metamod;

namespace
{
    constexpr int kRegistrationBytes = 3 + 16; // svc_newusermsg, ID, size and the fixed-length name.
    constexpr int kUserMessageIdLimit = 256;
    constexpr uint8_t kVariableSizeByte = 0xff;

    struct PendingRegistrations
    {
        std::array<uint8_t, kUserMessageIdLimit * kRegistrationBytes> bytes;
        int size;

        PendingRegistrations()
        {
            cssdk::SizeBuf buffer{"user registrations", 0, bytes.data(), static_cast<int>(bytes.size()), 0};
            core::rehlds_api::Funcs()->send_user_reg(&buffer);
            size = buffer.cur_size;
        }
    };
} // namespace

namespace msg_ex
{
    void RegisterUserMessage(const char* name, int size, UserMessageRegistration& registration)
    {
        if (registration.name_conflict)
        {
            return;
        }

        auto conflicts = [&](const char* existing_name, int existing_id, int existing_size) {
            return existing_name && core::str::ICompare(existing_name, name) == 0 &&
                   (existing_id != registration.id || existing_size != size || std::strcmp(existing_name, name) != 0);
        };

        PendingRegistrations pending;
        bool name_conflict = false;
        for (int offset = 0; !name_conflict && offset < pending.size; offset += kRegistrationBytes)
        {
            const uint8_t* entry = pending.bytes.data() + offset;
            int pending_size = entry[2] == kVariableSizeByte ? -1 : entry[2];
            name_conflict = conflicts(reinterpret_cast<const char*>(entry + 3), entry[1], pending_size);
        }

        for (int id = static_cast<int>(cssdk::SvcMessage::StartOfUserMessages); !name_conflict && id < kUserMessageIdLimit; ++id)
        {
            int existing_size = 0;
            const char* existing_name = utils::GetUserMsgName(id, &existing_size);
            name_conflict = conflicts(existing_name, id, existing_size);
        }

        if (!name_conflict)
        {
            int existing_size = 0;
            int existing_id = utils::GetUserMsgId(name, &existing_size);
            if (existing_id)
            {
                if (existing_id == registration.id && existing_size == size)
                {
                    return;
                }
            }
            else
            {
                cssdk::EngineFunctions* engine = nullptr;
                utils::GetHookTables(&engine, nullptr, nullptr);

                // Metamod-P retains the pointer in its process-wide registry even after this module unloads.
                size_t length = std::strlen(name) + 1;
                auto registered_name = std::make_unique<char[]>(length);
                std::memcpy(registered_name.get(), name, length);

                int id = engine->reg_user_message(registered_name.get(), size);
                if (utils::GetUserMsgName(id, &existing_size) == registered_name.get())
                {
                    registered_name.release();
                }

                if (!id)
                {
                    registration.id = 0;
                    LOG(WARNING) << "Unable to register message " << name;
                    return;
                }

                // ReHLDS queues a registration only for a new ID. An older direct registration can be absent from Metamod.
                bool valid_id = id == registration.id || PendingRegistrations{}.size == pending.size + kRegistrationBytes;
                if (valid_id && utils::GetUserMsgId(name, &existing_size) == id && existing_size == size)
                {
                    registration.id = id;
                    return;
                }
            }
        }

        registration = {0, true};
        LOG(WARNING) << "User message name already reserved: " << name;
    }

    bool HasPendingUserMessageRegistrations()
    {
        return PendingRegistrations{}.size != 0;
    }

    void MessageBegin(cssdk::MessageType msg_type, int msg_id, const float* origin, cssdk::Edict* client)
    {
        engine::MessageBegin(msg_type, msg_id, origin, client);
    }

    void MessageBegin(cssdk::MessageType msg_type, int msg_id, const cssdk::Vector& origin, cssdk::Edict* client)
    {
        engine::MessageBegin(msg_type, msg_id, origin, client);
    }

    void MessageEnd()
    {
        engine::MessageEnd();
    }

    void WriteByte(uint8_t data)
    {
        engine::WriteByte(data);
    }

    void WriteShort(int16_t data)
    {
        engine::WriteShort(data);
    }

    void WriteUShort(uint16_t data)
    {
        engine::WriteShort(data);
    }

    void WriteInt(int32_t data)
    {
        engine::WriteLong(data);
    }

    void WriteUInt(uint32_t data)
    {
        engine::WriteLong(*reinterpret_cast<int32_t*>(&data));
    }

    void WriteFloat(float data)
    {
        engine::WriteLong(*reinterpret_cast<int32_t*>(&data));
    }

    void WriteCoord(float data)
    {
        engine::WriteCoord(data);
    }

    void WriteString(const char* data)
    {
        engine::WriteString(data);
    }
} // namespace msg_ex
