// Kessen III's menu font, redrawn smooth. Our own strokes; no game data.
// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include <cstdint>

// The dialog and prompt font: a 256x512 4-bit sheet, white with soft edges, whose letters are 16x20 cells in ASCII
// order from y 256 (PCSX2 hash of that part below). The replacement is 4 times larger; each letter is fitted into the
// box its original ink fills, so the game's spacing stays as it was.
constexpr uint64_t kKzFontRowHash = 0xf9e359f0c8c2da2bull; // x 0..256, y 256..400
constexpr int kKzFontSheetWidth = 256, kKzFontSheetHeight = 512, kKzFontScale = 4;

// src: the decoded sheet (RGBA8, R in the low byte), 256x512, `srcPitch` pixels per row. dst: 1024x2048 pixels.
// The letters take the colour and the strength of the sheet's strongest texel.
void kzDrawFontSheet(const uint32_t* src, int srcPitch, uint32_t* dst);

// On or off (any thread sets it; the GS thread reads it), and the sheet's identity for the renderer.
void KzSetMenuFontSharp(bool sharp);
bool KzMenuFontSharp();
uint32_t KzMenuFontChanges(); // how often it has changed: textures built before a change must go
bool KzIsFontSheet(uint64_t rowHash);

// The deployment menu's words ("Position" ... "Start Battle"): ready-made pictures, dark letters on a soft light
// halo, in the lower part of a 256x512 256-colour sheet (PCSX2 hash of x 0..208, y 352..512 below). Sharpened 4 times
// larger along with the letters above; the rest of the sheet is filtered up as the game would.
constexpr uint64_t kKzWordsPartHash = 0xc4478586e31346a3ull; // x 0..208, y 352..512
// src: the decoded sheet, 256x512. dst: 1024x2048 pixels.
void kzDrawWordSheet(const uint32_t* src, int srcPitch, uint32_t* dst);
bool KzIsWordSheet(uint64_t partHash);

// Numbers, headings, labels and the experience bar that are ready-made pictures in 256-colour sheets 256 rows high:
// the battle display's clock and troop count, the results screens' headings, figures and bar, the officers' stats
// (labels, and white, red and blue numbers) and the experience screen's narrow figures. Letters and digits are drawn
// again with our strokes; the rest of the sheet is filtered up. A sheet is told by a hash of one part of it.
// The sheet's width and the part that names it (x0, y0, x1, y1, on whole 16x16 blocks); false past the last sheet.
bool kzUiSheetPart(int sheet, int* width, int part[4]);
bool KzIsUiSheet(int sheet, uint64_t partHash);
// src: the decoded sheet, width x 256. dst: 4 times as wide and as high.
void kzDrawUiSheet(int sheet, const uint32_t* src, int srcPitch, uint32_t* dst);
