// Redrawn controller buttons for Kessen III. Our own shapes and lettering; no game art.
// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include <cstdint>

// Kessen III keeps its buttons in one row of the menu sheet (1024x512, 256 colours in the alpha plane) and keeps one
// larger Cross button of its own (32x32, the "go on" prompt). The replacements are 4 times larger: the menu sheet is
// filtered up as the game would, with the button row drawn anew; the Cross picture is drawn anew.
// The hashes are of the named part only, so that whatever else video memory holds there does not change them.
constexpr uint64_t kKzIconRowHash = 0xe814c16c1c744fbfull; // menu sheet, x 256..640, y 416..448
constexpr uint64_t kKzIconCrossHash = 0x35370e7d5ae82cbfull; // the 32x32 picture
constexpr int kKzIconSheetWidth = 1024, kKzIconSheetHeight = 512, kKzIconScale = 4;
constexpr int kKzIconCrossSize = 32;

enum KzButtonIcons : int
{
	kKzIconsOriginal = 0,
	kKzIconsPlayStation = 1,
	kKzIconsXbox = 2,
};

// src: the decoded menu sheet (RGBA8, R in the low byte), 1024x512, `srcPitch` pixels per row. dst: 4096x2048 pixels.
void kzDrawButtonSheet(const uint32_t* src, int srcPitch, uint32_t* dst, int style);
// A sheet of W x H filtered up S times exactly as the GS filters it (also for the letter sheet). dst: W*S x H*S.
void kzFilterUp(const uint32_t* src, int srcPitch, int W, int H, int S, uint32_t* dst);
// The Cross picture: src 32x32, dst 128x128.
void kzDrawCrossButton(const uint32_t* src, int srcPitch, uint32_t* dst, int style);

// The style in use (any thread sets it; the GS thread reads it), and the pictures' identities for the renderer.
void KzSetButtonIconStyle(int style);
int KzButtonIconStyle();
uint32_t KzButtonIconChanges(); // how often it has changed: textures built before a change must go
bool KzIsButtonSheet(uint64_t rowHash);
bool KzIsCrossButton(uint64_t texHash);
// PlayStation art is the "original" symbols; Xbox takes its letters by position (Cross = A).
