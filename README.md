<p align="center"><img src="docs/banner.png" width="520" alt="Kessen III Recompiled"></p>

# Kessen III PC

<a href="https://github.com/nacholuver1/kessen3-pc/releases"><img alt="Downloads" src="https://img.shields.io/github/downloads/nacholuver1/kessen3-pc/total?style=flat-square&label=downloads"></a> <a href="https://github.com/nacholuver1/kessen3-pc/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/nacholuver1/kessen3-pc?style=flat-square&label=release"></a> <img alt="Windows x64" src="https://img.shields.io/badge/Windows_x64-0078D6?style=flat-square"> <a href="LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-blue?style=flat-square"></a>

<a href="https://recomplauncher.com/game/kessen3-pc"><img alt="Get it on RecompLauncher" height="40" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg"></a> <a href="https://playported.com/games/kessen-iii/"><img alt="Listed on PlayPorted" src="https://playported.com/badge.svg"></a>

A native Windows port of **Kessen III** (Koei, PlayStation 2, 2004, US release SLUS-21119), made by statically
recompiling the game's executable with [PS2Recomp](https://github.com/ran-j/PS2Recomp) and a reimplemented runtime.

> **AI-assisted.** This project was written with Claude (Anthropic) as a coding assistant, with
> independent review by other AI tools and testing by a human. See "Credits".

**You need your own copy of the game.** This repository contains no game data: no disc image, no game
executable, no assets, no generated game code.

> **Status: early beta.** Download the Windows zip from the
> [Releases](https://github.com/nacholuver1/kessen3-pc/releases) page. Only the first few battles have been played to
> their end, on one PC. Keep a copy of your saves.

## Features
- Runs the recompiled game natively, with the PS2's graphics, vector units and sound chip handled by
  code taken from PCSX2 (GPL-3.0+) through the KillzoneRecomp-derived libraries in `external/`.
- A launcher for picture, sound and control settings, usable with keyboard, mouse or controller.
- Internal resolution 1x to 8x, anti-aliasing, anisotropic filtering, sharpening, TV looks and colour controls.
- A wider 3D view at 16:9 and beyond, with an option to keep menus and the battle display in shape (both experimental).
- Xbox or PlayStation button pictures to match your controller, and smoother letters.
- Optional, made on your own PC from your own disc, off by default:
  - sharper movies (Real-ESRGAN),
  - sharper ground, scenery and characters (Real-ESRGAN).
- Experimental, off by default: more detailed soldiers at longer range, and softer soldier shadows.
- Keyboard and mouse as a controller, rumble.
- Import a save from a PS2 memory card image (PCSX2 `.ps2`) or a PSU file: "Import Save" in the launcher, or
  `kessen3 --import-card <file> [--overwrite]`.
- Hold Back + Start on the controller for 3 seconds to quit (unsaved progress is lost).
- Asks before installing a newer version from GitHub; it can be turned off.
- Keys in game: F1 frame counter, F2 mouse capture, F3/F4 resolution down/up, F8 key list, F12 screenshot, F9 screenshot plus bug
  capture, Alt+Enter window or full screen.

## Using it (the Windows zip)
1. Dump your own US Kessen III disc (SLUS-21119) to an `.iso` of the whole dual-layer DVD (about 8.5 GB).
2. Unzip into a folder you can write to (not `Program Files`), start `kessen3.exe` (or use
   [RecompLauncher](https://recomplauncher.com), which reads `recomplauncher.json`) and choose the `.iso`.
   Windows 10/11 64-bit, a CPU with AVX2 (any since about 2015).
3. **The first start builds the game code from your disc.** A window shows progress and takes about 6 to 7 minutes on
   an 8-core PC (longer on fewer cores; needs about 2 GB of free disk space). The compiler is in the zip, so nothing
   is downloaded for this. It happens once per version.

Everything stays in the program's folder (portable). Saves are in `game\disc\mc0`. Settings and logs are written
there too; send the log file (`logs\kessen3.log`) when you report a problem. It starts with a block describing your
PC.

The F9 capture contains game data: do not attach it to a public report.

## Steam Deck and Linux (untested)
There is no native Linux build. The Windows zip might run through Proton, but nobody has tried it. Reports are
welcome.

## Known issues
- Sometimes the Yes/No choices and button pictures are blank (the mini-map marker or arrows can be missing too). It
  lasts until you close the game; the next start is usually fine. The cause is not known.
- At 16:9, a plain grey patch of ground can appear beside the sea in the first battle, and unit name tags may sit off
  centre.
- The red lettering in tutorial text looks fuzzy, and some menu words and the small score numbers look soft.
- With extras on, the game has felt slow at times. In one busy battle with the experimental options (View Distance,
  Battle Detail) on, the picture rate fell from 30 to about 20 a second for half a minute.
- Duels and later chapters are untested. The mono, stereo and Pro Logic II sound modes and the Japanese voices have
  not been judged by ear.

## Tested on
One PC: Windows 11, AMD Ryzen 7 5700X, NVIDIA GeForce RTX 4070 SUPER, 32 GB of memory.

## Building
Needs Visual Studio 2022, CMake and the PS2Recomp fork in `external/` (a submodule). `tools/clone-check.sh
<new-folder>` clones, fetches the PCSX2 sources and libraries, configures and builds the program. The game code is built from your own disc. Read `CLAUDE.md` first: it lists the hard rules (no
game data in commits, never edit generated code).

## License
GPL-3.0 (see `LICENSE`), because PS2Recomp and the PCSX2-derived code are GPL. Third-party components and credits:
`THIRD_PARTY_NOTICES.md`; licence texts in `licenses/`.

## Credits
- [PS2Recomp](https://github.com/ran-j/PS2Recomp) by ran-j and its contributors.
- [PCSX2](https://pcsx2.net) (GS, microVU and SPU2 code), via KillzoneRecomp by drakolordx7.
- [Real-ESRGAN ncnn Vulkan](https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan) and FFmpeg for the optional
  upscaling steps.
- The launcher's row layout follows darkuni's recomp menus.
- The sibling projects Kessen II PC and Kessen PC (same author), whose launcher, settings and tools were reused.
- Written with Claude (Anthropic); code reviewed with Codex and challenged by another Claude model.

Kessen III is a trademark of its owner. This project is not affiliated with Koei Tecmo.
