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
- 21:50 local commits: project ff1f22b; fork external/PS2Recomp branch kessen3 (c6e360f FFmpeg local dir, 3475ff3 cop0 ERET/TLB), pin = 3475ff3. Fable approved run 4 (one boot, 40 s).
- 21:50 RUN 4 (work/run3/boot3.log): override worked; IOP modules load now (sio2man, padman, mcman, mcserv, cdvdstm ...); game thread parked at the loop 0x131118: do r=sceCdStandby() while (r != 0). Game's own 0x1225B0 returns 0 when NcmdDiskReady==6; host stub returns 1 always. Override #2: return 0. (Static reading of the game function; the analyser's name 'sceCdStandby' may be wrong, behaviour is what counts.)
- 21:52 FABLE SERIES APPROVAL: up to 8 boots (incl. override-2 run), each <= 60 s, hard kill 90 s, throwaway cwd work/runN (fresh shots/card),
  PS2X_PERF_LOG=1, shots every 10 s, parked PC read from the log's `threads running` line. Conditions: (1) before run 6 one static sweep of
  unbound/stubbed cd/sif/pad/mc/sound functions whose callers loop on the return value, batch fixes per rebuild; (2) stop and consult again
  on: same stall twice, a fix needing a runtime header / recompiler / regeneration change, the TLB code reached, any non-stall (crash,
  runaway log, 100% CPU no frames); (3) every override is marked "static reading, unvalidated" for a later PCSX2 check; (4) finding + fix written to
  this plan before each launch; hands-off warning before, controller-back after, process confirmed gone. Runs used so far in the series: 0/8.
- 21:50 RUN 5 (series 1/8, work/run4/boot4.log): override 2 worked (loop passed); game now loops over its file table:
  sceCdSearchFile K3RES.BIN, MODELS.BIN found, then `\MOVIE.BIN;1` fails forever (1,250+ retries). CAUSE: MOVIE.BIN (3.75 GB) lives
  on LAYER 1 of this dual-layer disc, which has its OWN ISO9660 volume: PVD at LSN 2,072,976 (= layer 0's volume size), root dir record
  LBA 261 relative to (layer1 start - 16); MOVIE.BIN LBA 240000 -> absolute LSN 2,312,960 (measured: starts with `LINK` table like
  K3RES.BIN, last sector ends with MPEG end code 00 00 01 B9). The host's sceCdLayerSearchFile ignored the layer and searched layer 0.
  FIX (runtime src, no ABI header): fork `external/PS2Recomp/ps2xRuntime/src/lib/Kernel/Stubs/{CD.cpp,Helpers/Support.h}`: findIsoFile(..., layer1) and
  registerCdFile(..., layer1); sceCdLayerSearchFile passes layer 1 when $a2 == 1. (The earlier root-dir listing of 9 files was layer 0 only.)
  STATIC SWEEP (Fable condition 1) of 84 unbound named cd/sif/pad/mc/sound/fs functions with game callers: only sceScfGetLocalTimefromRTC
  (caller 0x1FBE18; libscf -> S-command RPC, would hit the same bind loop if reached), the sceFs* RPC wrappers (internal), scePadSetDmaCallback
  and sceSifQueryTotalFreeMemSize (1 caller each, plain). Nothing batched now; sceScf* gets an override when a run reaches it.
- 21:58 RUN 6 (series 2/8, work/run5/boot5.log): MOVIE.BIN now found (lsn 0x234b00 = layer-1 file; all 5 big files located). Game thread then parked
  at 0x110328 on semaphore 10 (wait=2:10, 0/1 and 1 waiter); thread 2 (entry 0x13ab70) hit `missing-target` JALR 0x144498 -> 0x13ABF0.
  FINDING: 0x13ABF0 is a 2-instruction vtable thunk (`j 0x110320; lw a0,8(a0)`) that Ghidra did not list as a function (no prologue, only
  reached through a vtable), so the recompiler produced nothing for it. Same class as Kessen II's "functions reached only through vtables".
  Sweep: code gaps not covered by any CSV function = 506 segments (253 end in return/jump; 0x13ABF0 is one). Fable condition 3 (a fix needing
  regeneration) applies: consulting Fable before changing the config.
- 22:05 Wrote tools/py/find_orphan_code.py (gap scan of the Ghidra CSV; 510 gap segments, 275 qualify: ends in return/jump or starts with an
  addiu-sp prologue; includes 0x13ABF0). Output work/k3_orphans.csv (not yet wired into make_recomp_config; waiting for Fable's answer on regeneration).
- 21:55 FABLE ANSWER (regeneration): MODIFY - approved as ONE regeneration (this boot counts 3/8). Conditions: (a) split gap segments at every
  `jr ra`/`j`+delay, entry at each sub-start not branched-to from earlier in segment; (b) reference scan (data words + jal/j targets into gaps),
  0x13ABF0 positive control, referenced fragment starts added too, record counts referenced vs heuristic-only; (c) only `jr ra` counts as return;
  (d) state how the recompiler sizes an entry-point function, assert full decode, branch exits hit known starts, no fall-through into next function;
  (e) keep old generated tree + old DLL, diff old vs new: only new functions + tables may differ, else stop and consult; (f) pass criterion BEFORE
  boot: thread 2 passes 0x144498 without missing-target and game thread wakes or reaches a NEW named stop. Batch only same-kind config additions
  (not the 16 cfc2 vi18 sites). Codex reviews the make_recomp_config/find_orphan_code diff before commit; content check before commit.
  Consult again if old/new diff shows changed existing functions, reference scan disagrees badly, or a recompiler source change is needed.
- 21:58 ORPHAN SCAN (find_orphan_code.py, Fable's conditions a-d): 510 gap segments -> 651 pieces; references into gaps 36 (data 30, jal/j 6);
  added 237 functions = 36 referenced + 201 heuristic-only; dropped 343 (no terminator/fall-through) + 71 (a branch leaves the piece);
  every referenced address is in the added set. NOTE: the positive control 0x13ABF0 is NOT referenced by any data word/jal (its pointer is built
  at run time or sits in heap vtables), it is in via the heuristic. Extents = CSV rows (recompiler takes End exclusive from the CSV).
  Merged CSV game/analysis/k3_ghidra.full.csv (63,243 rows); the config differs from the old one only in the ghidra_output path (verified by diff).
  Old tree hashes work/recomp/gen-old.sha, old config/DLL kept as *.before-orphans.*. Pass criterion for the next boot (written before it): thread 2
  passes 0x144498 with no missing-target at 0x13ABF0, and the game thread wakes or reaches a new named stop (a different stop = progress).
- 22:03 REGENERATION done (recompiler: 63,250 functions processed, 0 decode failures, 0 unhandled; 237 orphan_* + 3 new entry_* fallback files).
  OLD-vs-NEW DIFF (sha1 of every generated file): removed 0; changed 4 = register_functions.cpp, ps2_recompiled_functions.h, ps2_recompiled_stubs.h
  (expected tables) + entry_0035f390: its tail `j 0x15B250` is now a direct call to new orphan_0015b250 (was an unresolved dispatch). Explained and
  benign, no existing function body otherwise changed. Next: DLL rebuild (low priority), trap check, then boot 7 (series 3/8).
- 22:12 First DLL build FAILED: 5 orphans (0x44812c, 0x4485e0, 0x4488c0, 0x4488e0, 0x45180c) were data blocks past the real code end (~0x4481A8) that
  decoded as invalid instructions (generated `throw std::runtime_error`). Fix in find_orphan_code.py (Fable cond. d): every word must decode
  (valid SPECIAL funct / primary opcode), and code range for orphans ends at 0x4481A8 (earlier finding: data words from there). Regenerating.
- 22:16 Regenerated again (63,189 functions, 0 decode failures, no `throw`/ERROR in new files; diff vs old: only 4 expected files changed, 0 removed, 178 new:
  175 orphan_* + 3 entry_*), DLL rebuilt (434 s) and copied to out/kessen3/Release/game/code. Boot 7 (series 3/8) next. Pass criterion (written before): thread 2 passes
  0x144498 with no missing-target at 0x13ABF0; game thread wakes or reaches a new named stop.
- 22:25 RUN 7 (series 3/8, work/run6/boot6.log, with the 178 new functions): thread 2 passed 0x13ABF0 (criterion met: no missing-target there; it now sleeps on
  semaphore 16 at 0x110328 = a wait call) and the game thread hit a NEW stop: `missing-target` JALR 0x14428C -> 0x13AC00 (a function head that Ghidra cut off
  from entry_0013ac30; my script had dropped it as "falls through"). BUG FOUND in the script: segments were split at single nop words inside functions
  (delay-slot nops), so functions were cut in pieces. Fixed: two nop words in a row end a segment; a prologue piece that runs straight into a following
  orphan_/entry_ row is merged with it into one row (0x13AC00 + entry_0013ac30 -> [0x13AC00,0x13AC40)). Re-running generation (counts as a rebuild within
  the same batch, not a new boot). Same-stop rule: this is a different address, not the same stall twice.
- 22:30 Regenerated (63,181 functions, 0 decode failures, no throw/ERROR), DLL rebuilt. Old-vs-new: changed 4 (3 tables + entry_0035f390 whose tail `j 0x15B250` is a direct call now),
  removed 11 resumable-entry fallback files (entry_102460_0x1024e0, entry_115080_0x115120, ...: those mid-function resumes are now inside whole functions),
  new 171. Slip recorded: I deleted 15 "stale" files with a too-narrow filter, regenerated to restore them (rule: never delete generated files by a guessed filter;
  regenerate instead). Boot 8 (series 4/8). Pass criterion (before the run): game thread passes JALR 0x14428C -> 0x13AC00 with no missing-target;
  a different named stop = progress.
- 22:33 RUN 8 (series 4/8, work/run7/boot7.log) - CRITERION MET and a NON-STALL result (Fable condition: consult): no missing-target at all; the game
  reached its first movie (sceCdSearchFile of all 5 big files, then sceCdStStart on MOVIE.BIN lbn 0x234b01 and ~30 sceCdStRead chunks). At ~12 s (vsync 720)
  guest time stopped: guest_vps 60 -> 23 -> 0, ee_mhz 0, iop=96% of the game thread (iop_mhz=2367), `[iop:longwait] ms=1000 thevent 10 rpc_sid=0x4b534e48
  rpc_fn=181` x3,360 (the EE's SIF RPC to the game's own sound driver KOEISND, function 181, never completes; the host waits on it inline), 293k
  `[audio:drop] ... queued=12000` lines (log 24 MB). Game thread parked at 0x110328 (ra 0x43F928), thread 4 entry 0x43CCF8 present. The exe did not stop
  in time (exit 3, 70 s) and exited by itself; process confirmed gone. Not a repeat of an earlier stall (new class).
- 22:40 FABLE ANSWER (sound RPC runaway): MODIFY. Analysis approved (no launch needed). Boots stay in the series (4/8 used) but only with a named cause + pass
  criterion written first, one boot per named change, external hard kill 60 s (kill only our own pid, confirm gone), at most 2 of the remaining 4 boots on this
  symptom before consulting again. Order: (0) dedupe boot7.log + give-up dump: which IOP thread RUNS, is its PC moving, top imports, fn sequence sent to
  KSNH before 181 (did earlier 181s complete?), spin vs block; (1) Kessen II comparison (poll-loop fast-forward proof conditions, is that switch on here);
  (2) local decompile of the KSNH RPC server/handler only as far as naming the awaited event; (3) fix + one boot. Traps: thread-1 wait on 0x4155 may be idle state;
  fn 181 may differ between builds; EE wait may be circular (inline design); verify the first MOVIE.BIN chunk bytes are a valid stream header; the two recent
  overrides and 178 new functions are unproven upstream inputs. No hack forcing RPC 181 to complete. Docs-only PCSX2 notes for SLUS-21119 allowed. IRX decompile
  and stream bytes stay in work/.
- 22:55 STATIC FINDINGS (step 0-2, no launch): (1) The stuck wait is IOP-side: a KOEISND routine at IOP 0x68218-import caller 0x58128 (ring-buffer write: if
  wptr+len > limit then WaitEventFlag(flag, 0x100000, 0), clear-flag import 0x68208 in the loop) waits for ring space. The only setters of 0x100000 are the stream
  refill routine at ~0x56670-0x567c8 (sceSdVoiceTrans [libsd #0x11] then SetEventFlag/iSetEventFlag(0x100000)), i.e. the SPU2 IRQ/DMA refill chain. All 13 IOP
  threads are asleep (state 3), two timers armed, so no IOP thread is spinning: the IOP idles and the host fast-forwards time (iop_mhz 2367) waiting for an
  event that nothing raises. Same architecture as Kessen II (its docs/plan.md 240-256: "ring drained only by the SPU2 IRQ handler"; K2's IRQ chain broke there).
  (2) This run used the default `--spu2 toolkit` (log line `[spu2] engine: toolkit`); K2's own notes call `--spu2 pcsx2` (kzspu2, PCSX2's SPU2 incl. IRQ/DMA
  completion callbacks into the IOP) the second opinion for sound bugs. (3) Fn 181 = ring write; earlier KSNH calls: not yet separated (log has none).
  OPEN: whether the EE side sends data the driver cannot place (EE-circular wait) - not shown by anything yet.
  BOOT 9 PLAN (series 5/8, 1st of max 2 on this symptom), the cheap discriminator = Fable's "second implementation behind a switch": same build, only
  `--spu2 pcsx2`. PASS CRITERION written before the run: (a) `[spu2] engine: PCSX2 SPU2 (kzspu2)` printed; (b) no `[iop:longwait]` for sid 0x4b534e48 and
  guest_vps stays ~60 through 30 s; => the toolkit SPU2's IRQ/DMA completion is the fault and K3 uses pcsx2 SPU2 by default (dev default only, noted for the user).
  If the same hang appears with both engines, the driver's inputs (EE side / CD stream) are wrong: stop and consult. Hard kill: `timeout 60`, log filtered of the
  repeating audio:drop line, own process only. Hands-off warning given before.
- 22:40 RUN 9 (series 5/8, work/run8/boot8.log, `--spu2 pcsx2`): `[spu2] engine: PCSX2 SPU2 (kzspu2)` confirmed, but the SAME hang at the same point (vsync 720,
  guest_vps 0, iop 98.5%, 1,130 longwait lines for sid 0x4b534e48, threads parked at the same PCs). Criterion (b) FAILED: the toolkit SPU2 is cleared as the cause, so the
  driver's inputs are suspect (EE side or CD stream), per the plan written before the run. Process gone, log filtered (130 KB). Series 5/8 used, 2nd boot on this
  symptom not yet used. Consulting Fable (instruction: stop and consult if both engines hang).
- 22:45 Offline check (disc image only): MOVIE.BIN LSN 0x234B00 holds a `LINK` table (150 entries, 2048 stride) and the stream the game started
  (lbn 0x234B01) begins with a valid MPEG-PS pack header (00 00 01 BA); so the first chunk is right data at the right place.
- 22:50 FABLE ANSWER (both SPU2 engines hang): MODIFY. Boot approved (series 6/8, 2nd and LAST on this symptom before another consult) only after static checks:
  (1) settle who runs sceMpeg (the stubs list binds 13 sceMpeg + 4 sceIpu names: mixed host/game library = SOP hang class); (2) read the sceCdStRead layer-1 path (clamp/wrap/zero-fill
  against layer-0 size); (3) fix the offline header check (follow LINK entry to first sub-file, explain lbn file+1). Instrument = driver inputs (cpp only): one line per RPC
  to sid 0x4b534e48 (fn, size, first words, completed?), at give-up the ring fields + the 181 buffer from IOP RAM, counts of VoiceTrans / transfer-complete / SPU2 IRQ / SetEventFlag(0x100000).
  Pass criteria: H1 len > capacity (or first 181 never completes); H2 many 181 completed, used near capacity, setters 0/stopped; H3 neither. No hack forcing 181 to complete.
  "SPU2 cleared" overstated (shared libsd/IRQ delivery/fast-forward still suspect). Deterministic 12 s only means not a race. Binding host sceMpeg not approved.
- 22:58 Static checks (Fable 1-3): (1) public sceMpeg/sceIpu calls ARE host-bound (13 sceMpeg + 4 sceIpu names in `stubs`, k3_recomp.toml 85-101; only internal `_sceMpeg*` helpers and
  sceMpegSetBuffType (no callers found) stay game code) - my earlier "game's own sceMpeg" note was wrong; PS2X_MPEG_AUDIO_LOG lives in the host demux, so it can print if sceMpegDemuxPssRing runs.
  (2) layer-1 read path: readCdSectors maps an lbn inside a registered file entry to image offset lsn*2048 (entry registered with the absolute layer-1 LSN), no clamp/zero-fill against layer 0
  (total-sector check only applies outside registered files); stream end = base+sectors = 0x3F3E3E OK. (3) LINK table sector 0 then stream from sector 1 (see header dump).
  Instrument added (cpp only, ps2xIOP): PS2X_IOP_RPCLOG=1 (each RPC: sid, fn, mode, send/recv size, server buffer, first 8 payload words, 4000 lines max) and
  PS2X_IOP_RAM_DUMP=<file> (2 MB IOP RAM at the first give-up; local game data, work/ only). exe rebuilt 22:37.
  BOOT 10 (series 6/8, last on this symptom): `--spu2 toolkit` (default), PS2X_PERF_LOG=1 PS2X_IOP_RPCLOG=1 PS2X_MPEG_AUDIO_LOG=1 PS2X_IOP_RAM_DUMP=work/run9/iopram.bin, 40 s, timeout 60, log filtered.
  PASS CRITERIA (written now): H1 = the first fn-181 payload length > ring capacity (read from the RAM dump) or the first 181 never completes; H2 = many 181 calls completed
  before the stall and used~capacity (and few/none VoiceTrans-setter events); H3 = neither (EE waits on an IOP reply). Offline: capacity/used read from the dump via the 0x580c0 routine's fields.
- 23:05 RUN 10 RESULT (series 6/8; work/run9/boot9.log, iopram.bin): H2 CONFIRMED, H1 excluded. (a) KSNH RPC order: fn176 (open) -> fn177 (rate 0xAC44=44100, 0x20) -> fn181 x N (each 4 bytes
  payload 0x1000 = "write 4096 bytes of audio", mode 1) -> fn179 (start) -> ... -> fn180/fn178 (stop/close) per movie. Movie 1 (stream from lbn 0x234B01): 62 chunks (254 KB) then 180/178: it ended normally.
  Movie 2 (stream from lbn 0x2350EA): 15 chunks, fn179, then 125 more chunks, then the ring is full and fn181 never returns. (b) IOP RAM dump: the ring structure at IOP 0x68D34 (found from the
  0x580C0 routine: base = module va 0x13634 + load base 0x55700): flag id 4, capacity (+48) = 0x44800, used (+56) = 0x44800 = FULL, state (+68) = 2, rate (+0x40) 0xAC44. So the driver accepted
  exactly one ring of audio and nothing drained it. (c) mpeg:audio lines show the movie code hands 4 KB PES audio packets (id 0xBD, "SShd" ADPCM) correctly, gen 1 and gen 2.
  Open: did movie 1 ever drain (62 chunks = 254 KB < 280 KB capacity, so it may never have needed to)? Movie 2's drain never started or stalled: the consumer is the SPU2 IRQ/DMA refill chain
  (K2 notes); both SPU2 engines fail the same, so suspect the start (fn179 -> key-on/IRQA setup) or the IOP-side IRQ delivery/timers/libsd shared by both engines.
  Series 6/8 used; the symptom's 2-boot budget is used up: consulting Fable before any further boot.
- 23:10 Pacing from the existing log (no launch): movie 1 (fn176 -> fn180) spans the vsync=300 perf line and ends before vsync=600; movie 2 starts after vsync ~300 and the EE blocks at vsync 720,
  i.e. movie 2 wrote ~140 chunks (573 KB = ~13 s of 44.1 kHz ADPCM) in at most ~7 s of guest time. Back-pressure by blocking on a full ring is the driver's design (the real console blocks
  the same way and relies on playback draining it), so the full ring is expected; the fault is that nothing drains it. Hypothesis C (unpaced feeder) therefore only explains WHEN the ring fills, not WHY it stays full.
- 22:48 FABLE ANSWER (ring full): MODIFY, boot approved (series 7/8; fresh budget for this symptom = this boot + one more with a named change and a criterion first). CORRECTION of the 23:05 note
  (so "nothing drained it" is WRONG): from boot9.log, movie 2 fed ~577 KB in <= 6.9 guest s (>= 83 KB/s) into a 280 KB ring, so >= ~232-297 KB were DRAINED during movie 2 (~35-43 KB/s,
  near real time); the drain chain worked while the EE ran; A ("never armed") refuted unless fn181 places fewer than 0x1000 bytes. The real question: why the blocked writer is never woken once the
  EE is parked in fn181. Fast-forward = consequence (poll_skip=on skips/s=0; idle jump nextIdleWake bounded by timers/DMA/SPU2; advanceSpu2 runs each pass). Traps to check: (1) fn181 mode=1 (no-wait RPC):
  on hardware the EE keeps running; inline we park it - does the drain/wake path need the EE (thread 11 does ~39,600 sifcmd#12+sifman#8 SIF sends per 5 s)? (2) servicePendingGuestCallbacks 100,000-instruction
  cap (iop_emulator.cpp ~878) may cut a refill handler before SetEventFlag; (3) servicingDmaInterrupts/servicingGuestCallbacks lock-outs; (4) lost wake-up: writer clears the flag inside its loop; count sets/clears
  of 0x100000; (5) IRQA behind an already-passed voice address never fires; (6) suppress audio:drop at source; (7) plan.md stamps ran ahead of the PC clock: use `date`. Boot changes: toolkit engine,
  cpp-only, 60 s kill, RAM dump again; print counters with IOP ms (rates per IOP second, the IOP runs 33-64x in the stall); periodic read of ring used (0x68D34+56) and state (+68); per core IRQ-enable, IRQA,
  stream voice address/envelope at give-up, VoiceTrans mode/size, handler budget cut-offs, servicing flags, sets and clears of 0x100000. PASS CRITERIA: D1 counters keep rising and `used` falls during the stall
  but the writer never wakes (event-flag/wake semantics); D2 counters go flat at the first longwait (EE dependence or lock-out; first counter to stop names the link); D3 counters flat before the ring filled
  (chain broke on its own, K2 IRQA style); A only if `used` never fell in movie 2. Still no hack forcing fn181 to complete. Also: derive the real audio byte rate from the disc's SShd header offline.
- 22:50 (PC clock) Added cpp-only diagnostics in ps2xIOP (exe rebuilt 22:43): PS2X_IOP_RING=<hex addr> prints, per fn181 RPC (`[iop:ringrpc]`) and every 250 IOP-ms inside the stalled wait
  (`[iop:ring]`): IOP ms, ring used (+56), state (+68), sets and clears of event flag 4 bit 0x100000, servicingDma/servicingGuestCallbacks flags, pending guest callbacks.
  BOOT 11 (series 7/8; first of this symptom's fresh 2-boot budget), same as run 10 + PS2X_IOP_RING=68d34, toolkit SPU2, 40 s, timeout 60, audio:drop filtered.
  PASS CRITERIA (Fable's, written before): D1 sets/clears/`used` keep changing (used falls) during the stall but the writer never wakes -> event-flag/wake semantics;
  D2 all counters go flat at the first longwait -> EE dependence or servicing lock-out (first counter to stop names the link); D3 counters flat BEFORE the ring filled -> chain broke on its own.
- 22:52 RUN 11 RESULT (series 7/8; work/run10/boot10.log) - D3 pattern: the refill chain works in movie 1 and never runs in movie 2.
  Movie 1 (IOP 1.5-6.5 s): fn176 1514 ms, fn177 1531, fn179 (start) 1599 with used 0x2800; afterwards `used` stays 0x2800-0x3000 (writes = drain) and flag-4 sets rise ~10/s (0 -> 61).
  Movie 1 ends fn180/fn178 at 6515 ms; movie 2: fn176 6748 (233 ms later), fn177 6765, fn179 6835 with used 0x6800 already queued; from then sets stay at 63 (no refill signal at all),
  used grows 0x6000 per ~0.47 s (writes ~ real-time rate, nothing drains), full (0x44800) at ~12 s IOP time, then the writer waits forever. servicing flags 0/0 and no pending callbacks:
  no lock-out, nothing pending. So the fault is a new stream that does not start draining after a previous stream was stopped 0.23 s earlier. Also correct: the 22:48 arithmetic ("drain worked in movie 2") was wrong.
  Candidates: (i) stop/start race exposed by zero-latency RPC (the stop's work finishes after the next start); (ii) driver state left by the stop (voice, IRQ enable, IRQA) that the host SPU2/libsd path does not reset;
  (iii) the first start's pre-fill 0x6800 vs 0x2800 (start threshold). Next: static read of KOEISND fn179/fn178/fn180 handlers (IOP 0x55700 base).
- 22:58 STATIC (KOEISND, IOP load base 0x55700; local, work/iopdis.py): RPC dispatcher 0x59964 (fn 176-187 jump table at va 0x12D30): 176 open (error if byte +118 set; init 0x562E8; byte118=1; 0x56374 resets ring pointers),
  177 set rate, 178 close (0x5629C stop; byte118=0), 179 start, 180 stop, 181 write (the ring writer 0x5807C). A "prefill phase" byte at 0x68DA7 (module va 0x136A7): the write routine (0x581C4-0x58244) runs
  the half-buffer refill 0x563F0 for phase 0 and 1 and increments it; start (179) completes phases <2, sets the byte to 2 and calls 0x573EC. NO code path found that resets this byte to 0
  (searched all sb/sh/sw with those offsets, one site increments, one sets 2). Dump during the movie-2 stall shows the byte = 2 and byte118 = 1. HYPOTHESIS P: movie 2 starts with the byte already 2, so the prefill
  (sceSdVoiceTrans into SPU RAM + IRQ arming done by 0x563F0) is skipped and playback never begins; whether the real console resets it elsewhere (SPU2 IRQ handler at stream end?) is open.
  BOOT 12 (series 8/8, diagnostic only, no behaviour change): the existing import trace PS2X_IOP_TRACE_IMPORTS=55700-6f700 with PS2X_IOP_TRACE_LIB=libsd, extended in cpp with
  PS2X_IOP_TRACE_MS windows 1450-1750 (movie 1 start) and 6400-7200 (movie 1 stop + movie 2 start), limit 6000 lines. PASS CRITERIA (before the run): P supported if movie 1's window shows VoiceTrans (libsd#17) and
  IRQ/attr setup calls that movie 2's window lacks; if both windows show the same libsd call pattern then the difference is in how the host SPU2/IRQ layer reacts (then trace SPU2 IRQ/DMA events next); if
  movie 2 shows the calls but with errors/odd args, record them. After this boot the series cap (8/8) is reached: further boots need Fable's new approval.
- 22:56 RUN 12 RESULT (series 8/8; work/run11/boot11.log): the 6000-line limit was used up inside window 1 by polling spam (libsd#6 GetParam from 0x5C508/0x5C52C/0x6443C: 5,900 of 6,000 lines),
  so window 2 (movie 2 start) is EMPTY. What window 1 shows (movie 1 start, IOP 1.5-1.7 s), i.e. the working sequence: prefill VoiceTrans x2 pairs (libsd#17 to SPU addr 0x5010/0x6010 and
  0x5810/0x6810 from IOP 0x83440/0xC7C40...) at 1533 ms (at the first writes, state byte 0->2), then at fn179 (1601 ms): SetAddr (#9: IRQA 0x206D/0x216D/0x206F... with voice addrs 0x5010/0x6010), SetSpu2IntrHandler
  (#27, handler 0x56930), SetCoreAttr/SetSwitch (#7 0x1501 key-on-ish, #10), SetAddr 0x1F01 (IRQ address 0x5810), then IRQ-driven refills (#9 0x1F01, #17 mode 8 = PIO, #19 status).
  So a working start = prefill + arm IRQ handler + key-on + IRQA, all on stream 1. Window 2 still needed to show whether stream 2 repeats it. Series cap 8/8 reached: consulting Fable for one more boot.
  Change made (cpp only): PS2X_IOP_TRACE_SKIP_ORD=6 skips the polling ordinal so the 6000-line budget is not wasted.
- 22:59 FABLE ANSWER (one more trace boot): APPROVE run 13 (9th boot, diagnostic only; one more only for a named change; if movie 2 repeats the same calls the SPU2 IRQ/DMA event trace is that boot without a new consult;
  any behaviour change (HLE fix, byte reset) needs a new consult). Conditions: confirm the skip drops only ordinal 6 and both windows are filled (if window 2 is empty again the run is VOID); keep RPCLOG with timestamps;
  add the phase byte to the periodic print if cheap (done: `phase=` and `open=` in [iop:ringrpc]); trap list: the byte may be a correlate (search writes to the containing struct, memset in open/close, handler 0x56930 writes);
  alternative Q: teardown at movie 1's end (what follows fn180/178: IRQ off, SetSpu2IntrHandler(0), key-off, final handler call?) - widen window 2 to include it; check whether movie 1 stopped at its natural end or early;
  branch 2 means the host IRQ delivery/intr-handler dispatch layer, not the SPU2 engine; add a partial-pattern branch (arming present/prefill absent or reverse). Fix must restore environment/HLE behaviour, never force the byte.
- 23:01 RUN 13 RESULT (series run 9; work/run12/boot12.log; trace VALID: only 100 import lines in total, both windows filled, budget not hit): BRANCH 2 (same call pattern, host IRQ side).
  Movie 2 repeats movie 1 exactly: prefill pairs (libsd#17 to 0x5010/0x6010/0x5810/0x6810) at 6766 ms, start (fn179) at 6836 ms with the same SetAddr x4, SetSpu2IntrHandler(0x56930), key-on (#7 0x1501), IRQA 0x1F01=0x5810, enable (#11).
  Difference: after the start in movie 1 the IRQ handler ran 81 ms later (1681 ms: refill VoiceTrans, status) and kept running about every 81 ms to 6477 ms; in movie 2 NOTHING follows the start up to the window end (7300 ms), i.e. the SPU2 IRQ never fires.
  Phase byte was already 2 at movie 2's start (phase=2 open=0 at fn176) but the prefill pairs DID run, so the phase byte is a correlate, not the cause (hypothesis P refuted). Movie 1 teardown: last refill 6477 (end-of-data path 0x5685C),
  fn180 at 6517 does 2x SetCoreAttr(0x1601 core0/1) only; fn178 close; no SetSpu2IntrHandler(0) -> handler stays registered, IRQA/IRQ-enable state left as is.
  Next (named, Fable-allowed without new consult): look at host-side IRQ delivery: why the second IRQ chain never starts: candidates = SPU2 IRQ latched/pending flag from the previous stream not cleared (no new edge), IRQ-enable bit (core attr 0x1601 stop write) not re-set by the start's #7 0x1501 in our libsd, IRQA compare against a voice position that does not advance (voice not keyed because still 'playing' or ENDX).
- 23:08 BOOT 14 (series run 10; the named SPU2 IRQ/DMA trace boot Fable allowed for branch 2; diagnostic only, existing PS2X_SPU2_IRQ_LOG=1 switch, no code change, toolkit SPU2, 30 s, timeout 60):
  PASS CRITERIA before the run: compare IRQ lines around movie 1 start (~1.6 s IOP), movie 1 end (~6.5 s) and movie 2 start (~6.84 s). (a) movie 2 shows ATTR irqEnable=1 and IRQA=0x5810 but no "IRQ raised": voice not reading blocks (not keyed/ended) or irqInfo bit stuck -> look at voice state/irqInfo; (b) no ATTR irqEnable=1 write in movie 2: libsd enable not reaching the chip (stale cached ATTR); (c) IRQ raised in movie 2 but the handler/event is not delivered: delivery layer (EventIrq consumption).
- 23:20 RUN 14 RESULT + ROOT-CAUSE LEAD (work/run13/boot13.log, work/scan_pes.py offline on the disc): cases (c)/(a) refuted in the sense of the chip: in movie 2 the SPU2 voices 22/23 DO play but hit a loop-end block (flags=0x53) at SPU word 0x2BF8 (block 126 of the half buffer)
  every pass and jump back to 0x2808, so the IRQ address 0x2C08 is never read = no IRQ = no refill. In movie 1 the loop end is at 0x3000 (flags 3, the driver's own end marker). 0x53 is ASCII 'S': header text ("SShd"/"SSbd") inside the ADPCM data.
  Offline scan of the disc: movie 1 has ONE audio sub-stream (packets prefixed ff a1 00 00, one SShd header); movie 2 has TWO audio tracks interleaved (prefix ff a1 00 00 and ff a1 00 01, each packet pair with its own SShd header; 202 packets in the first 3 MB, alternating).
  So the host demux hands BOTH tracks to the game's audio callback (or fails to filter the track byte), the sound driver gets two interleaved streams, header text lands in the ADPCM blocks and a flag byte 0x53 ends the loop early -> no IRQ -> the ring never drains.
  Next (static, free): how the fork's sceMpeg demux selects audio (track/channel byte, sceMpegAddStrCallback channel arg) and what the game registers.
- 23:25 STATIC FINDING (game code, local): the game registers its movie stream callbacks at 0x43ABEC/0x43AC1C/0x43AC4C via wrapper 0x43CAA0 -> sceMpegAddStrCallback(mpeg, type, channel, cb, data): type 0 (video), type 3 and type 4 (audio), each with a channel number
  read from the movie descriptor ([desc+72/76/80]); callbacks 0x43B060 (type 3) / 0x43B140 (type 4) do NOT check the track byte: they skip 4 bytes (the ff a1 00 0T sub-header) and copy the rest to the sound driver.
  Our host (`ps2xRuntime/src/lib/Kernel/Stubs/MPEG.cpp`, matchingStreamCallbacks()) matches callbacks by stream TYPE only and ignores the registered channel, so in movie 2 (two interleaved audio tracks T=0/T=1, each with its own SShd header)
  BOTH tracks are fed to the one callback: header text and the other track's blocks land in the ADPCM stream (flag byte 0x53 = 'S' at a block position -> loop-end -> no IRQ at 0x2C08 -> ring never drains -> EE blocks in fn181).
  The real libmpeg filters audio packets by the channel given to sceMpegAddStrCallback. Candidate fix: in the demux, deliver an audio packet only to callbacks whose registered channel equals the packet's channel (candidate field: byte 3 'T' of the sub-header, or low nibble of byte 1 (0xA1 -> 1 in BOTH tracks, so it cannot be the separator)).
  Unknown: which channel value the game registers in movie 1/2 and whether it maps to T. Needs one cheap log (env-gated, cpp) of the AddStrCallback arguments, then the filter. Series cap exceeded -> consult Fable before the boot.
- 23:30 FABLE ANSWER (MPEG channel fix): APPROVE boots A and B (cap 2, 40 s, kill at 60 s, hands-off notice; a third only for a named change written first; Codex review of the filter before commit). Modifications: (1) free offline control first (done below);
  (2) boot A also logs per audio packet the stream type the host assigned, which registered callbacks got it, the 4 sub-header bytes, and [desc+72/76/80]; lead (unverified): types 0 M2V,1 IPU,2 PCM,3 ADPCM,4 DATA; check whether 0xA1 packets go to BOTH type 3 and 4 callbacks;
  (3) branch: registered channel wildcard-looking (negative/0xFF) or matching neither T -> M stays open, no invented mapping; (4) boot B: filter behind an env switch (off = old behaviour), log delivered/dropped per (type,channel); pass: movie 2 dropped>0 and exactly one T delivered, movie 1 dropped=0;
  (5) filter inside matchingStreamCallbacks via queueStreamCallbackEvent (dropped packet takes the existing no-callback path, never the hold/stopAt path); check audio clock/PTS bookkeeping not advanced by the dropped track; (6) audio only; correct sound needs the user's ear later (queue it).
  OFFLINE CONTROL (work/scan_pes.py arithmetic): with both tracks interleaved the first packet leaves 4033 data bytes = 252 blocks + 1 byte, so the second packet's header text 'SShd' starts at byte 1 of block 252 = a block FLAG byte = 'S' = 0x53; with the driver's 0x20-byte interleave block 252 maps to block 126 of the channel's half buffer = SPU word 0x2BF8 exactly as run 14 shows. M reproduced offline.
- 23:40 Built (exe 22:56 PC clock): MPEG.cpp (runtime .cpp only): PS2X_MPEG_AUDIO_LOG=1 now also prints [mpeg:addstr] (type, channel, func of every registered stream callback) and [mpeg:audiopkt] (4 sub-header bytes, len, channel byte 3; first 60); PS2X_MPEG_AUDIO_FILTER=b3 (off by default) drops an audio packet for callbacks whose registered channel != byte 3 (logs [mpeg:audiofilter], first 40 + running total).
  BOOT A (series 1/2 of the new allowance): filter OFF, logs on, 30 s. Criteria are Fable's 23:30 list.
- 23:45 BOOT A RESULT (work/run14/bootA.log): M SUPPORTED. Game registers: movie 1 video ch0 + ADPCM type 3 channel 0 (cb 0x43B060), all movie 1 packets have byte3 = 0 (matches);
  movie 2 video ch0 + ADPCM type 3 channel **1** -> the game selects track T=1, while the host delivered both tracks. Only type 3 (no type 4 registered at runtime). Rule for boot B: byte 3 == registered channel.
- 23:55 BOOT B RESULT (work/run15/bootB.log, PS2X_MPEG_AUDIO_FILTER=b3, 40 s): PASS. Movie 2 no longer stalls: fn181 completes (478 writes), ring `used` stays 0x3000-0x3800 at IOP 39.8 s, flag-4 sets 469 (refill chain alive), guest_vps 60.0 all run, 2402 vsyncs, normal exit, no longwait/give-up.
  Filter dropped T=0 packets for the T=1 callback (>=40 logged); movie 1 behaviour identical to before (62 chunks, sets 61 at stop, same fn176-180 times as run 13). Screenshots at 32 s and 40 s show movie 2's picture (ship fleet, then a woman in fire); the frame appears narrow (about 160x336 inside the 640x448 shot):
  OPEN: check movie 2 picture size/aspect (decoder width? screenshot crop?) separately. Sound correctness (right track, no noise) is for the user's ear later (queue).
  SERIES: new allowance 2/2 used. Next (no boot needed): make the filter default-on (it only affects multi-channel streams), Codex review, content check, local commits with Fable approval.
- 00:00 NAMED CHANGE (third boot of the allowance, written before the run): the filter is now default-on (only for sub-header ff a0+n 00 0T packets), PS2X_MPEG_AUDIO_FILTER=off disables. Verification boot C (hands off, 30 s, no filter env var): PASS = same as boot B (ring used <= 0x3800 at the end, sets rising past 400, guest_vps 60, no longwait, movie 2 picture in the shots).
- 00:05 BOOT C RESULT: PASS (default-on filter): 30 s, 1800 vsyncs (59.94/s), ring used 0x3800 at the end, flag sets 345, no longwait. Allowance 3/3 used. Next: Codex review (fork diff: CD.cpp, Support.h, MPEG.cpp, IOP diagnostics; tools/py/find_orphan_code.py), content check, Fable approval for local commits.
- 00:15 CODEX REVIEW 1 (work/codex_review1.md; 12 findings + 4 opportunities). Fixed in code (cpp only): #8 host-folder layer-1 fallthrough kept (miss is final only for a disc image), #9 audio signature now ff a? 00 0T(<16), #10 LSN+bias widened to 64 bit, #11 diagnostic atomics gated by PS2X_IOP_RING (relaxed), #12 counter renamed rejected_matches, cached log flag.
  Script fixes: #1 (delay-slot nop dropped: real; the old rule also rejected 102 valid small leaf functions `...; jr ra; nop`) and #3 (0x2D = SDR is valid, removed from badop). New output work/k3_ghidra.full.new.csv: +102 orphan rows, 9 end addresses +4, nothing removed (old csv saved work/k3_ghidra.full.prev.csv).
  Accepted/deferred with reason: #2/#4/#5/#6/#7 (head-merge/branch-validation/ref heuristics): the script is a one-off analysis aid; its output is validated downstream by the recompiler (0 decode failures) and by running; only 1 head merge (0x13AC00) is applied and verified by run 7/8; risk recorded here. Opportunity (use the Rabbitizer decoder instead) = later cleanup, not now.
  PENDING: regenerate with the new CSV (+102 functions), rebuild DLL, one verification boot (criteria = boot C, plus no missing-target); needs Fable approval (regeneration) - in the consult below. Review round 2 after that.
- CLOCK NOTE (real PC clock, `date` 23:04 EST Mon 2026-12-21): the "HH:MM" stamps in the entries above from "22:50" on ran ahead of the real clock (about 70 min by the last ones); use `date` between steps; Auto Mode deadline Tue 14:00 EST by the real clock. Last hourly update to the user: sent in text after Codex round 1 at about real 23:02.
- FABLE ANSWER (regeneration/commits, real ~23:04): (1) approve regeneration after a pre-check (done: 102 new rows 4-aligned, inside code, no overlap with any non-caseD row; 9 end changes no overlap) and diff of generated/ (expect 102 new + 9 changed + tables, else stop); boot D = new runtime + new game DLL together: boot C criteria + no missing-target/decode failure + filter rejected_matches > 0 in movie 2 (proves Codex fix #9 still matches); if D fails, attribution boot E = new runtime + k3_game.before-orphans.dll; cap 2 launches. A pass = "no regression", not proof the 102 are right.
  (2) Fork commits only after boot D passes (runtime edited after the 22:58 build); project commit after D; Codex round 2 on whole changed files after (commit first, fixes in follow-ups). Fork split: MPEG diagnostics folded into the filter commit, 3 ps2xIOP files separate; run content-check by hand over the fork diff too; check diagnostics write under work/ only; fix CLAUDE.md fork-branch line (kessen3); commit message notes default-on filter only acts on multi-channel `ff a? 00 0T` streams, off switch PS2X_MPEG_AUDIO_FILTER=off.
  Fail-old/pass-new: boot A (filter off) was a 30 s run that did NOT reach the stall window... see run 13/9: the stall is shown by runs 8-13 (movie 2 stall at IOP ~12 s); boot A at 30 s with filter off: record below after checking its log.
  OPEN for the user: movie 2 picture narrow (~160x336 in shot); audio track correctness by ear.
- (real 23:16) Regenerated with the new CSV: generated/ diff = 102 new + 9 changed orphan files + 3 tables, 0 removed, 0 decode failures, no ERROR lines (gen-before-leaf.sha vs gen-after-leaf.sha). DLL (434 s) and exe rebuilt at real 23:14 (runtime with Codex fixes). BOOT D (hands off, 30 s, no env switches except logging): criteria = boot C + no missing-target/decode failure + `PS2X_MPEG_AUDIO_LOG=1` shows [mpeg:audiofilter] rejected_matches>0.
  Fail-old arm confirmed from boot A's log (filter off): ring full at IOP 11.8 s, used=0x44800, fn181 never returns = the stall; B/C pass-new arm: used <= 0x3800 and sets rising.
- (real 23:16) BOOT D RESULT: PASS (work/run17/bootD.log): 30 s, 1799 vsyncs, ring used 0x3800, sets 345 (identical to boot C), 0 longwait/missing-target/decode failure, [mpeg:audiofilter] rejected_matches=40. = no regression with +102 leaf functions and the Codex-fixed runtime. Allowance 4/4 used. Next: content checks, commits (fork first), Codex round 2.
- (real 23:20) Commits (local): fork 9dbbf47 (CD layer-1 + MPEG audio filter), fork 66b1e32 (IOP diagnostics), project 5eee5c2. CODEX ROUND 2 (work/codex_review2.md): one finding, single-layer ISO regression in registerCdFile (layer-1 request on an image without a second volume must fall back to the ordinary search): fixed (noLayer1Volume out flag in Support.h, exe rebuilt 23:17); to be verified by the next boot (dual-layer path must still find MOVIE.BIN: movies play) then committed as a follow-up; round 3 on that fix.
- FABLE ANSWER (real ~23:22) 120 s progress boot: APPROVED (timeout 150, own PID, defaults + PS2X_PERF_LOG=1, shots/10 s, old shots deleted, normal close at 120 s). At most one more boot: a named change for a stall/crash it exposes, or the same run extended to <=300 s if movie 2 is still healthy at 120 s; scripted START presses = new consult.
  CRITERIA (before run): (a) movie 2 plays as in boot D; (b) no crash/give-up/longwait for 120 s, guest_vps median >= 59.5 over the 5 s lines and no line < 55 outside a load/scene transition; (c) record the screen reached + first error/stall with guest PC; classify stalls by the log (vsync rising, guest_vps, last file/overlay load, ring state, pad polling), identical screenshots alone are not a stall.
  Also: record which path found MOVIE.BIN (layer-1 volume present); the new single-layer fallback branch is NOT exercised by this disc, so the follow-up commit says "not exercised", not "verified"; follow-up commit of the Support.h fix pre-approved if (a),(b) pass, Codex round 3 clean, content check clean. Memory-card prompt / press-START waiting hands-off is an expected end state; attract-loop returning to movie 1 is a free stream stop/start test (ring must drain again). Exe time must be >= 23:17, DLL current.
- (real 23:25) BOOT 120 s RESULT (work/run18/boot18.log + shots + montage.png): (a) PASS movie 2 plays through (last fn181 at IOP 49 s, ring used 0x3000-0x3800 throughout); (b) PASS 7200 vsyncs in 120.04 s, guest_vps 59.8-60.2 on every 5 s line (median 60.0, none < 55), 0 longwait, 0 missing-target/decode/give-up, normal close, no relaunch; DLL current, exe 23:17.
  (c) SCREEN REACHED: after the two intro movies the **KESSEN III title screen with "PRESS START BUTTON"** (shots at ~80-100 s); at 110 s a grey frame (fade/transition) and a third sceCdStStart (movie 2's LBN again = attract loop or next movie); game thread pc=0x110198 polling, thread 2 sleeping: not a stall (vsync rising, frames change).
  MOVIE.BIN was found on the layer-1 volume (K3RES.BIN/MODELS.BIN found as before); the single-layer fallback branch of the Support.h fix is NOT exercised by this disc.
  OPEN: the whole picture (movies and title) is squeezed into a ~160x336 rectangle of the 640x448 shot: a window/viewport size problem, not the movie decoder (the title has the same shape); to check the window size the app opens and the GS display rectangle. Sound by ear: queued for the user.
- (real 23:30) Codex rounds 3-4 on the Support.h single-layer fallback: R3 found the fallback skipped the ordinary ISO search (now delegates to registerCdFile(...,false)); R4 found an I/O error on a present second volume was treated as "no second volume" (now only: layer0Sectors<32, nothing past layer 0, or no CD001 at the second PVD). Round 5 pending. Exe rebuilt 23:22. REGRESSION BOOT E (hands off, 30 s, same criteria as boot D: ring used <=0x3800, sets ~345, 1799 vsyncs, no longwait; the dual-layer path must still find MOVIE.BIN since the movies play) - same kind of run as boot D, written before launch.
- (real 23:31) BOOT E: PASS (work/run19/bootE.log): 1800 vsyncs/30 s, ring used 0x3800, sets 345, 0 longwait/missing-target, K3RES/MODELS/STREAM found. Codex R5: only 'file_size error must return failure, not pastEnd': applied (trivial, no behavioural change on this disc); no further round needed for a 2-line guard.
- FABLE ANSWER (real ~23:35) scripted-input boot: APPROVED, one hands-off boot (200 s max, timeout 240, own PID) + at most one more for a single named change; new press kinds (menu navigation into a new game, anything writing the card) need a new consult. Rules: syntax `T:button[/hold][*N]`, T in game seconds; confirm the script loaded with the expected step count from the log else the run is VOID; START times from run 18 (title shots 80-105 s; third StStart between game_time 100 and 110 s); /0.5 holds; presses >= 6-8 s apart; only START, START and <=2 crosses in this first run; back up mc0/mc1 (hashes) and compare after (both folders are EMPTY now = no card files); stop conditions: crash, give-up, longwait, any card write; pad readiness checked from the log before concluding a press was ignored; classify by log; exploratory: PASS = screens recorded.
  SCRIPT (before launch): `--input "88:start/0.5 94:start/0.5 104:cross/0.5 114:cross/0.5"`, 160 s, shots every 4 s, PS2X_PERF_LOG=1. Criteria: (a) no crash/give-up/longwait, guest_vps >= 55 on every 5 s line except load transitions (named from the log after the fact as listed), median >= 59.5; (b) screens recorded; (c) first error/stall + guest PC.
- (real 23:40) BOOT 20 RESULT (work/run20/boot20.log, shots, montage.png/menu.png): script loaded (4 input lines logged at t=88.0/94.0/104.0/114.0). 160.1 s, 9604 vsyncs (59.99/s), guest_vps 59.8-60.2 on EVERY 5 s line, 0 longwait/missing-target/give-up, normal close, no card file written (mc0/mc1 still empty).
  Screens: title "PRESS START" -> START (t=88/94) -> dialog "There is no Kessen III save data on the memory card (MEMORY CARD slot 1). Will begin a game without loading system data" -> cross (t=104) -> main menu (Continue / **New Game** / Scrolls, cursor on New Game) -> cross (t=114) on New Game -> a THIRD movie stream starts (sceCdStStart lbn 0x238d83; the new game's opening) and plays at 60 vps for the rest of the run.
  Pad readiness: presses were accepted (the menu reacted to every press). First error/stall: none. OPEN unchanged: the picture is squeezed horizontally (menus readable but narrow), sound by ear.
  Next candidates (each needs its own Fable consult as menu navigation): let the opening movie finish and see the first game screen; the squeeze (host presentation) fix.
- FABLE ANSWER (real ~23:36) geometry diagnostic: MODIFY then APPROVED one 25 s hands-off boot. Done: logs on change (`[present:geom]` in ps2_runtime.cpp present path with frame/aspect/crop/dst; `[gs:readback]` in app/gs_pcsx2.cpp with target and result size); GS register dump skipped (kzgs API; the readback result vs target already splits the cases).
  CRITERION (before run): the culprit = earliest changed field in the chain readback target -> readback result -> frame size -> aspect/crop -> dst rect. Reading: result 160 while target 640x448 = kzgs display rectangle (MAGH/DW handling); target 160 = present box/window feedback; aspect 0 + crop 0.75 = separate height fault (336 = 448*0.75). Two faults possible, do not let one fix claim both. Exe 23:30. Second boot only if the log names one cause, with its pass criterion first (`Texture loaded 640x448` after movie start and the picture fills the shot); renderer change -> Codex review before commit.
- (real 23:44) BOOT 21 RESULT (work/run21/boot21.log): FIRST CHANGE = kzgs readback: seq=1 target 640x448 -> result 640x448 (black frame); seq=3 target 640x448 -> result **160x448**; present frame/dst then follow (160 wide, centred), aspect 0 crop 1 window 640x448. So the culprit is the GS display rectangle PCSX2/kzgs derives (width 160 = DW+1 / (MAGH+1) with the game's DISPLAY value), not the window/aspect. Next (named, diagnostic, same investigation): PS2X_GS_DISP_LOG=1 prints SetDefDispEnv args and the DISPLAY value (DX/DY/MAGH/MAGV/DW/DH) the game puts; one 20 s boot. Criterion: DW+1 / (MAGH+1) = 160 names which stub input is wrong (w, omode/interlace from sceGsResetGraph, or a direct register write path).
- (real 23:47) BOOT 22 (work/run22): PS2X_GS_DISP_LOG showed NO [gs:dispenv] lines: the game does not call the host sceGsSetDefDispEnv/PutDispEnv; it sets DISPLAY itself. Added [gs:privregs] (registers handed to kzgs, on change) in app/gs_pcsx2.cpp; BOOT 23 (20 s, same kind): criterion = DW+1 / MAG = 160 in DISPLAY1/2 names a register-level cause (MAGH or DW as the game wrote them), else a kzgs-side reading.
- (real 23:55) BOOT 23 (work/run23): game DISPLAY1/2 = DW+1 2560, MAG 4 (MAGH=3), DH+1 448, PMODE 0x8067 (both circuits), SMODE2 1, DISPFB psm 24-bit alternating 0x9400/0x948c: registers are CORRECT (640x448). kzgs ReadbackScaled w=min(max, current texture width) so the GS output texture itself is 160 wide: PCSX2 derives the width (SetRects: min(DW/MAGH, DW/(VideoModeDividers[videomode].x+1))). Added KZGS_DISPLAY_LOG (kzgs.cpp, on change: current texture size, both circuits' enabled/displayRect/mag/framebufferRect, videomode, interlaced, FFMD). BOOT 24 (20 s): criterion = whichever of displayRect width / mag / videomode is 160 or off names the PCSX2 input (SMODE1 videomode divider vs MAGH).
- (real 23:58) BOOT 24 RESULT (work/run24/boot24.log) = ROOT CAUSE of the squeezed picture: PCSX2's CRTC briefly sees the boot-default DISPLAY (DW 639, MAGH 0, PMODE 1) = a 160x448 GS output (`min(640, DW/(NTSC divider 3+1))`), kzgs reports current=160x448; the app's readbackSize() (target = present box) then latches: the present box is built from the FRAME width when no display aspect is set (g_displayAspect = 0 in ps2_runtime.cpp; app/player.cpp playerConfigure is never called in this skeleton, so the settings/aspect layer from Kessen II is not wired yet), box = 160 -> readback target 160x448 -> every later frame (current=640x448 from the real DISPLAY 2559/MAG4) is read back at most 160 wide. Not a decoder, GS-register or movie fault.
  FIX (named, minimal): in the fork's present path, aspect <= 0 means the PS2's own 4:3 (box width = height * 4/3), independent of the frame width, so a transient narrow frame cannot shrink the target. PASS CRITERIA (before): `readback scaled to at most 597x448` (or equal to the window's 4:3 box) and `[gs:readback] result` 597x448 after the real DISPLAY; the shots show the picture filling a 4:3 box (title and menu fill about 597 px of the 640 px shot); fps unaffected. Renderer path -> Codex review before commit. Wiring the player/settings layer (window size, aspect choice, launcher manifest) stays a later task.
- (real 24:02) BOOT 25 RESULT (work/run25): PASS. readback target stays 597x448 (4:3 box in the 640x448 window), the transient 160x448 frame at seq=3 is read at 160 once and the next frame is 597x448 again (no latch); shots show the movie picture correct (letterboxed 4:3). 2404 vsyncs/40 s. Next: Codex review of the diffs (ps2_runtime.cpp aspect default; diagnostics in GS.cpp, gs_pcsx2.cpp, kzgs.cpp), then commits.
- (real 24:05) Commits: fork (present 4:3 default + GS diagnostics), project 8eee17f. Codex review 6: no issues. Note: tools/content-check.sh flags the fork's upstream ps2_runtime.cpp as 'generated code' (it uses the runtime's function-table symbol; my diff adds none): false positive, recorded; the fork has no hook, the check is run by hand.
- (real 23:41) FABLE ANSWER (new-game exploration): MODIFY/approved. Cap 2 launches (no third without a consult). Run 1 = 300 s as scripted (prefix 88/94/104/114 + crosses every 15 s 135..240). Run 2 default = NO-PRESS arm (prefix only, nothing after 114, long enough to see movie 3 end and the next screen) unless run 1 shows a stall needing a targeted change (name it first). Card writes acceptable on a scratch card if mc0/mc1 are the run-folder scratch dirs (CONFIRMED: each run dir has its own mc0/mc1 created by the exe, cwd = run dir) and both are hashed before/after; a write = finding, copy to work/ as evidence, series ends until recorded.
  CRITERIA (before run 1): on-course = shots at ~88-120 s match boot 20/25 (title, notice, menu, movie start) else off course and counts. Read the log only up to the FIRST event. Stop conditions (checked after): card write, crash, give-up, longwait, missing-target. Stuck-in-menu = identical shots across 3+ presses (result, not reason for more presses). Record: scene/overlay sequence, vps/underruns, first stall with guest PC. vps during skipped movie/load is not a speed baseline. Old shots deleted first; exe time stamp in log; verbose toolkit logs off; close by own PID; check process list for self-relaunch.
- (real 23:46) RUN 1 RESULT (work/run26, 300 s, launch 1 of 2): ON COURSE (title 84 s, menu with New Game 108 s, opening movie from ~132 s). No crash/stall/longwait/missing-target, 18001 vsyncs (59.99/s), mc0/mc1 empty (no card writes). The crosses at 135-240 s did NOT skip the opening movie: it was still playing at 276 s (fire/castle sequence, picture correct 4:3). Nothing past the movie reached yet. Run 2 (the last allowed launch) = no-press arm, prefix only, 480 s, to see the movie end and the next screen.
- (real 00:03) RUN 2 RESULT (work/run27, 480 s, launch 2 of 2, no presses after 114 s): ON COURSE; opening movie ended ~320 s, a 'Loading...' screen, then the FIRST GAME SCENE (a general on horseback with troops) drew; at ~330 s [guest-branch:missing-target] JR source=0x36f59c (virtual call, ra=0x36f478) target=0x35f3b0, then the picture froze (identical shots 330-450 s, vsync still 60/s, EE 98.5% idle-loop, game_fps 0). No card writes. CAUSE: 0x35f3b0 (a 3-instruction vtable thunk: sb a2,11(a1); j 0x15b250) sits inside the analysis row entry_0035f390, so no callable entry was generated. FIX (no launch needed to prepare): vtable-pointer scan (work/vtscan.py: words in the data segments that point into code at non-function-starts after a jr ra) found 7 real function starts inside entry_ rows: 109b28, 1630b0, 163400, 35a0e0, 35f3b0, 381200, 38d550; csv rows split (old csv: work/k3_ghidra.full.before-vt.csv; generated code before: work/gen.before-vt). Launch cap (2) reached: verification boot needs a new Fable consult.
- (real 00:08) FABLE ANSWER (verification boot): MODIFY. Do NOT launch yet: the strict scan missed real starts (>=23 more in vtable context: 163410/163420/163430 inside my FUN_00163400, 1630c0 inside FUN_001630b0, entry_ rows 162ef0 162f00 1639e0 1639f0 1b9660 1c4d90 1c4ed0 213a70 363420 213990 344070 349520 379410 379460 379620 381280 381300, and two in NO row: 164b60, 2a68f0). New accept rule: referring data word has a neighbour (+-4/+-8) that is a known function start and the target is not a known start; classify by first instructions; record every candidate's disposition here; ambiguous (108100/129100/139900 table 0x5a74c4; 10a6f4/10a724/10a748 table 0x5745c4; 3eae98) I settle; split must handle several starts per row and ASSERT end state (every accepted address is a row start, no row contains another, each trimmed neighbour ends in jr ra / j + delay slot); orphans (164b60, 2a68f0) get rows with computed ends; after regen: diff vs backup (new files, trimmed neighbours, indexes only), grep new files for '// ERROR' and bare 'return;', confirm each j thunk's target is a generated entry. Then ONE boot (cap 1): same prefix, no later presses, 420 s, shots/10 s, on-course check first, log DLL time stamp (must be later than the csv), record if a new missing-target address was in the scan's reject list, 'picture keeps changing' = pass but not proof of correct scene. Drop the 'v-4 == jr ra' clause. Scan only sees pointers in the ELF data (code-built function pointers, overlays not covered: expect more missing-targets later). Codex pass on the scan/split script before commit (reviewer exception for excerpts).
- (real 00:20) Scan v2 done (tools/py/find_vtable_entries.py; every candidate's disposition in work/vt_report.txt): 87 candidates, 30 accepted (28 by rule: data word beside a known function start, target not a start, a j/jr (+delay, nop padding skipped) right before it, first instruction not nop; + 2 forced: 35a0e0 and 38d550, lone pointers with no known neighbour, first instructions are real code), 57 rejected: first-instruction nop (100000,1a0020,1a01bc,200020,240028,3800e4,3c00dc) and 50 'no j/jr before it' = labels inside functions (incl. the ambiguous 108100/129100/139900, 10a6f4/10a724/10a748, 3eae98: switch/jump-table labels, left alone). Orphans 164b60 (end 164cbc) and 2a68f0 (end 2a6938) got rows with computed ends. Regenerated vs backup: 30 new files + 20 trimmed neighbours + 2 index files, nothing else; no '// ERROR', no bare return; DLLs link (all thunk targets exist); built 00:18:56 > csv 00:08. Installed. Disposition list kept locally in work/vt_report.txt (instruction words: not committed). Verification boot next (cap 1), then Codex on the script.
- (real 00:29) RUN 3 RESULT (work/run28, 420 s, verification launch, cap 1 used; DLL 00:19:29 > csv 00:08): PASS and more. On course; no [guest-branch:missing-target] at all; 25136 vsyncs (59.84/s, guest_vps 60.0 at the end); mc0/mc1 empty (no card writes); no stall. Sequence: opening movie -> Loading -> general-on-horseback scene -> two characters on horseback -> 'Encounter at Kira-Ohama' title card -> the FIRST BATTLE screen (Nobunaga, troops on a grey field, clock) with the dialog 'Will you view the battle tutorial? Yes / No' waiting for a button (shots 340-400 s identical: waiting for input, as expected with no presses). Scan v2 rejects list had no part in this (no new missing-target). The game is therefore playable up to the battle start. NEXT: Codex pass on tools/py/find_vtable_entries.py, commit; further steps need a new Fable consult (answering the tutorial prompt and playing into the battle = new run kind; battle will exercise VU/GS paths, sound, input).
- (real 00:35) Codex on tools/py/find_vtable_entries.py: round 1 (delay slot as start, overlap, pc>=mx, unmapped, forced validation, terminator) and round 2 (orphan delay slot mapped, duplicate rows) fixed; the script's output is byte-identical to the csv that was built and booted. One tolerated overlap: orphan 2a68f0 vs chunk row 2a6928 (printed as WARN). Committing script + plan.
- (real 00:31) FABLE ANSWER (first-battle boot): MODIFY then go; cap 1 launch, 540 s, hands-off, consult again with the finding. Presses (cross only, no start after prefix): 348 (+backup 360), 390, 430, 470; shots every 2 s so each press is tied to its screen. PASS/criteria (before launch): prefix on course = same scene sequence as run 3 up to the tutorial prompt (else void, not a finding). 'Battle started' = shots differ while no press is pending after the prompt is answered AND guest step/vsync keep advancing. Stop conditions (read only up to the first event): card write (hash before/after), crash/non-zero exit, missing-target, longwait; on a stall at the end leave the game OPEN and read guest state/stacks first (lldb last). Sound: only audio rate/underrun counters, 'sounds right' is the user's ear test (queued). Picture: 'plausible, squeeze gone', not validated. Perf numbers: first look only, not a baseline. Check build identity and verbose log options off; check process list for relaunch.
- (real 00:41) RUN 4 RESULT (work/run29, 540 s, cap 1 used; exe 23:36, commit 2a31c93; exit 0): PASS. Prefix on course. Tutorial prompt answered (press 348), 'cutscene' of Nobunaga on horseback, then the BATTLE RUNS: units and terrain drawn, HUD (Nobunaga, minimap, countdown clock 29:53 -> 27:xx), shots differ in 70 of 71 pairs after 400 s. No missing-target/longwait/crash, no card writes, 32334 vsyncs (59.87/s). FIRST LOOK numbers (not a baseline): guest_vps 60.0, host_fps 58.6-59.2, EE 295 MHz caught_up 2%, dma 8.6%, vu1 6.3%, vu1_programs/s ~98.6k, gs_packets/s ~1134, audio_rate ~4800 (no underrun line printed). Picture: plausible, squeeze gone, not validated against a reference; sound only by counters (user's ear test queued). Units looked static (no orders given: expected). NEXT (each needs its own Fable consult as a new run kind): scripted battle play (move/attack orders), a longer soak, user's hands-on play test; battle-end/save prompts will write the card (use scratch card, back up).
  QUEUE FOR USER (unchanged): pushes, publishing, jump-table TOML public/private decision, sound listening test, play test with real controller, downloads/installs.
- FABLE ANSWER (real ~02:40, 12-22) scripted battle probe: MODIFY then go. Cap 1 hands-off launch, 700 s (timeout 760, own PID); no second launch without a new consult (void runs too). START stays out. Prefix + presses through 470 s as run 4; NO presses 470-500 s (control window); then every 10 s, /0.5 holds: 500 right, 510 right, 520 cross, 530 circle, 540 up, 550 cross, 560 circle, 570 triangle, 580 circle, 590 square, 600 circle; nothing after 600 (100 s observation). Shots every 2 s.
  CRITERIA (before launch): void unless prefix on course (scene sequence = run 4) and the log shows all 20 input lines at the expected times. An EFFECT = new/removed HUD or menu element, cursor/selection move or camera jump, absent in the control window and in the same window of run 29; anything else = 'no visible effect', not 'button does nothing'. Stops (checked afterwards): crash/non-zero exit, missing-target, longwait, card write (hash mc0/mc1 before/after, copy to work/, series ends), battle-result/game-over/save screen = finding, series ends. Confounders: game may use the analog stick (d-pad result only for this state; sticks untested if harness can't script them); results hold for this state only; idle units may be attacked; perf during open menus is not a baseline.
  Docs-only commit (symptoms rows): approved, local, hook runs, Co-Authored-By.
- (real 02:37, 12-22; earlier note's '02:40' was written before the run, clock is the real one) RUN 5 RESULT = BATTLE PROBE (work/run30, 700 s, exit 0; first attempt void at argument parsing = the game never started, so no launch used; quoting fixed in work/run30.ps1): PASS (exploratory). All 20 input lines logged at the scripted times. Prefix on course (same sequence as run 4). No missing-target/longwait/give-up/crash, no card write (mc0/mc1 empty), 41718 vsyncs (~59.6/s), 349 shots (8 identical consecutive pairs), guest_vps 60.0 on the last lines; one line at 43.2 at vsync 19431 (~324 s, the Loading transition, allowed) with the usual 188 'kzvu force-stopping VU0' lines that appear identically in runs 28/29 (baseline, scene-load, not new). Audio: 19 underruns in total, 5 lines non-zero, all in the first ~21 s and at the load (vsync 288/585/19431/19723/20020), none in the battle; audio_rate ~48 kHz.
  Battle controls observed (this state only; d-pad/buttons, sticks untested): Nobunaga's unit marches by itself (infantry -> cavalry formation); cross (520) opened the skill menu (Support: Rally 'Increases unit ATT'), up (540) switched category (Tactical: Berate), cross (550) used Berate -> dialog 'No enemy unit within range' with a CROSS icon; circle presses at 560/580/600 did NOT close it (the dialog wants cross; expected game behaviour, not an input fault); triangle/square: no visible effect while the dialog was up (context-dependent). Right x2 (500/510): no visible effect. Dialog stayed to 700 s. No battle-result/save screen.
  Result is plausibility, not validation; game_fps=0.0 in the [perf:ee] lines (counter probably not wired for this game, ignore until checked).
