// Function addresses of this game's library functions, by name (app/k3_audit_addrs.inc, written by
// tools/py/make_audit_set.py from the recompiler config: the same addresses the recompiler binds or unbinds).
// Nothing here is keyed to another game: a name that is not in the table gives 0 and the caller skips it.
#pragma once
#include <cstdint>

namespace kessen3
{
    uint32_t k3Addr(const char *name);
}
