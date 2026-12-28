# Troubleshooting plan for the 2026-12-27 play session

Written 2026-12-27 (Fable, at the user's request). Goal: public beta before 2027-01-01. Source of the bug list:
`work/play/notes-2026-12-27.md` (local). Nothing here was launched or changed; every run proposed below needs the
user's approval first. "Measured" and "inferred" are kept apart on purpose.

**Update, later on 12-27:** fault 1 is fixed (see the findings at the end and `docs/agents/symptoms.md`): the new unit
test fails before and passes after, 571/571 tests and the self-test pass. Not yet seen in the game.

## 0. What the two shortcuts really differ in (read this first)

From the session logs (`boot.out` head lines):

| | "extras on" (10:54 on F:, 11:23 on D:) | "current build" (11:26 on D:) |
|---|---|---|
| Internal resolution | 3x | 1x |
| Picture shape | 16:9 (projection widened, ground-order fix active) | 4:3 |
| Sharper textures | on | off |
| Sharper (AI) movies | on | off |
| Window | borderless | as default |
| Drive | F: (old hard disk) for the long session | D: (SSD) |

Five settings and the drive change together, and each fault was seen once per shortcut, at different camera positions.
So "an extra causes it" is established for some faults, but "which extra" is not, for any of them, from the live
comparison alone. The offline replays narrow some of this (below).

### Limits of the instruments (they changed what can be concluded)

1. **The offline replay is blind to anything loaded into graphics memory before F9 was pressed.** An F9 capture holds
   12 screen refreshes of drawing commands plus main memory, but not the graphics chip's own memory. Replays of both
   the faulty and the good capture show no button icons, no map marker and none of the long-lived text, at every
   setting (read: `1798387494` plain and up3, `1798388982` plain, `1798387569` per the coordinator). So the replays
   cannot say anything about the blank icons, Yes/No boxes or the map marker. They are valid for what is drawn from
   data sent inside the 12 refreshes: the 3D scene, the panel background, the thin lines.
2. **A capture holds only about 5 game pictures** (the game draws one picture every second refresh: measured in
   `1798388982`, draw commands on refreshes 3, 5, 7, 9, 11 only). That is 0.2 s: short for a fault that comes and goes.
3. **The log cannot see the slowdown the user described.** `guest_vps` is the console's clock (60 a second) and the
   on-screen counter counts window presents; neither counts new game pictures. The field meant for that (`game_fps`,
   `[perf:frame]`) reads 0 in every line of all three sessions: it is not wired up for this game.
4. A replay re-draws what the game sent. It cannot undo what the game did differently at 16:9, and it uses the same
   graphics code as the game, so "replay agrees with the screenshot" clears the settings, not the graphics code.

Instrument fixes worth doing before more play testing (small, developer-only, no shipped default changes):
- **I1** F9 also saves the graphics chip's memory and registers at the first captured refresh, and the replayer starts
  from it (the replayer already loads such a snapshot for emulator save states). Optionally 60 refreshes, not 12.
- **I2** A "new game pictures per second" value in the 5-second log line (and, as an option, in the F2 counter).
  Kessen II's flip counter is in the tree; it needs this game's display buffers (0 and 140).

## 1. Priority list

| # | Fault | Seen with | Blocks the beta? |
|---|---|---|---|
| 1 | Close-up figures drawn as flat pale-blue shapes (victory scene) | extras on (only time the scene was reached) | Yes if it also happens at default settings; decide after check 1b |
| 2 | Own riders and horses vanish and reappear while moving | both shortcuts | No (battle is winnable); list it unless the cause turns out cheap |
| 3 | Blank Yes/No boxes, grey button icons, map marker missing | extras on only | No, if the responsible extra ships off and labelled |
| 4 | Felt slowdown while the counter shows 60 | extras on (place not given) | Not known: cannot be judged until I2 exists |
| 5 | Thin lines and dashes through panels and text | 3x resolution | No: extra, off by default |
| 6 | Thin line at the bottom of movies | both | No: it is in the disc's own video |
| 7 | One intro scene looked blockier | extras on, unconfirmed | No |

Not bugs, still untested (section 4): loading the save, the sound options, Japanese voices, subtitles, mission 2.

## 2. The faults

### 1. Pale-blue silhouettes (highest priority)

**Seen.** In the scene after the first battle, the general, his horse and a large near shape are flat pale blue;
far soldiers, banners and scenery are normal (screenshots 11-15-40, 11-15-50; captures `1798388140`, `1798388151`).

**Evidence, measured today (offline, no launch).**
- The replay at 1x with no texture replacement shows the same silhouettes as the 3x + sharper-textures replay and the
  live screenshot (read: `1798388151` plain and up3hd frame 12, `1798388140` plain frame 12). So 3x, sharper
  textures, AI movies and borderless are not the cause.
- The silhouette colour in the replay is RGB (184, 215, 232). The fog colour the game sets in both captures is
  (185, 216, 232). It is the fog colour.
- In the drawing commands themselves, 17.6% (`...151`) and 36.3% (`...140`) of fogged vertices carry fog value 0
  (= show only the fog colour), all in one depth band. In two ordinary battle captures (`1798387514` at 16:9 and
  `1798388982` at 4:3) the share is 0.1% and 0.5%. The figures are textured draws; the texture is simply fogged out.
  (Script: a small parser of the capture's packets, PACKED vertices only; REGLIST data not counted.)
- So the wrong value is already in what the game hands to the graphics chip. The graphics emulation and every
  picture extra are cleared. The fault is upstream: the game code as recompiled, the vertex processor (VU1) emulation,
  or something our own overrides change.
- PCSX2's database lists the game as perfect with no patches (docs/plan.md), so this is very unlikely to be how the
  game looks on a console. Inferred, not checked on a console.

**Hypotheses.**
- H1a. The fog constants for this scene are computed on the main processor with PS2 number rules (a division by zero
  gives a very large number on the PS2, infinity or "not a number" on a PC); the result turns into fog 0. Classic for
  a camera much closer than battle views.
- H1b. The vertex-processor emulation clamps or converts the fog value differently from the console for very near
  points (clamp mode, float-to-integer overflow).
- H1c. The known missing VU0 status flags (open symptom row: ClipScreen self-test mismatch) feed the calculation.
- H1d. The 16:9 projection override. Not excluded: both captures are 16:9 and the scene was never reached at 4:3. The
  override scales only the sideways column, so it should not touch depth or fog; that is reasoning, not a test.
- H1e. A scene parameter that comes from a host stub or was left over from earlier in a 20-minute session.
- Alternative reading to keep in mind: the scenes set a second fog colour (166, 194, 209) that ordinary battle
  captures do not. A separate "character fog" set-up in story scenes would fit H1a/H1b and says where to look.

**Cheapest first checks, in order.**
- 1a (desk, 1-2 h, no launch). In capture `...151`: list the fog-0 draws (which packets, which vertex program
  produced them) and find that program's fog constants in the main-memory dump; compare with a normal capture. An
  infinite, not-a-number or absurd constant points to H1a/H1e, sane constants point to H1b/H1c. Also run the
  replayer's draw dump on one silhouette draw to confirm fog on, texture on, fog colour.
- 1b (one launch, the single most useful observation). Does it happen at default settings? First try an unattended
  replay of this morning's recorded input (the 10:54 session's `input.txt` with its starting card) at 4:3, 1x, no
  extras: 1 run, about 23 minutes, hands off, the user's card set aside and restored. On course only if the scene
  sequence matches and the "Celebrate!" scene is reached (screenshot). Replays drift inside real-time battles, so
  this may go off course; then it is void, and the fallback is the user playing the first battle once at default
  settings (about 15 minutes) and pressing F9 in the victory scene.
- 1c (only if 1a is unclear). Same scene in PCSX2 with the user's own BIOS dump, as the reference standard.

**Pass criterion (written now).** In an F9 capture of the "Celebrate!" scene, the share of fogged vertices with fog
value 0 is under 1% (old build: 17.6% and 36.3%), and the general and horse are textured in the screenshot. The same
number must stay under 1% in a battle capture (no regression). User's eye on the scene is the final gate.

**Needs the user.** Approval for 1b; possibly 15 minutes of play; the BIOS dump only if 1c is needed.

**Beta.** Every player meets this scene in the first quarter hour if it occurs at default settings, and it looks
broken. Recommendation: treat as blocking until 1b answers. If it is 16:9-only, widescreen ships as an extra with the
issue listed. If it is at default too and not fixed by the end of 12-29, the user decides between listing it and
slipping; a beta label makes listing it defensible, but it is the one fault here that I would spend the days on.

### 2. Riders and horses vanish and reappear

**Seen.** Own unit's riders pop out and back while moving; in both shortcuts (11:06 and 11:29).

**Evidence.**
- Measured: happens with no extras at 4:3, so no extra and not the widescreen culling.
- Measured: no draw-list cap involved (the longest list was 29,821 entries; the limit is about a million), no
  vertex-processor budget stops (0 in the session total), no missing-function lines.
- Measured in `1798388982`: the amount of model drawing the game sends changes from 6,295 to 6,825 packets over five
  consecutive pictures (0.13 s). Replayed picture by picture today (1x): riders at the lower centre of picture 5 are
  not in picture 11 (my eye on two small pictures, not counted). So the capture probably contains the event, and the
  change is probably in what the game sends, not in how it is drawn. Camera movement also changes the count: not proof.

**Hypotheses.**
- H2a. The game's own detail or draw budget (a console-era limit; riders may pop on a PS2 too). Not compared.
- H2b. On-screen tests going wrong because the recompiler does not produce the VU0 status flags (open symptom row;
  the game's own ClipScreen copies disagree with the host in 6 self-test cases).
- H2c. Timing between the game's threads (the unit list read while another thread rebuilds it).
- H2d. Riders are sent but invisible (wrong depth or transparency): the renderer after all.

**Cheapest first checks.**
- 2a (desk, 1 h). In the 5 pictures of `1798388982`, count rider model draws per picture and match them to the
  riders visible. Sent-and-visible counts falling together: upstream (H2a-c). Sent but not visible: H2d.
- 2b (desk, 30 min, no game needed). Look at footage of the original on a console for the same popping in the first
  battle. If it is there, this is the game, and it goes on the list as "as on the console".
- 2c (desk, 2 h). Find where the unit draw path decides visibility and whether it reads the VU0 flags (generated code
  may be read locally). If yes, H2b is live, and the fix is the flag support in the fork, with the self-test as the
  assertion (6 mismatching cases to 0).
- 2d (launch, only after I1 and a longer capture): one F9 during popping with the improved capture.

**Pass criterion.** Self-test ClipScreen cases match (if H2b), and in a recording replay of the march the rider draw
count per picture does not drop by more than the camera change explains (to be set after 2a gives the normal range:
the limit is written into docs/plan.md before the run). User's eye is the final gate.

**Needs the user.** Nothing for 2a-2c.

**Beta.** Not blocking: the battle was won with it. List as a known issue unless 2b shows it is original behaviour.

### 3. Blank Yes/No boxes, grey button icons, missing map marker

**Seen.** With extras on, the tutorial prompt's choices are blank, button icons are grey squares, the map marker is
absent (screenshots 11-03-57, 11-04-22, 11-05-14, 11-06-41). With the current build at the same places they are
right (11-28-30, 11-28-50, 11-29-05). Body text draws in both.

**Evidence.** Live comparison only, with five settings changed at once. The replay cannot help (limit 1). Known from
the widescreen work: the button-icon sheet sits inside the memory of a display buffer, and the map marks come from the
same sheet. All the faulty items are things from that sheet; text from the font is fine. Inferred link, plausible.

**Hypotheses.**
- H3a. 3x internal resolution: the graphics emulation treats that memory as a (now enlarged) screen buffer and the
  sheet is read back wrongly. Favoured: thin lines are already proven to come from 3x, and the sheet's location fits.
- H3b. Sharper textures: the sheet, or the Yes/No labels, replaced by a bad or empty enlarged copy.
- H3c. Both together only. H3d. 16:9 (unlikely: 2D is not rewritten, wide_2d is off).

**Cheapest first check.** One factor at a time, live but unattended: replay the current-build recording (11:26
session, its own starting card; it reaches the prompt, tutorial page and map in about 3 minutes through menus and
movies only, where replays stay in step) with exactly one extra switched on.
- Run 1: 3x only. Run 2: sharper textures only. Run 3 (only if both are clean): 16:9 only. Run 4 (only if all three
  are clean): 3x plus sharper textures. Cap 4 launches, about 4 minutes each, hands off, screenshots at the recorded
  moments, card set aside and restored.
- Read-out, fixed now: at the tutorial page, are the stick icon and direction-button icon pictures or grey squares;
  at the prompt, do "Yes" and "No" show; on the map, is the triangle there. A run counts only if the three screens
  match the recording's (same page text); otherwise void.
- With I1 done, the same question can instead be answered offline from one new F9 capture, with no further launches.
  If the user would rather not have four launches, do I1 first and ask for one F9 on the tutorial page.

**Next steps.** If 3x: try the replayer's upscaling options offline on an I1 capture (half-pixel offset, native
scaling of 2D), then decide between a fix and capping the option. If textures: find the offending pack entries and
add them to the maker's skip rule.

**Pass criterion.** With all extras on, the three read-outs above are right in one run, and unchanged at default.

**Needs the user.** Approval of the launches (or one F9 after I1).

**Beta.** Not blocking. The responsible extra ships off by default (extras already are) and is labelled
"experimental" in the README and launcher row, with this issue listed, if not fixed.

### 4. Felt slowdown with the counter at 60

**Seen.** The user felt slow motion or stutter in places not yet named; the counter stayed at 60.

**Evidence.**
- Measured: the console clock held 59-60 in 267 of 271 five-second windows of the long session. The four low windows
  (51.0 at start-up, 58.5, 49.7, 58.4) were not matched to F9 presses or loads here; sound under-runs occurred in
  five windows (11 in total). So game time itself did not slow, apart from those moments.
- Measured, and this changes the earlier reading: the window's own loop fell to 39-48 passes a second in 13 windows
  of the extras session, mostly between about 11:03:50 and 11:06:40 (tutorial and start of the first battle), while
  the console clock stayed at 60. In the current-build session it never fell below 53. Lateness up to 178 ms and
  draw-list sends of 8-17 ms appear in the same stretch.
- Not measured at all: how many new game pictures a second were drawn (limit 3). The session average is one new
  picture per two refreshes (40,755 of 81,597), i.e. the game runs at about 30 pictures a second here, as designed.
- Unexplained: a window loop at 40 should have shown about 40 on the counter, and the user saw 60. Either the dips
  were short inside their windows, or the two numbers count different things. Read the code before trusting either.

**Hypotheses.**
- H4a. Host side: at 3x (plus texture replacement, plus the 2560x1440 read-back each picture) the drawing thread
  stalls and pictures arrive unevenly or are repeated. Fits the dips being in the extras session only.
- H4b. The game itself drops from 30 to 20 pictures a second in heavy scenes, as it would on a console at the
  emulated processor speed. Game speed is tied to pictures, so that is real slow motion, and no log line shows it.
- H4c. Uneven pacing: 30 pictures a second shown at irregular intervals feels slow though nothing is.
- H4d. The old F: hard disk (the long session ran from it; disk stalls have been seen here, 12-24). E: is the failing drive, not F:.

**Cheapest first check.** Ask the user where it was (one question). Build I2. Then one unattended replay of a battle
stretch at default settings and one with extras (ABBA if a difference shows): new pictures per second, median and
5th percentile, per scene. All runs from D:, nothing copying.

**Pass criterion.** Set once I2 exists and a baseline is known; provisionally: no 5-second window in a battle with
fewer new pictures than the same stretch in PCSX2 or at default settings minus 10%.

**Needs the user.** Where it happened; later, an eye test.

**Beta.** Not judged yet. If it is extras-only (H4a), it is a known issue of the extras. If H4b, it is original
behaviour, and a later option could raise the emulated processor speed.

### 5. Thin lines and dashes at 3x

**Evidence.** Measured by the coordinator on capture `1798387569`: lines in the 3x replay, none at 1x or with sharper
textures alone. Live: present with extras (11-03-57, 11-04-22, 11-24-11), absent in the current build (11-26-52).
Cause established: internal resolution above 1x. The usual reason is 2D pieces that meet exactly at 1x and leave a
seam when enlarged.

**First check (desk, no launch).** This one the replay can test: re-draw the same capture at 3x with each of the
replayer's switches (half-pixel offset modes, native scaling, texture filter nearest for 2D) and at 2x and 4x.
Pass: no lines on the panel, text unchanged, 3D still sharp, in the three panel captures.

**Beta.** Not blocking. If no switch clears it by 12-29, list "thin lines in menus above 1x".

### 6. Line at the bottom of movies

In the disc's own video for one movie (frame extracted offline), and still faintly there with no extras. Fix is a
crop of the bottom rows of the movie picture, as an option or always. Check two more movies first so the crop height
is not guessed from one. Not blocking; list or crop.

### 7. Blockier intro scene (unconfirmed)

Not located. Candidates, all cheap to check once the user says which scene: an AI movie whose first frames fall back
to the original (the log shows 9 of 9 and 14 of 6,504 frames missed on one movie, 1-4 on others); a movie that is
low resolution on the disc; an in-engine scene drawn through a small off-screen buffer that the 3x setting does not
enlarge. Needs one question to the user. Not blocking.

## 3. Ways the comparisons so far could mislead

- Several settings at once, one observation each, different camera positions: only one-factor runs or a valid
  offline replay can name a cause.
- Replays of today's captures show missing icons and text at every setting: that is the capture's gap, not a result.
- "Extras off fixes it" does not mean the extra is wrong: 3x can expose a fault that exists at 1x but is too small to
  see, and 16:9 changes what the game sends.
- The silhouette finding rests on two captures of one scene in one session. The numbers are clear, but "all story
  close-ups" or "only this scene" is not known.
- The rider reading rests on two small pictures judged by eye.
- A log that shows 60 says the console clock kept time. It says nothing about smoothness.
- The long session ran from the old F: hard disk; timing impressions from it are suspect. Use D: from now on.

## 4. Test items still open (not bugs)

- Load the save made after the first battle (a spare copy exists), then start mission 2. A beta whose save cannot be
  loaded would be the worst known issue of all, so this comes before most fixes: 5 minutes, user or script.
- Sound: mono, stereo, Pro Logic II; Japanese voices; subtitles. By ear, user, 10 minutes.
- From before today: the grey ground patch at 16:9, the ground-order fix not yet judged by eye, name tags off centre.

## 5. Order of work for the days left

- **12-27, rest of the day (desk only, no launches):** check 1a (fog constants); check 2b (console footage) and 2a
  (count riders in the capture); check 5 (replayer switches at 3x); build I1 and I2 (Codex review: they touch the
  renderer hook). Three questions to the user: where was the slowdown, which intro scene looked blocky, is a PS2 BIOS
  dump of their own available for PCSX2.
- **12-28:** with approval: save-load test; run 1b (default-settings replay to the victory scene, or the user's
  15 minutes); the one-factor runs for fault 3 (up to 4 short ones). Fix for fault 1 if 1a named the cause. Release
  chores from docs/plan.md in the gaps (README, log header, update check, manifest).
- **12-29:** validate the fault-1 fix against its number; riders only if 2c found the flags are involved; Codex loop;
  content check; virus check; clean-folder start. Decision point at the end of the day: anything not fixed goes on
  the known-issues list.
- **12-30:** the user tests the release zip; community files; visibility. **12-31:** spare.

Ship as listed known issues or as extras left off, without further work if time runs out: faults 3 and 5 (extras
off by default, labelled experimental), 6, 7, and 2 unless the flag fix is quick. Fault 4 is listed as "under
investigation with extras on". Fault 1 is the only one worth holding the date for, and only if it shows at default
settings.

## Findings 2026-12-27: check 1a, the pale-blue silhouettes (desk work, no launch, nothing changed)

**Cause.** Our host replacement for the PS2 library's "clamp a vector" routine (`sceVu0ClampVector`, in the fork's
`Kernel/Stubs/VU.cpp`) compares values with ordinary PC number rules. The PS2's largest number has a bit pattern
that a PC reads as "not a number", for which every comparison is false, so the value passes through unclamped. The next
step turns it into an integer with no valid fog bits: fog 0, only the fog colour. The scene sets fog start = fog end
(both 15000, which reads as "no fog"), so the game's fog slope is 255 divided by zero = the PS2's largest number.
That is normal on a console: the clamp turns the result into 255 (no fog).

**How the value travels.** For each figure the game computes one fog value on the main processor
(255 - slope x (depth - start depth), clamp to 0..255, convert to integer x 16) and sends it to the vertex program,
which copies it to every vertex. Terrain, sky and similar work out fog per vertex on VU1 and are right.

**Why only close figures.** The product passes the PC's number range only when the figure's depth is at least 0.5
below the fog start depth. Far soldiers in the same picture stay in range and come out right.

**Measured.**
- All fog-0 vertices under fog colour (185, 216, 232) in `...151` come from one vertex program, the one that takes a
  per-figure fog value (6,247 of 6,247 in one picture). Under the scenery's fog colour: none in that picture.
- Per-figure value uploaded: 0x80000000 for the silhouettes, 0xFF0 (= 255, no fog) for the soldiers. The four other
  captures decoded (`1798387514`, `...7463`, `...7598`, `1797979433`) contain no 0x80000000.
- Fog slope in the camera data: 0x7FFFFFFF in both faulty captures (start = end = 15000); 7228 in `...7514` and
  `...7463` (start 9051, end 12026).
- Prediction test: from the captured camera and each figure part's position, the chain with our clamp reproduces the
  uploaded value for 1,835 of 1,835 parts in four captures (98 bad, 1,737 good). Bad parts have depth -0.92 to 0.46,
  good parts 0.85 to 0.95. With PS2 ordering in the clamp all 1,835 give 0xFF0.
- The captured drawing list was re-run offline through the VU1 emulation (microVU at clamp modes 0-3, and PCSX2's
  interpreter): the same 6,247 fog-0 vertices every time. VU1 emulation and its clamp setting are cleared (H1b).
- What-if picture: both captures replayed with those vertices' fog set to 255 show the general, his horse and the
  second figure fully textured (`work/fog/sheet.png`, local).

**Hypotheses.** H1a confirmed in a changed form (the division is handled correctly; the clamp after it is not). H1b
cleared by measurement. H1c not involved: the path reads no status flags. H1d cleared by reading: the 16:9 override
changes only the sideways scale, and this calculation uses only depth. H1e: it is a host stub, but no stale value.

**At 4:3 default settings?** Expected, yes: same stub, and fog start/end and depth do not depend on picture shape,
resolution or textures. Inferred, not seen: no 4:3 capture of this scene exists. Any scene with fog start = end and a
figure close to the camera should show it.

**Proposed fix (not implemented).**
1. In the fork's `sceVu0ClampVector`, compare in PS2 order (sign and magnitude as integers) instead of PC floats. This
   alone fixes the fault. It is a runtime .cpp, not an ABI header, so no game-code rebuild is expected.
2. Do not swap in the recompiled copy of the routine instead: the recompiler's vector max/min use the PC instructions,
   which give 0 here, so the figures would stay blue (computed: 0 for all 98 bad parts).
3. Same weakness elsewhere, separate change, needs regeneration: the recompiler's vector max/min and float-to-integer
   (the PS2 saturates; the PC gives 0x80000000), and in the macros header the scalar float-to-integer and compares. No
   visible fault is tied to these yet. Kessen I and II share the fork and may share the clamp fault (not checked).

**Assertion for `--selftest` (fails now, passes with fix 1).** Call the clamp with limits 0 and 255 on the bit patterns
0x7FFFFFFF, 0xFFFFFFFF, 0x7F800000 and the value 100. Expected 255, 0, 255, 100. The present code leaves the first two
unchanged. Then the game's own per-figure fog routine with a made-up camera (slope 0x7FFFFFFF, depth 0.6 nearer than the
start depth): expected 0xFF0, present result 0x80000000. Compare with these constants, not with the game copy as the
audit does, because the recompiled copy is wrong for these inputs too. The capture criterion in fault 1 stays.

**Open.** A live check after the fix (one F9 in the "Celebrate!" scene, the user's eye), and 4:3 seen live. The
scripts are in `work/fog/` (`pred.py` prediction test, `vusim.cpp` VU1 re-run, `patchtrace.py` what-if).

## Update, 12-27 afternoon (desk work only, nothing launched)

**Fault 2, riders (cause found, fix built, not validated).**
- Measured: the recompiler's `CVT.W.S` rounded to nearest (`FPU_CVT_W_S` = `nearbyintf`); PCSX2 `FPU.cpp` `CVT_W`
  truncates and saturates. The fix is in the fork's `ps2_runtime_macros.h` (an ABI header: full game-code rebuild done)
  with test `CvtW_truncates_and_saturates`, which fails on the old macro and passes on the new one. Only `CVT.W.S` is
  used by the generated code of the convert-to-integer family.
- Measured, from 11 old-build captures (110 soldier records each): the stored visible bit matches the game's rule
  computed on rounded cells in 1,210 of 1,210 records, and on truncated cells in 1,194. All 16 differences are records
  where the two rules disagree, and in each the soldier is stored hidden. Only 4 distinct soldiers are involved (three in
  one standing unit seen in 6 captures, one in a seventh), so the independent evidence is small.
- Measured: in captures 1798387438, 1798388911 and 1798388946 those three soldiers are on screen and their meshes are
  not sent (17 of 20 drawn).
- Measured: the visibility grid is laid on truncated cells (4 captures: no near on-screen cell unflagged under truncated
  cells, 1 or 2 unflagged under rounded). The check is coarse (one ground height, a screen margin).
- Inferred: popping on the march is this rounding. Still needed: a new-build capture during a march (stored bit equals
  the truncated rule for every soldier, pass criteria below) and the user's eye.
- Changes to the sections above: H2a to H2d are not needed to explain these captures; none of them is excluded as a
  second cause.

**Fault 3, blank Yes/No, icons, map marker.** Not reproduced on the new build (3 unattended runs: 3x only, sharper
textures only, all extras; on course by the movie-stream sequence and matching pages). No old-build control run yet, so
"not reproduced", not "fixed". Cause not established.

**Fault 5, thin lines.** Patch `tools/patches/pcsx2-z-sprite-seams.patch` (texel-exact paletted sprites sample nearest
above 1x; not with forced bilinear filtering or on mip layers, added after review, in the 12-27 16:29 build). Offline replay at 3x: in 7 panel captures the strongest line goes from 18-112 grey levels to at most 9;
10 of the 25 captures are pixel-identical. Side effect, measured: on a result screen and the system-box screen 10-18%
of pixels change (background art and HUD edges now sample nearest), 2-4% in battle panel captures. Unattended all-extras run: no lines on the system-data box or tutorial panel.
The 3x-only and textures-only runs cannot show lines: their screenshots are 640x448. Red-letter ticks remain.

**Fault 6, movie line.** Fix in the guest MPEG decode and the AI-movie copy. The AI-movie path now places 640x336 movies
at row 64 (checked offline against two screenshots: best fit at row 64, error rising away from it). The user saw no line
in one viewing.

**Instrument I2.** `game_fps` in the 5-second line now counts refreshes at which the displayed buffer changed: 28-30 in
every window of the three runs (30 is the designed rate here). It cannot tell even from uneven pacing.

**Still not done:** I1 (capture with graphics memory), control launches, the validation play.

**FPU compares, 16:30 (preventive; no seen fault tied to it).** C.EQ / C.LT / C.LE now read the PS2's largest numbers
and denormals as PCSX2 does; unit test failed before, passes after (573 of 573), Codex "No issues", clean full rebuild,
play copy refreshed. Not run in the game. The three earlier unattended runs are one build behind.
