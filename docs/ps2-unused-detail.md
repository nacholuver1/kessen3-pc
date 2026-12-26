# Kessen III: what a PC could use that the PS2 dropped (survey, 2026-12-22)

Desk survey only: no launch, no build, nothing changed in the port. Sources: a scan of the user's own disc
(headers and counts only), the port's source, one earlier run log (`work/run29`), PCSX2 v2.8.2's bundled
patches, and `D:\Kessen II\docs\ps2-unused-detail.md` for comparison. Kessen II results are leads, not facts, here.

Marks: **measured** = seen in this project's data or code; **not measured** = unknown; **nothing there** = looked
and found nothing (within the limits given).

## Ranked

| # | Candidate | Mark | Evidence | Expected gain | Cost / risk |
|---|---|---|---|---|---|
| 1 | Sound chip: the port's default does less than the PS2's (no reverb, no noise voices, linear instead of 4-point resampling) | measured (code); whether K3 uses reverb or noise: not measured | `iop_spu2.cpp` has no reverb or noise and interpolates linearly; run log shows `engine: toolkit` | Audible if the game uses them | Low: `--spu2 pcsx2` exists. Not tried on K3 |
| 2 | Widescreen 16:9 (wider 3D view) | measured (patch exists); look in K3: not measured | PCSX2 `patches.zip`, `SLUS-21119_FB539DD4.pnach`, "Widescreen 16:9": two one-word code patches (0x15BE08, 0x38F4D8). No author or licence text in the file | Large on a wide screen | Small to try the projection change; 2D/HUD fixes may be long (Kessen II took nine rounds) |
| 3 | Higher internal resolution (6x, filtering, anti-aliasing) | measured (run log: `upscale 1`) | The renderer options exist; the player settings layer is not wired yet, so runs draw at native size. `K2_GS_UPSCALE` sets it for a test | Large, obvious | Low; check seams and movies |
| 4 | Port behaviour worse than console: VU0 clip/status flags missing from recompiled code | measured (selftest); in-game effect: not measured | `sceVu0ClipScreen`/`ClipScreen3` disagree between host and game copy; 16 sites in the game read the clip flag and are unreviewed | Could be missing or wrongly kept geometry | Review the 16 sites; a fix is in the recompiler (Codex review) |
| 5 | Battle detail: draw distance, soldier detail levels, soldier count, shadows | not measured | No study of the game's draw code; model files not decoded | Possibly the largest after 2 and 3 | Proof test cheap once a PCSX2 or port capture exists; changing limits is high (game logic, CPU load) |
| 6 | Frame rate above the game's own | measured: the game draws 30 pictures/s (movies, menus, story, idle battle; run 14) | Flip counter, every 2 VBlanks. No 60 fps patch in PCSX2's bundle; a short web search found none. Heavy combat not measured | Smoother picture | High if game logic is counted in frames |
| 7 | AI upscaled textures | measured: no larger source seen | See Textures | Sharper close-ups; invented detail | Medium; upscalers can wipe fine grain (Kessen II) |
| 8 | AI upscaled movies | measured: no larger source on the disc | See Movies | Sharper movies | Medium to high (long processing); downloads needed |
| 9 | Mipmap / distant-texture filtering | measured on disc; at run time: not measured | Unlike Kessen II, the disc data appears to turn mipmaps on for some textures | Probably small | Low: check the renderer draws them the same way at high resolution |
| - | Fraction bits of depth (Z), colour and texture-coordinate precision in the graphics stream | not measured | Needs a graphics-stream capture from a K3 run. Kessen II: only Z held extra data (94% of vertices) | Possibly steadier close surfaces | Cheap to measure once a capture exists (`K2_GS_TRACE`) |
| - | A larger or higher-rate copy of textures, audio or movies on disc | nothing there (within the limits below) | See below | None | - |

## Disc data (measured by scan, 2026-12-22)

Counts are of headers found, not de-duplicated, so they are not numbers of unique assets.

**Movies** (`MOVIE.BIN`, layer 1): 149 video sequence headers, all MPEG-2 marked progressive, 29.97 fps;
116 are 640x336, 33 are 640x448; declared bit rates 2.25 to 4.5 Mbit/s. Audio is 44.1 kHz stereo ADPCM. At least one
movie carries two audio tracks (the port plays the one the game asks for). No larger version was found.
The port decodes with FFmpeg and converts to RGBA with bilinear colour upsampling (`MPEG.cpp`), which is
not bit-for-bit what the PS2's decoder does; visual difference not measured.

**Textures**: ready-made upload blocks in `K3RES.BIN` (about 14,200, 8-bit) and `MODELS.BIN` (about 670, 4-bit
and 8-bit). Largest 512x512. No `TIM2` pictures. No larger master was seen; packed or other formats were not examined.

**Mipmaps**: mipmap register writes are common in both files. In `K3RES.BIN` about 180 texture settings combine
several levels with a mipmap filter. This is a byte-pattern scan and may include false hits; confirm in a capture.

**Models**: `MODELS.BIN` holds Koei's own tagged model and animation entries. Formats not decoded, so whether
characters have several detail levels is unknown.

**Audio**: sound-bank sample rates are mostly 22.05 kHz, with some 26.5 and 44.1 kHz. The streamed music/voice file
(`STREAM.BIN`) format and rate were not determined. No higher-rate copy was found.

## Widescreen and progressive support in the game itself

No "widescreen", "16:9", "progressive" or "480p" text in the executable. That is weak evidence: menu text may
live in the data files. Check the game's options screens in a run before adding a setting.

## What to try first (each needs the user's or the Auto Mode approver's OK to launch)

1. One battle stretch with `--spu2 pcsx2` against the default, listening for echo and checking the speed lines.
2. The same stretch at 3x to 6x internal resolution.
3. The two widescreen words applied to a throwaway run (3D only), to see what the HUD and 2D do.
4. A short graphics-stream capture of a battle to fill in the depth, mipmap and detail-level rows.

## Limits

- No graphics-stream capture, no model or battle-code analysis, no listening or visual test.
- Compressed or unknown containers on the disc were not unpacked.

## Update 2026-12-24 (desk only): sharper textures and movies, what it would take
Changed since the survey: widescreen and 3x internal resolution work (both off by default). `ai_movies` and
`hd_textures` are settings keys that are read but do nothing: the code was not brought over from Kessen II.
(2026-12-25: `hd_textures` now works, off by default; see docs/plan.md "Sharper textures". 2026-12-26: `ai_movies` now works too, off by default; see docs/plan.md "SHARPER MOVIES".)

| | Textures | Movies |
|---|---|---|
| Source on disc (measured 12-22) | about 14,200 ready-made 8-bit upload blocks in `K3RES.BIN`, about 670 in `MODELS.BIN`, largest 512x512 | 149 MPEG-2 sequences, progressive, 640x336 / 640x448; `MOVIE.BIN` 3.75 GB, so roughly 2-4 hours of footage (from the declared bit rates) |
| Kessen II code to port | `hd_textures.cpp` + `hd_textures_disc.cpp` (about 1,100 lines) | `ai_movies.cpp` + `ai_movies_play.cpp` (about 780 lines) |
| Specific to Kessen II, must be redone | how textures lie in the archives, the lists of special sheets | the hooks into the movie library and the movie list |
| Downloads on the player's PC | Real-ESRGAN (ncnn Vulkan) | Real-ESRGAN and FFmpeg |
| Main risk | the disc reader must name each texture exactly as the renderer does (check against dumps first); upscalers wipe fine grain | long processing; a movie that does not match must fall back to the original |
| Cheapest first proof (needs one launch) | dump the textures the renderer sees in one battle and check the disc reader reproduces their names | upscale one short movie by hand and compare on screen |

Recommendation: textures first (visible in every battle; the proof is cheap and settles whether the disc route works).
Before either, try 3x internal resolution, which costs nothing. Both stay the user's decision: they add features and downloads.
