#include "k3_symbols.h"

#include <cstring>

namespace
{
    struct Entry
    {
        const char *name;
        uint32_t address;
    };
    const Entry kEntries[] = {
#include "k3_audit_addrs.inc"
        {nullptr, 0u}};
}

namespace kessen3
{
    uint32_t k3Addr(const char *name)
    {
        for (const Entry *e = kEntries; e->name; ++e)
            if (std::strcmp(e->name, name) == 0)
                return e->address;
        return 0u;
    }
}
