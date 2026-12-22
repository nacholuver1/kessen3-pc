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
    // Stage 1: no hooks. A static_assert keeps this honest: adding an entry means editing this line on purpose.
    constexpr size_t kOverrideCount = 0;
    static_assert(kOverrideCount == 0, "stage 1 has no game overrides; see docs/port-stage1.md");

    void applyKessen3(PS2Runtime &)
    {
        std::cout << "[kessen3] boot ELF recognised (SLUS_211.19): no game overrides installed" << std::endl;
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
