#include "version.h"

#ifndef K3_VERSION
#define K3_VERSION "0.0.0"
#endif

namespace kessen2
{
    const char *versionString() { return K3_VERSION; }
}
