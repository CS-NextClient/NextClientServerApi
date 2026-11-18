#include <array>
#include <cstdlib>
#include <iostream>

#include "services/extended_ammo_state.h"

namespace
{
    void Require(bool condition, const char* description)
    {
        if (!condition)
        {
            std::cerr << description << '\n';
            std::exit(EXIT_FAILURE);
        }
    }
} // namespace

int main()
{
    using namespace extended_ammo;
    Require(
        LargeClipBit(1, 128) == 2 && LargeClipBit(30, 255) == 0x40000000 && !LargeClipBit(28, 127) && !LargeClipBit(0, 256) &&
            !LargeClipBit(31, 999999),
        "large clip mask uses only HUD weapon bits 1 through 30"
    );
    Packet inventory{};
    SetInventory(inventory, 2, 0x40020102);
    Require(
        inventory == Packet{2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 1, 2, 0x40},
        "inventory-only snapshot carries its owner and the little-endian mask"
    );
    int reserves[32]{};
    reserves[3] = 654321;
    reserves[8] = 1000000;
    Packet full = BuildPacket(2, 28, 999999, 3, 8, reserves);
    Require(full == Packet{2, 28, 3, 8, 0x3f, 0x42, 0x0f, 0, 0xf1, 0xfb, 9, 0, 0x3f, 0x42, 0x0f, 0}, "full snapshot wire bytes");
    Require(
        BuildPacket(2, 28, -1, -1, 32, reserves) == Packet{2, 28, 0, 0, 255, 255, 255, 255},
        "clipless weapon and absent or out-of-range ammo"
    );
    Require(BuildPacket(2, 99, 0, 1, 0, reserves) == Packet{}, "unsupported HUD weapon resets the view");
    for (int count : {0, 127, 128, 255, 256, 511, 512, 999, 1000, 999999})
    {
        reserves[3] = count;
        Packet p = BuildPacket(2, 28, count, 3, 0, reserves);
        for (int offset : {4, 8})
        {
            Require(
                (p[offset] | p[offset + 1] << 8 | p[offset + 2] << 16) == count && p[offset + 3] == 0,
                "clip and reserve retain all boundary values"
            );
        }
    }
    Require(SelectSource(1, 0, 3, 2, 4) == 1, "ordinary player sees own weapon");
    Require(SelectSource(1, 4, 2, 2, 4) == 2 && SelectSource(3, 4, 4, 4, 4) == 4, "independent observers");
    Require(SelectSource(1, 4, 2, 3, 4) == 0 && SelectSource(1, 4, 0, 3, 4) == 0, "GameDLL target must match the selected view");
    for (int mode : {1, 2, 3, 5, 6})
    {
        Require(SelectSource(1, mode, 2, 2, 4) == 0, "other observer modes reset the view");
    }
}
