#pragma once

#include <string>

#include "ClientFeatures.h"
#include "module_types.h"
#include "nclm_proto.h"

struct ClientAuthEvent
{
    ClientId client_id;
    std::string client_version;
    bool is_verified;
};

struct HwidReceivedEvent
{
    ClientId client_id;
    std::string hwid;
    bool valid;
};

struct PlatformReceivedEvent
{
    ClientId client_id;
    NCLM_PLATFORM platform;
};

struct ClientFeaturesEvent
{
    ClientId client_id;
    ClientFeatures features;
};
