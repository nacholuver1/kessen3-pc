// Kessen III (SLUS-21119) runtime overrides, stage 1: NONE. Registers the boot ELF's identity so the runtime
// knows this program, and keeps the small switches the shared platform files call (idle skip, aspect, stats).
// The hook tables are in app/k3_override_tables.inc and are empty.
#include "kessen2_overrides.h"

#include "battle_detail.h"
#include "cheats.h"
#include "game_overrides.h"
#include "ground_order.h"
#include "player.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_stubs.h"
#include "soft_shadow.h"
#include "view_distance.h"
#include "wide2d.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

void ps2SetDisplayAspect(float aspect); // fork, ps2_runtime.cpp

namespace
{
    std::atomic<bool> g_idleSkip{true};
    std::atomic<float> g_xScale{1.0f};
    float g_aspect = 4.0f / 3.0f;

    // Widescreen (Hor+), off unless --aspect / "aspect" asks for wider than 4:3 (docs/widescreen.md).
    // The game's one perspective builder writes (projection x scale) whose X scale has a numerator of 1.0, then
    // multiplies further matrices onto it from the left. Those leave a column scale in place, so multiplying
    // column 0 of its output by k is the same as that numerator being k. The function can leave early at its
    // two inner calls (scheduler checkpoint) and resume through other table slots; column 0 is already written
    // then and the rest multiplies from the left, so this still scales exactly once.
    constexpr uint32_t kProjectionBuilder = 0x0015BDB0u; // K3-ADDR-OK: perspective builder
    // The whole builder as the boot ELF has it (0x15BDB0..0x15BFE0), FNV-1a: any other code stays 4:3. K3-ADDR-OK
    constexpr uint32_t kProjectionEnd = 0x0015BFE0u; // K3-ADDR-OK
    constexpr uint32_t kProjectionHash = 0x79AFC55Eu;
    bool g_widescreenInstalled = false;
    PS2Runtime::RecompiledFunction g_projectionOriginal = nullptr;

    void projectionBuilder(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t matrix = getRegU32(ctx, 4);
        g_projectionOriginal(rdram, ctx, runtime);
        uint8_t *p = getMemPtr(rdram, matrix);
        if (!p)
            return;
        float column[4];
        std::memcpy(column, p, sizeof(column));
        const float k = g_xScale.load(std::memory_order_relaxed), before = column[0];
        for (float &v : column)
            v = FPU_MUL_S(v, k);
        std::memcpy(p, column, sizeof(column));
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true))
            std::cout << "[kessen3] widescreen: first projection scaled, m00 " << before << " -> " << column[0] << std::endl;
    }

    bool codeMatches(PS2Runtime &runtime, uint32_t begin, uint32_t end, uint32_t expected)
    {
        const uint8_t *p = getMemPtr(runtime.memory().getRDRAM(), begin);
        if (!p)
            return false;
        uint32_t hash = 0x811C9DC5u;
        for (uint32_t n = 0; n < end - begin; ++n)
            hash = (hash ^ p[n]) * 0x01000193u;
        return hash == expected;
    }

    void installWidescreen(PS2Runtime &runtime)
    {
        const float k = g_xScale.load();
        if (!(k < 1.0f))
            return; // 4:3: nothing is touched
        const bool match = codeMatches(runtime, kProjectionBuilder, kProjectionEnd, kProjectionHash);
        g_projectionOriginal = match && runtime.hasFunction(kProjectionBuilder) ? runtime.lookupFunction(kProjectionBuilder) : nullptr;
        const bool ok = g_projectionOriginal && runtime.replaceFunction(kProjectionBuilder, projectionBuilder);
        std::cout << "[kessen3] widescreen: aspect " << g_aspect << ", projection X scale " << k << " at 0x15BDB0: " // K3-ADDR-OK
                  << (ok ? "installed" : match ? "FAILED" : "NOT installed (code does not match)") << std::endl;
        g_widescreenInstalled = ok;
    }

    bool switchedOn(const char *name)
    {
        const char *v = std::getenv(name);
        return v && std::strcmp(v, "1") == 0;
    }

    // Widescreen only: the ground cell builder stops at 128 visible blocks, and the list ends with blocks near the
    // camera, so the near ground went missing (docs/plan.md "Blue ground"). Over the limit, give up the farthest
    // blocks instead. The set and count stay (the game clears its marks from this list next frame).
    constexpr uint32_t kGroundCells = 0x00296A70u;     // K3-ADDR-OK: a0 = terrain, a1 = list slot; s2 = camera
    constexpr uint32_t kGroundCellsEnd = 0x002979A0u;  // K3-ADDR-OK
    constexpr uint32_t kGroundCellsHash = 0x5600552Cu; // FNV-1a of the boot ELF's function
    PS2Runtime::RecompiledFunction g_groundOriginal = nullptr;

    // A guest range as one host block, or null when it wraps or crosses the end of RAM or the scratchpad.
    uint8_t *guestRange(uint8_t *rdram, uint32_t addr, uint32_t bytes)
    {
        uint8_t *first = getMemPtr(rdram, addr), *last = getMemPtr(rdram, addr + bytes - 1u);
        return first && last && reinterpret_cast<uintptr_t>(last) - reinterpret_cast<uintptr_t>(first) == bytes - 1u ? first : nullptr;
    }

    // At most one line a second: how many blocks, and the distances that show the camera and the choice are sane.
    // Game thread only.
    void logGroundOrder(const uint8_t *entries, uint32_t count, float camX, float camZ)
    {
        static std::chrono::steady_clock::time_point next{};
        const auto now = std::chrono::steady_clock::now();
        if (now < next)
            return;
        next = now + std::chrono::seconds(1);
        float nearest = 1e30f, kept = 0.0f, moved = 1e30f;
        for (uint32_t i = 0; i < count; ++i)
        {
            int16_t b[2];
            std::memcpy(b, entries + 4u * i, sizeof(b));
            const float d = std::hypot((b[0] + 0.5f) * 2000.0f - camX, (b[1] + 0.5f) * 2000.0f - camZ);
            nearest = std::min(nearest, d);
            if (i < 128u)
                kept = std::max(kept, d);
            else
                moved = std::min(moved, d);
        }
        const auto unix = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        std::cout << "[kessen3] ground order: t=" << unix << " blocks=" << count << " nearest=" << nearest
                  << " kept_max=" << kept << " moved_min=" << moved << std::endl;
    }

    void groundCells(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t terrain = getRegU32(ctx, 4), slot = getRegU32(ctx, 5), camera = getRegU32(ctx, 18);
        const uint32_t list = terrain + 0x109008u + slot * 16396u; // K3-ADDR-OK: offset inside the terrain object
        const uint8_t *cam = guestRange(rdram, camera, 12u);
        const uint8_t *countAt = slot < 2u ? guestRange(rdram, list + 0x4008u, 4u) : nullptr;
        if (cam && countAt)
        {
            float x, z;
            uint32_t count;
            std::memcpy(&x, cam, sizeof(x));
            std::memcpy(&z, cam + 8, sizeof(z));
            std::memcpy(&count, countAt, sizeof(count));
            // 64 x 64 blocks exist; anything else is not the list this was written for.
            uint8_t *entries = count > 128u && count <= 4096u ? guestRange(rdram, list + 8u, count * 4u) : nullptr;
            if (entries && std::isfinite(x) && std::isfinite(z) && kessen3::nearestFirst(entries, count, 128u, x, z))
            {
                logGroundOrder(entries, count, x, z);
            }
        }
        g_groundOriginal(rdram, ctx, runtime);
    }

    void installGroundOrder(PS2Runtime &runtime)
    {
        if (!g_widescreenInstalled)
            return; // 4:3 lists stay under the limit: nothing is touched
        if (const char *v = std::getenv("K3_GROUND_ORDER"); v && std::strcmp(v, "0") == 0) // on at widescreen
        {
            std::cout << "[kessen3] ground order off (K3_GROUND_ORDER=0)" << std::endl;
            return;
        }
        const bool match = codeMatches(runtime, kGroundCells, kGroundCellsEnd, kGroundCellsHash);
        g_groundOriginal = match && runtime.hasFunction(kGroundCells) ? runtime.lookupFunction(kGroundCells) : nullptr;
        const bool ok = g_groundOriginal && runtime.replaceFunction(kGroundCells, groundCells);
        std::cout << "[kessen3] ground order at 0x296A70: " // K3-ADDR-OK
                  << (ok ? "installed" : match ? "FAILED" : "NOT installed (code does not match)") << std::endl;
    }

    // Battle detail (setting battle_detail, app/battle_detail.h). Hooks only when asked for, and only all together.
    // The draw setup can be preempted and resumed elsewhere, so the two values are written into guest RAM before
    // it runs, never swapped back around the call: every later part of the frame reads the same ones.
    struct Hooked
    {
        uint32_t address, end, hash;
        PS2Runtime::RecompiledFunction replacement, original;
    };

    struct DetailState // game thread only
    {
        bool drawing = false; // this frame runs with the option
        uint32_t mgr = 0;
        kessen3::detail::Level level = kessen3::detail::Level::Off; // of the frame being built
        kessen3::detail::Guard guard;
        kessen3::detail::Frame frame;
        // since the last log line
        uint32_t frames = 0, maxSoldiers = 0, maxDetailSlots = 0, maxSlots = 0, maxList = 0, maxCapped = 0, plain = 0;
        std::chrono::steady_clock::time_point next{};
        bool said = false;
    } g_detail;

    void detailSetup(uint8_t *, R5900Context *, PS2Runtime *);
    void detailSoldier(uint8_t *, R5900Context *, PS2Runtime *);
    void detailFlipA(uint8_t *, R5900Context *, PS2Runtime *);
    void detailFlipB(uint8_t *, R5900Context *, PS2Runtime *);
    Hooked g_detailHooks[] = {
        {0x0028C240u, 0x0028C3F8u, 0x06BFEA40u, detailSetup, nullptr},   // K3-ADDR-OK: figure draw setup, a0 = manager
        {0x0028C550u, 0x0028CCACu, 0x1A7BE205u, detailSoldier, nullptr}, // K3-ADDR-OK: one soldier, a1; a2 = simple model
        {0x0013C7E0u, 0x0013C8BCu, 0x91452B60u, detailFlipA, nullptr},   // K3-ADDR-OK: drawing list sent, a0 = render object
        {0x0013C8C0u, 0x0013CC1Cu, 0x4E6D59F2u, detailFlipB, nullptr},   // K3-ADDR-OK: the other sender
    };

    void detailSetup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t mgr = getRegU32(ctx, 4);
        if (ctx->pc == g_detailHooks[0].address && guestRange(rdram, mgr, 0x78720u))
        {
            g_detail.mgr = mgr;
            g_detail.level = g_detail.guard.level();
            g_detail.drawing = kessen3::detail::prepare(rdram, mgr, g_detail.level);
            if (g_detail.drawing && !g_detail.said)
            {
                g_detail.said = true;
                std::cout << "[kessen3] battle detail: acting (first battle frame, 96 slots, detail threshold "
                          << kessen3::detail::load32(rdram, mgr + kessen3::detail::kThreshold) << ")" << std::endl;
            }
        }
        g_detailHooks[0].original(rdram, ctx, runtime);
    }

    void detailSoldier(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t soldier = getRegU32(ctx, 5);
        if (ctx->pc == g_detailHooks[1].address && g_detail.drawing && getRegU32(ctx, 4) == g_detail.mgr &&
            guestRange(rdram, soldier, 0x90u))
        {
            const bool simple = getRegU32(ctx, 6) != 0u;
            const bool use = kessen3::detail::useSimple(rdram, soldier, simple, g_detail.frame);
            if (use != simple)
                ctx->r[6] = _mm_set_epi64x(0, use ? 1 : 0);
        }
        g_detailHooks[1].original(rdram, ctx, runtime);
    }

    // Before the list is sent: what this frame used of it, and of the slots.
    void detailFrameEnd(uint8_t *rdram, uint32_t render)
    {
        using namespace kessen3::detail;
        DetailState &d = g_detail;
        uint32_t used = 0, size = 0;
        if (!guestRange(rdram, render, 0x10u) || !listUsed(rdram, render, used, size))
            used = size = 0;
        d.maxList = std::max(d.maxList, used);
        const Level step = d.guard.sent(size && used > size / 4u * kListTripQuarters, d.drawing ? d.level : Level::Off);
        if (step != Level::Full)
            std::cout << "[kessen3] battle detail: " << (step == Level::Off ? "OFF" : "extra detail off, 96 slots kept,")
                      << " for " << kBlockedPictures << " pictures, drawing list " << used / 1024u << " of "
                      << size / 1024u << " KB" << std::endl;
        if (d.drawing)
        {
            d.drawing = false;
            const uint32_t pool = load32(rdram, d.mgr + kPoolPointers + 4u * (load32(rdram, d.mgr + kView) & 1u));
            const uint32_t slots = guestRange(rdram, pool, 0x780ECu) ? load32(rdram, pool + kPoolUsed) : 0u;
            ++d.frames;
            d.plain += d.level == Level::SlotsOnly ? 1u : 0u;
            d.maxSlots = std::max(d.maxSlots, slots);
            d.maxSoldiers = std::max(d.maxSoldiers, d.frame.detailSoldiers);
            d.maxDetailSlots = std::max(d.maxDetailSlots, d.frame.detailSlots);
            d.maxCapped = std::max(d.maxCapped, d.frame.capped);
        }
        d.frame = {}; // the cap is per picture: however often it was set up, the count ends here
        const auto now = std::chrono::steady_clock::now();
        if (!d.frames || now < d.next)
            return;
        d.next = now + std::chrono::seconds(5);
        const auto unix = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        std::cout << "[kessen3] battle detail: t=" << unix << " frames=" << d.frames << " detailed_soldiers_max=" << d.maxSoldiers
                  << " detailed_slots_max=" << d.maxDetailSlots << " slots_used_max=" << d.maxSlots << "/96 capped_max=" << d.maxCapped
                  << " list_kb_max=" << d.maxList / 1024u << " frames_without_extra_detail=" << d.plain << std::endl;
        d.frames = d.maxSoldiers = d.maxDetailSlots = d.maxSlots = d.maxList = d.maxCapped = d.plain = 0;
    }

    void detailFlipA(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == g_detailHooks[2].address)
            detailFrameEnd(rdram, getRegU32(ctx, 4));
        g_detailHooks[2].original(rdram, ctx, runtime);
    }

    void detailFlipB(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == g_detailHooks[3].address)
            detailFrameEnd(rdram, getRegU32(ctx, 4));
        g_detailHooks[3].original(rdram, ctx, runtime);
    }

    void installBattleDetail(PS2Runtime &runtime)
    {
        if (!switchedOn("K3_BATTLE_DETAIL")) // setting battle_detail
            return;
        bool ok = true;
        for (Hooked &h : g_detailHooks)
        {
            h.original = codeMatches(runtime, h.address, h.end, h.hash) && runtime.hasFunction(h.address)
                             ? runtime.lookupFunction(h.address)
                             : nullptr;
            ok = ok && h.original;
        }
        size_t installed = 0;
        for (Hooked &h : g_detailHooks)
        {
            ok = ok && runtime.replaceFunction(h.address, h.replacement);
            installed += ok ? 1 : 0;
        }
        if (!ok) // all or none: the raised values without the cap and the frame end would be unguarded
            for (size_t i = 0; i < installed; ++i)
                runtime.replaceFunction(g_detailHooks[i].address, g_detailHooks[i].original);
        std::cout << "[kessen3] battle detail: " << (ok ? "installed" : "NOT installed (code does not match)") << std::endl;
    }

    // Soft shadows (setting soft_shadows, app/soft_shadow.h): the blob and its size are put in place each time the
    // game sets up its shadow drawing, so a reload of the texture is covered.
    constexpr uint32_t kShadowSetup = 0x00290290u;     // K3-ADDR-OK
    constexpr uint32_t kShadowSetupEnd = 0x002904B8u;  // K3-ADDR-OK
    constexpr uint32_t kShadowSetupHash = 0x5D83100Fu; // FNV-1a of the boot ELF's function
    PS2Runtime::RecompiledFunction g_shadowOriginal = nullptr;

    void shadowSetup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == kShadowSetup)
        {
            static uint32_t ourHash = 0;
            static bool saidBlob = false, saidOther = false;
            const kessen3::shadow::Result r = kessen3::shadow::writeBlob(rdram, ourHash);
            const bool sizes = r != kessen3::shadow::Result::NotTheBlob && kessen3::shadow::writeSizes(rdram);
            if (r == kessen3::shadow::Result::Written && !saidBlob)
            {
                saidBlob = true;
                std::cout << "[kessen3] soft shadows: acting (blob replaced, larger size " << (sizes ? "set" : "NOT set") << ")" << std::endl;
            }
            if (r == kessen3::shadow::Result::NotTheBlob)
                kessen3::shadow::restoreSizes(rdram); // another texture there: not our larger patch under it
            if (r == kessen3::shadow::Result::NotTheBlob && !saidOther)
            {
                saidOther = true;
                std::cout << "[kessen3] soft shadows: the shadow texture is not the expected one; left as it is" << std::endl;
            }
        }
        g_shadowOriginal(rdram, ctx, runtime);
    }

    void installSoftShadows(PS2Runtime &runtime)
    {
        if (!switchedOn("K3_SOFT_SHADOWS")) // setting soft_shadows
            return;
        const bool match = codeMatches(runtime, kShadowSetup, kShadowSetupEnd, kShadowSetupHash);
        g_shadowOriginal = match && runtime.hasFunction(kShadowSetup) ? runtime.lookupFunction(kShadowSetup) : nullptr;
        const bool ok = g_shadowOriginal && runtime.replaceFunction(kShadowSetup, shadowSetup);
        std::cout << "[kessen3] soft shadows: " << (ok ? "installed" : match ? "FAILED" : "NOT installed (code does not match)") << std::endl;
    }

    // View distance (setting view_distance, app/view_distance.h). The game's reader of its per-map table is a leaf
    // (no calls, so it cannot be preempted part-way) and returns the distance in f0.
    constexpr uint32_t kFarReader = 0x00293E90u;     // K3-ADDR-OK
    constexpr uint32_t kFarReaderEnd = 0x00293EE0u;  // K3-ADDR-OK
    constexpr uint32_t kFarReaderHash = 0xAEC36761u; // FNV-1a of the boot ELF's function
    PS2Runtime::RecompiledFunction g_farOriginal = nullptr;

    void farReader(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t mapAt = getRegU32(ctx, 28) - 32516u; // the map number the reader uses
        g_farOriginal(rdram, ctx, runtime);
        const float game = ctx->f[0], used = kessen3::fartherView(game);
        ctx->f[0] = used;
        static uint32_t saidMap = ~0u;
        static float saidGame = 0.0f;
        const uint8_t *p = getMemPtr(rdram, mapAt);
        uint32_t map = 0;
        if (p)
            std::memcpy(&map, p, sizeof(map));
        if (map != saidMap || game != saidGame) // game thread only
        {
            saidMap = map;
            saidGame = game;
            std::cout << "[kessen3] view distance: map " << map << " far " << game << " -> " << used << std::endl;
        }
    }

    void installViewDistance(PS2Runtime &runtime)
    {
        if (!switchedOn("K3_VIEW_DISTANCE")) // setting view_distance
            return;
        const bool match = codeMatches(runtime, kFarReader, kFarReaderEnd, kFarReaderHash);
        g_farOriginal = match && runtime.hasFunction(kFarReader) ? runtime.lookupFunction(kFarReader) : nullptr;
        const bool ok = g_farOriginal && runtime.replaceFunction(kFarReader, farReader);
        std::cout << "[kessen3] view distance: " << (ok ? "installed" : match ? "FAILED" : "NOT installed (code does not match)") << std::endl;
    }

    // Cheats (settings cheat_gold, cheat_god_mode; app/cheats.h). Gold: the reader answers the game's maximum and
    // purchases are dropped, so the real amount stays in the save. God mode: a unit's soldiers are filled when the
    // unit update looks up its army entry, and the officer's life once a picture in the hands-on fights.
    constexpr uint32_t kGoldRead = 0x00188B50u;    // K3-ADDR-OK: a0 = purse
    constexpr uint32_t kGoldAdd = 0x00188B00u;     // K3-ADDR-OK: a0 = purse, a1 = signed amount
    constexpr uint32_t kArmyLookup = 0x001BC150u;  // K3-ADDR-OK: returns the army entry
    constexpr uint32_t kArmyLookupFromUpdate = 0x001EE2BCu; // K3-ADDR-OK: its return in the unit update; s2 = unit
    PS2Runtime::RecompiledFunction g_goldReadOriginal = nullptr, g_goldAddOriginal = nullptr, g_armyOriginal = nullptr;
    PS2Runtime::RecompiledFunction g_lifeFlipA = nullptr, g_lifeFlipB = nullptr;

    void goldRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc != kGoldRead || kessen3::cheats::goldReaderSeesReal(getRegU32(ctx, 31)))
        {
            g_goldReadOriginal(rdram, ctx, runtime);
            return;
        }
        ctx->r[2] = _mm_set_epi64x(0, kessen3::cheats::kGold);
        ctx->pc = getRegU32(ctx, 31);
    }

    void goldAdd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc != kGoldAdd || !kessen3::cheats::goldSpend(getRegU32(ctx, 5)))
        {
            g_goldAddOriginal(rdram, ctx, runtime);
            return;
        }
        ctx->pc = getRegU32(ctx, 31);
    }

    void armyLookup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const bool fromUpdate = ctx->pc == kArmyLookup && getRegU32(ctx, 31) == kArmyLookupFromUpdate;
        const uint32_t unit = getRegU32(ctx, 18);
        g_armyOriginal(rdram, ctx, runtime);
        if (!fromUpdate || ctx->pc != kArmyLookupFromUpdate)
            return;
        const uint8_t *p = guestRange(rdram, unit + 4u, 2u);
        uint16_t number = 0xFFFFu;
        if (p)
            std::memcpy(&number, p, sizeof(number));
        if (kessen3::cheats::fillMembers(rdram, getRegU32(ctx, 2))) // the player's side only
        {
            static bool said[256] = {}; // game thread only; one line per unit number
            if (number < 256u && !said[number])
            {
                said[number] = true;
                std::cout << "[kessen3] god mode: acting on troops (unit " << number << ")" << std::endl;
            }
        }
    }

    void fillOfficerLife(uint8_t *rdram)
    {
        static bool said = false; // game thread only
        if (kessen3::cheats::fillLife(rdram) && !said)
        {
            said = true;
            std::cout << "[kessen3] god mode: acting on officer life" << std::endl;
        }
    }

    void lifeFlipA(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == 0x0013C7E0u) // K3-ADDR-OK: once a picture, not on a resumption
            fillOfficerLife(rdram);
        g_lifeFlipA(rdram, ctx, runtime);
    }

    void lifeFlipB(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == 0x0013C8C0u) // K3-ADDR-OK: once a picture, not on a resumption
            fillOfficerLife(rdram);
        g_lifeFlipB(rdram, ctx, runtime);
    }

    // The function now at an address, when the boot ELF's code there is the one the hook was written for.
    PS2Runtime::RecompiledFunction hookable(PS2Runtime &runtime, uint32_t begin, uint32_t end, uint32_t hash)
    {
        return codeMatches(runtime, begin, end, hash) && runtime.hasFunction(begin) ? runtime.lookupFunction(begin) : nullptr;
    }

    void installCheatGold(PS2Runtime &runtime)
    {
        if (!switchedOn("K3_CHEAT_GOLD")) // setting cheat_gold
            return;
        g_goldReadOriginal = hookable(runtime, kGoldRead, 0x00188B58u, 0x577292BAu); // K3-ADDR-OK
        g_goldAddOriginal = hookable(runtime, kGoldAdd, 0x00188B38u, 0x38B87852u);   // K3-ADDR-OK
        bool ok = g_goldReadOriginal && g_goldAddOriginal && runtime.replaceFunction(kGoldAdd, goldAdd);
        if (ok && !runtime.replaceFunction(kGoldRead, goldRead))
        {
            runtime.replaceFunction(kGoldAdd, g_goldAddOriginal); // both or neither
            ok = false;
        }
        std::cout << "[kessen3] cheat gold: " << (ok ? "installed" : "NOT installed (code does not match)") << std::endl;
    }

    // After installBattleDetail: the two picture senders may already be hooked, and are chained.
    void installCheatGodMode(PS2Runtime &runtime)
    {
        if (!switchedOn("K3_CHEAT_GOD_MODE")) // setting cheat_god_mode
            return;
        g_armyOriginal = hookable(runtime, kArmyLookup, 0x001BC1A8u, 0x79AF8F97u); // K3-ADDR-OK
        const bool troops = g_armyOriginal && runtime.replaceFunction(kArmyLookup, armyLookup);
        std::cout << "[kessen3] god mode troops: " << (troops ? "installed" : "NOT installed (code does not match)") << std::endl;
        g_lifeFlipA = hookable(runtime, 0x0013C7E0u, 0x0013C8BCu, 0x91452B60u); // K3-ADDR-OK
        g_lifeFlipB = hookable(runtime, 0x0013C8C0u, 0x0013CC1Cu, 0x4E6D59F2u); // K3-ADDR-OK
        bool life = g_lifeFlipA && g_lifeFlipB && runtime.replaceFunction(0x0013C7E0u, lifeFlipA); // K3-ADDR-OK
        if (life && !runtime.replaceFunction(0x0013C8C0u, lifeFlipB)) // K3-ADDR-OK
        {
            runtime.replaceFunction(0x0013C7E0u, g_lifeFlipA); // K3-ADDR-OK: both or neither
            life = false;
        }
        std::cout << "[kessen3] god mode officer life: " << (life ? "installed" : "NOT installed (code does not match)") << std::endl;
    }

    struct Override
    {
        uint32_t address;
        PS2Runtime::RecompiledFunction replacement;
    };
    // Overrides are added only with the run evidence that found the need (docs/plan.md). Three so far, plus the
    // two widescreen ones above, battle detail, soft shadows, view distance and the two cheats (only when asked for).
    constexpr size_t kOverrideCount = 16; // call sites: as before plus the cheats' (gold 3 with rollback, god mode 3)
    static_assert(kOverrideCount == 16, "update this count and docs/plan.md when adding an override");

    // sceCdReadDvdDualInfo (libcdvd 3.0, the game's own copy; address in applyKessen3): an S-command RPC to the CDVD module,
    // which the host does not run, so the game's retry loop bound 0x80000593 forever (run 3, 2026-12-21: game thread
    // parked in the bind-retry loop, "Libcdvd bind err S cmd"). Its only caller (the disc-type check after sceCdMmode)
    // keeps the two results on its own stack and retries until the return value is non-zero (static reading, not yet observed). Answer truthfully: dual-layer, layer 1 starts after layer 0.
    void cdReadDvdDualInfo(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        const uint32_t onDual = getRegU32(ctx, 4), layer1Start = getRegU32(ctx, 5);
        if (uint8_t *p = getMemPtr(rdram, onDual))
            *reinterpret_cast<uint32_t *>(p) = 1u;
        if (uint8_t *p = getMemPtr(rdram, layer1Start))
            *reinterpret_cast<uint32_t *>(p) = 2072976u; // layer-1 start LSN = layer 0 size = the ISO9660 volume size in the disc's PVD (measured; the disc is 4,154,944 sectors, dual layer)
        ctx->r[2] = _mm_set_epi64x(0, 1); // success
        ctx->pc = getRegU32(ctx, 31);
    }

    // sceCdStandby (the analyser's name for the game's libcdvd 3.0 copy at the address in applyKessen3): the game's disc check
    // loops `do r = sceCdStandby(); while (r != 0)` (run 4, 2026-12-21: game thread parked at the loop). The game's own
    // code returns 0 when the drive is already ready (NcmdDiskReady == 6) and the host's shared stub returns 1 always
    // ("command issued"), so the loop never ended. With no drive to wait for the answer is "ready": 0.
    void cdStandby(uint8_t *, R5900Context *ctx, PS2Runtime *)
    {
        ctx->r[2] = _mm_setzero_si128();
        ctx->pc = getRegU32(ctx, 31);
    }

    // sceSifFreeSysMemory, the game's own libkernel copy. The IOP heap's init and allocate calls are the fork's host
    // stand-ins, so the game's own "heap started" word stays -1 and this copy returns without freeing anything (also
    // behind sceSifFreeIopHeap). In three RAM dumps of the silent scene after New Game the word was -1 and the voice
    // buffer pointer 0 (docs/plan.md "VOICES"; which allocation fails is inferred). Same fix as Kessen II.
    // The other users of that word are not overridden: the two QueryMem calls the game makes discard their answers,
    // and the rest have no direct caller (static reading).
    constexpr uint32_t kIopHeapFree = 0x00118708u;    // K3-ADDR-OK: sceSifFreeSysMemory
    constexpr uint32_t kIopHeapFreeEnd = 0x00118780u; // K3-ADDR-OK
    constexpr uint32_t kIopHeapFreeHash = 0xF0660A9Cu; // FNV-1a of the boot ELF's function

    void installIopHeapFree(PS2Runtime &runtime)
    {
        const bool match = codeMatches(runtime, kIopHeapFree, kIopHeapFreeEnd, kIopHeapFreeHash);
        const bool ok = match && runtime.replaceFunction(kIopHeapFree, ps2_stubs::sceSifFreeSysMemory);
        std::cout << "[kessen3] override sceSifFreeSysMemory 0x118708 (host IOP heap): " // K3-ADDR-OK
                  << (ok ? "installed" : match ? "FAILED" : "NOT installed (code does not match)") << std::endl;
    }

    void applyKessen3(PS2Runtime &runtime)
    {
        std::cout << "[kessen3] override sceCdStandby 0x1225B0: " // K3-ADDR-OK: libcdvd copy
                  << (runtime.replaceFunction(0x001225B0u, cdStandby) ? "installed" : "FAILED") << std::endl; // K3-ADDR-OK
        std::cout << "[kessen3] boot ELF recognised (SLUS_211.19); override sceCdReadDvdDualInfo 0x1227D0: " // K3-ADDR-OK: libcdvd copy
                  << (runtime.replaceFunction(0x001227D0u, cdReadDvdDualInfo) ? "installed" : "FAILED") << std::endl; // K3-ADDR-OK
        installIopHeapFree(runtime);
        installWidescreen(runtime);
        installGroundOrder(runtime);
        installBattleDetail(runtime);
        installSoftShadows(runtime);
        installViewDistance(runtime);
        installCheatGold(runtime);
        installCheatGodMode(runtime);
    }
}

// CRC32 0: the fork then matches on name and entry only (the SHA-256 of the boot ELF is the identity that counts).
PS2_REGISTER_GAME_OVERRIDE("Kessen III (SLUS-21119)", "SLUS_211.19", 0x00100008u, 0u, applyKessen3) // K3-ADDR-OK: this game's ELF entry

namespace kessen2
{
    void setIdleSkip(bool enabled) { g_idleSkip.store(enabled); }

    void setAspect(float aspect)
    {
        if (!std::isfinite(aspect) || aspect <= 0.0f)
            aspect = 4.0f / 3.0f;
        g_aspect = aspect;
        g_xScale.store((4.0f / 3.0f) / aspect);
        ps2SetDisplayAspect(aspect); // before initialize(): the window opens at this shape
        wide2d::setShownAspect(aspect);
    }

    void widescreenFallback()
    {
        if (g_widescreenInstalled || !(g_xScale.load() < 1.0f))
            return;
        std::cout << "[kessen3] widescreen: not available, picture stays 4:3" << std::endl;
        g_aspect = 4.0f / 3.0f;
        g_xScale.store(1.0f);
        ps2SetDisplayAspect(g_aspect);
        wide2d::setShownAspect(g_aspect);
        playerSetAspect(g_aspect);
    }

    Stats stats() { return Stats{}; }
    void installFrameRateOverlayHooks() {}
    void printFrameRateStats() {}
}
