// SPDX-License-Identifier: GPL-3.0+
#include "kz_menu_font.h"
#include "kz_button_icons.h"

#include <algorithm>
#include <iterator>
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
	// The pen is wider sideways. Letters are squeezed sideways on screen, so the outline's copies (2 screen pixels apart)
	// are further apart in texels than a round pen is wide, and showed as a row of teeth.
	constexpr float Wide = 1.5f;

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

	// Squarish ends (fourth-power distance: round ones still showed between the outline copies), measured to the pixel centre; nothing outside the cell (x0..x1, y0..y1).
	void stroke(std::vector<uint8_t>& mask, const Segment& s, int x0, int y0, int x1, int y1)
	{
		const float r = s.width * 0.5f * S;
		const float ax = s.ax * S / Wide, ay = s.ay * S, ex = s.bx * S / Wide - ax, ey = s.by * S - ay, len = ex * ex + ey * ey;
		for (int y = y0; y < y1; ++y)
			for (int x = x0; x < x1; ++x)
			{
				const float px = (x + 0.5f) / Wide - ax, py = y + 0.5f - ay;
				float t = len > 0 ? std::clamp((px * ex + py * ey) / len, 0.0f, 1.0f) : 0.0f;
				const auto fourth = [&](float at)
				{
					const float dx = px - at * ex, dy = py - at * ey;
					return dx * dx * dx * dx + dy * dy * dy * dy;
				};
				// The nearest point in this measure is not the round one on a slanted stroke. Near the edge, search for
				// it (the measure has one minimum along the stroke).
				const float dx = px - t * ex, dy = py - t * ey, reach = (r + 1.0f) * 1.2f;
				if (dx * dx + dy * dy > reach * reach)
					continue;
				if (ex != 0 && ey != 0)
				{
					float lo = 0.0f, hi = 1.0f;
					for (int i = 0; i < 16; ++i)
					{
						const float a = lo + (hi - lo) / 3.0f, b = hi - (hi - lo) / 3.0f;
						if (fourth(a) < fourth(b))
							hi = b;
						else
							lo = a;
					}
					t = (lo + hi) * 0.5f;
				}
				const float cover = std::clamp((r + 1.0f - std::sqrt(std::sqrt(fourth(t)))) * 0.5f, 0.0f, 1.0f); // an edge two pixels wide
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
					const float side = half * 1.2f; // between the pen's two half widths: counters stay open, spacing hardly moves
					const float left = l + side, right = r - side;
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

namespace
{
	// Digits of one style: cells of one size, in up to three runs that count 0 to 9 across them.
	struct Digits
	{
		int w, h;
		float pen, rim; // stroke and rim widths in sheet texels; rim 0: plain figures with no rim
		struct
		{
			int x, y, count;
		} runs[3];
	};
	// A word that is a picture: where to look for it, what it says, and how it is inked. Dark: dark letters, over a
	// glow or nothing. Rimmed: light letters with a dark rim over nothing.
	struct Word
	{
		int x0, y0, x1, y1;
		const char* text;
		float pen, rim; // rim 0: dark letters
	};
	constexpr Word kResultWords[] = {
		{4, 8, 158, 50, "Officers Defeated", 2.3f, 0}, {159, 8, 314, 50, "Battle Evaluation", 2.3f, 0},
		{316, 8, 452, 50, "Sell Items", 2.3f, 0}, {4, 64, 180, 106, "Experience Earned", 2.3f, 0},
		{188, 64, 284, 106, "Spoils", 2.3f, 0}, {402, 227, 470, 256, "Rank", 2.3f, 0}, {320, 97, 346, 113, "Lv", 1.7f, 0},
		{62, 175, 92, 190, "INT", 1.6f, 0}, {93, 175, 126, 190, "WAR", 1.6f, 0}, {470, 224, 506, 240, "STA", 1.6f, 0},
		{470, 240, 506, 256, "EXP", 1.6f, 0}};
	constexpr Word kStatWords[] = {{58, 99, 97, 118, "WAR", 1.8f, 1.5f}, {100, 99, 136, 118, "INT", 1.8f, 1.5f},
		{138, 99, 177, 118, "STA", 1.8f, 1.5f}, {178, 99, 217, 118, "ATT", 1.8f, 1.5f}, {218, 99, 254, 118, "DEF", 1.8f, 1.5f},
		{218, 122, 254, 140, "MOV", 1.8f, 1.5f}};
	// The experience bar's two halves, the full one and the empty one: the game cuts each to length.
	struct Bar
	{
		float x0, y0, x1, y1;
		bool full;
	};
	constexpr Bar kBars[] = {{280.6f, 201.2f, 327.6f, 206.9f, true}, {328.4f, 201.2f, 375.6f, 206.9f, false}};

	// The evaluation's score bars, on the sheet of the experience screen's narrow figures: a rounded frame with a rough
	// dotted line, empty above and filled below. The screen draws a length of each. Edges are the line's centres.
	struct ScoreBar
	{
		float y0, y1;
		bool full;
	};
	constexpr ScoreBar kScoreBars[] = {{1.5f, 20.5f, false}, {23.5f, 42.5f, true}};
	constexpr float kScoreX0 = 0.7f, kScoreX1 = 215.3f;

	struct UiSheet
	{
		int width;
		int part[4];
		uint64_t hash;
		Digits digits[3];
		const Word* words;
		int wordCount;
		bool bars;
		bool scoreBars = false;
		bool mapPieces = false;
	};
	constexpr UiSheet kUiSheets[] = {
		// The battle display: the clock (with its colon) and the troop count.
		{256, {96, 112, 256, 160}, 0x3f83d95aee07bcb4ull, {{14, 18, 1.7f, 1.4f, {{96, 120, 11}}}, {16, 20, 2.6f, 1.5f, {{96, 138, 10}}}}, nullptr, 0, false},
		// The officers' stats: white, red and blue.
		{256, {0, 0, 256, 256}, 0xa0443814271f2344ull,
			{{14, 18, 2.2f, 1.4f, {{192, 24, 4}, {192, 42, 4}, {192, 60, 2}}}, {14, 18, 2.2f, 1.4f, {{136, 136, 5}, {136, 154, 5}}},
				{14, 18, 2.2f, 1.4f, {{228, 158, 2}, {200, 176, 4}, {200, 194, 4}}}},
			kStatWords, int(std::size(kStatWords)), false},
		// The results screens: headings, labels, the large figures and the experience bar.
		{512, {0, 0, 512, 256}, 0x94483753fb415149ull, {{20, 24, 2.5f, 0.0f, {{128, 176, 10}}}}, kResultWords, int(std::size(kResultWords)), true},
		// The experience screen's narrow figures.
		{256, {0, 32, 80, 64}, 0x85c49aeab990fdb6ull, {{8, 16, 1.25f, 0.0f, {{0, 44, 10}}}}, nullptr, 0, false, true},
		// The chapter map's sheet: "Chap." and its figures, the four arrows and the difficulty flame.
		{1024, {516, 112, 740, 176}, 0x50e0bbecbe41a68full, {}, nullptr, 0, false, false, true},
	};

	// Paints strokes (sheet texels) over what dst holds inside a rect of the sheet. Colours are the sheet's own, alpha
	// 0x80 opaque: `light` fills the stroke; with a rim, `dark` lies right against it and `edge` further out.
	void paint(const std::vector<Segment>& segments, int x0, int y0, int x1, int y1, float pen, float rimWidth,
		uint32_t light, uint32_t dark, uint32_t edge, uint32_t* dst, int dstPitch)
	{
		const bool rimmed = rimWidth > 0;
		// How near each pixel is to a stroke (squared), looked for only as far as a stroke or its rim shows.
		const float reach = pen * 0.5f + std::max(rimWidth, 1.0f / S);
		const int left = x0 * S, top = y0 * S, width = (x1 - x0) * S, height = (y1 - y0) * S;
		std::vector<float> nearest(size_t(width) * height, 1e9f);
		for (const Segment& s : segments)
		{
			const float ex = s.bx - s.ax, ey = s.by - s.ay, len = ex * ex + ey * ey;
			const int fromX = std::max(int((std::min(s.ax, s.bx) - reach) * S) - left, 0);
			const int toX = std::min(int((std::max(s.ax, s.bx) + reach) * S) + 1 - left, width);
			const int fromY = std::max(int((std::min(s.ay, s.by) - reach) * S) - top, 0);
			const int toY = std::min(int((std::max(s.ay, s.by) + reach) * S) + 1 - top, height);
			for (int y = fromY; y < toY; ++y)
				for (int x = fromX; x < toX; ++x)
				{
					const float px = (left + x + 0.5f) / S, py = (top + y + 0.5f) / S;
					const float t = len > 0 ? std::clamp(((px - s.ax) * ex + (py - s.ay) * ey) / len, 0.0f, 1.0f) : 0.0f;
					const float dx = px - s.ax - t * ex, dy = py - s.ay - t * ey;
					float& best = nearest[size_t(y) * width + x];
					best = std::min(best, dx * dx + dy * dy);
				}
		}
		for (int Y = top; Y < y1 * S; ++Y)
			for (int X = left; X < x1 * S; ++X)
			{
				const float best = nearest[size_t(Y - top) * width + X - left];
				if (best > reach * reach)
					continue;
				const float d = std::sqrt(best) - pen * 0.5f; // texels outside the stroke's edge
				const float fill = std::clamp(0.5f - d * S, 0.0f, 1.0f);
				const float around = rimmed ? std::clamp((rimWidth - d) / (rimWidth * 0.6f), 0.0f, 1.0f) : 0.0f;
				const float outer = rimmed ? std::clamp((d - rimWidth * 0.35f) * S, 0.0f, 1.0f) : 0.0f;
				const float lit = fill * (light >> 24), shaded = (1.0f - fill) * around * (dark >> 24);
				const float alpha = lit + shaded;
				if (alpha <= 0)
					continue;
				uint32_t& out = dst[size_t(Y) * dstPitch + X];
				const float below = (out >> 24) * (1.0f - std::min(alpha / 128.0f, 1.0f)), total = alpha + below;
				const float share = lit / alpha; // colours mix by how solid each is
				uint32_t rgb = 0;
				for (int b = 0; b < 24; b += 8)
				{
					const float near = float(dark >> b & 255), far = float(edge >> b & 255);
					const float rim = near + (far - near) * outer;
					const float text = rim + (float(light >> b & 255) - rim) * share;
					rgb |= uint32_t((text * alpha + float(out >> b & 255) * below) / total + 0.5f) << b;
				}
				out = rgb | (uint32_t(total + 0.5f) << 24);
			}
	}

	int lum(uint32_t p) { return int((p & 255) * 3 + (p >> 8 & 255) * 6 + (p >> 16 & 255)) / 10; }

	void drawDigits(const Digits& style, const uint32_t* src, int srcPitch, uint32_t* dst, int dstPitch)
	{
		struct Cell
		{
			int x, y;
		};
		std::vector<Cell> cells;
		for (const auto& run : style.runs)
			for (int i = 0; i < run.count; ++i)
				cells.push_back({run.x + i * style.w, run.y});
		const auto at = [&](const Cell& cell, int x, int y) { return src[(cell.y + y) * srcPitch + cell.x + x]; };
		uint32_t solid = 0;
		for (const Cell& cell : cells)
			for (int y = 0; y < style.h; ++y)
				for (int x = 0; x < style.w; ++x)
					solid = std::max(solid, at(cell, x, y) >> 24);
		const auto there = [&](uint32_t p) { return (p >> 24) * 2 > solid; };
		// The digit colour; with a rim, also the colour right against the digit and the colour of the rim's outer edge.
		uint32_t light = 0, dark = 0, edge = 0;
		int hi = -1, lo = 1000, covered = 0;
		uint32_t sum[3] = {}, edges = 0;
		for (const Cell& cell : cells)
			for (int y = 0; y < style.h; ++y)
				for (int x = 0; x < style.w; ++x)
				{
					const uint32_t p = at(cell, x, y);
					if (!there(p))
						continue;
					++covered;
					if (lum(p) > hi)
						hi = lum(p), light = p;
					if (lum(p) < lo)
						lo = lum(p), dark = p;
					if ((x > 0 && !there(at(cell, x - 1, y))) || (x + 1 < style.w && !there(at(cell, x + 1, y))) ||
						(y > 0 && !there(at(cell, x, y - 1))) || (y + 1 < style.h && !there(at(cell, x, y + 1))))
					{
						for (int b = 0; b < 3; ++b)
							sum[b] += p >> (b * 8) & 255;
						++edges;
					}
				}
		// Cells that are mostly filled hold something else, or a palette that shows a background: left as the game has it.
		if (solid == 0 || covered * 10 > int(cells.size()) * style.w * style.h * 8)
			return;
		const bool rimmed = style.rim > 0;
		if (rimmed)
		{
			if (hi - lo < 60 || edges == 0) // no light digits on a darker rim under this palette
				return;
			edge = (dark & 0xFF000000u) | sum[0] / edges | (sum[1] / edges) << 8 | (sum[2] / edges) << 16;
			if (lum(edge) * 2 >= hi + lo) // dark digits on a light rim: the other way round from what is drawn here
				return;
		}
		else
		{
			light = 0;
			for (const Cell& cell : cells)
				for (int y = 0; y < style.h; ++y)
					for (int x = 0; x < style.w; ++x)
						if ((at(cell, x, y) >> 24) > (light >> 24))
							light = at(cell, x, y);
			dark = edge = light;
		}
		const auto ink = [&](const Cell& cell, int x, int y)
		{
			const uint32_t p = at(cell, x, y);
			return there(p) && (!rimmed || lum(p) * 2 > hi + lo);
		};
		// One top and bottom for all of them, so that the digits stand on one line.
		int top = style.h, bottom = 0;
		for (size_t n = 0; n < cells.size() && n < 10; ++n)
			for (int y = 0; y < style.h; ++y)
				for (int x = 0; x < style.w; ++x)
					if (ink(cells[n], x, y))
						top = std::min(top, y), bottom = std::max(bottom, y + 1);
		if (bottom <= top)
			return;
		for (size_t n = 0; n < cells.size(); ++n)
		{
			const Cell& cell = cells[n];
			int l = style.w, r = 0;
			for (int y = 0; y < style.h; ++y)
				for (int x = 0; x < style.w; ++x)
					if (ink(cell, x, y))
						l = std::min(l, x), r = std::max(r, x + 1);
			if (r <= l)
				continue;
			std::vector<Segment> segments;
			if (n < 10)
				path(segments, shapeFor(6, int(n)));
			float gl = 1e9f, gt = 1e9f, gr = -1e9f, gb = -1e9f;
			for (const Segment& s : segments)
			{
				gl = std::min({gl, s.ax, s.bx}), gr = std::max({gr, s.ax, s.bx});
				gt = std::min({gt, s.ay, s.by}), gb = std::max({gb, s.ay, s.by});
			}
			const float half = style.pen * 0.5f;
			// A narrow figure (the one) keeps some width, about its own middle.
			const float middle = (l + r) * 0.5f, across = n < 10 ? std::max(float(r - l), style.w * 0.4f) : float(r - l);
			// Kept half a texel inside the cell: the game samples that far into the next one, and narrow cells touch.
			const float left = std::max(middle - across * 0.5f + half, 0.5f + half);
			const float right = std::min(middle + across * 0.5f - half, style.w - 0.5f - half);
			const float up = top + half, down = bottom - half;
			const auto fit = [](float v, float from0, float from1, float to0, float to1)
			{ return from1 - from0 < 0.5f || to1 <= to0 ? (to0 + to1) * 0.5f : to0 + (v - from0) * (to1 - to0) / (from1 - from0); };
			for (Segment& s : segments)
				s = {fit(s.ax, gl, gr, left, right), fit(s.ay, gt, gb, up, down), fit(s.bx, gl, gr, left, right),
					fit(s.by, gt, gb, up, down), style.pen};
			if (n >= 10) // the clock's colon: two dots, placed where they are, not stretched to the digits' height
				for (const float where : {0.3f, 0.8f})
				{
					const float y = up + (down - up) * where;
					segments.push_back({middle, y, middle, y, style.pen});
				}
			for (int Y = 0; Y < style.h * S; ++Y)
				std::fill_n(dst + size_t(cell.y * S + Y) * dstPitch + cell.x * S, style.w * S, edge & 0x00FFFFFFu);
			for (Segment& s : segments) // cell to sheet
				s.ax += cell.x, s.bx += cell.x, s.ay += cell.y, s.by += cell.y;
			paint(segments, cell.x, cell.y, cell.x + style.w, cell.y + style.h, style.pen, rimmed ? style.rim : 0.0f, light,
				dark, edge, dst, dstPitch);
		}
	}

	// The strokes of a word in the glyphs' own units, each letter as wide as its strokes.
	std::vector<Segment> spell(const char* text)
	{
		std::vector<Segment> all;
		float cursor = 0;
		for (const char* c = text; *c; ++c)
		{
			const char* shape = *c == ' ' ? nullptr : shapeFor((*c - 32) / 16, (*c - 32) % 16);
			if (!shape)
			{
				cursor += 4.0f;
				continue;
			}
			std::vector<Segment> letter;
			path(letter, shape);
			float left = 1e9f, right = -1e9f;
			for (const Segment& s : letter)
				left = std::min({left, s.ax, s.bx}), right = std::max({right, s.ax, s.bx});
			for (Segment s : letter)
			{
				s.ax += cursor - left, s.bx += cursor - left;
				all.push_back(s);
			}
			cursor += right - left + 4.0f;
		}
		return all;
	}

	void drawWord(const Word& word, const uint32_t* src, int srcPitch, uint32_t* dst, int dstPitch)
	{
		const int w = word.x1 - word.x0, h = word.y1 - word.y0;
		std::vector<uint32_t> texels(size_t(w) * h);
		for (int y = 0; y < h; ++y)
			std::copy_n(src + (word.y0 + y) * srcPitch + word.x0, w, texels.data() + size_t(y) * w);
		uint32_t solid = 0;
		for (const uint32_t p : texels)
			solid = std::max(solid, p >> 24);
		uint32_t light = 0, dark = 0;
		int hi = -1, lo = 1000;
		for (const uint32_t p : texels)
			if ((p >> 24) * 2 > solid)
			{
				if (lum(p) > hi)
					hi = lum(p), light = p;
				if (lum(p) < lo || (lum(p) == lo && (p >> 24) > (dark >> 24))) // the most solid of the darkest
					lo = lum(p), dark = p;
			}
		const bool rimmed = word.rim > 0;
		if (solid == 0 || (rimmed && hi - lo < 60))
			return;
		// Dark letters on a glow have a light colour beside them; letters over nothing do not.
		const bool glow = !rimmed && hi - lo >= 60;
		if (!rimmed && lo > 90) // no dark letters under this palette
			return;
		const uint32_t ink = rimmed ? light : dark;
		std::vector<uint8_t> letter(texels.size());
		int left = w, top = h, right = 0, bottom = 0, inked = 0;
		uint32_t edgeSum = 0, edges = 0; // how light the outer texels are
		const auto thereAt = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && (texels[size_t(y) * w + x] >> 24) * 2 > solid; };
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				const uint32_t p = texels[size_t(y) * w + x];
				const bool there = (p >> 24) * 2 > solid;
				if (there && !(thereAt(x - 1, y) && thereAt(x + 1, y) && thereAt(x, y - 1) && thereAt(x, y + 1)))
					edgeSum += lum(p), ++edges;
				if (there && (rimmed ? lum(p) * 2 > hi + lo : !glow || lum(p) < lo + (hi - lo) / 3))
					++inked, left = std::min(left, x), right = std::max(right, x + 1), top = std::min(top, y), bottom = std::max(bottom, y + 1);
				letter[size_t(y) * w + x] = glow && lum(p) < lo + (hi - lo) * 3 / 4 && (p >> 24) > 0;
			}
		std::vector<Segment> segments = spell(word.text);
		if (right <= left || segments.empty())
			return;
		// Mostly ink: something else than letters. A light rim: the other way round from what is drawn here.
		if (inked * 2 > w * h || (rimmed && (edges == 0 || int(edgeSum / edges) * 2 >= hi + lo)))
			return;
		if (glow)
		{
			// The old letters are filled in from the glow around them, one texel inwards at a time.
			for (bool more = true; more;)
			{
				more = false;
				std::vector<uint8_t> next = letter;
				std::vector<uint32_t> filled = texels;
				for (int y = 0; y < h; ++y)
					for (int x = 0; x < w; ++x)
					{
						if (!letter[size_t(y) * w + x])
							continue;
						uint32_t sum[4] = {}, n = 0;
						for (int dy = -1; dy <= 1; ++dy)
							for (int dx = -1; dx <= 1; ++dx)
							{
								const int ax = x + dx, ay = y + dy;
								if (ax < 0 || ay < 0 || ax >= w || ay >= h || letter[size_t(ay) * w + ax])
									continue;
								for (int b = 0; b < 4; ++b)
									sum[b] += texels[size_t(ay) * w + ax] >> (b * 8) & 255;
								++n;
							}
						if (n)
						{
							filled[size_t(y) * w + x] = sum[0] / n | (sum[1] / n) << 8 | (sum[2] / n) << 16 | (sum[3] / n) << 24;
							next[size_t(y) * w + x] = 0;
							more = true;
						}
					}
				letter.swap(next);
				texels.swap(filled);
			}
			std::vector<uint32_t> up(size_t(w * S) * (h * S));
			kzFilterUp(texels.data(), w, w, h, S, up.data());
			for (int y = 0; y < h * S; ++y)
				std::copy_n(up.data() + size_t(y) * w * S, w * S, dst + size_t(word.y0 * S + y) * dstPitch + word.x0 * S);
		}
		else
			for (int y = word.y0 * S; y < word.y1 * S; ++y)
				std::fill_n(dst + size_t(y) * dstPitch + word.x0 * S, w * S, (rimmed ? dark : ink) & 0x00FFFFFFu);
		float gl = 1e9f, gt = 1e9f, gr = -1e9f, gb = -1e9f;
		for (const Segment& s : segments)
		{
			gl = std::min({gl, s.ax, s.bx}), gr = std::max({gr, s.ax, s.bx});
			gt = std::min({gt, s.ay, s.by}), gb = std::max({gb, s.ay, s.by});
		}
		const float half = word.pen * 0.5f;
		const float x0 = word.x0 + left + half, x1 = word.x0 + right - half, y0 = word.y0 + top + half, y1 = word.y0 + bottom - half;
		const float sx = (x1 - x0) / (gr - gl), sy = (y1 - y0) / (gb - gt);
		for (Segment& s : segments)
			s = {x0 + (s.ax - gl) * sx, y0 + (s.ay - gt) * sy, x0 + (s.bx - gl) * sx, y0 + (s.by - gt) * sy, word.pen};
		paint(segments, word.x0, word.y0, word.x1, word.y1, word.pen, word.rim, ink, dark, dark, dst, dstPitch);
	}

	// A rounded bar with a thin dark outline, filled or empty, in the colours of the picture it replaces.
	void drawBar(const Bar& bar, const uint32_t* src, int srcPitch, uint32_t* dst, int dstPitch)
	{
		const float middle = (bar.y0 + bar.y1) * 0.5f, radius = (bar.y1 - bar.y0) * 0.5f, centre = (bar.x0 + bar.x1) * 0.5f;
		const uint32_t inside = src[int(middle) * srcPitch + int(centre)];
		uint32_t line = 0; // the most solid texel of the top and bottom lines
		for (int x = int(bar.x0 + radius); x < int(bar.x1 - radius); ++x)
			for (const int y : {int(bar.y0), int(bar.y1)})
				if ((src[y * srcPitch + x] >> 24) > (line >> 24))
					line = src[y * srcPitch + x];
		if (lum(line) > 90 || (line >> 24) == 0 || (bar.full ? (inside >> 24) < 0x20 : (inside >> 24) >= 0x20))
			return; // not a bar under this palette
		for (int Y = int(bar.y0) * S; Y < (int(bar.y1) + 1) * S; ++Y)
			for (int X = int(bar.x0) * S; X < (int(bar.x1) + 1) * S; ++X)
			{
				const float px = (X + 0.5f) / S, py = (Y + 0.5f) / S;
				const float along = std::clamp(px, bar.x0 + radius, bar.x1 - radius);
				const float d = std::hypot(px - along, py - middle) - radius; // texels outside the bar
				const float there = std::clamp(0.5f - d * S, 0.0f, 1.0f), core = std::clamp(0.5f - (d + 1.0f) * S, 0.0f, 1.0f);
				const float body = bar.full ? float(inside >> 24) : 0.0f;
				const float alpha = (there - core) * (line >> 24) + core * body;
				const float share = alpha > 0 ? core * body / alpha : 0.0f;
				uint32_t rgb = 0;
				for (int b = 0; b < 24; b += 8)
					rgb |= uint32_t(float(line >> b & 255) + (float(inside >> b & 255) - float(line >> b & 255)) * share + 0.5f) << b;
				dst[size_t(Y) * dstPitch + X] = rgb | (uint32_t(alpha + 0.5f) << 24);
			}
	}
} // namespace

namespace
{
	// Distance to a rounded rectangle's edge, negative inside.
	float roundedBox(float px, float py, float x0, float y0, float x1, float y1, float radius)
	{
		const float qx = std::abs(px - (x0 + x1) * 0.5f) - (x1 - x0) * 0.5f + radius;
		const float qy = std::abs(py - (y0 + y1) * 0.5f) - (y1 - y0) * 0.5f + radius;
		return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
	}

	void drawScoreBar(const ScoreBar& bar, const uint32_t* src, int srcPitch, uint32_t* dst, int dstPitch)
	{
		const int centre = int((kScoreX0 + kScoreX1) * 0.5f), middle = int((bar.y0 + bar.y1) * 0.5f);
		const uint32_t inside = src[middle * srcPitch + centre];
		uint32_t line = 0; // the most solid texel of the top line: the line is rough
		for (int x = int(kScoreX0) + 4; x < int(kScoreX1) - 4; ++x)
			if ((src[int(bar.y0) * srcPitch + x] >> 24) > (line >> 24))
				line = src[int(bar.y0) * srcPitch + x];
		if (lum(line) > 90 || (line >> 24) < 0x40 || (bar.full ? (inside >> 24) < 0x20 : (inside >> 24) >= 0x20))
			return; // not a bar under this palette
		const uint32_t rim = src[middle * srcPitch + int(kScoreX0) + 3]; // the filling's darker edge
		const int top = int(bar.y0) - 1, bottom = int(bar.y1) + 2;
		for (int Y = top * S; Y < bottom * S; ++Y)
			for (int X = 0; X < (int(kScoreX1) + 2) * S; ++X)
			{
				const float px = (X + 0.5f) / S, py = (Y + 0.5f) / S;
				const float d = roundedBox(px, py, kScoreX0, bar.y0, kScoreX1, bar.y1, 3.0f);
				const float stroke = std::clamp(0.5f - (std::abs(d) - 0.55f) * S, 0.0f, 1.0f);
				float body = 0.0f, deep = 0.0f;
				if (bar.full)
				{
					const float f = roundedBox(px, py, kScoreX0 + 2.6f, bar.y0 + 1.8f, kScoreX1 - 2.6f, bar.y1 - 1.8f, 1.5f);
					body = std::clamp(0.5f - f, 0.0f, 1.0f) * float(inside >> 24);
					deep = std::clamp(1.0f + f / 3.0f, 0.0f, 1.0f);
				}
				const float ink = stroke * (line >> 24);
				const float alpha = ink + body * (1.0f - stroke);
				const float share = alpha > 0 ? ink / alpha : 0.0f;
				uint32_t rgb = 0;
				for (int b = 0; b < 24; b += 8)
				{
					const float fill = float(inside >> b & 255) + (float(rim >> b & 255) - float(inside >> b & 255)) * deep;
					rgb |= uint32_t(fill + (float(line >> b & 255) - fill) * share + 0.5f) << b;
				}
				dst[size_t(Y) * dstPitch + X] = rgb | (uint32_t(alpha + 0.5f) << 24);
			}
	}

	// The chapter map's lettering: white letters shaded downwards over a black shadow. Cells of the sheet.
	struct Plate
	{
		int x0, y0, x1, y1;
		const char* text;
	};
	constexpr Plate kPlates[] = {{520, 112, 545, 143, "0"}, {545, 112, 567, 143, "1"}, {567, 112, 592, 143, "2"},
		{592, 112, 616, 143, "3"}, {616, 112, 640, 143, "4"}, {640, 112, 664, 143, "5"}, {664, 112, 689, 143, "6"},
		{689, 112, 712, 143, "7"}, {712, 112, 737, 143, "8"}, {616, 144, 641, 176, "9"}, {641, 144, 710, 176, "Chap."}};

	void drawPlate(const Plate& plate, const uint32_t* src, int srcPitch, uint32_t* dst, int dstPitch)
	{
		// The letters' own box: the solid light texels.
		int left = plate.x1, top = plate.y1, right = plate.x0, bottom = plate.y0;
		for (int y = plate.y0; y < plate.y1; ++y)
			for (int x = plate.x0; x < plate.x1; ++x)
			{
				const uint32_t p = src[y * srcPitch + x];
				if ((p >> 24) >= 0x50 && lum(p) > 120)
					left = std::min(left, x), right = std::max(right, x + 1), top = std::min(top, y), bottom = std::max(bottom, y + 1);
			}
		std::vector<Segment> segments = spell(plate.text);
		if (right - left < 4 || bottom - top < 12 || segments.empty())
			return; // not lettering under this palette
		uint32_t high = 0, low = 0; // the colours near the top and near the bottom
		for (int x = left; x < right; ++x)
			for (int y = 0; y < 5; ++y)
			{
				const uint32_t a = src[(top + y) * srcPitch + x], b = src[(bottom - 1 - y) * srcPitch + x];
				if ((a >> 24) >= 0x50 && lum(a) > lum(high))
					high = a;
				if ((b >> 24) >= 0x50 && lum(b) > lum(low))
					low = b;
			}
		float gl = 1e9f, gt = 1e9f, gr = -1e9f, gb = -1e9f;
		for (const Segment& s : segments)
		{
			gl = std::min({gl, s.ax, s.bx}), gr = std::max({gr, s.ax, s.bx});
			gt = std::min({gt, s.ay, s.by}), gb = std::max({gb, s.ay, s.by});
		}
		const float pen = 3.4f, half = pen * 0.5f;
		const auto fit = [](float v, float from0, float from1, float to0, float to1)
		{ return from1 - from0 < 0.5f ? (to0 + to1) * 0.5f : to0 + (v - from0) * (to1 - to0) / (from1 - from0); };
		for (Segment& s : segments)
			s = {fit(s.ax, gl, gr, left + half, right - half), fit(s.ay, gt, gb, top + half, bottom - half),
				fit(s.bx, gl, gr, left + half, right - half), fit(s.by, gt, gb, top + half, bottom - half), pen};
		const int W = (plate.x1 - plate.x0) * S, H = (plate.y1 - plate.y0) * S;
		for (int Y = 0; Y < H; ++Y)
			std::fill_n(dst + size_t(plate.y0 * S + Y) * dstPitch + plate.x0 * S, W, 0u);
		paint(segments, plate.x0, plate.y0, plate.x1, plate.y1, pen, 0.0f, 0x80FFFFFFu, 0, 0, dst, dstPitch);
		std::vector<float> face(size_t(W) * H);
		for (int Y = 0; Y < H; ++Y)
			for (int X = 0; X < W; ++X)
				face[size_t(Y) * W + X] = (dst[size_t(plate.y0 * S + Y) * dstPitch + plate.x0 * S + X] >> 24) / 128.0f;
		const auto at = [&](int X, int Y) { return X < 0 || Y < 0 || X >= W || Y >= H ? 0.0f : face[size_t(Y) * W + X]; };
		constexpr int kDrop = 2 * S, kSoft = S; // the shadow: down and right, blurred at its edge
		for (int Y = 0; Y < H; ++Y)
			for (int X = 0; X < W; ++X)
			{
				const int sx = X - kDrop, sy = Y - kDrop;
				const float shadow = 0.85f * (at(sx, sy) * 2 + at(sx - kSoft, sy) + at(sx + kSoft, sy) + at(sx, sy - kSoft) +
					at(sx, sy + kSoft)) / 6.0f;
				const float lit = at(X, Y), alpha = lit + (1.0f - lit) * shadow;
				const float down = std::clamp((plate.y0 + (Y + 0.5f) / S - top) / float(bottom - top), 0.0f, 1.0f);
				uint32_t rgb = 0;
				for (int b = 0; b < 24; b += 8)
				{
					const float colour = float(high >> b & 255) + (float(low >> b & 255) - float(high >> b & 255)) * down;
					rgb |= uint32_t((alpha > 0 ? colour * lit / alpha : colour) + 0.5f) << b;
				}
				dst[size_t(plate.y0 * S + Y) * dstPitch + plate.x0 * S + X] = rgb | (uint32_t(alpha * 128.0f + 0.5f) << 24);
			}
	}

	// Distance to a triangle's edge, negative inside.
	float triangle(float px, float py, const float (&v)[3][2])
	{
		float nearest = 1e9f;
		int same = 0;
		for (int i = 0; i < 3; ++i)
		{
			const float ax = v[i][0], ay = v[i][1], ex = v[(i + 1) % 3][0] - ax, ey = v[(i + 1) % 3][1] - ay;
			const float t = std::clamp(((px - ax) * ex + (py - ay) * ey) / (ex * ex + ey * ey), 0.0f, 1.0f);
			nearest = std::min(nearest, std::hypot(px - ax - t * ex, py - ay - t * ey));
			same += ex * (py - ay) - ey * (px - ax) > 0 ? 1 : -1;
		}
		return std::abs(same) == 3 ? -nearest : nearest;
	}

	// A colour between two, by how far.
	uint32_t blend(uint32_t a, uint32_t b, float t)
	{
		uint32_t rgb = 0;
		for (int s = 0; s < 24; s += 8)
			rgb |= uint32_t(float(a >> s & 255) + (float(b >> s & 255) - float(a >> s & 255)) * std::clamp(t, 0.0f, 1.0f) + 0.5f) << s;
		return rgb;
	}

	// The arrows: a triangle with a dark line inside a pale edge, shaded from its tip to its base.
	void drawArrows(const uint32_t* src, int srcPitch, uint32_t* dst, int dstPitch)
	{
		static const float corners[4][3][2] = {{{528, 145}, {535, 159}, {521, 159}}, {{551, 152}, {537, 159}, {537, 145}},
			{{560, 159}, {553, 145}, {567, 145}}, {{569, 152}, {583, 145}, {583, 159}}};
		const uint32_t pale = src[158 * srcPitch + 528], line = src[157 * srcPitch + 528];
		const uint32_t tip = src[150 * srcPitch + 528], base = src[155 * srcPitch + 528];
		if ((pale >> 24) < 0x40 || (line >> 24) < 0x40 || lum(pale) - lum(line) < 80)
			return;
		for (const auto& v : corners)
		{
			const int x0 = int(std::min({v[0][0], v[1][0], v[2][0]})), y0 = int(std::min({v[0][1], v[1][1], v[2][1]}));
			const float backX = (v[1][0] + v[2][0]) * 0.5f, backY = (v[1][1] + v[2][1]) * 0.5f;
			const float ax = backX - v[0][0], ay = backY - v[0][1];
			for (int Y = (y0 - 1) * S; Y < (y0 + 15) * S; ++Y)
				for (int X = (x0 - 1) * S; X < (x0 + 15) * S; ++X)
				{
					const float px = (X + 0.5f) / S, py = (Y + 0.5f) / S, d = triangle(px, py, v);
					const float along = ((px - v[0][0]) * ax + (py - v[0][1]) * ay) / (ax * ax + ay * ay);
					uint32_t rgb = blend(tip, base, along * 1.6f - 0.4f);
					rgb = blend(rgb, line, (d + 2.4f) * S + 0.5f);
					rgb = blend(rgb, pale, (d + 0.7f) * S + 0.5f);
					const float alpha = std::clamp(0.5f - d * S, 0.0f, 1.0f) * 128.0f;
					dst[size_t(Y) * dstPitch + X] = rgb | (uint32_t(alpha + 0.5f) << 24);
				}
		}
	}

	// The difficulty flame: the game's own painting, resampled smoothly from its 16x16 cell with a crisper edge.
	void drawFlame(const uint32_t* src, int srcPitch, uint32_t* dst, int dstPitch)
	{
		constexpr int X0 = 584, Y0 = 144, N = 16;
		if ((src[(Y0 + 9) * srcPitch + X0 + 5] >> 24) < 0x40)
			return; // no flame here under this palette
		const auto cubic = [](float t) // Mitchell-Netravali: smooth, with little ringing
		{
			t = std::abs(t);
			if (t < 1.0f)
				return (7.0f * t * t * t - 12.0f * t * t + 16.0f / 3.0f) / 6.0f;
			return t < 2.0f ? (-7.0f / 3.0f * t * t * t + 12.0f * t * t - 20.0f * t + 32.0f / 3.0f) / 6.0f : 0.0f;
		};
		// A texel beyond the cell too, all empty in the sheet: the filtered flame of the game bleeds into it.
		for (int Y = (Y0 - 1) * S; Y < (Y0 + N + 2) * S; ++Y)
			for (int X = X0 * S; X < (X0 + N + 1) * S; ++X)
			{
				const float u = (X + 0.5f) / S - X0 - 0.5f, v = (Y + 0.5f) / S - Y0 - 0.5f; // in texel centres
				const int iu = int(std::floor(u)), iv = int(std::floor(v));
				float alpha = 0, sum[3] = {};
				for (int y = iv - 1; y <= iv + 2; ++y)
					for (int x = iu - 1; x <= iu + 2; ++x)
					{
						if (x < 0 || y < 0 || x >= N || y >= N)
							continue;
						const uint32_t p = src[(Y0 + y) * srcPitch + X0 + x];
						const float a = cubic(u - x) * cubic(v - y) * (p >> 24);
						alpha += a;
						for (int b = 0; b < 3; ++b)
							sum[b] += a * (p >> (b * 8) & 255); // weighted by how solid: empty texels add no colour
					}
				uint32_t rgb = 0;
				for (int b = 0; b < 3 && alpha > 1.0f; ++b)
					rgb |= uint32_t(std::clamp(sum[b] / alpha, 0.0f, 255.0f) + 0.5f) << (b * 8);
				const float edge = std::clamp((alpha / 128.0f - 0.5f) * 2.0f + 0.5f, 0.0f, 1.0f) * 128.0f;
				dst[size_t(Y) * dstPitch + X] = rgb | (uint32_t(edge + 0.5f) << 24);
			}
	}
} // namespace

bool kzUiSheetPart(int sheet, int* width, int part[4])
{
	if (sheet < 0 || sheet >= int(std::size(kUiSheets)))
		return false;
	*width = kUiSheets[sheet].width;
	std::copy_n(kUiSheets[sheet].part, 4, part);
	return true;
}

bool KzIsUiSheet(int sheet, uint64_t partHash) { return partHash == kUiSheets[sheet].hash; }

void kzDrawUiSheet(int sheet, const uint32_t* src, int srcPitch, uint32_t* dst)
{
	const UiSheet& uiSheet = kUiSheets[sheet];
	kzFilterUp(src, srcPitch, uiSheet.width, 256, S, dst);
	for (const Digits& style : uiSheet.digits)
		if (style.w > 0)
			drawDigits(style, src, srcPitch, dst, uiSheet.width * S);
	for (int i = 0; i < uiSheet.wordCount; ++i)
		drawWord(uiSheet.words[i], src, srcPitch, dst, uiSheet.width * S);
	if (uiSheet.bars)
		for (const Bar& bar : kBars)
			drawBar(bar, src, srcPitch, dst, uiSheet.width * S);
	if (uiSheet.scoreBars)
		for (const ScoreBar& bar : kScoreBars)
			drawScoreBar(bar, src, srcPitch, dst, uiSheet.width * S);
	if (uiSheet.mapPieces)
	{
		for (const Plate& plate : kPlates)
			drawPlate(plate, src, srcPitch, dst, uiSheet.width * S);
		drawArrows(src, srcPitch, dst, uiSheet.width * S);
		drawFlame(src, srcPitch, dst, uiSheet.width * S);
	}
}
