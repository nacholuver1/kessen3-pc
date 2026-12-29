# Kessen III PC (beta)

A native Windows port of Kessen III (Koei, PS2, 2004), made with static recompilation, developed with AI assistance (Claude, Anthropic). This is an early beta. You need your own US disc
(SLUS-21119) as a disc image (`.iso`) of the whole dual-layer DVD, about 8.5 GB. No game data or game code is included.

## Playing

1. Unzip into a folder you can write to (not `Program Files`).
2. Put your `.iso` beside `kessen3.exe`, or start `kessen3.exe` and choose it when asked.
3. The first start builds the game's code from your disc. It takes several minutes and needs about 2 GB of free space.
   It is done once; later starts skip it.

## The launcher

A settings window opens before the game: picture (window mode, resolution, internal resolution, aspect ratio,
anti-aliasing, texture filtering, sharpening, VSync, FPS counter), the sharper textures and movies, sound, rumble,
keyboard, controller and mouse. It works with keyboard, mouse or controller (d-pad or left stick). Changes are saved to `kessen3.ini`; press Start Game.

To skip it, turn off "Show Launcher at Start" or start with `--no-launcher`; `--launcher` shows it again. Settings
given on the command line override the saved ones for that start only.

The compiler it uses (`compiler\`) is LLVM/Clang (Apache-2.0 with LLVM exception; licence in
`compiler\LLVM-LICENSE.txt`) and our recompiler (PS2Recomp, GPL-3.0).

## Bringing your save over

"Import Save" in the launcher takes a PS2 memory card image (PCSX2 `.ps2`) or a PSU file of the US release. An existing
save is only replaced after you agree, and the card is copied to `backups\` first. From a command line:
`kessen3 --import-card <file> [--overwrite]`.

## Keys and quitting

F8 lists the keys in game. On a controller, holding Back + Start for 3 seconds closes the game; unsaved progress is
lost.

## Buttons and text

The game shows Xbox or PlayStation button pictures to match your controller (PlayStation for the keyboard), and
redraws its letters and deployment menu smoother. "Button Icons" and "Menu Text" on the Graphics page change this;
`original` gives the disc's own pictures.

## Updates

At start the game asks GitHub whether a newer version exists, and asks you before it changes anything. Settings, saves
and game files are kept; the next start builds the game code again. To turn this off: "Check for Updates" in the
launcher, or `--no-update-check`.

## Files

- `kessen3.ini`: settings, written on the first normal start.
- `game\disc\mc0`: your saves (the emulated memory card). Keep it when you update.
- `logs\`: attach `kessen3.log`, `build-game-code.log` or `start-error.txt` to a bug report.

## If it does not start

A message says why. `logs\start-error.txt` keeps the same text.

## Optional extras (experimental, off by default)

Change them in the launcher or in `kessen3.ini`. They have had much less testing than the default settings.

- `internal_resolution` (2 to 8): sharper 3D and text.
- `aspect = 16:9` (and wider): a wider 3D view. `wide_2d = on` ("Widescreen Menus") keeps menus and the battle display in shape; it is experimental and
  the duel and later screens have not been checked.
- `hd_textures`: sharper ground, scenery and characters. Make them once first: the launcher's Sharper Textures row
  (or `kessen3 --make-hd-textures --iso <disc.iso>`).
- `ai_movies`: sharper movies. Make them once first: the launcher's Sharper Movies row (or
  `kessen3 --make-ai-movies --iso <disc.iso>`). Several hours, a strong graphics card and about 25 GB free while it
  works; it downloads the Real-ESRGAN upscaler. Starting the game stops the making; finished movies are kept.
- `movies = zoom` (wide aspects only, untested): movies fill the width, with their top and bottom cut off.
- `display = borderless` or `fullscreen`, `anti_aliasing`, `sharpening`, `sound_engine = pcsx2`.
- `battle_detail` (the launcher's Graphics page, or `--battle-detail on`): in battles, the detailed soldier and horse
  models out to about 3,000 units instead of 500, and up to 96 soldier figures in 3D instead of 58 (a rider counts
  twice). At most 48 of them are detailed. Barely tested: it may slow large battles, and it switches itself off for
  a while in very busy scenes.
- `view_distance` (same page, or `--view-distance on`): battlefields with a short view see farther (15,000 to 20,000
  units, 20,000 to 23,000). The first battle already has 25,000 and is unchanged. Tried on one battlefield.
- `soft_shadows` (same page, or `--soft-shadows on`): a smoother, slightly larger round shadow under soldiers. It is
  still the game's kind of blob, not a real shadow. Works with or without the sharper textures.
- `tv_look` (scanlines, masks, CRT screen), `brightness`, `contrast`, `saturation` and `picture_scaling` (the launcher's
  Graphics page): imitate an old TV, adjust the colours, or keep a low-resolution picture's pixels crisp.

## Known issues

- Sometimes the Yes/No choices and button pictures in the tutorial are blank (the mini-map marker can be missing too),
  at standard settings or with extras. It lasts until you close the game; the next start is usually fine. Cause not known.
- At 16:9, a plain grey patch of ground can appear beside the sea in the first battle.
- At 16:9, unit name tags may sit off centre.
- With extras on, the game has felt slow at times; this is still being looked into. In one busy battle with the
  experimental options on, the picture rate fell from 30 to about 20 a second for half a minute. Cause not known.
- Some menu words still look soft or speckled.
- Only the first few battles have been played to their end. Duels and later chapters are untested.
- The mono, stereo and Pro Logic II sound modes and the Japanese voices have not been judged by ear.

## Tested on

One PC: Windows 11, AMD Ryzen 7 5700X, NVIDIA GeForce RTX 4070 SUPER, 32 GB of memory.

## Needs

64-bit Windows 10 or 11, a processor with AVX2 (Intel 4th generation or newer, AMD Ryzen or newer).

## Steam Deck and Linux

Untested. There is no Linux version; the Windows zip might run through Proton, but nobody has tried it.

## Credits and licence

GPL-3.0; see `LICENSE` and `THIRD_PARTY_NOTICES.md`. The licence texts of the bundled components are in `licenses\`. Developed with Claude (Anthropic) as a coding assistant.
