// SPDX-License-Identifier: GPL-3.0+
#include "kz_button_icons.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

// Our own shapes: dark round pads with a coloured symbol, rounded bumpers, a cross pad. No game art is used except the
// picture around the buttons, which is filtered up as the game would filter it.
namespace
{
	constexpr int W = kKzIconSheetWidth, H = kKzIconSheetHeight, S = kKzIconScale, SS = 4;

	struct Color
	{
		int r = 0, g = 0, b = 0, a = 0;
	};

	Color unpack(uint32_t p) { return {int(p & 255), int((p >> 8) & 255), int((p >> 16) & 255), int(p >> 24)}; }
	uint32_t pack(const Color& c) { return uint32_t(c.r) | (uint32_t(c.g) << 8) | (uint32_t(c.b) << 16) | (uint32_t(c.a) << 24); }

	// ---- shapes ----

	bool inEllipse(float x, float y, float cx, float cy, float rx, float ry)
	{
		const float dx = (x - cx) / rx, dy = (y - cy) / ry;
		return dx * dx + dy * dy <= 1.0f;
	}
	bool inCircle(float x, float y, float cx, float cy, float r) { return inEllipse(x, y, cx, cy, r, r); }

	bool inRound(float x, float y, float x0, float y0, float x1, float y1, float r)
	{
		if (x < x0 || x > x1 || y < y0 || y > y1)
			return false;
		const float dx = std::max({x0 + r - x, 0.0f, x - (x1 - r)});
		const float dy = std::max({y0 + r - y, 0.0f, y - (y1 - r)});
		return dx * dx + dy * dy <= r * r;
	}

	float segDist(float x, float y, float ax, float ay, float bx, float by)
	{
		const float ex = bx - ax, ey = by - ay, len = ex * ex + ey * ey;
		const float t = len > 0 ? std::clamp(((x - ax) * ex + (y - ay) * ey) / len, 0.0f, 1.0f) : 0.0f;
		const float dx = x - (ax + t * ex), dy = y - (ay + t * ey);
		return std::sqrt(dx * dx + dy * dy);
	}

	// ---- lettering: polylines in a unit box; -1 breaks the line ----

	const float* glyph(char c, int& n)
	{
#define KZ_GLYPH(ch, ...)                          \
	case ch:                                       \
	{                                              \
		static const float p[] = {__VA_ARGS__};    \
		n = int(sizeof(p) / sizeof(p[0])) / 2;     \
		return p;                                  \
	}
		switch (c)
		{
			KZ_GLYPH('A', 0, 1, .5f, 0, 1, 1, -1, -1, .2f, .65f, .8f, .65f)
			KZ_GLYPH('B', 0, 0, 0, 1, .7f, 1, 1, .85f, 1, .65f, .7f, .5f, 0, .5f, -1, -1, 0, 0, .65f, 0, .9f, .13f, .9f, .37f, .7f, .5f)
			KZ_GLYPH('C', 1, .15f, .75f, 0, .25f, 0, 0, .2f, 0, .8f, .25f, 1, .75f, 1, 1, .85f)
			KZ_GLYPH('E', 1, 0, 0, 0, 0, 1, 1, 1, -1, -1, 0, .5f, .8f, .5f)
			KZ_GLYPH('I', .5f, 0, .5f, 1)
			KZ_GLYPH('K', 0, 0, 0, 1, -1, -1, 1, 0, 0, .6f, -1, -1, .3f, .4f, 1, 1)
			KZ_GLYPH('L', 0, 0, 0, 1, 1, 1)
			KZ_GLYPH('M', 0, 1, 0, 0, .5f, .55f, 1, 0, 1, 1)
			KZ_GLYPH('N', 0, 1, 0, 0, 1, 1, 1, 0)
			KZ_GLYPH('R', 0, 1, 0, 0, .7f, 0, 1, .15f, 1, .38f, .7f, .53f, 0, .53f, -1, -1, .55f, .53f, 1, 1)
			KZ_GLYPH('S', 1, .12f, .75f, 0, .25f, 0, 0, .14f, 0, .36f, .25f, .5f, .75f, .5f, 1, .64f, 1, .86f, .75f, 1, .25f, 1, 0, .88f)
			KZ_GLYPH('T', 0, 0, 1, 0, -1, -1, .5f, 0, .5f, 1)
			KZ_GLYPH('U', 0, 0, 0, .8f, .25f, 1, .75f, 1, 1, .8f, 1, 0)
			KZ_GLYPH('V', 0, 0, .5f, 1, 1, 0)
			KZ_GLYPH('W', 0, 0, .25f, 1, .5f, .4f, .75f, 1, 1, 0)
			KZ_GLYPH('X', 0, 0, 1, 1, -1, -1, 1, 0, 0, 1)
			KZ_GLYPH('Y', 0, 0, .5f, .5f, 1, 0, -1, -1, .5f, .5f, .5f, 1)
			KZ_GLYPH('1', .15f, .22f, .6f, 0, .6f, 1)
			KZ_GLYPH('2', 0, .2f, .25f, 0, .75f, 0, 1, .2f, 1, .38f, 0, 1, 1, 1)
			KZ_GLYPH('3', 0, .1f, .25f, 0, .75f, 0, 1, .16f, 1, .34f, .75f, .49f, .35f, .5f, -1, -1, .75f, .49f, 1, .66f, 1, .84f, .75f, 1, .25f, 1, 0, .9f)
		default:
			n = 0;
			return nullptr;
		}
#undef KZ_GLYPH
	}

	// A line of text filling the box x0..x1, y0..y1 with strokes `weight` thick.
	bool inText(float x, float y, const char* text, float x0, float y0, float x1, float y1, float weight)
	{
		const float h = weight * 0.5f;
		if (x < x0 || x > x1 || y < y0 || y > y1)
			return false;
		const int len = int(std::strlen(text));
		const float gap = len > 1 ? weight * 0.7f : 0.0f;
		const float gw = (x1 - x0 - gap * float(len - 1)) / float(len);
		for (int i = 0; i < len; ++i)
		{
			int n = 0;
			const float* p = glyph(text[i], n);
			const float ox = x0 + float(i) * (gw + gap) + h, oy = y0 + h;
			const float sx = std::max(gw - weight, 0.0f), sy = y1 - y0 - weight;
			for (int k = 0; k + 1 < n; ++k)
			{
				if (p[2 * k] < 0 || p[2 * k + 2] < 0)
					continue;
				if (segDist(x, y, ox + p[2 * k] * sx, oy + p[2 * k + 1] * sy, ox + p[2 * k + 2] * sx, oy + p[2 * k + 3] * sy) <= h)
					return true;
			}
		}
		return false;
	}

	// ---- the buttons. Coordinates are texels of one button's own box; A is how much a point is painted (0 or 1) ----

	struct Paint
	{
		float r = 0, g = 0, b = 0;
		bool on = false;
	};
	Paint rgb(int r, int g, int b) { return {float(r), float(g), float(b), true}; }

	const Paint kOutline = rgb(8, 8, 10);
	const Paint kLabel = rgb(235, 235, 240);
	Paint bodyAt(float t) { return rgb(int(66 - 30 * t), int(66 - 30 * t), int(73 - 30 * t)); } // lit from above

	enum Kind { Cross, Circle, Square, Triangle, Bumper, Stick, Pad, View, Menu };

	struct Button
	{
		Kind kind;
		const char* ps;
		const char* xbox;
		unsigned lit; // the pad's arms: up, right, down, left
	};

	// A round face button of radius 9 around (10, 10).
	Paint face(float x, float y, Kind kind, bool xbox)
	{
		if (!inCircle(x, y, 10, 10, 9.6f))
			return {};
		if (!inCircle(x, y, 10, 10, 8.9f))
			return kOutline;
		if (!inCircle(x, y, 10, 10, 7.9f))
			return rgb(int(150 - 4 * y), int(150 - 4 * y), int(158 - 4 * y)); // the rim, brighter on top
		if (xbox)
		{
			const char* letter = kind == Cross ? "A" : kind == Circle ? "B" : kind == Square ? "X" : "Y";
			if (inText(x, y, letter, 6.3f, 4.8f, 13.7f, 15.2f, 2.0f))
				return kind == Cross ? rgb(120, 205, 80) : kind == Circle ? rgb(240, 85, 75)
				       : kind == Square ? rgb(80, 160, 245) : rgb(250, 200, 55);
		}
		else if (kind == Cross)
		{
			if (segDist(x, y, 6.4f, 6.4f, 13.6f, 13.6f) <= 0.95f || segDist(x, y, 13.6f, 6.4f, 6.4f, 13.6f) <= 0.95f)
				return rgb(135, 170, 245);
		}
		else if (kind == Circle)
		{
			if (inCircle(x, y, 10, 10, 5.1f) && !inCircle(x, y, 10, 10, 3.4f))
				return rgb(245, 105, 95);
		}
		else if (kind == Square)
		{
			if (inRound(x, y, 5.7f, 5.7f, 14.3f, 14.3f, 0.9f) && !inRound(x, y, 7.3f, 7.3f, 12.7f, 12.7f, 0.2f))
				return rgb(235, 135, 200);
		}
		else if (segDist(x, y, 10, 4.9f, 5.3f, 13.0f) <= 0.85f || segDist(x, y, 10, 4.9f, 14.7f, 13.0f) <= 0.85f ||
		         segDist(x, y, 5.3f, 13.0f, 14.7f, 13.0f) <= 0.85f)
			return rgb(80, 215, 165);
		return bodyAt((y - 2) / 16);
	}

	Paint button(float x, float y, const Button& b, bool xbox)
	{
		const char* label = xbox ? b.xbox : b.ps;
		switch (b.kind)
		{
			case Cross:
			case Circle:
			case Square:
			case Triangle:
				return face(x, y, b.kind, xbox);
			case Bumper:
				if (!inRound(x, y, 0.6f, 2.8f, 19.4f, 17.2f, 4.6f))
					return {};
				if (!inRound(x, y, 1.4f, 3.6f, 18.6f, 16.4f, 3.8f))
					return kOutline;
				if (inText(x, y, label, 4.4f, 6.4f, 15.6f, 13.8f, 1.6f))
					return kLabel;
				if (!inRound(x, y, 2.2f, 4.4f, 17.8f, 15.6f, 3.0f))
					return y < 10 ? rgb(125, 125, 133) : rgb(60, 60, 66);
				return bodyAt((y - 4) / 12);
			case Stick: // a stick seen from above: ring, then the cap with its name
				if (!inCircle(x, y, 10, 10, 9.6f))
					return {};
				if (!inCircle(x, y, 10, 10, 8.9f))
					return kOutline;
				if (inText(x, y, label, std::strlen(label) > 1 ? 4.8f : 7.0f, 6.4f, std::strlen(label) > 1 ? 15.2f : 13.0f, 13.6f, 1.6f))
					return kLabel;
				if (!inCircle(x, y, 10, 10, 7.3f))
					return bodyAt(1.0f - y / 20);
				if (!inCircle(x, y, 10, 10, 6.5f))
					return rgb(130, 130, 138);
				return bodyAt((y - 3) / 14);
			case Pad:
			{
				const auto cross = [&](float g) {
					return inRound(x, y, 6.6f - g, 0.9f - g, 13.4f + g, 19.1f + g, 1.6f) ||
					       inRound(x, y, 0.9f - g, 6.6f - g, 19.1f + g, 13.4f + g, 1.6f);
				};
				if (!cross(0))
					return {};
				if (!cross(-0.8f))
					return kOutline;
				const int arm = y < 6.6f ? 0 : x > 13.4f ? 1 : y > 13.4f ? 2 : x < 6.6f ? 3 : -1;
				if (arm >= 0 && (b.lit >> arm & 1))
					return rgb(245, 196, 56);
				return rgb(int(150 - 3 * y), int(150 - 3 * y), int(158 - 3 * y)); // light enough to read on a dark bar
			}
			case View:
			case Menu: // 40 wide: a pill in the middle
				if (!inRound(x, y, 8.6f, 3.6f, 31.4f, 16.4f, 6.4f))
					return {};
				if (!inRound(x, y, 9.4f, 4.4f, 30.6f, 15.6f, 5.6f))
					return kOutline;
				if (b.kind == Menu) // Menu / Options: three lines
				{
					for (int i = -1; i <= 1; ++i)
						if (inRound(x, y, 15.5f, 9.3f + i * 2.7f, 24.5f, 10.7f + i * 2.7f, 0.7f))
							return kLabel;
				}
				else if (xbox) // View: two overlapping windows
				{
					const bool back = inRound(x, y, 15.0f, 6.0f, 22.0f, 11.6f, 0.5f) && !inRound(x, y, 16.0f, 7.0f, 21.0f, 10.6f, 0.2f);
					const bool front = inRound(x, y, 18.0f, 8.4f, 25.0f, 14.0f, 0.5f);
					if ((front && !inRound(x, y, 19.0f, 9.4f, 24.0f, 13.0f, 0.2f)) || (back && !front))
						return kLabel;
				}
				else // Create / Share: three rays
				{
					if (segDist(x, y, 20, 6.4f, 20, 10.4f) <= 0.75f || segDist(x, y, 15.6f, 7.6f, 17.6f, 11.0f) <= 0.75f ||
					    segDist(x, y, 24.4f, 7.6f, 22.4f, 11.0f) <= 0.75f)
						return kLabel;
				}
				return bodyAt((y - 4) / 12);
		}
		return {};
	}

	// Paints a button into the box whose top left output pixel is (px, py); `zoom` output pixels per texel of the box.
	// The edge is smoothed by alpha; the colour goes everywhere the box does not already have one, so no dark fringe.
	void draw(uint32_t* dst, int dstPitch, int px, int py, int w, int h, float zoom, const Button& b, bool xbox, int alpha, bool grey)
	{
		for (int Y = 0; Y < int(h * zoom); ++Y)
			for (int X = 0; X < int(w * zoom); ++X)
			{
				float r = 0, g = 0, bl = 0;
				int n = 0;
				for (int j = 0; j < SS; ++j)
					for (int i = 0; i < SS; ++i)
					{
						const Paint p = button((X + (i + 0.5f) / SS) / zoom, (Y + (j + 0.5f) / SS) / zoom, b, xbox);
						if (p.on)
							r += p.r, g += p.g, bl += p.b, ++n;
					}
				Color c;
				if (n)
					c = {int(r / n), int(g / n), int(bl / n), alpha * n / (SS * SS)};
				if (grey)
					c.r = c.g = c.b = (c.r * 3 + c.g * 6 + c.b) / 10;
				dst[(py + Y) * dstPitch + px + X] = pack(c);
			}
	}

	// The strongest alpha of a box, and whether it has no strong colour at all (the game's dimmed look).
	void look(const uint32_t* src, int pitch, int x0, int y0, int w, int h, int& alpha, bool& grey)
	{
		alpha = 0;
		int spread = 0;
		for (int y = y0; y < y0 + h; ++y)
			for (int x = x0; x < x0 + w; ++x)
			{
				const Color c = unpack(src[y * pitch + x]);
				alpha = std::max(alpha, c.a);
				if (c.a)
					spread = std::max(spread, std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}));
			}
		grey = spread < 45;
	}

	// The row at y 428..448, in the sheet's order.
	struct Place
	{
		int x, w;
		Button button;
	};
	const Place kRow[] = {
		{260, 20, {Pad, "", "", 0b1010}}, {280, 20, {Pad, "", "", 0b0101}}, {300, 20, {Pad, "", "", 0b1111}},
		{320, 20, {Stick, "R3", "RS", 0}}, {340, 20, {Stick, "L3", "LS", 0}},
		{360, 20, {Stick, "R", "R", 0}}, {380, 20, {Stick, "L", "L", 0}},
		{400, 20, {Bumper, "R2", "RT", 0}}, {420, 20, {Bumper, "L2", "LT", 0}},
		{440, 20, {Bumper, "R1", "RB", 0}}, {460, 20, {Bumper, "L1", "LB", 0}},
		{480, 40, {View, "", "", 0}}, {520, 40, {Menu, "", "", 0}},
		{560, 20, {Square, "", "", 0}}, {580, 20, {Triangle, "", "", 0}}, {600, 20, {Cross, "", "", 0}}, {620, 20, {Circle, "", "", 0}}};
	constexpr int kRowY = 428, kRowH = 20;

	std::atomic<int> g_iconStyle{kKzIconsOriginal};
	std::atomic<uint32_t> g_iconChanges{0};
}

// A sheet filtered up exactly as the GS filters it (texel centres at half units, colour and alpha apart).
void kzFilterUp(const uint32_t* src, int pitch, int W, int H, int S, uint32_t* dst)
{
	for (int Y = 0; Y < H * S; ++Y)
	{
		const int fy = std::max((Y * 2 + 1) * 128 / S - 128, 0);
		const int y0 = fy >> 8, wy = fy & 255, y1 = std::min(y0 + 1, H - 1);
		for (int X = 0; X < W * S; ++X)
		{
			const int fx = std::max((X * 2 + 1) * 128 / S - 128, 0);
			const int x0 = fx >> 8, wx = fx & 255, x1 = std::min(x0 + 1, W - 1);
			const uint32_t a = src[y0 * pitch + x0], b = src[y0 * pitch + x1], c = src[y1 * pitch + x0], d = src[y1 * pitch + x1];
			// Two channels at a time (red and blue, then green and alpha): 8 million pixels on the GS thread.
			const auto mix = [](uint32_t p, uint32_t q, int w) {
				const uint32_t rb = ((p & 0x00FF00FFu) * (256 - w) + (q & 0x00FF00FFu) * w) >> 8;
				const uint32_t ga = ((p >> 8) & 0x00FF00FFu) * (256 - w) + ((q >> 8) & 0x00FF00FFu) * w;
				return (rb & 0x00FF00FFu) | (ga & 0xFF00FF00u);
			};
			const uint32_t out = wx | wy ? mix(mix(a, b, wx), mix(c, d, wx), wy) : a;
			dst[Y * W * S + X] = out;
		}
	}
}

void KzSetButtonIconStyle(int style)
{
	const int wanted = style == kKzIconsPlayStation || style == kKzIconsXbox ? style : kKzIconsOriginal;
	if (g_iconStyle.exchange(wanted, std::memory_order_relaxed) != wanted)
		g_iconChanges.fetch_add(1, std::memory_order_release); // after the style: a reader of the count sees it
}

int KzButtonIconStyle() { return g_iconStyle.load(std::memory_order_relaxed); }
uint32_t KzButtonIconChanges() { return g_iconChanges.load(std::memory_order_acquire); }

// uint64_t is not the same type as PCSX2's u64 on every compiler; MSVC's are both unsigned long long.
bool KzIsButtonSheet(uint64_t rowHash) { return rowHash == kKzIconRowHash; }
bool KzIsCrossButton(uint64_t texHash) { return texHash == kKzIconCrossHash; }

void kzDrawButtonSheet(const uint32_t* src, int srcPitch, uint32_t* dst, int style)
{
	kzFilterUp(src, srcPitch, W, H, S, dst);
	for (const Place& p : kRow)
	{
		int alpha = 0;
		bool grey = false;
		look(src, srcPitch, p.x, kRowY, p.w, kRowH, alpha, grey);
		// The pads and the other colourless buttons keep their colours; only a face button is shown dimmed.
		const bool faceKind = p.button.kind <= Triangle;
		draw(dst, W * S, p.x * S, kRowY * S, p.w, kRowH, float(S), p.button, style == kKzIconsXbox, alpha, faceKind && grey);
	}
}

void kzDrawCrossButton(const uint32_t* src, int srcPitch, uint32_t* dst, int style)
{
	constexpr int N = kKzIconCrossSize;
	int alpha = 0;
	bool grey = false;
	look(src, srcPitch, 0, 0, N, N, alpha, grey);
	std::memset(dst, 0, size_t(N * S) * (N * S) * sizeof(uint32_t));
	// The 20-texel button, 28 texels wide in the middle of the picture, where the game's own sits.
	const Button b{Cross, "", "", 0};
	draw(dst, N * S, 2 * S, 2 * S, 20, 20, 28.0f / 20.0f * S, b, style == kKzIconsXbox, alpha, grey);
}
