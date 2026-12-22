// Kessen III game-specific hook tables (stage 1: all EMPTY, on purpose). Nothing is hooked until a run shows the need.
// Kessen I's and II's hooks are keyed to their own executables' addresses and must never be copied here.
// CMake runs tools/py/check_scaffold.py, which fails the configure when any table below has an entry.
// K3_OVERRIDE_TABLE_BEGIN
// (frame gate, pad words, widescreen projection hooks go here, each with the evidence that found it)
// K3_OVERRIDE_TABLE_END
