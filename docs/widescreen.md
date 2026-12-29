# Widescreen (Hor+), stage 1: 3D view only

Status: both stages built and run; experimental. Off by default (`aspect = 4:3`, `wide_2d = off`). Launcher row
"Widescreen Menus" added 2026-12-29; see the run notes at the end.

## Use
`--aspect 16:9` (this run) or `aspect = 16:9` in kessen3.ini. Also 16:10, 21:9, 32:9, auto (the screen's shape,
or the chosen resolution's). Shapes narrower than 4:3 count as 4:3.

## How
- The game builds its perspective matrices in one function (0x15BDB0). The override in `app/k3_overrides.cpp` runs
  the game's own function and multiplies the X column of the result by (4/3) / aspect (0.75 for 16:9).
- It first checks a hash of the whole builder function; on a mismatch, or for an unrecognised ELF, nothing is installed and the picture stays 4:3.
- The picture box and the desktop-sized window take the same aspect, so the 3D shapes come out undistorted and the
  view is wider. With 4:3 nothing is called or installed.
- Lead: PCSX2's bundled "Widescreen 16:9" patch names two code addresses (no licence; only the addresses were used
  as a pointer). The first is in the perspective builder. The second (0x38F4D8) sets the fourth component of a
  point in a camera-follow routine; its purpose was not established and it is not changed.

## Expected, not fixed here
- HUD, menus, portraits and other 2D are stretched horizontally.
- All users of the builder are widened, including the game's own margin / guard-band matrices and views built with a
  fixed 800x600 shape. A 3D model placed inside a 2D frame may sit off its frame.
- Movies are shown at 4:3 if the runtime's decoder counter sees them (to check).
- Culling done on the CPU with its own angle would show as objects popping in at the left and right edges.

## Later (2D)
Kessen II narrows 2D in the graphics stream (`app/wide2d.cpp`, off here). Its rules are keyed to Kessen II's
textures and layouts, so Kessen III needs its own classification from captured frames: what is HUD (move to the
corners), what is a full-screen effect (leave stretched), what tracks the 3D world (move with the projection).

## Check in a run
Same scene at 4:3 and 16:9: circles and figures keep their proportions, more terrain is visible at the sides,
no popping or holes at the edges; log lines `[kessen3] widescreen: ... installed` and `first projection scaled`.

## wide_2d trial (2026-12-22, run 58): FAIL, stays off
`--aspect 16:9 --wide-2d true` with Kessen II's GS rewriter: 59.9 vps, but only part of the 2D is narrowed.
Text glyphs are narrowed; panel backgrounds, frames and the minimap are not. The unit banner's pieces separate,
and on the START map screen text and button icons shift off their panels. So Kessen III's panels do not arrive
the way the rewriter classifies 2D. Next step: a short bounded GS capture (a full run is tens of GB) of one HUD
frame and one map frame, classified like Kessen II's `work/ws/classify2d.py`, then Kessen III rules.

## Kessen III rules (2026-12-24, captures run69/run70; `app/wide2d.cpp`)
What the captures showed (the desk reading's H1 held only for the march arrow; H3 was the main cause):
- Display buffers are FBP 0 and 140 (FBW 10). The minimap goes through an off-screen buffer at FBP 382 (FBW 8), and
  texture memory at that address is re-uploaded every frame with the HUD atlas: the old rule took the atlas for a screen
  effect. An upload now ends the screen mark; only FBW 10 buffers get one; draws into narrower buffers are left alone.
- The button-icon sheet lies in FBP 140's memory: shapes up to 32 px from a display buffer are pictures, not effects.
- The march arrow is XYZ written as A+D data: now read.
- About one draw per packet, so groups inside a packet mean little. Battle corners are judged draw by draw: banner and
  card left; clock right (tight region); the minimap by its picture (a turned strip), its marks by the icon sheet.
- Unit name tags: one packet per glyph. Grouped from the previous frame (the banner, once a frame, closes a frame) and
  narrowed about the group's own centre, on the assumption that the game places them with the widened projection
  (NOT verified: the only tag captured is at the screen centre).
- Outside battle everything narrows about the screen centre; full-height screen-wide draws (fades, backgrounds) stay
  stretched, low screen-wide bars narrow.

Known limits: a name tag overlapping the top-left banner or the clock may split; other minimap marks, duel, result and
later screens were not captured.
Offline check: `work/ws/replay.exe`, `work/ws/check.py`, `work/ws/odd.py` (local, game data). Codex: 10 rounds.

### Test runs 2026-12-24 (verify; all 5 approved launches used)
- run71 (menus on): banner, minimap, clock, name tag, tutorial box, load list, map screens in shape. The offline check had
  hidden the scrolling map picture (screen-wide, left stretched); fixed after this run (sprites past the screen are cut and
  narrowed). run72 has the fix; its map view looks right.
- run72 (menus on, march, fight, results): HUD right in shape. FAIL on speed: 4 windows below 58 vps (min 40.1), 7
  underruns, DMA sends stalling 330-1378 ms at the start of the march.
- run73 (same exe and input, wide_2d false): no window below 58, no underrun, no send over 100 ms. Runs 67, 68a/c/d and 70
  (no rewrite) had none either. So the rewrite very likely causes the stalls (one run per arm). Cause NOT known: not disk;
  host_fps fell to 3, so the GS side was stuck (guess: moved draws that sample render targets). Next: find it.
- Also open: the enemy's card (top right) is narrowed in place, not moved to the edge; name tags away from the screen
  centre are not confirmed; duel and later screens unchecked. Added from Kessen II's symptom list: the minimap also marks a
  battle (banner hidden), textured march arrows are cut at the screen edge (hand-made cases only, `work/ws/synth.cpp`).
- Later the same day: two more menus-on march runs with the slow-step recorder (run74, run75) had no stall. The run72
  freeze is unexplained and not reproduced; the statement above that the rewrite very likely causes it no longer holds.
- wide_2d stays off by default.

Freeze explained, very likely (user's idea, 2026-12-24): a clean-up was moving files between drives. 1.2 GB were written
to F: (the HDD the game runs from) 13:55:33-13:55:56, and run72's stalls fall in about 13:55:40-13:56:00 (estimated
from the log start time and VBlank count). run71's stall was during the ~60 GB F: to D: move (13:00-13:47). No writing
during run73-75, all clean. Not proof: runs 69/70 (menus off) ran during the move without stalls. Treat timing runs made
while files are copying as invalid.

## 2026-12-24, runs 81-83 (3 of the 4 allowed)
- Enemy officer card now goes to the right edge (x >= 500, y <= 66 anchors at 640). run83 (wide_2d on, load, march,
  fight to "Battle Lost"): card complete and flush right, mirroring the own card; 151 speed windows, none below 58
  (min 59.8), 0 underruns, no slow or missing-target lines. runs 81/82 were lost to driving errors (no result).
- Known limit (Codex finding, accepted as for the banner): a unit name tag that high on the right would be moved too.
- Name tags at several off-centre places looked right by eye (over their units). The pre-written test (within 4 game
  px of the offset in a 4:3 shot of the same scene) was NOT measured: the same scene cannot be reproduced yet.
- Start skips the in-engine story scene after a load (saves about 4 minutes per battle run).
- wide_2d stays off by default.

- Checks before the commit: wide_2d OFF replay of the five captures is byte-identical; Codex round 2 "No issues" (name-tag
  limit accepted). Result: enemy card PASS (run 83); name tags UNVERIFIED (queued for the user's eye).

## Offline check of 32 saved screens (2026-12-29)
- FAIL: a large panel over the top-left banner (bugcapture 1798388930) comes apart: its corner pieces are moved to the left
  edge with the banner (white square on the banner, left strip offset). Fixed the same day: draws after a dark,
  see-through whole-screen sprite are a pop-up, narrowed about the screen centre until the banner is drawn again; only
  this capture changes in the replay. Solid and tinted whole-screen sprites are in every battle frame and do not count.
- Minor: map screen, the two upper bars reach the right screen edge while the lower ones stop at the 4:3 box.
- Results, experience, load, title and battle HUD frames: shapes as at 4:3. Dialog and name-tag text does not show in the
  replay with or without wide_2d, so text placement was not checked. Movies are not judged by this method.
- Dark lines across pop-up boxes at 3x with wide_2d on: the narrowed region-repeat tiles were no longer 1:1, so they
  were sampled bilinear and wrapped to the far end of their region. K3TexelExactSprites (pcsx2-z-sprite-seams) now takes
  narrowed region-repeat sprites too. Offline previews must use the game's GS settings: --hpo 0 --native 0 --round 1
  (the replay tool's defaults differ and draw seams the game does not have).
