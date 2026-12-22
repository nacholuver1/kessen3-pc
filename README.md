# Kessen III PC

Work in progress: a native PC port of Kessen III (Koei, PS2, 2004, US release SLUS-21119) made by statically
recompiling the game's executable with PS2Recomp. It needs the player's own copy of the game disc; no game data,
game code or recompiled code is included in this repository. There is no release yet.

## Status

- Boots, plays the movies, the story scenes and the first battle through to its end.
- Saving to the (emulated) memory card and loading the save back work.
- The game draws 30 pictures per second, as it does in the menus, movies and first battle.
- Only the first campaign's first battle has been exercised, with scripted button presses. Sound has not been
  checked by ear, and a play-through with a real controller is still to be done.
- A heavily loaded disk can stall the game while it writes its log.

See `docs/plan.md` for what was measured and how, and `docs/agents/symptoms.md` for solved problems.

## Settings

On a normal start the program writes `kessen3.ini` beside itself (window size, internal resolution, anti-aliasing,
filtering, volume, sound engine, key bindings). The defaults show the original 640x448 4:3 picture.

`aspect = 16:9` (or `--aspect 16:9`) widens the 3D view; menus and on-screen displays are stretched. The
`wide_2d` option, meant to keep those in shape, is **not working yet** on this game: leave it off.

## Building

`tools/clone-check.sh <new-folder>` clones, fetches the PCSX2 sources and libraries, configures and builds the
program with Visual Studio's x64 tools (not yet run end to end). The recompiled game code is built separately from
your own disc; see `docs/port-stage1.md`.

## Licence and credits

GPL-3.0 (PS2Recomp is GPL-3.0). Credits and borrowed ideas: `THIRD_PARTY_NOTICES.md`.

AI assistance: this project is developed with Claude (Anthropic) as a coding assistant; commits it contributed to
carry a `Co-Authored-By: Claude` line.
