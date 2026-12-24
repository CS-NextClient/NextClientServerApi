#include "ClientFeatures.h"

std::optional<ClientFeatures> ClientFeatures::Parse(std::string_view payload)
{
    ClientFeatures features;

    while (!payload.empty())
    {
        size_t end = payload.find('\0');

        if (end == std::string_view::npos || end == 0)
        {
            return std::nullopt;
        }

        std::string_view name = payload.substr(0, end);

        if (name == "advanced_radar_v1")
        {
            features.advanced_radar_v1 = true;
        }
        else if (name == "materials_v1")
        {
            features.materials_v1 = true;
        }

        payload.remove_prefix(end + 1);
    }

    return features;
}
