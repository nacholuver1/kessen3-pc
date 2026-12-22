# Kessen III (PS2, SLUS-21119) - recomp research notes (known-blockers survey)

Date: 2026-12-21. Leads, not facts. Items marked UNVERIFIED were not read from a primary source. Nothing was
downloaded or run; no game data was sent anywhere. Done by one agent with web fetches; PCSX2 wiki/forum pages
returned HTTP 403, Reddit not used.

## 0. Target
| Item | Value | Source |
|---|---|---|
| Serial / CRC | SLUS-21119 (NTSC-U), PCSX2 CRC FB539DD4 | PCSX2 wiki search snippet (page itself 403) |
| Release | JP 2004-12-22, US 2005-02-22, PAL 2005-05-13; PS3 PSN PS2 Classic US 2013-08-20, EU 2013-01-30 | Wikipedia Kessen III |
| Developer | Koei, director Kazuhiro Fujishige | Wikipedia |
| Dump | Not yet checked: record ISO SHA-256, ELF SHA-256/CRC32, region (SOP section 1) | TODO |
| PCSX2 GameIndex | no patches (checked by the coordinator) - note K2 needed the COP2 flag patch, K3 apparently does not | coordinator |

## 1. Blockers table
Licences: every PS2Recomp-derived repo below is GPL-3.0 (ran-j: read from the repo's LICENSE/README via KB; forks
inherit). Where I could only see "a LICENSE file" on the page, it is marked "LICENSE (type not shown)".

| Blocker | Who hit it | Existing fix (PR/commit, licence) | Take it or write our own |
|---|---|---|---|
| Overlays sharing one address (single global function table) - only if K3 uses Metrowerks `MWo3` overlays (UNVERIFIED for K3) | Kessen II (ours + creativeprofit22 BRINGUP #4), DQ8-Recompiled, rogue-galaxy-recomp (credits DQ8 for MWo3) | Upstream RFC [ran-j/PS2Recomp#438](https://github.com/ran-j/PS2Recomp/issues/438) open, 0 comments; Tzeentchnet prototype (`symbol_prefix`, `table_register_function`, `table_end_min`) GPL-3.0; Sinan-Karakaya 1d4c4dc1 "dispatch overlaid code"; our own `make_overlay_sets.py`, `overlay_manager.cpp`, fork 0caa98f (GPL-3.0, local + [nacholuver1/Kessen2-Recomp](https://github.com/nacholuver1/Kessen2-Recomp)) | Reuse our own K2 pipeline if the ELF has NOLOAD segments / `MWo3` headers. First check that, it decides everything |
| Ghidra folds shared tail into one huge function (12 MB generated file) | K2 ours, creativeprofit22 BRINGUP #3a (`K2SplitFarChunks.java`) | our `fix_ghidra_csv.py`; GPL-3.0 | Take our own script |
| `name@addr` skip entries skip every same-named function | K2 ours | our `make_recomp_config.py` rule (address-only skips) | Take our own |
| Delay-slot-only rows / branch exits without entry rows (`missing-target` deep in play) | K2 ours (47 exits in 25 sets) | `row_flow.py`, `check_exits` in our scripts; upstream [#415](https://github.com/ran-j/PS2Recomp/pulls) (in main via #359), [#451](https://github.com/ran-j/PS2Recomp/pulls) (open, M-Rocchinotti), issue #370 (delay slot past function end becomes NOP, open), [#487](https://github.com/ran-j/PS2Recomp/pulls) (warn on synthetic NOP delay slot, open) | Take our scripts; consider #451/#487 |
| Unresolved JALR fallback too broad / JR tables missed (stock analyser found 0 jump tables on K1; 12% recall on K2 pointer-only functions) | K1 feasibility, K2 | [#436](https://github.com/ran-j/PS2Recomp/pulls) (Tzeentchnet, open); our jump-table pass (324 listed + 15 heuristic in K1); gap fill rules in `make_overlay_sets.py` | Take our pass; test #436 |
| libcdvd function (`sceCdDiskReady` variant) not matched by the analyser, first-boot spin | K2 ours (0x114C80), creativeprofit22 #2 | `EXTRA_STUBS` in our `make_recomp_config.py` | Own: find the equivalent by symptom (spin at one PC) |
| `sceCdSearchFile` pseudo LBNs vs real ISO LSNs | K2 ours | fork e5f6d39 (ISO9660 lookup); upstream #359 has CD search | Take our fork patch (check if still needed on current main) |
| IOP AllocSysMemory pool too small / IRX images and alloc not sharing one pool | K2 ours + creativeprofit22 #7 | upstream [#410](https://github.com/ran-j/PS2Recomp/pulls) (0xLeathery); in main since #359 | Already upstream; verify |
| `sceCdReadIOPm` writes EE RAM instead of IOP RAM | K2 ours, creativeprofit22 patch 0004 | our fork d012497; creativeprofit22 `patches/ps2recomp/0004` (GPL-3.0) | Already in our `kessen2-next`; port |
| IOP heap free leaks per movie (game's own `sceSifFreeSysMemory` sees heap not started) | K2 ours (12/2026) | `app/kessen2_overrides.cpp` override at 0x111618 | Write our own for K3 if same symptom (all battle music silent after 3rd movie) |
| VSync callback arg: libgraph passes cause 2, runtime passed tick | K2 ours, creativeprofit22 #5 | fork 895c078; creativeprofit22 patch 0001 | In `kessen2-next`; carry over |
| Spin-wait on frame-busy flag burns host time; guest time follows counted cycles | K2 ours + creativeprofit22 #6 | idle skip in `kessen2_overrides.cpp` (26.7 -> 60 VBlank/s); host-time catch-up 67618dd; upstream [#328](https://github.com/ran-j/PS2Recomp/pulls), [#332](https://github.com/ran-j/PS2Recomp/pulls), [#470](https://github.com/ran-j/PS2Recomp/pulls) (timer ordering), [#473](https://github.com/ran-j/PS2Recomp/pulls) (no time-slice for equal priority), issue #423 | Carry our patches; find K3's frame gate by the poll PC |
| IOP interpreted inline: poll loops starve the EE thread | K2 ours | `PS2X_IOP_POLL_SKIP` (fork b529546), `PS2X_PERF_LOG` | Carry over |
| libmpeg: stream type values off by one (PCM=2, ADPCM=3) | K2 ours, creativeprofit22 patch 0005 | fork bc54cea | Carry over; confirm K3's registrations |
| libmpeg: NoData callback, Create reset, toIPU DMA | K2 ours | upstream [#412](https://github.com/ran-j/PS2Recomp/pulls), [#376](https://github.com/ran-j/PS2Recomp/pulls), our IPU ownership de35345 | Take; in `kessen2-next` |
| libmpeg: callback return obeyed (0 = offer again), end at video sequence end code, `mp->sys` words 0/1 | K2 ours (beep + freeze; black screen after opening) | fork ba0dc7e, ea0c55b; upstream [#414](https://github.com/ran-j/PS2Recomp/pulls) (end at PSS program end, open) | Carry over; re-verify per movie (K3 movie end codes unknown) |
| libmpeg HLE writes game-specific addresses (0x1717BC, 0x171800..) inherited from another game's stub | K2 ours (still open), battlestadium journal 009 | none | Remove them in the K3 build before first movie test |
| Runtime guest allocations collide with game heap (MPEG callbacks dropped) | K2 ours | runtime-private arena 0x01F00000 (fork 172e2a9); upstream [#413](https://github.com/ran-j/PS2Recomp/pulls) (invocation stacks from reserved RAM, open) | Carry over; check K3's heap range |
| `sceGsSetDefDBuffDc` layout (lower-half-only picture) | K2 ours, creativeprofit22 #11 | upstream [#336](https://github.com/ran-j/PS2Recomp/pulls)/#331 (in main), patch 0012 | Already upstream |
| DMA chain cap 4096 tags / VU1 65536-cycle cap cut scenes | K2 ours (battle list 36,486 tags) | our lift in `ps2_memory.cpp`; upstream [#417](https://github.com/ran-j/PS2Recomp/pulls) (stop on real loops, open) | Take ours, or #417 |
| VU1 interpreter and CPU GS too slow | K2 ours, KillzoneRecomp, battlestadium-don | `kzvu`/`kzgs`/`kzspu2` from drakolordx7/KillzoneRecomp `ext/` (GPL-3.0+, PCSX2 646df006); our `app/vu1_microvu.cpp`, `app/gs_pcsx2.cpp`, `app/spu2_pcsx2.cpp` | Take ours (KB house rules, ps2.md section 10). Do the GS read-back gate first |
| Toolkit SPU2 lacked reverb/noise/AutoDMA | K2 ours | upstream #359 SPU2 + `kzspu2` option | Take `kzspu2` as default if reverb matters |
| COP2 / VU0 macro-mode MAC flags never set | K2 ours | fork e42ab63; upstream [#481](https://github.com/ran-j/PS2Recomp/pulls) (VU0 macro tests, vi0, CTC2 masks), [#483](https://github.com/ran-j/PS2Recomp/pulls) (VMAX/VMINI), [#469](https://github.com/ran-j/PS2Recomp/pulls) (R register) - all open | Take ours, review #481/#483; K3 has no PCSX2 COP2 patch, so check flag-read sites by scan instead |
| Soft-float double `pow`/`fabs` bound to float handlers (every number in messages wrong, later a lock) | K2 ours | `UNBIND` in `make_recomp_config.py` + selftest | Audit all bound libm/libc against the game's copies before first boot |
| Host `sprintf` printing 0.00 for `%f`; rand ignoring the game's seed | K2 ours (`hle_audit`) | `app/hle_audit.cpp`, `make_audit_set.py`; upstream [#474](https://github.com/ran-j/PS2Recomp/pulls) (run game's own rand/srand, open) | Take our audit tool |
| libvu0 HLE computes in host IEEE float (exp-255 NaN) | K2 ours (audit set), upstream [#486](https://github.com/ran-j/PS2Recomp/issues/486) | our audit set runs the game's 12 sceVu0 functions | Take audit set approach |
| Pad: port 2 copies port 1; both ports in one word | K2 ours | our libpad HLE fix; upstream [#464](https://github.com/ran-j/PS2Recomp/pulls) (keyboard + controller) | Carry over, test K3's pad reads |
| libmc saves written in place | K2 ours | write temp + rename | Take |
| `MXCSR` / FP rounding around GS calls | battlestadium-don; upstream [#472](https://github.com/ran-j/PS2Recomp/pulls) (GS rasterise round-to-nearest) | n/a with kzgs (own thread) | Not needed with kzgs |
| `/fp:fast` flips with CMAKE_BUILD_TYPE=Release | K2 ours | CMake refusal, packager check | Take |
| MMI / FPU / EE instruction semantics (many mismatches vs hardware) | M-Rocchinotti (PRs open) | [#478](https://github.com/ran-j/PS2Recomp/pulls) FPU MAX/MIN/MADD, [#479](https://github.com/ran-j/PS2Recomp/pulls) MMI permutations, [#480](https://github.com/ran-j/PS2Recomp/pulls) BLTZALL link, [#482](https://github.com/ran-j/PS2Recomp/pulls) MMI mul/div lanes, [#484](https://github.com/ran-j/PS2Recomp/pulls) PADDUH/PABS/shifts, [#443](https://github.com/ran-j/PS2Recomp/pulls) PSLLH (K2 not needed), [#455](https://github.com/ran-j/PS2Recomp/pulls) FCR31 | Grep K3's generated code for the instructions touched; take the PRs whose instructions appear |
| GS FINISH/SIGNAL interrupt, DMA MADR after transfer | none hit in K2 (kept in reserve) | [#411](https://github.com/ran-j/PS2Recomp/pulls), [#419](https://github.com/ran-j/PS2Recomp/pulls), [#471](https://github.com/ran-j/PS2Recomp/pulls) | Only if a symptom shows |
| Black frame at FBP 0 replaced by another context buffer (presentation) | upstream issue [#485](https://github.com/ran-j/PS2Recomp/issues/485) | n/a (kzgs bypasses) | Note if black frames appear with CPU GS |
| PS2 SPU2/IOP kernel semantics (DelayThread latency, DeleteSema, ReleaseWaitThread) | upstream open PRs | [#448](https://github.com/ran-j/PS2Recomp/pulls), [#462](https://github.com/ran-j/PS2Recomp/pulls), [#461](https://github.com/ran-j/PS2Recomp/pulls), [#491](https://github.com/ran-j/PS2Recomp/pulls), [#492](https://github.com/ran-j/PS2Recomp/pulls) | Take only on a sound-driver symptom |
| Upstream main fails its own CI on MSVC (GCC attributes in two GS files; missing `<cstring>`) | K2 ours | our fork 86ff0e1 | Base on `kessen2-next` |

Upstream state read 2026-12-21: 195 open PRs on ran-j/PS2Recomp (pages 1-2 read = #410-#493; older/newer not read).
Heaviest recent contributor: M-Rocchinotti (hardware-accuracy tests and fixes). Upstream main last known base for us:
ccc1655f (#359). Re-check that main has not moved before choosing the K3 base.

## 2. Reference projects (what they offer, licence)
| Project | Licence | Use for K3 |
|---|---|---|
| [creativeprofit22/kessen2](https://github.com/creativeprofit22/kessen2) | GPL-3.0 (search API) | `docs/BRINGUP.md` read: 11 numbered blockers, matching ours. Idle since 2026-10-06. Leads only (decision 2026-11-24: independent) |
| [nacholuver1/Kessen2-Recomp](https://github.com/nacholuver1/Kessen2-Recomp) | GPL-3.0 | Our public K2 release; `docs/improvements.md`; source of all patches above |
| [Scotho/socom-unzipped](https://github.com/Scotho/socom-unzipped) | GPL-3.0 | `docs/KNOWN.md` (proven/retracted record), `DEVELOPING.md` (`PS2X_*` knobs); hooks in `game_overrides_*.cpp`; game main thread limits 25 fps vs 30 target |
| [dvilelaf/battlestadium-don](https://github.com/dvilelaf/battlestadium-don) | GPL-3.0 | `docs/knowledge/`, `STATUS.md`, DECISIONS; the page did not show subsystem detail; KB has the journal lessons |
| [victor-takai/rogue-galaxy-recomp](https://github.com/victor-takai/rogue-galaxy-recomp) | GPL-3.0 | `docs/HOOKS.md`, STATUS, CHANGELOG; credits DQ8-Recompiled for MWo3 overlays |
| Sinan-Karakaya/DQ8-Recompiled, Sinan-Karakaya/PS2Recomp (1d4c4dc1) | GPL-3.0 (per KB) | Overlay resolver design; not re-read today |
| [Tzeentchnet/PS2Recomp](https://github.com/Tzeentchnet/PS2Recomp) | LICENSE file present, type not shown (KB: GPL-3.0) | #438 prototype, JALR fallback #436 |
| [BigDaddyJRich/PS2Recomp](https://github.com/BigDaddyJRich/PS2Recomp) | LICENSE file present, type not shown (KB: GPL-3.0) | Page showed only `main`, 168 commits, "Game Override Hooks" (build-scoped patch modules at loadELF). The `hctp` branch (VU1, paraLLEl-GS) was NOT visible; UNVERIFIED |
| Destinity13/TimeSplitters-2-Native-Recomp | GPL-3.0 (KB) | URL returned 404 today: moved/renamed/deleted; use KB notes only (FINDINGS, PERFORMANCE) |
| RampageRE | not read today | KB/our K2 notes: stream callbacks run synchronously; stop demux on refusal |
| drakolordx7/KillzoneRecomp (`ext/kzvu`, `kzgs`) | GPL-3.0+ | VU1/GS/SPU2 libraries |
| plaught-armor/ps-recomp | GPL-3.0 | Ideas only: deterministic replay, interpreter fallback for unseen code |
| PCSX2 | GPL-3.0 | Oracle; user's own BIOS only |
| Play! (jpd002) | BSD-2-clause style | IOP HLE reference |
| ps2sdk | AFL-2.0 | struct layouts, read only |

## 3. Kessen III specifics
Existing work on Kessen III: **none found.**
- GitHub repository search "kessen iii": 0 results. Search API "kessen": 59 repos, none is a K3 recomp, decomp or
  RE project (only K2 repos: creativeprofit22/kessen2 and nacholuver1/Kessen2-Recomp; unrelated names otherwise).
  A web search for K3 recomp/decomp/reverse engineering returned nothing relevant.
- recomp.fyi and Recompendium were not re-queried today; K2 research (2026-11-24) found 0 Kessen rows in both
  (recomp.fyi 0 of 7,170). Re-check the catalogue JSON once before announcing (UNVERIFIED for today).
- PCSX2: the wiki page exists (https://wiki.pcsx2.net/Kessen_III) with CRC FB539DD4 and a link to a forum thread
  "Kessen 3 (SLUS 21119) (U)", but both returned HTTP 403 to every tool. **Compatibility rating, test reports and
  known graphics/audio/speed issues are UNREAD.** Ask the user to open the wiki page in their browser (or save
  it as HTML into `F:\Kessen III\work\`), or read it through the browser pane. The generic Kessen wiki page
  (the first game) says no known issues.
- Engine/middleware: not documented publicly in anything found. Wikipedia: cinematics mix in-engine graphics and
  FMV. No source names K3's compiler (Metrowerks vs ee-gcc), SDK version, movie format or sound driver. All of
  that must come from our own static analysis of the ELF (`.comment` string, SDK version strings, IOP module list).
- PS3 PSN PS2 Classics re-release exists (2013): an emulated re-release, not a port. No PC/Steam/GOG port known
  (K2 survey 2026-11-24; not re-checked for K3).
- What the KB expects (leads from Kessen II and Kessen I, verify per game; `kb/publishers/koei.md`): 2004-2005
  Koei title, a later engine generation than K1 (2000, SDK 1.6.x, no overlays, KOEIADS/KESSOUND drivers) and K2
  (2001, SDK 2.3.0, Metrowerks 2.4.1.01, `MWo3` overlays in LINKDATA.BNS, KOEISND.IRX). K3 probably has a newer
  SDK (2.4-3.x era) and may use LINKDATA-style containers again; the Dynasty Warriors 4-5 era also uses Koei's own
  engine, but no source in this survey connects K3 to it (UNVERIFIED). K2 lesson set to check on day one:
  1. Does the ELF have NOLOAD segments and a big file full of `MWo3` headers? (decides overlay work)
  2. Which IOP modules are in MODULES/ (KOEISND again? other Koei driver?) and which are not in the interpreter's
     HLE list.
  3. COP2/VU0 macro-mode MAC-flag reads (`cfc2 vi17`) near `vsub`/`vadd` sites; PCSX2 has no patch here, so any
     such site is a candidate without oracle help.
  4. Game's message formatter and `pow/fabs` soft-float: audit bound libm.
  5. Pad reads both ports in one word; unused port must read idle.
  6. Movie container: K2's 85 movies are MPEG-2 PS inside LINKDATA files with a `sceCdSt*` stream; K1 has 123 PSS
     files. Census K3's before touching the libmpeg HLE.
  7. IOP heap `sceSifFreeSysMemory` copy and per-movie leak.
  8. Soldier-count/LOD constants for the later "enhancements" stage (K2 draw loop compares camera distance to 6000.0).

## 4. Open questions
1. PCSX2 wiki/forum report for SLUS-21119: not read (403). Needs the user's browser or a saved HTML. What state
   does it list (Playable?), any software-renderer or speed notes, any known FMV issue?
2. K3 ELF facts: compiler (`.comment`), SDK version strings, NOLOAD overlay segments, size, symbols, SHA-256. Which
   build is the target (retail NTSC-U; check the redump entry)?
3. K3 IOP modules and sound driver (KOEISND? new driver?) and whether it streams from the disc through IOP heap.
4. Which upstream base: our `kessen2-next` (ccc1655f + our patches) or newer upstream main? Re-check whether main
   has moved and whether the CI fixes are still needed. Decide the PR set from section 1 only when a symptom appears.
5. BigDaddyJRich `hctp` branch: does it exist, and is its VU1/paraLLEl-GS work useful beside kzvu/kzgs? Not visible
   on the page read today.
6. TimeSplitters-2 recomp repo returned 404 (moved?); battlestadium-don and rogue-galaxy detail pages (journal,
   HOOKS, GS-AUDIT, VU1-NATIVE) were only skimmed from their READMEs, not read in depth. A Sonnet pass over their
   docs folders can fill the gaps if a subsystem needs it.
7. recomp.fyi and Recompendium K3 entries: re-query before starting public work (nothing found in the K2-era checks).
8. Licence of Tzeentchnet and BigDaddyJRich forks: file exists, type not shown on the pages; confirm from LICENSE
   before borrowing code (KB says GPL-3.0).
9. How many of the 195 open upstream PRs matter: only pages 1-2 (#410-#493) were read. The numbers above are
   leads; read a PR's body and diff before taking it.

## 5. PCSX2 wiki test configurations for Kessen III (pasted by the user 2026-12-21; wiki page itself blocks our tools)
- Two reports only. NTSC-U (Machina, PCSX2 0.9.8, 2010s): needed hacks "INTC, Wait Idle Loop, **mVU flag hack**", 60+ FPS.
  PAL (TomBoss, v1.7.0 dev-13, preset 3 Balanced): runs "perfectly stable", but **cutscenes can show a flickering line at
  the bottom** in hardware mode; fixed by switching to the software renderer during FMV (PCSX2 has a "Switch to software
  rendering when an FMV plays" game fix). Played only to level 2.
- Lessons for us: (1) the mVU flag hack matches the COP2 MAC-flag risk at the 4 `cfc2 vi17` sites (plan.md): check each;
  (2) movie bottom-line flicker with the hardware GS (kzgs): watch the first movie, check if it is the video buffer's
  last lines (crop/height) before blaming the renderer; (3) no known game-breaking bug, but evidence is thin.

## 6. Re-check for save, audio, movie and frame rate (2026-12-22)

Read with `gh` (titles, descriptions, merge state; diffs not reviewed). PRs/issues updated since 2026-12-21: only
#491, #492 (already above) and #493; no issues. **Upstream main has moved past our base `ccc1655f`:** many PRs were
merged on 2026-12-11 and #489 on 2026-12-20; our fork does not have them as upstream commits (our own versions may
overlap). The older PRs below were not in the pages read on 2026-12-21.

| Blocker | Who hit it | Existing fix (PR/commit, licence GPL-3.0) | Take it or write our own |
|---|---|---|---|
| Save: memory-card slot other than 0 reported "no card" | upstream contributor | [#174](https://github.com/ran-j/PS2Recomp/pull/174) open | Not needed now (K3 saves and loads); only if a second slot/multitap is used |
| Audio: game's own LIBSD silent without SPU2 emulation | upstream contributor | [#308](https://github.com/ran-j/PS2Recomp/pull/308) open | Not needed: our base has SPU2; kzspu2 is the alternative |
| Audio/timing: IOP timer periods drift by interrupt latency | upstream | [#447](https://github.com/ran-j/PS2Recomp/pull/447) merged 2026-12-11 | Check our `iop timrman`; take if missing (small, sound-driver timing) |
| Movie: plays too fast (GetPicture not paced to the stream's rate) | upstream contributor | [#175](https://github.com/ran-j/PS2Recomp/pull/175) open | Only if movies run fast or drift from sound; compare with PCSX2 first |
| Movie: game feeds the stream from the IOP side | upstream contributor | [#178](https://github.com/ran-j/PS2Recomp/pull/178) open | Not needed (K3 demuxes through sceMpeg) |
| Movie: another game's hard-coded addresses in the IPU stubs | upstream (the K2 open item above) | [#324](https://github.com/ran-j/PS2Recomp/pull/324) open | Take, or remove the addresses ourselves; verify ours first |
| Movie: no EE IPU core | upstream contributor | [#345](https://github.com/ran-j/PS2Recomp/pull/345) open | Not needed with the libmpeg HLE |
| Frame rate: slow phase repaid as faster-than-real time | upstream contributor | [#332](https://github.com/ran-j/PS2Recomp/pull/332) open (listed above; 13 lines) | Take if the game speeds up after loads |
| Video mode read back wrong (`sceGsGetGParam` layout) | upstream | [#493](https://github.com/ran-j/PS2Recomp/pull/493) open, 2026-12-21 | Check whether K3 calls it; small |
| DMA chains cut at a tag cap; scratchpad bit dropped | upstream (supersedes the #417 lead above) | [#313](https://github.com/ran-j/PS2Recomp/pull/313) merged 2026-12-11 | Compare the scratchpad-address part with our cap lift |
| Other merged 2026-12-11: kernel return values (#458-#460), VIF MPG wrap (#437), VU1 EFU numbering (#312), CVT.S.W rounding (#457), PSLLH shift (#443) | upstream | merged | Candidates for the next base update; not a current symptom |
