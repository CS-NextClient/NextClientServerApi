#include "Miscellaneous.h"

#include <metamod/engine.h>
#include <core/type_conversion.h>

#include "utils/msg_ex.h"

using namespace metamod;
using namespace core;
using namespace msg_ex;

Miscellaneous::Miscellaneous(ServerEventsManager& server_events_manager)
{
    server_events_manager.on_server_activated().connect(&Miscellaneous::ServerActivatedHandler, this);
}

void Miscellaneous::ClientSetFOV(ClientId client, int fov, float lerp_time)
{
    if (!message_set_fov_ex_.id)
    {
        return;
    }

    MessageBegin(cssdk::MessageType::One, message_set_fov_ex_.id, nullptr, type_conversion::EdictByIndex(client));
    WriteByte(fov & 0xFF);
    WriteFloat(lerp_time);
    MessageEnd();
}

void Miscellaneous::ClientInvertMouse(ClientId client, bool invert_pitch, bool invert_yaw)
{
    if (!message_invert_mouse_.id)
    {
        return;
    }

    MessageBegin(cssdk::MessageType::One, message_invert_mouse_.id, nullptr, type_conversion::EdictByIndex(client));
    WriteByte(static_cast<uint8_t>(invert_pitch) | static_cast<uint8_t>(invert_yaw) << 1);
    MessageEnd();
}

void Miscellaneous::ServerActivatedHandler(ServerActivatedEvent event)
{
    RegisterUserMessage("SetFOVEx", -1, message_set_fov_ex_);
    RegisterUserMessage("InvertMouse", -1, message_invert_mouse_);
}
