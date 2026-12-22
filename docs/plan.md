# Kessen III PC port: plan and facts (started 2026-12-21)

## Disc facts (measured 2026-12-21, from `Kessen III (USA).iso`, 8.5 GB DVD)
- Serial SLUS-21119, NTSC-U, VER 1.00. Boot ELF `SLUS_211.19` 4,946,992 B, entry 0x100008, SHA-256
  `7170e63935dc9d9533cf35d220169eccf7ff63f3efb292043755086035de62cd`. One load segment 0x100000, memsz 0x1DC3E00.
- Compiler string: `MW MIPS C Compiler (2.4.1.01)` = same as Kessen II (Metrowerks). No `MWo3` strings in the ELF
  (overlays, if any, are in K3RES.BIN: check).
- Files: K3RES.BIN 1.1 GB, SOUNDRES.BIN 267 MB, STREAM.BIN 271 MB, MODELS.BIN 88 MB, MODULES/ (CDVDSTM, KOEISND, LIBSD,
  SDHD, MCMAN, MCSERV, PADMAN, SIO2MAN, IOPRP300.IMG).
- Uses sceMpeg (movies), own KOEISND.IRX sound driver (as Kessen II).
- Extracted locally to `work/game/` (gitignored game data).

## PCSX2 (GameIndex, v2.8.2)
- SLUS-21119 entry: compat 5 (perfect), NO patches, NO gsHWFixes, no COP2 flag patch (Kessen II has one).
  PAL SLES-53119/20/21 and JP SLAJ-25057 also have none.

## Reuse
- Kessen II fork + KB `consoles/ps2.md` house rules + `publishers/koei.md` apply. Kessen I port showed siblings reuse
  most of the platform layer.

## Next steps (in order)
1. Known-blockers survey -> docs/research.md (running, Sonnet subagent).
2. Project skeleton: CLAUDE.md, content-check hook, sop_guard, symptoms table (copy from Kessen II).
3. Run analyser on the ELF, check for overlays in K3RES.BIN, then first recompile.

## Update 2026-12-21 (evening)
- Survey done: docs/research.md. No prior Kessen III recomp/decomp found. PCSX2 wiki/forum pages return 403: user can save
  https://wiki.pcsx2.net/Kessen_III as HTML into work\ (CRC FB539DD4 per survey).
- K3RES.BIN and MODELS.BIN: no `MWo3` headers (scanned whole files). K3RES starts with a `LINK` table (data archive).
  So no Metrowerks overlays found; the ELF has one load segment. Treat as Kessen-I-like single ELF (not proven until the
  analyser shows no calls into unmapped code).
- Project skeleton created (CLAUDE.md, tools copied from Kessen II, git init, external/PS2Recomp local clone).

## First analysis (2026-12-21, Ghidra 12.2 headless, 78 s)
- Exported 7,790 functions, 55,225 executable labels: `game/analysis/k3_ghidra.csv/.toml` (local, gitignored).
  Run via `work/run-ghidra.sh`. ELF copy at `game/analysis/SLUS_211.19.elf` (no overlays to merge).
- Static counts of the code segment (0x100000-0x5b7a00): 44,519 jal, 4,083 jalr, 3,567 `jr` not via ra (jump tables
  / vtable calls: need own pass, as for Kessen I), 21,766 COP2 words.
- `cfc2 vi17` (MAC-flag read) sites: 0x13CFE4, 0x4A1B70, 0x4A6788, 0x4B89A8 (4; Kessen II had 3). PCSX2 has no patch for
  Kessen III, so each needs a look for a flag read right after vsub/vadd in macro mode (Kessen II patch pattern).
- Next: build toolkit (out/ps2recomp), run analyzer, make recomp config (adapt tools/py/make_recomp_config.py:
  Kessen II names/addresses are hard-coded), first recompile. Items 3-8 of research.md day-one list still open.

## Toolkit build and analyser (2026-12-21)
- `out/ps2recomp` built (VS 2022, Release, via `work/build-toolkit.bat`, low priority). Analyser, recompiler, entry runner and
  tests built; ps2xStudio (IGFD API mismatch) and `ps2_gs_clut_cache_tests` (link) fail: known, unused.
- `ps2x_tests.exe` (run from external/PS2Recomp): 566 of 566 pass on branch kessen2-next a7e07ff.
- Analyser: 630 SCE SDK symbols matched; only 2 jump tables found (as for Kessen I: own jump-table pass needed for the
  ~3,567 `jr`). Output `game/analysis/k3_analyzer.toml`.

## Recompiler config (2026-12-21; Sonnet helper, checked by me)
- CORRECTION: the earlier static counts (44,519 jal, 4,083 jalr, 3,567 `jr`, 4 `cfc2 vi17`) scanned the whole segment, which
  includes data. Code ends near 0x456000 (max jal target 0x4477D8). In code: 321 `jr` (non-ra), 3,232 `jalr` (mostly
  vtable calls, unresolved by design).
- `tools/py/find_jumptables.py`: 258 accepted `jr` tables (6,432 entries) in `analysis/k3_jumptables.toml`; 33 heuristic tables
  left out (`k3_jumptables_heuristic.toml`); 31 `jr` unexplained. 
- `cfc2 vi17`: only 0x13CFE4 is code and it just saves VU0 registers (no vsub/vadd flag read): NO COP2 flag patch
  needed so far. The other three hits were data. (Matches PCSX2 having no patch.) Details: work/vi17-sites.txt.
- Ghidra CSV: 2 tail folds trimmed (FUN_002c6d00, FUN_002c6d30), 69 data rows >= 0x456000 dropped
  (`game/analysis/k3_ghidra.code.csv`). Overrides: unbind fabs, rand, _mbtowc_r, __ieee754_rem_pio2f (pow/sprintf not bound
  here); sceCdDiskReady already bound by analyser. printf is host-bound: needs the --selftest audit (Kessen II sprintf lesson).
- Config: `work/recomp/k3_recomp.toml`. Not yet run through ps2_recomp.

## AUTO MODE: started Mon 2026-12-21 20:29 EST, until Tue 2026-12-22 14:00 EST
Rules (user's global CLAUDE.md): work the plan in order without asking; Fable approves routine decisions and game launches;
held for the user (queue below): pushes, publishing, downloads, installs, scope/default changes. Local commits: Fable approves, I make them (user rule change 2026-12-21 ~21:15). Hourly plain updates.
### Held for the user
- Before any push: decide whether analysis/k3_jumptables*.toml (7,605 target entries = a transcription of the executable's pointer tables) may be public (Fable 2026-12-21 flagged it; content-check has no rule for it).
- Uncommitted fork change (cop0_translator.cpp ERET) to be committed in external/PS2Recomp (local commit, Fable-approved separately).
### Log
- 20:29 started. Step: first ps2_recomp run on work/recomp/k3_recomp.toml.
- 21:0x recomp ok: 62,967 functions, 0 unhandled, 0 decode failures, 0 // ERROR, 492 MB generated (35k+ files like Kessen I; build as game DLL via clang, template F:\Kessen\k1proj). Next: app/CMake port from k1proj.

## Fable consult 2026-12-21 (template choice: Kessen I vs II)
Fable (methodology challenger; it read only my evidence, checked nothing on disk): split is sound. K2 = source of truth for runtime/platform
layer and toolkit pin; K1 only for single-ELF build glue. Risks and my answers:
1. K1 drift (forked once; later K2 fixes missing): ACCEPTED. Helper told to take K2's version wherever platform files differ.
2. K1 copy came off the failing E drive: ACCEPTED, to do: `git fsck` on F:\Kessen\k1proj (it is on F already) and check backup _logs.
3. Overlays not excluded by the MWo3 scan: ACCEPTED. My check (this date): j/jal targets outside the code range = 132, ALL from
   words at/after 0x4481A8 (garbage targets like 0x40D6000), none below, so they are data words, not calls out of the ELF. Max
   real jal target 0x4477D8. ELF strings name only K3RES/MODELS/SOUNDRES/STREAM.BIN and MODULES\*.IRX, plus `MOVIE.BIN`
   which is NOT on the disc (leftover string). No loader for code files seen. Not yet fully proven (one PCSX2 boot with load log is
   the decisive test; needs user approval, queue). Still true: code end is probably ~0x448000, not 0x456000 (0x448000-0x456000 mostly data).
4. Compiler identity vs SDK versions: ACCEPTED, and it matters: libs here are SDK 3.0.0/3.0.20 (libpad 3020, libmc 3020, libcdvd/
   libdma/libgraph/libipu/libvu0 3000); Kessen II had 2.3.0. Do NOT assume K2 HLE fixes apply: every bound HLE needs the audit.
5. VU0 flags: ACCEPTED. cfc2 counts in code range: vi16 x4, vi17 x1, vi18 x16 (clip flag; K2's ClipScreen fault was a clip-flag miss),
   vi22 x76, vi28/29; 518 vcallms. Need a review of the 16 vi18 sites and a PCSX2-vs-port numeric check later.
6. Residual addresses in copied code: ACCEPTED, given to helper.
Kill criterion: out-of-range code targets => switch scaffold to K2. Not triggered.
- 20:57 stage 1 done (helper): out/kessen3/Release/kessen3.exe links (6.9 MB, 20:52), audit DLL built, trap check 500 files OK. Stage 2 (full game DLL, clang, low priority) started 20:57; est 10-15 min. Selftest command prepared (work/selftest-command.txt), not run. Open: vu0_ps2 rebuild for K3 (host sceVu0 float rules), git fsck of k1proj.
- 21:15 stage 2 first try failed: 5 generated files (ERET code in kernel exception vectors 0x11A040-0x11AC78) call
  `runtime->clearLLBit`, missing from guest ABI v2 `Runtime`. A header edit was BLOCKED by the SOP hook (ABI header change needs the
  user's OK; NOT made). Skipping those functions was tried and reverted (synthesized tail entries cannot be skipped by address).
  Chosen fix: change the recompiler's ERET emission (external/PS2Recomp/ps2xRecomp/src/lib/cop0_translator.cpp) to write
  `ctx->llbit = 0; ctx->lladdr = 0;` inline (same body as PS2Runtime::clearLLBit); no runtime header change.
- 21:08 ERET fix done in recompiler (cop0_translator.cpp inline llbit/lladdr; fork change UNCOMMITTED, held for user). Regenerated: 62,967 funcs, 0 unhandled, 0 clearLLBit, 0 ERROR. Stage 2 game DLL build restarted 21:08. Auto Mode hourly update due ~21:30.

- 21:20 Fable approved first local commit (115 files) with conditions: leave analysis/k3_jumptables.json out (gitignored, regenerable); jump-table TOML decision queued before any push (above); record the commit rule change (done).
- 21:25 second missing-member failure: TLBWI/TLBR/TLBP/TLBWR in kernel TLB code (0x454A2C-0x454CE0, no guest callers) -> guest ABI v2
  `Runtime` has no handleTLB*. Recompiler now emits a no-op comment for the four TLB ops (flat host memory), fork change in
  cop0_translator.cpp together with the ERET change (both uncommitted in external/PS2Recomp). Checked: every `runtime->X` used in
  generated code (11 members) exists in ps2_guest_abi.h. Stage 2 build restarted 21:26. Risk: if that code ever runs, TLB state is not
  modelled (host maps memory flat); watch for it at runtime.
- ~21:24 stage 2 DONE: out/clang-game/k3_game.dll (8.1 MB, 986 batches, 428 s) + k3_audit.dll built, 0 errors; copied by hand into
  out/kessen3/Release/game/code (CMake only stages them if they exist at configure time: reconfigure to automate). Next: --selftest
  (prepared command), then first boot. Both need Fable approval in Auto Mode; user is at the PC.
- ~21:25 Fable (approver, Auto Mode active per user's own instruction): APPROVE 2 runs with changes: record hashes; run 2 only if run 1 does not
  crash and runs >0 of 43 cases; throwaway settings AND memory card; delete old shots; tell user hands-off before run 2 and when
  controller is theirs again; close game and confirm gone; hard kill at 60 s; cap 2 launches, no retries. ISO sha256 498bcca971647176cfd8a0de53f7abd4030a018d6d473e6e26a26dd4e5ef9920; ELF sha256 7170e639...5de62cd.
- ~21:26 RUN 1 (--selftest) done, no crash, exit 0, log work/selftest1.log: guest-frame selftest 0 failures; HLE audit 45 functions /
  460 cases / 6 mismatching: sceVu0ClipScreen & ClipScreen3 (host v0=0x80, game 0x0: the same fault class as Kessen II's ClipScreen,
  the recompiler's missing VU0 status/clip flags, not the HLE), sceVu0RotMatrix variant 2 (floats differ in low bits: host trig vs
  game), __kernel_sinf one close-float. 48 "No exact recompiled function for guest PC ..." lines come from the audit harness
  (nested calls inside game copies at 0x104BF8.. etc, resume points after jal not in the audit DLL's table): audit artefact to check,
  not a game result. Leads, not verdicts. Pass criterion met (completed, >0 cases). Run 2 (first boot) next.
- ~21:28-21:30 RUN 2 (first boot, 30 s, work/run1/boot1.log, shots black): runtime + game DLL start, VBlanks 60/s, no crash, but the
  game thread stops at once: `guest-branch:missing-target JALR 0x100b24 -> 0x5a5f00` (a constructor-list loop). CAUSE (my error):
  there is REAL CODE at 0x5A5F00-0x5B1A78 (~37 functions, 54 `jr ra`), a code island in the data area. I had dropped it from the
  function list as "data rows >= 0x456000" after the helper's unverified "code ends ~0x456000". Code = [0x100000,0x456000) +
  [0x5A5F00,0x5B1A78); 0x456000-0x5A5F00 is data (prologue/jr-ra scan: none). LESSON: verify a code-extent claim by a prologue scan of
  the whole segment before filtering rows. (Also: 132 "outside" jal targets earlier were only from data words 0x4481A8..0x456000.)
  Fix: CSV filter now keeps rows < 0x456000 and >= 0x5A5F00 (game/analysis/k3_ghidra.code.csv, +60 rows); find_jumptables got
  --skip-range (same 258 tables, no switch tables in the island); regenerated; stage 2 DLL rebuild started 21:30.
  Launch cap of the Fable approval (2 runs) is used up: next run needs a fresh Fable approval.
(Timestamps in this log between 21:08 and 21:30 were first written from memory and corrected by the system clock; later entries use the clock.)
- 21:39 DLL rebuilt (987 batches, 434 s, 0 errors) and staged. Asking Fable for run 3 approval.
- 21:39 Fable approved run 3 (one launch, kill at 70 s, no retry).
- 21:42 RUN 3 (40 s, work/run2/boot2.log): the island fix worked: no missing-target at startup, game thread alive, 60 VBlank/s, audio ok, black
  screen. Game thread parked at 0x121B58 for the whole run: inside libcdvd's S-command start (0x121AA8) retrying
  sceSifBindRpc(0x80000593) ("Libcdvd bind err S cmd"). Caller chain (static): 0x1312D0 (disc-type check) -> sceCdMmode(2) (bound) ->
  sceCdReadDvdDualInfo 0x1227D0 (game's own copy, NOT bound; host has no handler; results are kept only in the caller's locals and it
  retries until nonzero). Fix: runtime.replaceFunction override in app/k3_overrides.cpp (on_dual=1, layer1=0, return 1); first K3 override.
  check_scaffold now requires kOverrideCount == number of replaceFunction calls. Exe rebuilt 21:42. Other unbound S-cmd users
  (_sceCdSetTimeout 0x1226F8, _sceCdSC 0x121C00) have no callers in code: nothing to do yet.
- Fable (run 4 approval): disc is dual layer (8.5 GB, 4,154,944 sectors; PVD volume size 2,072,976 = layer 0), so override answers on_dual=1, layer1=2,072,976 (truthful). 'Caller ignores the values' is a static reading, not yet observed.
