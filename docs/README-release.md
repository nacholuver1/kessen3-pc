# Kessen III PC (beta)

A native Windows port of Kessen III (Koei, PS2, 2004), made with static recompilation. You need your own US disc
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

## Needs

64-bit Windows 10 or 11, a processor with AVX2 (Intel 4th generation or newer, AMD Ryzen or newer).

## Credits and licence

GPL-3.0; see `LICENSE` and `THIRD_PARTY_NOTICES.md`. The licence texts of the bundled components are in `licenses\`. Developed with Claude (Anthropic) as a coding assistant.
