#pragma once

#include <optional>
#include <string_view>

struct ClientFeatures
{
    bool materials_v1{};
    bool advanced_radar_v1{};

    static std::optional<ClientFeatures> Parse(std::string_view payload);
};
