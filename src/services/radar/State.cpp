#include "State.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

#include <core/strings/examination.h>
#include <cssdk/common/model.h>

namespace radar
{
    namespace
    {
        constexpr size_t kMaxSites = 8;
        constexpr size_t kMaxSprites = 64;
        constexpr size_t kMaxAssetLength = cssdk::MAX_MODEL_NAME - sizeof("sprites/.spr");

        struct Writer
        {
            std::vector<uint8_t> bytes;
            const AssetIds_t& assets;

            void Byte(int value)
            {
                bytes.push_back(static_cast<uint8_t>(value));
            }

            void Word(uint16_t value)
            {
                Byte(value);
                Byte(value >> 8);
            }

            void Long(uint32_t value)
            {
                Word(static_cast<uint16_t>(value));
                Word(static_cast<uint16_t>(value >> 16));
            }

            void Float(float value)
            {
                uint32_t bits;
                std::memcpy(&bits, &value, sizeof(bits));
                Long(bits);
            }

            void Text(const std::string& value)
            {
                Byte(static_cast<int>(value.size()));
                bytes.insert(bytes.end(), value.begin(), value.end());
            }

            void Asset(const std::string& asset)
            {
                uint16_t id = asset.empty() ? 0 : assets.at(asset);

                if (id)
                {
                    Byte(255);
                    Word(id);
                    return;
                }

                Text(asset);
            }

            void Point(const Position_t& position)
            {
                for (float value : position)
                {
                    Float(value);
                }
            }

            template <size_t Size>
            void WriteColors(const std::array<std::optional<PlayerColor_t>, Size>& colors, int count)
            {
                Byte(count);

                for (size_t slot = 0; slot < colors.size(); ++slot)
                {
                    if (!colors[slot])
                    {
                        continue;
                    }

                    Byte(static_cast<int>(slot));

                    for (int channel : *colors[slot])
                    {
                        Byte(channel);
                    }
                }
            }

            void WritePlayerPositions(const PlayerPositions_t& player_positions, int count)
            {
                Byte(count);

                for (size_t slot = 1; slot < player_positions.size(); ++slot)
                {
                    if (player_positions[slot])
                    {
                        Byte(static_cast<int>(slot));
                        Point(*player_positions[slot]);
                    }
                }
            }

            void WritePolicy(const State& state)
            {
                const Policy& policy = state.policy;
                int signal = state.signal;
                bool self = state.show_self;
                int colors = CountSlots(state.colors);
                int teams = CountSlots(state.team_colors);
                int positions = CountSlots(state.player_positions);

                int overrides = static_cast<int>(
                    std::count_if(state.player_visibility.begin(), state.player_visibility.end(), [](const PlayerVisibility& entry) {
                        return entry.is_set();
                    })
                );

                Byte(policy.names | (overrides ? 128 : 0));
                Byte(
                    (policy.min_span > 0 ? 1 : 0) | (policy.max_span > 0 ? 2 : 0) | (signal << 2) | (self ? 16 : 0) | (colors ? 32 : 0) |
                    (teams ? 64 : 0) | (positions ? 128 : 0)
                );

                if (policy.min_span > 0)
                {
                    Float(policy.min_span);
                }

                if (policy.max_span > 0)
                {
                    Float(policy.max_span);
                }

                if (colors)
                {
                    WriteColors(state.colors, colors);
                }

                if (teams)
                {
                    WriteColors(state.team_colors, teams);
                }

                if (positions)
                {
                    WritePlayerPositions(state.player_positions, positions);
                }

                if (overrides)
                {
                    Byte(overrides);

                    for (size_t slot = 1; slot < state.player_visibility.size(); ++slot)
                    {
                        const PlayerVisibility& entry = state.player_visibility[slot];

                        if (entry.is_set())
                        {
                            Byte(static_cast<int>(slot));
                            Byte(static_cast<int>(entry.marker) | (static_cast<int>(entry.name) << 2));
                        }
                    }
                }
            }

            void WriteSites(const State& state)
            {
                Word(1); // Static bomb sites.
                Byte(state.server_sites);

                if (state.server_sites)
                {
                    Word(static_cast<uint16_t>(state.sites.size()));

                    for (const auto& [id, site] : state.sites)
                    {
                        Long(id);
                        Point(site.position);
                        Text(site.label);
                    }
                }
            }

            void WriteAnimation(int round_only, float fps, int frame, const Playback& playback, const Sprite* sprite = nullptr)
            {
                bool animated = fps > 0;
                bool selected = frame != 0;
                bool pin = sprite && sprite->pin_to_edge;
                bool rotate = sprite && (sprite->follow & FollowAngles);
                bool scaled = pin && sprite->pin_scale != 1.0f;

                Byte(
                    round_only | (animated ? 2 : 0) | (selected ? 4 : 0) | (pin ? 8 : 0) | (rotate ? 16 : 0) | (scaled ? 32 : 0) |
                    (playback.mode << 6)
                );

                if (animated)
                {
                    Float(fps);
                }

                if (selected)
                {
                    Word(static_cast<uint16_t>(frame));
                }

                if (rotate)
                {
                    Float(sprite->yaw);
                }

                if (scaled)
                {
                    Float(sprite->pin_scale);
                }

                if (playback.mode)
                {
                    Long(playback.sequence);
                }
            }

            void WriteSprite(int id, const Sprite& sprite)
            {
                Long(id);
                Asset(sprite.asset);
                Point(sprite.position);
                Byte(sprite.units);
                Float(sprite.width);
                Float(sprite.height);
                Byte(sprite.layer);
                Word(static_cast<uint16_t>(sprite.priority));
                WriteAnimation(sprite.round_only, sprite.fps, sprite.frame, sprite.playback, &sprite);
            }

            void WriteCover(const std::optional<Cover>& cover)
            {
                bool alpha = cover && cover->alpha != 255;
                bool border = cover && cover->keep_border;

                Byte(cover ? 1 + (border ? 1 : 0) + (alpha ? 2 : 0) : 0);

                if (cover)
                {
                    Byte(cover->red);
                    Byte(cover->green);
                    Byte(cover->blue);

                    if (alpha)
                    {
                        Byte(cover->alpha);
                    }

                    Asset(cover->asset);
                    WriteAnimation(cover->round_only, cover->asset.empty() ? 0 : cover->fps, cover->frame, cover->playback);
                }
            }

            template <typename Slots>
            static int CountSlots(const Slots& slots)
            {
                return static_cast<int>(std::count_if(slots.begin(), slots.end(), [](const auto& entry) { return entry.has_value(); }));
            }
        };

        bool IsPosition(const Position_t& position)
        {
            return std::all_of(position.begin(), position.end(), [](float value) { return std::isfinite(value); });
        }

        bool IsAsset(const std::string& asset)
        {
            return asset.size() <= kMaxAssetLength &&
                   asset.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-./") == std::string::npos &&
                   asset.find("..") == std::string::npos && asset.find("//") == std::string::npos &&
                   (asset.empty() || (asset.front() != '/' && asset.back() != '/'));
        }

        bool IsAnimation(float fps, int frame, int playback)
        {
            if (!std::isfinite(fps) || fps < 0 || frame < 0 || frame > UINT16_MAX || (frame && fps != 0))
            {
                return false;
            }

            return playback >= 0 && playback <= 2 && (!playback || fps > 0);
        }
    } // namespace

    bool IsFlag(int value)
    {
        return value == 0 || value == 1;
    }

    bool Policy::IsValid() const
    {
        return names >= 0 && names <= 2 && std::isfinite(min_span) && min_span >= 0 && std::isfinite(max_span) && max_span >= 0 &&
               (max_span == 0 || min_span <= max_span);
    }

    bool Site::IsValid() const
    {
        if (!IsPosition(position) || label.size() > 96 || label.find('\0') != std::string::npos ||
            core::str::Utf8Valid(label.c_str(), label.size()))
        {
            return false;
        }

        // Match the client's Q_UnicodeValidate after the SDK has checked the UTF-8 byte sequences.
        for (size_t i = 0; i < label.size(); ++i)
        {
            uint8_t lead = label[i];

            if (lead < 0xe0)
            {
                continue;
            }

            int trailing = lead < 0xf0 ? 2 : 3;
            uint32_t point = lead & (trailing == 2 ? 0x0f : 0x07);

            for (int j = 0; j < trailing; ++j)
            {
                point = (point << 6) | (label[++i] & 0x3f);
            }

            if (point > 0x10ffff || (point >= 0xd800 && point <= 0xdfff) || (point >= 0xfdd0 && point <= 0xfdef) ||
                (point & 0xffff) >= 0xfffe)
            {
                return false;
            }
        }

        return true;
    }

    bool Sprite::IsValid() const
    {
        if (asset.empty() || !IsAsset(asset) || !IsPosition(position))
        {
            return false;
        }

        if (!IsFlag(units) || !std::isfinite(width) || width <= 0 || !std::isfinite(height) || height <= 0)
        {
            return false;
        }

        if (!IsFlag(layer) || priority < INT16_MIN || priority > INT16_MAX || !IsFlag(round_only))
        {
            return false;
        }

        if (!IsFlag(pin_to_edge) || !std::isfinite(pin_scale) || pin_scale <= 0)
        {
            return false;
        }

        return IsAnimation(fps, frame, playback.mode) && follow >= 0 && follow <= (FollowPosition | FollowAngles) &&
               (follow ? entity > 0 : entity == 0);
    }

    bool Cover::IsValid() const
    {
        if (red < 0 || red > 255 || green < 0 || green > 255 || blue < 0 || blue > 255 || alpha < 0 || alpha > 255)
        {
            return false;
        }

        if (!IsAsset(asset) || !IsFlag(round_only) || !IsFlag(keep_border))
        {
            return false;
        }

        return IsAnimation(fps, frame, playback.mode) && ((!frame && !playback.mode) || !asset.empty());
    }

    bool PlayerVisibility::is_set() const
    {
        return marker != Visibility::Inherit || name != Visibility::Inherit;
    }

    bool State::CanApply(Change change) const
    {
        if (change.operation == Operation::Sites && change.id)
        {
            return sites.size() < kMaxSites || sites.count(change.id);
        }

        if (change.operation == Operation::Sprite)
        {
            return sprites.size() < kMaxSprites || sprites.count(change.id);
        }

        return true;
    }

    void State::RestartRound()
    {
        for (auto it = sprites.begin(); it != sprites.end();)
        {
            it = it->second.round_only ? sprites.erase(it) : std::next(it);
        }

        if (cover && cover->round_only)
        {
            cover.reset();
        }
    }

    std::vector<uint8_t> State::EncodeMotion(const std::vector<std::pair<int, int>>& changes, bool positions_changed) const
    {
        constexpr int kMotion = 6;
        constexpr int kPlayerPositions = 7;

        Writer out = {{}, {}};
        out.Word(static_cast<uint16_t>(changes.size() + positions_changed));

        for (const auto& [id, fields] : changes)
        {
            const Sprite& sprite = sprites.at(id);

            out.Byte(kMotion);
            out.Long(id);
            out.Byte(fields);

            if (fields & FollowPosition)
            {
                out.Point(sprite.position);
            }

            if (fields & FollowAngles)
            {
                out.Float(sprite.yaw);
            }
        }

        if (positions_changed)
        {
            out.Byte(kPlayerPositions);
            out.WritePlayerPositions(player_positions, Writer::CountSlots(player_positions));
        }

        return std::move(out.bytes);
    }

    std::vector<uint8_t> State::Encode(Change change, const AssetIds_t& assets) const
    {
        Writer out = {{}, assets};

        if (change.operation != Operation::Snapshot && change.operation != Operation::NewRound)
        {
            out.Word(1);
            out.Byte(static_cast<int>(change.operation));
        }

        switch (change.operation)
        {
            case Operation::Snapshot:
                out.WritePolicy(*this);
                out.Word(server_sites ? 1 : 0);

                if (server_sites)
                {
                    out.WriteSites(*this);
                }

                out.Word(static_cast<uint16_t>(sprites.size()));

                for (const auto& [id, sprite] : sprites)
                {
                    out.WriteSprite(id, sprite);
                }

                out.WriteCover(cover);
                break;

            case Operation::Policy:
                out.WritePolicy(*this);
                break;

            case Operation::Sites:
                out.WriteSites(*this);
                break;

            case Operation::Sprite:
                out.WriteSprite(change.id, sprites.at(change.id));
                break;

            case Operation::RemoveSprite:
                out.Long(change.id);
                break;

            case Operation::Cover:
                out.WriteCover(cover);
                break;

            case Operation::NewRound:
                out.Word(0);
                break;
        }

        return std::move(out.bytes);
    }
} // namespace radar
