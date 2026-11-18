#include "extended_ammo_state.h"

#include <algorithm>

namespace
{
    constexpr int kMaxCount = 999999;

    bool IsHudWeapon(int id)
    {
        return id > 0 && id <= 30;
    }

    void WriteUint32(extended_ammo::Packet& packet, int offset, uint32_t bits)
    {
        for (int byte = 0; byte < 4; ++byte)
        {
            packet[offset + byte] = static_cast<uint8_t>(bits >> (8 * byte));
        }
    }
} // namespace

namespace extended_ammo
{
    uint32_t LargeClipBit(int weapon, int clip)
    {
        return IsHudWeapon(weapon) && clip > 127 ? uint32_t{1} << weapon : 0;
    }

    void SetInventory(Packet& packet, int player, uint32_t large_clip_mask)
    {
        packet[0] = static_cast<uint8_t>(player);
        WriteUint32(packet, 16, large_clip_mask);
    }

    Packet BuildPacket(int player, int weapon, int clip, int primary, int secondary, const int (&reserves)[32])
    {
        if (!IsHudWeapon(weapon))
        {
            return {};
        }

        const auto ammo_type = [](int type) -> uint8_t {
            return type > 0 && type < 32 ? static_cast<uint8_t>(type) : 0;
        };
        Packet packet = {static_cast<uint8_t>(player), static_cast<uint8_t>(weapon), ammo_type(primary), ammo_type(secondary)};
        WriteUint32(packet, 4, static_cast<uint32_t>(std::clamp(clip, -1, kMaxCount)));
        WriteUint32(packet, 8, packet[2] ? std::clamp(reserves[packet[2]], 0, kMaxCount) : 0);
        WriteUint32(packet, 12, packet[3] ? std::clamp(reserves[packet[3]], 0, kMaxCount) : 0);

        return packet;
    }

    int SelectSource(int recipient, int mode, int target, int view_target, int max_clients)
    {
        if (mode == 0)
        {
            return recipient;
        }

        return mode == 4 && target == view_target && target > 0 && target <= max_clients ? target : 0;
    }
} // namespace extended_ammo
