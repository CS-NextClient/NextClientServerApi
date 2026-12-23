#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <cssdk/common/const.h>

namespace radar
{
    using AssetIds_t = std::unordered_map<std::string_view, uint16_t>;
    using Position_t = std::array<float, 3>;
    using PlayerColor_t = std::array<int, 3>;
    using PlayerPositions_t = std::array<std::optional<Position_t>, cssdk::MAX_CLIENTS + 1>;

    struct Playback
    {
        int mode{};
        uint32_t sequence{};
    };

    struct Policy
    {
        int names{};
        float min_span{};
        float max_span{};

        bool IsValid() const;
    };

    struct Site
    {
        Position_t position{};
        std::string label;

        bool IsValid() const;
    };

    enum Follow
    {
        FollowPosition = 1,
        FollowAngles = 2
    };

    struct Sprite
    {
        std::string asset;
        Position_t position{};
        int units{};
        float width{};
        float height{};
        int layer{};
        int priority{};
        int round_only{};
        float fps{};
        int frame{};
        int entity{};
        int follow{};
        int pin_to_edge{};
        float pin_scale = 1.0f;
        Playback playback;
        int serial{};
        float yaw{};

        bool IsValid() const;
    };

    struct Cover
    {
        int red{};
        int green{};
        int blue{};
        std::string asset;
        int round_only{};
        int keep_border{};
        int alpha = 255;
        float fps{};
        int frame{};
        Playback playback;

        bool IsValid() const;
    };

    enum class Operation
    {
        Snapshot,
        Policy = 1,
        Sites = 2,
        Sprite = 3,
        RemoveSprite = 4,
        Cover = 5,
        NewRound = 8
    };

    struct Change
    {
        Operation operation{};
        int id{};
    };

    enum class Visibility
    {
        Inherit,
        Hide,
        Show
    };

    struct PlayerVisibility
    {
        Visibility marker{};
        Visibility name{};

        bool is_set() const;
    };

    struct State
    {
        Policy policy;
        int signal{};
        bool show_self{};
        std::array<std::optional<PlayerColor_t>, cssdk::MAX_CLIENTS + 1> colors;
        std::array<std::optional<PlayerColor_t>, 3> team_colors;
        bool show_enemies{};
        PlayerPositions_t player_positions;
        std::array<PlayerVisibility, cssdk::MAX_CLIENTS + 1> player_visibility{};
        bool server_sites{};
        std::unordered_map<int, Site> sites;
        std::unordered_map<int, Sprite> sprites;
        std::optional<Cover> cover;

        bool CanApply(Change change) const;
        void RestartRound();
        std::vector<uint8_t> Encode(Change change, const AssetIds_t& assets) const;
        std::vector<uint8_t> EncodeMotion(const std::vector<std::pair<int, int>>& changes, bool positions_changed) const;
    };

    bool IsFlag(int value);
} // namespace radar
