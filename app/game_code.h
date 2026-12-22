// Where the recompiled game code lives: game\code\k3_game.dll next to the exe (built by tools/build_game_clang.py; guest ABI v2,
// ps2_guest_context.h), exporting k3RegisterResident. No overlays (one resident set); k3_audit.dll is optional.
#pragma once

#include "ps2_runtime.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace kessen2
{
    // <exe folder>\game\code: the game DLL.
    std::filesystem::path gameCodeDir();

    // Registers the resident set into the runtime's function table. Call once, before the runtime is created.
    // False (with a message) when the game code is missing or was built for another ABI.
    bool loadGameCode(std::string &error);

    // The audit set (k3_audit.dll), or nullptr when it was not built.
    Ps2GuestRegisterFn auditRegisterFn();

    // The selftest probe: nullptr in K1 (k3_game.dll has no k2_guest_probe).
    using GuestProbeFn = int32_t (*)(void (*hostCallback)(void *), void *arg, int32_t value);
    GuestProbeFn guestProbeFn();

    const char *gameCodeKind();
}
