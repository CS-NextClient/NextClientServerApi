#pragma once
#include <kangaru/kangaru.hpp>
#include <sigslot/signal.hpp>

#include "server_events/ServerEventsManager.h"
#include "utils/msg_ex.h"

class Miscellaneous : public sigslot::observer
{
    msg_ex::UserMessageRegistration message_set_fov_ex_;
    msg_ex::UserMessageRegistration message_invert_mouse_;

public:
    explicit Miscellaneous(ServerEventsManager& server_events_manager);

    void ClientSetFOV(ClientId client, int fov, float lerp_time);
    void ClientInvertMouse(ClientId client, bool invert_pitch, bool invert_yaw);

private:
    void ServerActivatedHandler(ServerActivatedEvent event);
};

struct MiscellaneousService : kgr::single_service<Miscellaneous, kgr::dependency<ServerEventsManagerService>>
{};
