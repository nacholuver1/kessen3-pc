// Kessen III, settings cheat_gold and cheat_god_mode (both off by default). What the hooks in k3_overrides.cpp
// write and answer. Where the values are came from the public CodeBreaker codes for SLUS-21119, decoded and
// checked against the boot ELF (docs/plan.md "Cheats"); the code here is our own.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace kessen3::cheats
{
    // The most the game itself lets a purse hold (its "add gold" function clamps there).
    constexpr uint32_t kGold = 999999u;

    // Calls of the gold reader whose result is written back as the new amount (bonus multipliers): they get the
    // real number, or the cheat's would end up in the save.
    inline bool goldReaderSeesReal(uint32_t returnAddress)
    {
        return returnAddress == 0x00400724u || returnAddress == 0x00400754u || // K3-ADDR-OK
               returnAddress == 0x00400A3Cu || returnAddress == 0x00400A68u;   // K3-ADDR-OK
    }

    // "add gold" with a negative amount is a purchase: it is dropped, so the real amount never goes down.
    inline bool goldSpend(uint32_t amount) { return static_cast<int32_t>(amount) < 0; }

    constexpr uint32_t kRamBytes = 32u * 1024u * 1024u;
    // Army entry +4: the side, 0 the player's, 1 the enemy's (seen in saved battle memory; enemy numbers can be
    // below 22, so the public code's rule by unit number also kept enemies full).
    constexpr uint32_t kPlayerSide = 0u;
    constexpr float kSoldierStrength = 1000.0f; // the public code's value
    constexpr uint32_t kMaxMembers = 256u;    // anything longer is not the list this was written for

    inline bool readWord(const uint8_t *ram, uint32_t at, uint32_t &out)
    {
        if (at == 0u || (at & 3u) != 0u || at > kRamBytes - 4u)
            return false;
        std::memcpy(&out, ram + at, 4u);
        return true;
    }

    // A unit's army entry (+0x14 = its member list: +4 count, +8 array of member pointers). Every living member
    // (+0x5C zero, strength at +0x6C at least 1) gets full strength, before the game adds them up. Returns how many.
    inline uint32_t fillMembers(uint8_t *ram, uint32_t armyEntry)
    {
        uint32_t side = 0, list = 0, count = 0, array = 0, filled = 0;
        // Each base is checked before an offset is added to it, so a bad pointer cannot wrap round to low memory.
        if (!armyEntry || armyEntry > kRamBytes - 0x18u || !readWord(ram, armyEntry + 4u, side) || side != kPlayerSide ||
            !readWord(ram, armyEntry + 0x14u, list) || !list ||
            list > kRamBytes - 0xCu || !readWord(ram, list + 4u, count) || !readWord(ram, list + 8u, array) ||
            count > kMaxMembers || !array || array > kRamBytes - 4u * count)
            return 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            uint32_t member = 0, skip = 0, bits = 0;
            if (!readWord(ram, array + 4u * i, member) || !member || member > kRamBytes - 0x70u || !readWord(ram, member + 0x5Cu, skip) || skip ||
                !readWord(ram, member + 0x6Cu, bits))
                continue;
            float strength;
            std::memcpy(&strength, &bits, sizeof(strength));
            if (!(strength >= 1.0f) || !std::isfinite(strength))
                continue; // fallen stay fallen
            std::memcpy(ram + member + 0x6Cu, &kSoldierStrength, sizeof(kSoldierStrength));
            ++filled;
        }
        return filled;
    }

    // The officer's life in the hands-on fights: two words the public code holds at 4095. Written only while both
    // already hold a live value in range, so nothing else that uses this memory is touched.
    constexpr uint32_t kLifeAt = 0x00ED4EFCu; // K3-ADDR-OK
    constexpr uint32_t kLife = 0x0FFFu;

    inline bool fillLife(uint8_t *ram)
    {
        uint32_t a = 0, b = 0;
        if (!readWord(ram, kLifeAt, a) || !readWord(ram, kLifeAt + 4u, b) || a == 0u || b == 0u || a > kLife || b > kLife)
            return false;
        std::memcpy(ram + kLifeAt, &kLife, 4u);
        std::memcpy(ram + kLifeAt + 4u, &kLife, 4u);
        return true;
    }
}
