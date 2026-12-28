# Kessen III PC (beta)

A native Windows port of Kessen III (Koei, PS2, 2004), made with static recompilation, developed with AI assistance (Claude, Anthropic). This is an early beta. You need your own US disc
(SLUS-21119) as a disc image (`.iso`) of the whole dual-layer DVD, about 8.5 GB. No game data or game code is included.

## Playing

1. Unzip into a folder you can write to (not `Program Files`).
2. Put your `.iso` beside `kessen3.exe`, or start `kessen3.exe` and choose it when asked.
3. The first start builds the game's code from your disc. It takes several minutes and needs about 2 GB of free space.
   It is done once; later starts go straight to the game.

The compiler it uses (`compiler\`) is LLVM/Clang (Apache-2.0 with LLVM exception; licence in
`compiler\LLVM-LICENSE.txt`) and our recompiler (PS2Recomp, GPL-3.0).

## Files

- `kessen3.ini`: settings, written on the first normal start.
- `game\disc\mc0`: your saves (the emulated memory card). Keep it when you update.
- `logs\`: attach `kessen3.log`, `build-game-code.log` or `start-error.txt` to a bug report.

## If it does not start

A message says why. `logs\start-error.txt` keeps the same text.

## Optional extras (experimental, off by default)

Change them in `kessen3.ini`. They have had much less testing than the default settings.

- `internal_resolution` (2 to 8): sharper 3D and text.
- `aspect = 16:9` (and wider): a wider 3D view; flat 2D pictures are stretched. `wide_2d` does not work yet on this game.
- `hd_textures`: sharper ground, scenery and characters. Make them once first:
  `kessen3 --make-hd-textures --iso <disc.iso>`.
- `ai_movies`: sharper movies. Make them once first: `kessen3 --make-ai-movies --iso <disc.iso>` (several hours, needs a
  strong graphics card and about 25 GB free while it works; it downloads the Real-ESRGAN upscaler).
- `display = borderless` or `fullscreen`, `anti_aliasing`, `sharpening`, `sound_engine = pcsx2`.

In one early session with several extras on, the Yes/No choices and button pictures of the tutorial were blank and the
mini-map marker was missing. It has not been seen again, and the cause is not known. If you see it, please report which
extras you had on.

## Known issues

- At 16:9, a plain grey patch of ground can appear beside the sea in the first battle.
- At 16:9, unit name tags may sit off centre.
- The red lettering in tutorial text looks fuzzy, with small ticks on its outlines.
- With extras on, the game has felt slow at times; this is still being looked into.
- Only the first battle has been played to its end. Duels, the next battle and later chapters are untested.
- The mono, stereo and Pro Logic II sound modes and the Japanese voices have not been judged by ear.
- Loading the save made after the first battle has not been tried yet.

## Tested on

One PC: Windows 11, AMD Ryzen 7 5700X, NVIDIA GeForce RTX 4070 SUPER, 32 GB of memory.

## Needs

64-bit Windows 10 or 11, a processor with AVX2 (Intel 4th generation or newer, AMD Ryzen or newer).

## Credits and licence

GPL-3.0; see `LICENSE` and `THIRD_PARTY_NOTICES.md`. The licence texts of the bundled components are in `licenses\`. Developed with Claude (Anthropic) as a coding assistant.
