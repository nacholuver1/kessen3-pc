# Kessen III: draw distance, shadows, 60 pictures/s (study, 2026-12-28)

Read-only study: no launch, no build, no code change. Nothing below has been tried in the running game.

Sources: a local Ghidra reading of the game's executable; the RAM and graphics captures made by the user's play
sessions (12-27 and 12-28); the performance log of the 12-27 play session; Kessen II's docs.

Marks:
- **measured**: read from a capture, a log or a constant in the game's data.
- **inferred**: follows from reading the code or from measured numbers; not seen happening.
- **unknown**: not established.

Limits of the evidence: battle captures come from one map (the first battle) plus cutscenes on two maps. No capture
of a very large battle. The Ghidra project misses some small functions.

## Ranked list

| # | What | Gain | Size | Risk |
|---|---|---|---|---|
| 1 | Use the detailed soldier models at normal camera distance | Largest visible one: near soldiers and horses get about 3x and 1.7x the geometry. The models are already loaded | Small: one number the game sets every battle frame | Medium: VU1 load. Offer steps, measure first |
| 2 | More 3D soldiers before the flat pictures (58 -> 96 slots) | Far soldiers stop turning into flat pictures in crowded views | Very small: one byte | Low for memory, medium for load |
| 3 | 60 pictures/s, cheap experiment only: let the game run a frame every VBlank | Tells us whether a native 60 is worth pursuing | Very small: one word, test switch | Not shippable by itself: many things would run double speed |
| 4 | Ground cell cap raised above 2,048 | Removes a limit already reached at 16:9 (missing far ground, and soldiers standing on it) | Medium: new buffers, three functions | Medium |
| 5 | Longer draw distance, mainly on the 62 map entries set to 15,000 | Later battles see as far as the first one | Small on top of 4 | Medium: fog, depth, load; those maps have not been seen |
| 6 | "Smooth 60" (in-between pictures, as in Kessen II) | Real 60 on screen, game logic untouched | Large | High |
| 7 | Scenery always at full detail | Small: 3 of 22 object types on map 1, none on map 2 | Very small: one number | Low |
| 8 | Sharper or real shadows | Small (sharper blob) / large (real shape) | Small / large | Low / high |

Suggested order: 1 and 2 together as one "battle detail" option, then 3 as a one-run experiment, then 4 before 5.

## 1. Draw distance and detail

### Ground
- **Measured:** the far limit is the camera's far plane, from a byte table at 0x5974C0 (value x 100) indexed by map:
  25,000 for entry 0, 20,000 for entry 1, 15,000 for the others checked. Read by 0x293E90 for the battle cameras. Some
  other cameras have fixed values (10,000, 15,000 or 26,000).
- **Measured:** visible 2,000-unit blocks are turned into cells (16 per block) with a hard cap of 2,048 cells = 128
  blocks (0x296A70). One capture sits exactly at the cap (1798387602, 16:9). `docs/plan.md` recorded 158-159 blocks
  wanted at 16:9 in earlier runs.
- **Measured:** the two cell buffers (0x1D162E0, 0x1D662E0) are exactly full, and their pointer table follows directly.
  The cap **cannot** be raised in place.
- **Inferred:** a raise needs new buffers elsewhere in guest RAM (0xA0 bytes per cell, two per picture), a new cap in
  0x296A70 (already overridden by the port) and a matching prefill in 0x297C30. Free guest RAM was not looked for.
- **Inferred** (offline simulation with the captured cameras; on the six captures compared with the game's own block
  count it was within 1 to 12 blocks):

  | Far distance | Blocks wanted, three widest 16:9 captures |
  |---|---|
  | 15,000 | 48-53 |
  | 20,000 | 83-89 |
  | 25,000 | 125-131 |
  | 30,000 | 162-168 |
  | 37,500 | 189-262 |
  | 50,000 | 189-404 |

  So 15,000 -> 20,000 fits under today's cap in these views, 25,000 is at the cap, and anything beyond needs item 4.
- **Measured:** fog does not hide the far edge. In capture 1798452288 the most fogged pixels still keep 60% of their
  own colour. A longer distance would therefore be visible.
- **Inferred:** fog start and end are percentages of the far distance, set at map load, so changing the far distance
  moves the fog as well. Either accept it or keep the original fog values.
- **Unknown:** why the later maps use 15,000 (they may be closed-in, or heavier), and whether they have scenery that
  looks wrong from farther away.

### Scenery (trees, rocks, buildings)
- **Measured:** drawn only when its ground block is visible; at most 256 objects per view, 2-123 used in the captures.
- **Measured:** the switch to a simpler model is a percentage (50) held at T+0x149060, where T = 0x1BAC260 (about 12,400
  units on map 1). Only 3 of 22 object types on map 1 have a simpler model (110 of 595 objects), none on map 2.

### Soldiers
- **Measured:** a soldier can appear only if the ground block under it is on the visible list. **Inferred:** soldiers
  therefore vanish with the ground at the cap or the far plane. This could be connected with the riders seen
  vanishing on 12-27; not established, and that report also covers a 4:3 view with only 60 blocks.
- **Measured:** each soldier is drawn as a detailed model, a simple model or a flat picture.
- **Measured:** the detailed model is used only below a depth threshold the game sets to 50 each battle frame
  (0x289DC0, called from 0x148110). The depth scale is very uneven: 50 is about **500 units** from the camera. The
  nearest soldiers in the battle captures are 1,368-2,050 units away and **every** ordinary soldier there is the simple
  model. The game itself passes 100 in one special camera mode.
- **Measured:** detailed against simple, by vertices: foot soldier about 1,240-1,290 against 380-400 (3.2x), horse 766
  against 441 (1.7x). Skeletons 26 against 18 bones, and 21 against 16. Both versions of the types checked are in RAM
  during the battle, and the per-figure slot has room for the larger skeleton.
- **Inferred:** useful thresholds on map 1:

  | Value | Detailed out to about |
  |---|---|
  | 50 (original) | 500 units |
  | 88 | 2,000 |
  | 92.5 | 3,000 |
  | 96 | 5,000 |
  | 100 | everywhere |

- **Measured:** flat pictures start when the 3D slots run out, not at a distance: 58 slots in battle, 96 in cutscenes
  (byte table 0x5968B8). A rider takes two slots. Captures 1798387598 and 1798387602 use all 58 and show 7 and 9 foot
  soldiers as pictures at about 12,000 units while others equally far are models.
- **Measured:** the slot pool holds 96 per view, so 58 -> 96 stays inside existing memory. More than 96 needs a new pool.

### Load: is there room?
- **Measured** (12-27 play session, one PC): battle windows sampled held 60 VBlanks/s, with the main thread idle 44-78%
  of the time. VU1 took at most 20% of the time; the longest single send was 11.8 ms of a 33 ms picture.
- **Inferred:** about 20 riders all in detail means about 2.4x the figure vertices. If the longest send grew by the same
  factor it would reach about 28 ms, close to the limit. That is a pessimistic bound (ground, trees and effects do not
  grow), but it is why item 1 should start at 92.5, not 100. Weaker PCs and the Steam Deck: unknown.
- **Measured:** the drawing list has 1 MB per picture; the captures checked use at most about 0.4 MB. No overflow check
  was seen in the game, so the peak should be logged in the tests.

### How to test (each needs the user's OK to launch)
Use the same recorded battle and the same moments, original against changed, one change at a time.

| Item | Passes if |
|---|---|
| 1 Detailed soldiers (88, 92.5, 100) | A capture shows detailed models out to the intended distance; no 5 s window under 59 VBlanks/s; longest send under 25 ms; no broken limbs or wrong textures; the original value gives an identical picture to today's build |
| 2 Slots 96 | In the crowded view, no pictures while slots remain; 3D count above 58 and at most 96; same speed limits |
| 4 Ground cap | Capture shows more than 128 blocks drawn, nothing overwritten next to the new buffers, no holes when turning the camera at 16:9 |
| 5 Far distance | As 4, plus no flicker of distant surfaces and fog judged by eye, on at least one 15,000 map |
| 7 Scenery | Simple models no longer appear in a capture |

The game's own scripts could react to a changed picture only through these numbers; no use of them by game logic was
seen, but that was not searched exhaustively (**unknown**).

## 2. Shadows
- **Measured:** each 3D soldier's shadow is one soft blob: a 32x32 texture with smooth filtering, laid on the ground as a
  small patch of 8 triangles that follows the terrain, at fixed darkness in battle. One size for foot, one for mounted.
  There is one patch per drawn figure (17 in capture 1798388911). It is not cast from the model and not rendered to a texture.
- **Inferred:** higher internal resolution makes the patch's edges and the figure over it cleaner but cannot sharpen the
  shadow: the blob has no detail to show.
- **Inferred:** soldiers drawn as flat pictures do not go through this shadow code, so item 2 also gives more soldiers a
  shadow. Whether the picture itself contains one is unknown.
- **Unknown:** whether trees and buildings have shadows of their own or only what is painted into the ground.
- Options:
  - A better blob (larger, body-and-horse shaped) through the existing texture replacement: small, low risk, small
    gain. The angle would be right, because the patch turns with the figure (inferred).
  - Real shadows from the model: draw each figure a second time, flattened onto the ground or into a shadow picture.
    Large, roughly doubles figure load, and slopes need care. Kessen II's near soldiers do draw a shadow model, but
    that is that game's own data. Not recommended now.

## 3. From 30 to 60 pictures per second

### What the game ties to frames
- **Measured:** the game waits for 2 VBlanks per picture; the wait is one word (0xBD7EF0+0x3A8 = 2), set at start-up. No
  other writer was found in the decompiled code.
- **Inferred, encouraging:** the game counts how many VBlanks the last picture really took and derives a time step from
  it. The battle step 0x148110 hands that to the per-unit update (0x1F0BD0), the camera and some effects. Kessen II needed its
  step recalculated by us; here it adapts by itself.
- **Inferred, discouraging:** much else assumes 1/30 s:
  - about 180 functions contain the constant 1/30. Many look like special effects. Not every use is a time step.
  - soldier animation blending is called with a fixed 1/30 s.
  - the play-time counter adds a second every 30 frames.
  - scene fades count frames.
  - the per-unit battle update itself is mixed: one part receives the time step, but it also counts frames down from 30
    and gives some units a turn once every 30 frames, and most of its other steps receive no time step. So battle
    behaviour, not only looks, would change at 60.
- **Unknown:** the battle clock, damage timing, input repeat and cutscene scripts.

### Route A: the game itself at 60
- The experiment costs one word: wait 1 VBlank instead of 2. Expected result (inferred): camera and part of the movement
  at normal speed, animation and effects at double speed, as in Kessen II's test of 2026-11-30.
- Making it correct means classifying about 180 functions plus the frame counters that carry no constant, then a
  numerical check for each fix (the SOP's rule for timing changes). Weeks of work, with a risk of subtly changed battles.
- Load: every picture's game work and drawing would double. **Inferred:** main-thread idle of 44% leaves little or no
  room in the heaviest sampled windows (56% busy would become about 112%), so 60 would not hold there.

### Route B: in-between pictures (Kessen II's "Smooth 60")
- **Measured** (Kessen II docs): the game stays at 30. A second VU1 engine replays the previous picture's drawing list
  with positions halfway to the next. It shipped in Kessen II 1.0, needs Direct3D 11 and costs CPU in heavy battles.
- **Measured:** those source files are already compiled into Kessen III but switched off, because they know Kessen II's
  figure layout.
- Reusable (inferred): the second engine, helper thread, picture delivery, late-picture safeguards and test methods.
- To redo for Kessen III (inferred): recognising figures, bones and camera in this game's drawing list, pairing the same
  soldier across two pictures when slots are handed out nearest-first, scene-cut detection, and everything without
  a matrix (dust, flat soldiers, 2D).
- **Estimate (a guess, not a measurement):** Kessen II took roughly a week of concentrated work from first study to a
  setting, plus fixes after. With the engine in hand, perhaps half to the same again, with no guarantee on quality.
- Adds about one VBlank (17 ms) or more of delay to the picture (Kessen II's estimate).

### Recommendation
Do not start either as a feature now. If 60 is wanted, run the one-word experiment first: one session shows what breaks
and what it costs. If much runs at double speed, which is expected, go to route B rather than fixing the game function
by function. Items 1 and 2 compete with both routes for the same VU1 time, so settle them first and measure again.

## Open questions
1. Load in a really large battle, and on a weaker PC.
2. Whether the vanishing riders are the ground list, the slot limit or something else.
3. What the 15,000 maps look like, and whether they are used in battles at all.
4. Free guest RAM for larger ground buffers.
