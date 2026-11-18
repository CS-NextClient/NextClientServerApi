#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace extended_ammo
{
    using Packet = std::array<uint8_t, 20>;

    struct Recipient
    {
        bool in_server{};
        std::optional<Packet> last;
    };

    uint32_t LargeClipBit(int weapon, int clip);
    void SetInventory(Packet& packet, int player, uint32_t large_clip_mask);
    Packet BuildPacket(int player, int weapon, int clip, int primary, int secondary, const int (&reserves)[32]);
    int SelectSource(int recipient, int mode, int target, int view_target, int max_clients);
} // namespace extended_ammo
