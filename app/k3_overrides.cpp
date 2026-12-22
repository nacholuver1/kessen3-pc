// Kessen III (SLUS-21119) runtime overrides, stage 1: NONE. Registers the boot ELF's identity so the runtime
// knows this program, and keeps the small switches the shared platform files call (idle skip, aspect, stats).
// The hook tables are in app/k3_override_tables.inc and are empty.
#include "kessen2_overrides.h"

#include "game_overrides.h"
#include "ps2_runtime.h"
#include "wide2d.h"

#include <atomic>
#include <cmath>
#include <iostream>

namespace
{
    std::atomic<bool> g_idleSkip{true};
    std::atomic<float> g_xScale{1.0f};

    struct Override
    {
        uint32_t address;
        PS2Runtime::RecompiledFunction replacement;
    };
    // Overrides are added only with the run evidence that found the need (docs/plan.md). Two so far.
    constexpr size_t kOverrideCount = 2;
    static_assert(kOverrideCount == 2, "update this count and docs/plan.md when adding an override");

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

    void applyKessen3(PS2Runtime &runtime)
    {
        std::cout << "[kessen3] override sceCdStandby 0x1225B0: " // K3-ADDR-OK: libcdvd copy
                  << (runtime.replaceFunction(0x001225B0u, cdStandby) ? "installed" : "FAILED") << std::endl; // K3-ADDR-OK
        std::cout << "[kessen3] boot ELF recognised (SLUS_211.19); override sceCdReadDvdDualInfo 0x1227D0: " // K3-ADDR-OK: libcdvd copy
                  << (runtime.replaceFunction(0x001227D0u, cdReadDvdDualInfo) ? "installed" : "FAILED") << std::endl; // K3-ADDR-OK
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
        g_xScale.store((4.0f / 3.0f) / aspect); // no projection hook yet: kept for the log only
        wide2d::setShownAspect(aspect);
        std::cout << "[kessen3] aspect " << aspect << " (no widescreen hook in stage 1)" << std::endl;
    }

    Stats stats() { return Stats{}; }
    void installFrameRateOverlayHooks() {}
    void printFrameRateStats() {}
}
