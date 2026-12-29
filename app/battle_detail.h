// Kessen III, setting battle_detail (off by default): the detailed soldier and horse models out to a larger camera
// distance, and 96 3D-soldier slots in battle instead of 58 (docs/detail-study-2026-12-28.md). Pure logic on guest
// memory, so it can be tested alone; the hooks are in k3_overrides.cpp.
//
// The battle's figure manager keeps: a depth threshold (bucket 0..2047; nearer soldiers get the detailed model,
// the game sets 50 % = about 500 units each battle frame), the slot limit (58 in battle, 96 in cutscenes, from a
// table), and one pool of 96 slots, each with room for the 26-bone model. Both values are data words, rewritten
// by the game every frame, so changing them needs no change to the game's code.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace kessen3::detail
{
    // Offsets from the manager (a0 of the draw setup at 0x28C240). K3-ADDR-OK
    constexpr uint32_t kPoolPointers = 0x468;     // one per view
    constexpr uint32_t kView = 0x7866C;
    constexpr uint32_t kThreshold = 0x78670;
    constexpr uint32_t kLimit = 0x78674;
    constexpr uint32_t kMode = 0x78714;           // 0 = battle
    constexpr uint32_t kPoolUsed = 0x780E4;       // offset in the pool: slots taken this frame
    constexpr uint32_t kSlotBytes = 0xD60;

    constexpr uint32_t kRaisedThreshold = 1893;   // 92.5 %: about 3,000 units on the first battle's map
    constexpr uint32_t kBattleSlots = 58, kAllSlots = 96;
    // Slots drawn detailed in one picture at most. A detailed foot soldier writes about 7.5 KB of the 1 MB
    // drawing list, a simple one about 3 KB: 48 detailed + 48 simple is about 0.5 MB, and the captures' own
    // lists (ground, scenery, the rest) are at most 0.4 MB.
    constexpr uint32_t kDetailSlotCap = 48;
    constexpr uint32_t kListTripQuarters = 3;     // a picture using more than 3/4 of its list steps the option down (Guard)...
    constexpr uint32_t kBlockedPictures = 900;    // ...each step for this many pictures (about 30 s)

    inline uint32_t load32(const uint8_t *ram, uint32_t at)
    {
        uint32_t v;
        std::memcpy(&v, ram + (at & 0x1FFFFFFu), 4);
        return v;
    }
    inline void store32(uint8_t *ram, uint32_t at, uint32_t v) { std::memcpy(ram + (at & 0x1FFFFFFu), &v, 4); }
    inline uint8_t load8(const uint8_t *ram, uint32_t at) { return ram[at & 0x1FFFFFFu]; }

    // 50 % of 2047, however the runtime rounded it.
    inline bool isGamesThreshold(uint32_t t) { return t == 1023u || t == 1024u; }

    // The threshold found when it was last raised (1023 or 1024), to put back exactly.
    inline uint32_t gGamesThreshold = 1024u;

    // What a battle picture may use. When the drawing list fills, the extra detail is dropped first and the 96
    // slots are kept; only a picture that is still too big without it goes back to the game's 58.
    enum class Level { Full, SlotsOnly, Off };

    // At the draw setup of a frame. Raises the slot limit, and at Full the detail threshold too, for a battle that
    // uses the game's normal values; any other mode (cutscene, the game's own "everything detailed" camera) is left
    // alone, and values of ours that outlived their frame are put back. True: this frame is drawn with the option.
    inline bool prepare(uint8_t *ram, uint32_t mgr, Level level)
    {
        const uint32_t threshold = load32(ram, mgr + kThreshold), limit = load32(ram, mgr + kLimit);
        const bool battle = load32(ram, mgr + kMode) == 0u, raised = threshold == kRaisedThreshold;
        // The game's battle limit is 58, so 96 in a battle is ours (cutscenes set 96 themselves, in another mode).
        const bool ours = battle && (raised || isGamesThreshold(threshold)) &&
                          (limit == kBattleSlots || limit == kAllSlots);
        if (ours && level != Level::Off)
        {
            if (!raised)
                gGamesThreshold = threshold;
            store32(ram, mgr + kThreshold, level == Level::Full ? kRaisedThreshold : gGamesThreshold);
            store32(ram, mgr + kLimit, kAllSlots);
            return true;
        }
        if (raised)
            store32(ram, mgr + kThreshold, gGamesThreshold);
        if (ours && limit == kAllSlots)
            store32(ram, mgr + kLimit, kBattleSlots);
        return false;
    }

    // The step the option is on, and for how many more pictures sent.
    struct Guard
    {
        Level now = Level::Full;
        uint32_t left = 0;

        Level level() const { return now; }

        // One picture's list is about to be sent. over = it used more than the trip point; drawn = the level it was
        // built with (Off for a picture without the option). Returns the level that starts now, if it changed to a
        // lower one, else Full. Only a picture built without the extra detail can take the second step. A picture
        // still too big while the option is off renews that, the last one of the count included.
        Level sent(bool over, Level drawn)
        {
            const Level before = now;
            if (left && --left == 0)
                now = Level::Full;
            if (!over)
                return Level::Full;
            now = before == Level::Off || drawn == Level::SlotsOnly ? Level::Off : Level::SlotsOnly;
            left = kBlockedPictures;
            return now != before ? now : Level::Full;
        }
    };

    // The detailed horse's entry in the skeleton table (the game loads entry 66 + simple for a mounted soldier).
    constexpr uint32_t kDetailedHorse = 66u;

    inline bool modelAt(const uint8_t *ram, uint32_t at)
    {
        const uint32_t model = load32(ram, at);
        return model >= 0x100000u && model < 0x1FF0000u; // K3-ADDR-OK: a pointer into guest RAM
    }

    // Both detailed models of a soldier's type are loaded (skeleton and mesh tables; detailed = even entry), and for
    // a mounted soldier the detailed horse too.
    inline bool detailedModelsLoaded(const uint8_t *ram, uint32_t soldier)
    {
        if (load8(ram, soldier + 0x52) != 0x10u && !modelAt(ram, 0xEEA640u + 4u * kDetailedHorse)) // K3-ADDR-OK
            return false;
        const uint32_t type = load8(ram, soldier + 0x50), variant = load8(ram, soldier + 0x51);
        const uint32_t skeleton = load32(ram, 0x596910u + 4u * type) + 2u * variant; // K3-ADDR-OK
        const uint32_t mesh = load32(ram, 0x596980u + 4u * type) + 2u * variant;     // K3-ADDR-OK
        if (skeleton >= 188u || mesh >= 188u)
            return false;
        for (const uint32_t at : {0xEEA640u + 4u * skeleton, 0xEEA930u + 4u * mesh}) // K3-ADDR-OK
            if (!modelAt(ram, at))
                return false;
        return true;
    }

    struct Frame
    {
        uint32_t detailSlots = 0, detailSoldiers = 0, capped = 0;
    };

    // Before one soldier's 3D figures are built. simple = the model the game asks for. Returns the one to use:
    // a detailed request over the cap, or without its models, becomes simple. Counts what stays detailed.
    inline bool useSimple(const uint8_t *ram, uint32_t soldier, bool simple, Frame &frame)
    {
        const uint32_t type = load8(ram, soldier + 0x50);
        if (type == 28u) // drawn from its own six large slots; left as the game has it
            return simple;
        const bool forced = load8(ram, soldier + 0x56) == 2u; // the game insists on detail whatever is asked
        if (simple && !forced)
            return true;
        const uint32_t need = load8(ram, soldier + 0x52) != 0x10u ? 2u : 1u; // mounted: rider and horse
        if (!forced && (frame.detailSlots + need > kDetailSlotCap || !detailedModelsLoaded(ram, soldier)))
        {
            ++frame.capped;
            return true;
        }
        frame.detailSlots += need;
        ++frame.detailSoldiers;
        return false;
    }

    // Bytes written to the drawing list so far, from the game's render object: +0 base, +4 write pointer,
    // +8 size of one of its two buffers in quadwords, +0xC which one. False if the words do not fit that.
    inline bool listUsed(const uint8_t *ram, uint32_t render, uint32_t &used, uint32_t &size)
    {
        const uint32_t base = load32(ram, render), at = load32(ram, render + 4), quads = load32(ram, render + 8),
                       which = load32(ram, render + 0xC);
        if (quads == 0u || quads > 0x40000u || which > 1u)
            return false;
        size = quads * 16u;
        const uint32_t start = base + which * size;
        if (at < start)
            return false;
        used = at - start; // over size = it overflowed
        return true;
    }
}
