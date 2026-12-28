// SPDX-License-Identifier: GPL-3.0+
#include "kz_menu_font.h"
#include "kz_button_icons.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

// The letters are drawn into a coverage mask (how much of each output pixel the strokes cover), kept while palettes
// show the same texels as ink; a palette then only colours it.
namespace
{
	constexpr int W = kKzFontSheetWidth, H = kKzFontSheetHeight, S = kKzFontScale;
	constexpr int CellW = 16, CellH = 20, Top = 256, Rows = 7;
	constexpr float Width = 2.0f; // stroke width in sheet texels. Not thinner: the game outlines names with shifted copies, which then show apart

	struct Glyph
	{
		int row, col;
		const char* path;
	};
	const Glyph kGlyphs[] = {
#define G(row, col, path) {row, col, path},
#include "kz_menu_font_glyphs.inc"
#undef G
		// characters the Kessen II sheet does not have
		{8, 0, "M1 22 L9 22"},                                                                    // _
		{8, 1, "M5 2 C2 2 4.5 11 1.5 13.5 C4.5 16 2 25 5 25"},                                     // {
		{8, 2, "M3 3 L3 11 M3 16 L3 24"},                                                          // |
		{8, 3, "M1.5 2 C4.5 2 2 11 5 13.5 C2 16 4.5 25 1.5 25"},                                   // }
		{8, 4, "M1 14.5 C2.5 10.5 4.5 12 5.5 13.5 C6.5 15 8.5 16.5 10 12.5"},                      // ~
	};

	// One straight piece of a stroke, in the glyph's own coordinates.
	struct Segment
	{
		float ax, ay, bx, by, width;
	};

	// Reads a glyph's path. The commands are listed in the .inc file.
	void path(std::vector<Segment>& out, const char* p)
	{
		float width = 1.8f, penX = 0, penY = 0;
		char command = 0;
		while (*p)
		{
			if (*p == ' ')
			{
				++p;
				continue;
			}
			if (*p >= 'A' && *p <= 'Z')
				command = *p++;
			float v[6];
			const int count = command == 'C' ? 6 : command == 'W' ? 1 : 2;
			for (int i = 0; i < count; ++i)
			{
				char* end = nullptr;
				v[i] = std::strtof(p, &end); // the game never changes the C locale's decimal point
				if (end == p)
					return;
				p = end;
			}
			if (command == 'W')
				width = v[0];
			else if (command == 'U')
			{
				for (const Glyph& g : kGlyphs)
					if (g.row == int(v[0]) && g.col == int(v[1]))
						path(out, g.path);
			}
			else if (command == 'M')
				penX = v[0], penY = v[1];
			else if (command == 'L')
			{
				out.push_back({penX, penY, v[0], v[1], width});
				penX = v[0], penY = v[1];
			}
			else if (command == 'C')
			{
				float lastX = penX, lastY = penY;
				for (int i = 1; i <= 16; ++i)
				{
					const float t = i / 16.0f, u = 1.0f - t;
					const float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
					const float x = a * penX + b * v[0] + c * v[2] + d * v[4];
					const float y = a * penY + b * v[1] + c * v[3] + d * v[5];
					out.push_back({lastX, lastY, x, y, width});
					lastX = x, lastY = y;
				}
				penX = v[4], penY = v[5];
			}
			else
				return;
		}
	}

	// Round ends, distance measured to the output pixel's centre; nothing outside the cell (x0..x1, y0..y1).
	void stroke(std::vector<uint8_t>& mask, const Segment& s, int x0, int y0, int x1, int y1)
	{
		const float r = s.width * 0.5f * S;
		const float ax = s.ax * S, ay = s.ay * S, ex = s.bx * S - ax, ey = s.by * S - ay, len = ex * ex + ey * ey;
		for (int y = y0; y < y1; ++y)
			for (int x = x0; x < x1; ++x)
			{
				const float px = x + 0.5f - ax, py = y + 0.5f - ay;
				const float t = len > 0 ? std::clamp((px * ex + py * ey) / len, 0.0f, 1.0f) : 0.0f;
				const float dx = px - t * ex, dy = py - t * ey;
				const float cover = std::clamp((r + 1.0f - std::sqrt(dx * dx + dy * dy)) * 0.5f, 0.0f, 1.0f); // an edge two pixels wide
				uint8_t& m = mask[size_t(y) * W * S + x];
				m = std::max(m, uint8_t(cover * 255.0f + 0.5f));
			}
	}

	// Where the shape of the character in cell (row, col) is in the glyph table (laid out as Kessen II's sheet).
	const char* shapeFor(int row, int col)
	{
		const int c = 32 + row * 16 + col; // ASCII; the seventh row repeats the digits
		int r = -1, k = 0;
		if (row == 6)
			r = col < 10 ? 0 : -1, k = '0' - '!' + col;
		else if (c >= '!' && c <= '@')
			r = 0, k = c - '!';
		else if (c >= 'A' && c <= '[')
			r = 1, k = c - 'A';
		else if (c == '\\') // the sheet has a registered sign here
			r = 2, k = 29;
		else if (c == ']' || c == '^')
			r = 1, k = c - 'A';
		else if (c >= 'a' && c <= 'z')
			r = 2, k = c - 'a';
		else if (c == '_')
			r = 8, k = 0;
		else if (c >= '{' && c <= '~')
			r = 8, k = 1 + c - '{';
		for (const Glyph& g : kGlyphs)
			if (g.row == r && g.col == k)
				return g.path;
		return nullptr;
	}

	// Which texels of the letter rows are ink under this palette.
	using Ink = std::vector<uint8_t>;

	// The coverage of every letter, each fitted to the ink of the original letter, and which cells were drawn.
	struct Letters
	{
		Ink ink;
		std::vector<uint8_t> mask;
		std::vector<std::pair<int, int>> cells; // top left corners, sheet texels
	};

	// Drawn again only when a palette shows other texels as ink (GS thread only).
	const Letters& letters(const uint32_t* src, int pitch, uint32_t strongest)
	{
		static Letters result;
		Ink ink(size_t(W) * (Rows * CellH));
		for (int y = 0; y < Rows * CellH; ++y)
			for (int x = 0; x < W; ++x)
				ink[size_t(y) * W + x] = (src[(Top + y) * pitch + x] >> 24) * 5 >= strongest * 2;
		if (ink != result.ink)
		{
			result.ink = std::move(ink);
			result.cells.clear();
			std::vector<uint8_t>& mask = result.mask;
			const auto start = std::chrono::steady_clock::now();
			mask.assign(size_t(W * S) * (H * S), 0);
			std::vector<Segment> segments;
			for (int row = 0; row < Rows; ++row)
				for (int col = 0; col < W / CellW; ++col)
				{
					const char* shape = shapeFor(row, col);
					if (!shape)
						continue;
					const int cx = col * CellW, cy = Top + row * CellH;
					int l = CellW, t = CellH, r = 0, b = 0;
					for (int y = 0; y < CellH; ++y)
						for (int x = 0; x < CellW; ++x)
							if (result.ink[size_t(cy - Top + y) * W + cx + x])
								l = std::min(l, x), t = std::min(t, y), r = std::max(r, x + 1), b = std::max(b, y + 1);
					if (r <= l)
						continue;
					segments.clear();
					path(segments, shape);
					float gl = 1e9f, gt = 1e9f, gr = -1e9f, gb = -1e9f, widest = 0;
					for (const Segment& s : segments)
					{
						gl = std::min({gl, s.ax, s.bx}), gr = std::max({gr, s.ax, s.bx});
						gt = std::min({gt, s.ay, s.by}), gb = std::max({gb, s.ay, s.by});
						widest = std::max(widest, s.width);
					}
					if (segments.empty())
						continue;
					result.cells.push_back({cx, cy});
					// The box the stroke centres go into. It stays 3/4 texel inside the top and bottom of the cell: upscaled
					// filtering otherwise picks up the letter above or below as a faint dash.
					const float half = std::min(widest / 1.8f * Width, float(std::min(r - l, b - t))) * 0.5f;
					const float left = l + half, right = r - half;
					const float top = std::max(float(t), 0.75f) + half, bottom = std::min(float(b), CellH - 0.75f) - half;
					const auto fit = [](float v, float from0, float from1, float to0, float to1)
					{ return from1 - from0 < 0.5f || to1 <= to0 ? (to0 + to1) * 0.5f : to0 + (v - from0) * (to1 - to0) / (from1 - from0); };
					for (const Segment& s : segments)
						stroke(mask, {cx + fit(s.ax, gl, gr, left, right), cy + fit(s.ay, gt, gb, top, bottom),
						              cx + fit(s.bx, gl, gr, left, right), cy + fit(s.by, gt, gb, top, bottom), s.width / 1.8f * Width},
							cx * S, cy * S, (cx + CellW) * S, (cy + CellH) * S);
				}
			std::fprintf(stderr, "[font] letters drawn in %.0f ms\n",
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
		}
		return result;
	}

	std::atomic<bool> g_sharp{false};
	std::atomic<uint32_t> g_changes{0};
}

void kzDrawFontSheet(const uint32_t* src, int srcPitch, uint32_t* dst)
{
	uint32_t ink = 0;
	for (int y = Top; y < Top + Rows * CellH; ++y)
		for (int x = 0; x < W; ++x)
			if (const uint32_t p = src[y * srcPitch + x]; (p >> 24) > (ink >> 24))
				ink = p;
	const uint32_t rgb = ink & 0x00FFFFFFu, alpha = ink >> 24;
	// The sheet's own picture first: whatever is not a redrawn letter stays as it was.
	kzFilterUp(src, srcPitch, W, H, S, dst);
	if (!alpha) // a palette that shows nothing
		return;
	const Letters& drawn = letters(src, srcPitch, alpha);
	for (const auto& [cx, cy] : drawn.cells)
		for (int y = cy * S; y < (cy + CellH) * S; ++y)
			for (int x = cx * S; x < (cx + CellW) * S; ++x)
			{
				const size_t i = size_t(y) * W * S + x;
				dst[i] = rgb | (((drawn.mask[i] * alpha + 127) / 255) << 24); // the colour everywhere: no dark fringe
			}
}

void KzSetMenuFontSharp(bool sharp)
{
	if (g_sharp.exchange(sharp, std::memory_order_relaxed) != sharp)
		g_changes.fetch_add(1, std::memory_order_release); // after the value: a reader of the count sees it
}

bool KzMenuFontSharp() { return g_sharp.load(std::memory_order_relaxed); }
uint32_t KzMenuFontChanges() { return g_changes.load(std::memory_order_acquire); }
bool KzIsFontSheet(uint64_t rowHash) { return rowHash == kKzFontRowHash; }

bool KzIsWordSheet(uint64_t partHash) { return partHash == kKzWordsPartHash; }

void kzDrawWordSheet(const uint32_t* src, int srcPitch, uint32_t* dst)
{
	kzFilterUp(src, srcPitch, W, H, S, dst);
	// The words' cells, 104x32 each: five in the left column, two beside the lowest two.
	static const int cells[][2] = {{0, 352}, {0, 384}, {0, 416}, {0, 448}, {0, 480}, {104, 448}, {104, 480}};
	constexpr int CW = 104, CH = 32;
	const auto lum = [](uint32_t p) { return float((p & 255) * 3 + (p >> 8 & 255) * 6 + (p >> 16 & 255)) / 10.0f; };
	// Catmull-Rom: smooth, and it keeps thin strokes apart where a bilinear blow-up smears them.
	const auto weights = [](float t, float* w) {
		w[0] = ((-0.5f * t + 1.0f) * t - 0.5f) * t;
		w[1] = (1.5f * t - 2.5f) * t * t + 1.0f;
		w[2] = ((-1.5f * t + 2.0f) * t + 0.5f) * t;
		w[3] = (0.5f * t - 0.5f) * t * t;
	};
	for (const auto& cell : cells)
	{
		const int cx = cell[0], cy = cell[1];
		uint32_t strongest = 0;
		for (int y = cy; y < cy + CH; ++y)
			for (int x = cx; x < cx + CW; ++x)
				strongest = std::max(strongest, src[y * srcPitch + x] >> 24);
		// The letter colour and the halo colour, taken where the picture is solid enough to show.
		uint32_t dark = 0, light = 0;
		float lo = 1e9f, hi = -1e9f;
		for (int y = cy; y < cy + CH; ++y)
			for (int x = cx; x < cx + CW; ++x)
				if (const uint32_t p = src[y * srcPitch + x]; (p >> 24) * 2 > strongest)
				{
					const float v = lum(p);
					if (v < lo)
						lo = v, dark = p;
					if (v > hi)
						hi = v, light = p;
				}
		if (hi - lo < 60.0f) // not dark on light under this palette: left as the game has it
			continue;
		const float mid = (lo + hi) * 0.5f, soft = (hi - lo) * 0.2f;
		for (int Y = cy * S; Y < (cy + CH) * S; ++Y)
		{
			const float fy = (Y + 0.5f) / S - 0.5f;
			const int iy = int(std::floor(fy));
			float wy[4];
			weights(fy - iy, wy);
			for (int X = cx * S; X < (cx + CW) * S; ++X)
			{
				const float fx = (X + 0.5f) / S - 0.5f;
				const int ix = int(std::floor(fx));
				float wx[4], v = 0.0f;
				weights(fx - ix, wx);
				for (int j = 0; j < 4; ++j)
					for (int i = 0; i < 4; ++i)
					{
						const int sx = std::clamp(ix - 1 + i, cx, cx + CW - 1), sy = std::clamp(iy - 1 + j, cy, cy + CH - 1);
						const uint32_t p = src[sy * srcPitch + sx];
						// Outside the halo the colour means nothing: count it as halo, so no letter edge grows there.
						v += wx[i] * wy[j] * (p >> 24 ? lum(p) : hi);
					}
				const float t = std::clamp((v - (mid - soft)) / (2.0f * soft), 0.0f, 1.0f);
				const float m = t * t * (3.0f - 2.0f * t);
				uint32_t& out = dst[size_t(Y) * W * S + X];
				uint32_t rgb = 0;
				for (int b = 0; b < 24; b += 8)
					rgb |= uint32_t((dark >> b & 255) + (float(light >> b & 255) - float(dark >> b & 255)) * m + 0.5f) << b;
				out = (out & 0xFF000000u) | rgb; // the game's own soft edge of the halo stays
			}
		}
	}
}
