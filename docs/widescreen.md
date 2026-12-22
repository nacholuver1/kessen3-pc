# Widescreen (Hor+), stage 1: 3D view only

Status: built, not yet run. Off by default (`aspect = 4:3`).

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

## Why panels did not narrow (desk reading, 2026-12-22; no K3 trace, causes are hypotheses)
Code facts: only PATH2/3 are read and only PATH2 draws are moved (`app/wide2d.cpp` 503, 435). Vertices are collected
only from REGLIST tags (424-481); in PACKED tags (397-423) only state is read. The banner and minimap rectangles are
Kessen II's (339-351), so no K3 frame counts as a battle and HUD groups go to the centre (363-364), as seen.
- H1 (leading): panels, frames, pips, minimap and Yes/No are PACKED vertices on PATH2; text and timer are REGLIST.
- H2: some go by PATH1 (VU1) or PATH3 (DMA), which are never moved.
- H3: their texture base was also a frame buffer, so they count as screen effects (82-87, 472).
- Less likely: tag cut at a packet end (435), or the screen-wide / off-screen filters (535, 543).

Fix plan:
1. Capture with existing F9 (`app/player.cpp` 466-481 -> `gsBugCapture`, `app/gs_pcsx2.cpp` 884): 12 VBlanks
   (about 6 frames) of game packets on all paths in `<exe folder>/bugcaptures/*.gstrace`, plus RAM/scratchpad.
   One run, two presses (battle HUD; START map). Test runs need a setting flag for the key to work (`main.cpp` 365),
   and F9 is a keyboard key: the user presses it, or a window key message is sent. Local only (game data).
2. Classify with Kessen II `work/ws/classify2d.py` (path, packed/REGLIST, prim, texture, frame, screen box);
   state set before the capture is unknown, so judge from the second captured frame on.
3. H1: collect PACKED XYZ too (Y is at other bits than in REGLIST: mark the vertex form). H2: a K3 rule that tells
   2D from 3D on that path. Then K3 banner/minimap rectangles for corner anchoring.
4. Before a run: offline check on the trace (listed HUD draws scaled 0.75, 3D bytes unchanged), Codex, then one run.
