# Port stage 1: a program that compiles and links (2026-12-21)

State: `kessen3.exe` builds and links (version 0.1.0-dev). The game DLL (62,982 generated files) is NOT built yet (stage 2).
No game launch, no commit, nothing downloaded in stage 1.

## Sources of the scaffold (rule from the main session: Kessen II is the truth for the platform layer)
- **Kessen II (D:\Kessen II)**: every platform file in `app/` (see list), `external/kzgs` and `external/pcsx2` file changes,
  the toolkit pin (fork `external/PS2Recomp`, branch kessen2-next a7e07ff; K2's working tree differs only by an uncommitted
  K2_FRAME_TIMING diagnostic in `ps2_runtime.cpp`, not taken), and `tools/build_game_clang.py` (clang flags, stamps, DLL checks).
- **Kessen I (F:\Kessen\k1proj)**: the single-ELF glue only: CMake shape (exe loads `game\code\k3_game.dll`, no game code linked),
  `game_code.cpp/.h` (one resident set), the `.rc.in`, the PS2X_FFMPEG_LOCAL_DIR fork CMake patch
  (`patches/ps2recomp-ffmpeg-local-dir.patch`), and the local copies of `external/_deps`, `ffmpeg`, `kzvu`, `kzspu2`, and the
  kzgs/pcsx2 trees (then re-synced file by file to Kessen II's, see below).
- Third-party credit: `THIRD_PARTY_NOTICES.md` (copied from Kessen I's, edited).

### Files where Kessen I's copy differed from Kessen II's (K2's version taken)
App: boot_elf, disc_finder, ee_sampler, frame_stats, gs_pcsx2, input_record, perf_split, player, screenshots, settings, sysinfo,
win_platform, wide2d, cpu_check, early_env (K1's differences: K1 test switches (K1_TEST_STALL, K1_STALL_STACK), K1 HD/button-icon/battle-HUD
settings and hooks, K1 disc id). Not taken: K1's main.cpp, game_code (K1's taken as the single-set base), launcher, updater, hd_*, bug_report,
k1_* files, win_proc.h.
External: `pcsx2/pcsx2/GS/Renderers/HW/GSTextureCache.cpp`, `GSTextureReplacements.cpp`; `kzgs/include/kzgs.h`, `shim/EmuShims.cpp`,
`src/kz_button_icons.{cpp,h}`, `src/kz_hud.cpp`, `src/kzgs.cpp` (K1's were Kessen-I-sheet hooks). kzvu and kzspu2 were identical.
Same in both and taken as is: ai_hud (not built), fig_*, flip_counter, hle_audit (rewritten tables, below), input_script, mouse_pad,
probes, selftest (edited), spu2_pcsx2, timeline_log, vu1_microvu.

## Edits made to the copied scaffold (all game-specific names/addresses are removed or table-ized)
- Names: `[kessen2]`/"Kessen II PC"/kessen2.ini -> kessen3; SLUS_202.75/SLUS-20275 -> SLUS_211.19/SLUS-21119; boot ELF SHA-256 in
  `boot_elf.cpp` = the SHA of `game/analysis/SLUS_211.19.elf` (7170e639...62cd; the disc extraction path is untested). `namespace kessen2` is kept (shared platform namespace).
- `app/k3_overrides.cpp` + `k3_override_tables.inc`: registers the ELF identity (name SLUS_211.19, entry 0x100008) and keeps the shared
  switches (idle skip, aspect, stats); NO hooks (`kOverrideCount = 0`, static_assert).
- `hle_audit.cpp` and `selftest.cpp` had Kessen II addresses hard-coded. They now ask `kessen3::k3Addr("name")` (`app/k3_symbols.*`), a table
  written by `tools/py/make_audit_set.py` into `app/k3_audit_addrs.inc` from `work/recomp/k3_recomp.toml` and `analysis/recomp_overrides.json`
  (47 names). A name missing from the table makes the case skip ("unbound"), never a wrong address. The sceVu0 checks of selftest sit behind
  `#if defined(K3_VU0_PS2)` (off) because `vu0_ps2.cpp` (K2: replaces the sceVu0 host handlers with the game's own audit-set code, PS2 float
  rules) is not in the build: its address table is K2's and must be rebuilt from this game first (stage 2 item 3).
- `player.cpp`: the AI movie / AI HUD calls removed. `sysinfo.cpp`: `updater.h` -> `version.h` (`versionString()` from CMake `K3_VERSION`).
- `main.cpp` (new): test-run path of Kessen I's/II's main (`--iso --elf --seconds --input --record --replay --shots-dir --probe --vu1 --gs --spu2
  --selftest`); `--gs` default pcsx2. No launcher, updater, first-start build, disc search, card import, player-settings wrapper.
- `game_code.cpp`: loads `game\code\k3_game.dll` (`k3RegisterResident`, probe `k2_guest_probe` from the toolkit's guest probe) and the optional `k3_audit.dll` (`k3RegisterAudit`).
- Fork: `ps2xRuntime/CMakeLists.txt` takes Kessen I's PS2X_FFMPEG_LOCAL_DIR patch (no download; patch saved in `patches/`). Uncommitted in the fork.
- Guards: `tools/py/check_scaffold.py` (run by CMake at configure) fails on other-game names in `app/`, on guest-range hex literals in `app/`
  (code 0x100000-0x45FFFF; the two allowed ones carry `K3-ADDR-OK`), and on a non-empty override table.

## Left out of stage 1 (add later, each with its own check against Kessen III)
AI upscaling and AI movies/HUD, HD textures / HD pictures / HD movies (hd_*, ai_*), interpolation (fig_* files ARE compiled because
`vu1_microvu.cpp`/`gs_pcsx2.cpp` call into them; every `K2_FIG_*` switch is cleared at start, so the layer never runs), engine2, launcher and
launcher UI, updater, first-start build (player-side game-DLL build), bug_report, card_import (disc_finder/boot_elf compile but main does not call them),
jp_voice, overlay manager/registry (no overlays in this game), `vu0_ps2.cpp` (see above), wide2d is compiled but disabled, widescreen and
frame-gate/pad hooks (none known for this game), recomplauncher.json prepare/config sections, VERSIONINFO is present (SOP 6).

## Commands (all scripts in `work/`; paths quoted because of the space)
1. Configure (Ninja Multi-Config, VS 2022 tools through `tools\vsenv.bat`; no downloads): `cmd /c "F:\Kessen III\work\configure.bat"`
   (CMAKE_BUILD_TYPE stays empty on purpose; the CMake refuses a value).
2. Build the exe at low priority on half the cores: `powershell -File work\run-low.ps1 "F:\Kessen III\work\build-exe.bat" "F:\Kessen III\work\build-exe.log"`
   (BelowNormal, affinity 0xFF00, hidden). Result: `out\kessen3\Release\kessen3.exe`.
3. Audit set (game's own copies of the 43 bound library functions): `python -I tools/py/make_audit_set.py` (writes `generated/audit`, `app/k3_audit_addrs.inc`;
   asserts 0 unhandled, 0 `// ERROR`); then `python -I tools/build_game_clang.py --only audit --out out/clang-audit` (built and checked, 158 KB).
4. Trap check on 500 generated files: `work\trap-check.bat` (OK: flags, no undefined symbols besides `_fltused`, `.pdata/.xdata` present; `__chkstk` not used in the sample).
5. Clang: `D:\Crimson Skies - High Road to Revenge\dist\CrimsonSkiesRecomp-1.11.0-win64\compiler\clang.exe` (LLVM 23.1.6, the same all projects use) with lld-link beside it; resource headers copied
   locally from Kessen II to `work\s1\clang-res` (16 MB). `fetch-llvm.py` was not run.

## Stage 2 (next)
1. Full game DLL: `powershell -File work\run-low.ps1 "F:\Kessen III\work\stage2-game-dll.bat" "F:\Kessen III\work\stage2-game-dll.log"`
   (62,982 files, batches of 64; expect about 10 to 15 minutes at 8 jobs from the 500-file timing of 5 s; also builds k3_audit.dll). Then rebuild the exe (step 2) so both DLLs are staged to `game\code`.
2. `--selftest` (command prepared in `work\selftest-command.txt`, NOT run; it needs the user's go-ahead).
3. Table-ize `vu0_ps2.cpp` from `k3_audit_addrs.inc` (start/end from the audit CSV), re-enable `K3_VU0_PS2` checks.
4. First boot of the game, the frame gate / pad words / widescreen hooks as evidence appears (each into `k3_override_tables.inc` with its evidence; the scaffold check then needs updating on purpose).
5. Review per the SOP (Codex) before commits; nothing is committed yet.
