#include "wide2d.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace kessen2::wide2d
{
    namespace
    {
        // The game draws 640x448. The HUD places below were read from Kessen III captures (docs/widescreen.md).
        constexpr float kWidth = 640.0f;
        constexpr uint32_t kScreenFbw = 10u;  // FRAME's width field of the two display buffers (640 pixels)
        constexpr float kIcon = 32.0f;        // a picture this small is never a screen effect (the button icons)
        constexpr float kWideIcon = 40.0f;    // the help bar's widest button (40x20); as small, so no effect either
        constexpr uint8_t kOnScreen = 1, kFromCopy = 2, kFromFrame = 4, kFromOffscreen = 8, kClipped = 16;
        constexpr float kBarTall = 200.0f;    // a screen-wide draw lower than this is a title bar, not a fade
        constexpr float kTall = 440.0f;       // a draw this high is a background tile
        constexpr size_t kMaxClustered = 1024; // a 2D packet holds about 200 draws
        constexpr float kMapMargin = 16.0f;    // a unit dot or the camera cone on the map's edge sticks out

        std::atomic<bool> g_enabled{false};
        std::atomic<float> g_scale{1.0f};
        std::atomic<uint32_t> g_vsync{0};
        constexpr uint32_t kHudLifetime = 8; // VBlanks the battle is taken to go on after its unit banner
        struct Box
        {
            float x0, x1, y0, y1;
        };
        constexpr float kSpace = 24.0f;     // the widest gap inside one name tag
        constexpr size_t kMaxGroups = 256;

        // What the GS keeps between packets, as far as the placement needs it. Under g_mutex: packets come from
        // the game thread and the VU1 worker.
        struct State
        {
            uint32_t prim = 0;
            uint64_t tex0[2] = {0, 0};
            // XYOFFSET per context in 1/16 pixel: (2048 - 320, 2048 - 224) until the game writes another.
            uint32_t offset[2] = {27648u | (29184u << 16), 27648u | (29184u << 16)};
            uint64_t frameBases[8] = {}; // one bit per FBP seen: textures there are screen effects
            // The same for bases the GS has copied a frame to (local to local): the game never draws there, but the
            // heat shimmer around fire reads such a copy in 16x16 tiles. An upload to the base ends it.
            // Marked by base, not by copied rectangle (TRXPOS/TRXREG): enough for what the game does in 63 captures.
            uint64_t copyBases[8] = {};
            // Buffers narrower than the screen the game has ever drawn into (the battle's minimap goes through one).
            uint64_t offscreenBases[8] = {};
            uint32_t fbw[2] = {kScreenFbw, kScreenFbw}; // FRAME's width per context
            bool clipped[2] = {false, false}; // the context's clip rectangle is smaller than the screen
            uint32_t rgba = 0;                // RGBAQ's colour: a flat sprite takes its last vertex's
            uint64_t blit = 0; // BITBLTBUF
            // Per path: bytes of a tag's data still to come. A tag can run on into the next packet (a PATH2 upload
            // over two VIF1 DIRECTs), and those bytes are not GIF tags.
            uint64_t pending[4] = {0, 0, 0, 0};
            bool hudSeen = false;    // the battle's unit banner has been drawn
            uint32_t hudVsync = 0;   // when
            uint32_t bannerVsync = 0; // when the banner itself was last drawn
            uint32_t closedVsync = 0; // when a frame's groups were last closed
            // This frame has dimmed the battle: what follows is a pop-up, not corner HUD (which is drawn before).
            // Good for the frame it was set in (two VBlanks), so it cannot reach a next frame without a banner.
            bool dimSet = false;
            uint32_t dimVsync = 0;
            // In a battle, what is drawn away from the corners, grouped: this frame's so far and the last frame's.
            // The game sends each letter as a packet of its own, so a tag is only known whole a frame later.
            std::vector<Box> groups, lastGroups;
            Box map{0.0f, -1.0f, 0.0f, -1.0f}; // the minimap as last drawn: the icons on it move with it
        };
        std::mutex g_mutex;
        State g_state;

        struct Vertex
        {
            uint32_t xyzAt;  // byte position of the XYZ register in the packet
            uint32_t uvAt, stAt; // byte position of the UV / ST register in front of it, 0 = none in this tag
            uint64_t tex;          // TEX0 in force at this vertex
            float x, y;      // screen pixels
            uint8_t flags = 0; // kOnScreen etc, as things stood when the vertex was sent
            uint32_t rgba = 0;
            uint16_t raw = 0;      // the X register value as sent (1/16 pixel, offset included)
            uint8_t reg = 5;       // the register it was sent to: XYZF2 (4) holds a fog byte, XYZ2 (5) does not
        };

        struct Draw
        {
            uint32_t first, count; // vertices
            float x0, x1, y0, y1;
            uint32_t prim;
            bool offscreenTex = false; // shows a buffer the game rendered into: in a battle, the minimap
            bool iconTex = false;      // a small picture from the icon sheet (a display buffer's memory)
            bool clipped = false;      // drawn through a clip rectangle smaller than the screen
            uint32_t rgba = 0;         // a sprite's colour
        };

        // A shape that shows the screen: left where the game put it. The button icons' sheet lies in the second
        // display buffer's memory, so a small shape from a display buffer is an icon; the copies (tiles) always count.
        bool isScreenEffect(const Draw &d, uint8_t flags)
        {
            return (flags & kFromCopy) || ((flags & kFromFrame) && (d.x1 - d.x0 > kWideIcon || d.y1 - d.y0 > kIcon));
        }

        struct Scratch
        {
            std::vector<uint8_t> out;
            std::vector<Vertex> vertices;
            std::vector<Draw> draws; // the draws to narrow
            std::vector<int> parent;
            std::vector<uint32_t> scissors; // byte positions of PATH2 clip rectangles narrower than the screen
        };

        bool baseIn(const uint64_t (&bases)[8], uint32_t tbp)
        {
            const uint32_t fbp = tbp / 32u; // TBP0 counts 64-word blocks, FBP 2048-word pages
            return tbp % 32u == 0u && fbp < 512u && ((bases[fbp >> 6] >> (fbp & 63u)) & 1u);
        }

        uint64_t read64(const uint8_t *p)
        {
            uint64_t v;
            std::memcpy(&v, p, 8);
            return v;
        }

        void write64(uint8_t *p, uint64_t v) { std::memcpy(p, &v, 8); }

        bool isScreenTexture(uint32_t tbp) { return baseIn(g_state.frameBases, tbp) || baseIn(g_state.copyBases, tbp); }

        // A register that sets up state, from A+D or REGLIST.
        void noteState(uint32_t reg, uint64_t value)
        {
            if (reg == 1u) // RGBAQ
                g_state.rgba = static_cast<uint32_t>(value);
            if (reg == 0x18u || reg == 0x19u) // XYOFFSET_1 / _2
                g_state.offset[reg - 0x18u] = static_cast<uint32_t>(value & 0xFFFFu) |
                                              (static_cast<uint32_t>((value >> 32) & 0xFFFFu) << 16);
            else if (reg == 0x4Cu || reg == 0x4Du) // FRAME_1 / _2
            {
                const uint32_t fbp = static_cast<uint32_t>(value & 0x1FFu);
                const uint32_t fbw = static_cast<uint32_t>((value >> 16) & 0x3Fu);
                const uint64_t bit = 1ull << (fbp & 63u);
                g_state.fbw[reg - 0x4Cu] = fbw;
                // Only the display buffers make a screen effect of what samples them.
                (fbw == kScreenFbw ? g_state.frameBases : g_state.offscreenBases)[fbp >> 6] |= bit;
            }
            else if (reg == 0x50u) // BITBLTBUF
                g_state.blit = value;
            else if (reg == 0x53u) // TRXDIR: 0 upload, 2 local to local
            {
                const uint32_t dir = value & 3u, sbp = g_state.blit & 0x3FFFu, dbp = (g_state.blit >> 32) & 0x3FFFu;
                const uint32_t page = dbp / 32u;
                if (dbp % 32u != 0u || page >= 512u || (dir != 0u && dir != 2u))
                    return;
                const uint64_t bit = 1ull << (page & 63u);
                if (dir == 2u && isScreenTexture(sbp))
                    g_state.copyBases[page >> 6] |= bit;
                else
                    g_state.copyBases[page >> 6] &= ~bit;
                if (dir == 0u) // an upload: the game has put a picture where it once drew (it reuses the memory)
                {
                    g_state.frameBases[page >> 6] &= ~bit;
                }
            }
        }

        // The U (or S) of a vertex, for moving a sprite edge along its texture.
        float readU(const uint8_t *data, const Vertex &v, bool uv)
        {
            const uint64_t t = read64(data + (uv ? v.uvAt : v.stAt));
            if (uv)
                return static_cast<float>(t & 0x3FFFu);
            float s;
            std::memcpy(&s, &t, 4);
            return s;
        }

        void writeU(uint8_t *data, const Vertex &v, bool uv, float u)
        {
            const uint32_t at = uv ? v.uvAt : v.stAt;
            uint64_t t = read64(data + at);
            if (uv)
                t = (t & ~0x3FFFull) | static_cast<uint64_t>(std::clamp(std::lround(u), 0l, 0x3FFFl));
            else
            {
                uint32_t bits;
                std::memcpy(&bits, &u, 4);
                t = (t & ~0xFFFFFFFFull) | bits;
            }
            write64(data + at, t);
        }

        // Moves a vertex from v.x to x. A difference, so the offset that was in force when it was decoded stays.
        void writeX(uint8_t *data, const Vertex &v, float x)
        {
            const uint64_t reg = read64(data + v.xyzAt);
            const long raw = static_cast<long>(reg & 0xFFFFu) + std::lround((x - v.x) * 16.0f);
            write64(data + v.xyzAt, (reg & ~0xFFFFull) | static_cast<uint64_t>(std::clamp(raw, 0l, 0xFFFFl)));
        }

        void writeXY(uint8_t *data, const Vertex &v, float x, float y)
        {
            writeX(data, v, x);
            const uint64_t reg = read64(data + v.xyzAt);
            const long raw = static_cast<long>((reg >> 16) & 0xFFFFu) + std::lround((y - v.y) * 16.0f);
            write64(data + v.xyzAt,
                    (reg & ~0xFFFF0000ull) | (static_cast<uint64_t>(std::clamp(raw, 0l, 0xFFFFl)) << 16));
        }

        // A background tile reaching past the screen (the title screen's third tile is 512..768): cut the sprite
        // at the screen edge and move its texture coordinate with it, so narrowing does not pull the hidden part
        // into view.
        // False when a textured sprite does not carry both texture coordinates: it is then left as it is.
        bool clampSprite(uint8_t *data, Scratch &s, Draw &d)
        {
            Vertex &a = s.vertices[d.first], &b = s.vertices[d.first + 1];
            const bool textured = (d.prim >> 4) & 1u, uv = (d.prim >> 8) & 1u;
            const float ax = a.x, bx = b.x;
            const uint32_t at = uv ? a.uvAt : a.stAt, bt = uv ? b.uvAt : b.stAt;
            if (ax == bx || (textured && (!at || !bt || at == bt)))
                return false;
            const bool tex = textured;
            const float au = tex ? readU(data, a, uv) : 0.0f, bu = tex ? readU(data, b, uv) : 0.0f;
            for (Vertex *v : {&a, &b})
            {
                const float x = std::clamp(v->x, 0.0f, kWidth);
                if (x == v->x)
                    continue;
                if (tex)
                    writeU(data, *v, uv, au + (bu - au) * (x - ax) / (bx - ax));
                writeX(data, *v, x);
                v->x = x;
            }
            d.x0 = std::min(a.x, b.x);
            d.x1 = std::max(a.x, b.x);
            return true;
        }

        // The same for a small textured strip: a vertex past the edge moves to it, and its texture coordinate with
        // it, along the mark's edge to the corner level with it (whatever the corners' order). `data` is the packet
        // as the game sent it.
        void cutStrip(const uint8_t *data, uint8_t *out, Scratch &s, const Draw &d)
        {
            const bool uv = (d.prim >> 8) & 1u;
            const std::vector<Vertex> was(s.vertices.begin() + d.first, s.vertices.begin() + d.first + d.count);
            const int n = static_cast<int>(d.count);
            for (int i = 0; i < n; ++i)
            {
                const Vertex &v = was[i];
                const float x = std::clamp(v.x, 0.0f, kWidth);
                if (x == v.x)
                    continue;
                const uint32_t at = uv ? v.uvAt : v.stAt;
                for (int j = 0; j < n; ++j)
                {
                    if (was[j].x == v.x || was[j].y != v.y)
                        continue;
                    const uint32_t other = uv ? was[j].uvAt : was[j].stAt;
                    if (!at || !other || at == other)
                        continue;
                    const float a = readU(data, v, uv), b = readU(data, was[j], uv);
                    writeU(out, v, uv, a + (b - a) * (x - v.x) / (was[j].x - v.x));
                    break;
                }
                writeX(out, v, x);
                s.vertices[d.first + i].x = x;
            }
        }

        int root(std::vector<int> &parent, int i)
        {
            while (parent[i] != i)
                i = parent[i] = parent[parent[i]];
            return i;
        }

        // A unit marker: the diamond the battle draws over a soldier (seen when aiming a special attack), an
        // blended untextured 8x8 fan whose four corners are the middles of its box's sides. It follows the 3D troop under it,
        // which the game has already placed for the wide view: only its shape is narrowed, around its own centre.
        bool isUnitMarker(const Scratch &s, const Draw &d)
        {
            if ((d.prim & 7u) != 5u || ((d.prim >> 4) & 1u) || !((d.prim >> 6) & 1u) || d.count != 4u)
                return false;
            if (d.x1 - d.x0 != 8.0f || d.y1 - d.y0 != 8.0f) // the only size in 2968 captured
                return false;
            const float cx = (d.x0 + d.x1) / 2.0f, cy = (d.y0 + d.y1) / 2.0f;
            uint32_t sides = 0;
            for (uint32_t k = d.first; k < d.first + 4u; ++k)
            {
                const Vertex &v = s.vertices[k];
                const Vertex &next = s.vertices[d.first + (k - d.first + 1u) % 4u];
                if (v.x == next.x || v.y == next.y) // the corners must go round: no two neighbours opposite each other
                    return false;
                if (v.x == cx)
                    sides |= v.y == d.y0 ? 1u : v.y == d.y1 ? 2u : 0u;
                else if (v.y == cy)
                    sides |= v.x == d.x0 ? 4u : v.x == d.x1 ? 8u : 0u;
            }
            return sides == 15u;
        }

        // A blended untextured strip: the march arrows on the map screens. It is placed to the GS's 1/16 pixel,
        // not to whole pixels: rounding made its edges stair-stepped and left a gap behind the head.
        // This game's arrows and cursors are textured; the texture is near flat, so a vertex moved to the edge keeps
        // its texture coordinate.
        bool isRibbon(const Draw &d) { return (d.prim & 7u) == 4u && ((d.prim >> 6) & 1u); }

        // One that enters from past the screen's edge: it must move with the map under it and end at the map's edge.
        bool isMapArrow(const Draw &d) { return isRibbon(d) && (d.x0 < 0.0f || d.x1 > kWidth); }

        // Cuts a map arrow where the PS2's screen cut it, then narrows it. The two sides of the ribbon are the
        // strip's even and odd vertices: one past the edge goes to where its own side crosses the edge, so the
        // outline inside the picture keeps its shape. (Further vertices past the edge land on the same point.)
        void placeArrow(uint8_t *out, const Scratch &s, const Draw &d, float scale)
        {
            const auto inside = [](const Vertex &v) { return v.x >= 0.0f && v.x <= kWidth; };
            const int n = static_cast<int>(d.count);
            for (int i = 0; i < n; ++i)
            {
                const Vertex &v = s.vertices[d.first + i];
                float x = std::clamp(v.x, 0.0f, kWidth), y = v.y;
                // First the rung to the other side, for a side that never comes into the picture.
                for (int j : {i - 1, i + 1})
                    if (!inside(v) && j >= 0 && j < n && inside(s.vertices[d.first + j]))
                    {
                        const Vertex &a = s.vertices[d.first + j];
                        y = a.y + (v.y - a.y) * (x - a.x) / (v.x - a.x);
                        break;
                    }
                for (int away = 2; !inside(v) && away < n; away += 2)
                {
                    int j = -1; // the nearest vertex of this side that is on the screen
                    if (i - away >= 0 && inside(s.vertices[d.first + i - away]))
                        j = i - away;
                    else if (i + away < n && inside(s.vertices[d.first + i + away]))
                        j = i + away;
                    if (j < 0)
                        continue;
                    const Vertex &a = s.vertices[d.first + j], &b = s.vertices[d.first + j + (i > j ? 2 : -2)];
                    x = b.x > kWidth ? kWidth : b.x < 0.0f ? 0.0f : x;
                    if (!inside(b))
                        y = a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
                    break;
                }
                writeXY(out, v, kWidth / 2.0f + (x - kWidth / 2.0f) * scale, y);
            }
        }

        // Flat art drawn texel for pixel, such as a place name on a map screen. Past the screen's edge it must be cut
        // and moved with the map. The enlarged smoke of the screen effects is not: it fills the side bars. Its sheet
        // is 256x128 and some of its sprites start at 1:1, so that size is left out.
        bool isFlatArt(const uint8_t *data, const Scratch &s, const Draw &d)
        {
            if ((d.prim & 7u) != 6u || !((d.prim >> 4) & 1u) || !((d.prim >> 8) & 1u))
                return false;
            const Vertex &a = s.vertices[d.first], &b = s.vertices[d.first + 1];
            const uint32_t tw = (a.tex >> 26) & 15u, th = (a.tex >> 30) & 15u;
            if (!a.uvAt || !b.uvAt || (tw == 8u && th == 7u))
                return false;
            const uint64_t ta = read64(data + a.uvAt), tb = read64(data + b.uvAt);
            const auto texels = [](uint64_t p, uint64_t q, int shift) {
                return std::abs(static_cast<int>((p >> shift) & 0x3FFFu) - static_cast<int>((q >> shift) & 0x3FFFu)) / 16.0f;
            };
            const auto oneToOne = [](float drawn, float held) { return drawn >= held * 0.85f && drawn <= held * 1.15f; };
            return oneToOne(d.x1 - d.x0, texels(ta, tb, 0)) && oneToOne(d.y1 - d.y0, texels(ta, tb, 16));
        }

        // A small textured mark of the map screens: an upright 12x12 strip of four different corners.
        bool isSmallMark(const Scratch &s, const Draw &d)
        {
            if ((d.prim & 7u) != 4u || !((d.prim >> 4) & 1u) || d.count != 4u || d.x1 - d.x0 > 16.0f || d.y1 - d.y0 > 16.0f)
                return false;
            uint32_t corners = 0;
            for (uint32_t k = d.first; k < d.first + d.count; ++k)
            {
                const Vertex &v = s.vertices[k];
                if ((v.x != d.x0 && v.x != d.x1) || (v.y != d.y0 && v.y != d.y1))
                    return false;
                corners |= 1u << ((v.x == d.x1 ? 1 : 0) + (v.y == d.y1 ? 2 : 0));
                const uint32_t at = ((d.prim >> 8) & 1u) ? v.uvAt : v.stAt; // each corner has its own, or cutting one moves another
                if (!at)
                    return false;
                for (uint32_t m = d.first; m < k; ++m)
                    if (at == (((d.prim >> 8) & 1u) ? s.vertices[m].uvAt : s.vertices[m].stAt))
                        return false;
            }
            return corners == 15u;
        }

        // The battle's unit banner with the troop count and strength bar (top left). No map or menu screen has
        // anything of this shape: it is what says "this is a battle".
        bool isUnitBanner(float x0, float x1, float y0, float y1)
        {
            return x0 >= 12.0f && x0 <= 20.0f && y0 >= 6.0f && y0 <= 14.0f && x1 >= 210.0f && x1 <= 226.0f &&
                   y1 >= 66.0f && y1 <= 80.0f;
        }

        bool touches(const Box &a, const Box &b, float gap)
        {
            return a.x0 <= b.x1 + gap && b.x0 <= a.x1 + gap && a.y0 <= b.y1 && b.y0 <= a.y1;
        }

        void addBox(std::vector<Box> &groups, Box box)
        {
            for (size_t i = 0; i < groups.size();)
            {
                if (!touches(groups[i], box, kSpace))
                {
                    ++i;
                    continue;
                }
                box = {std::min(box.x0, groups[i].x0), std::max(box.x1, groups[i].x1), std::min(box.y0, groups[i].y0),
                       std::max(box.y1, groups[i].y1)};
                groups.erase(groups.begin() + i);
                i = 0;
            }
            if (groups.size() < kMaxGroups)
                groups.push_back(box);
        }

        // Ends a frame's name-tag groups: once a frame (two VBlanks), whichever of banner and minimap asks first.
        void closeGroups(uint32_t now)
        {
            if (now - g_state.closedVsync < 2u)
                return;
            g_state.closedVsync = now;
            g_state.lastGroups.swap(g_state.groups);
            g_state.groups.clear();
        }

        bool inBattle()
        {
            return g_state.hudSeen && g_vsync.load(std::memory_order_relaxed) - g_state.hudVsync <= kHudLifetime;
        }

        // Dark and see-through. The game also lays solid and tinted whole-screen sprites over every battle frame.
        bool isDimming(uint32_t rgba)
        {
            const uint32_t alpha = rgba >> 24;
            return alpha > 0u && alpha < 0x80u && (rgba & 0xC0C0C0u) == 0u;
        }

        bool isDimmed()
        {
            return g_state.dimSet && g_vsync.load(std::memory_order_relaxed) - g_state.dimVsync < 2u;
        }

        // The art of the map screens' title bar and bottom strips, known by its sheet (address and size) and the exact
        // part of it (UVs in 1/16 texel). The title plate and the lettering are left out: they are not copied.
        struct BarPiece
        {
            uint16_t tbp, tw, th; // tw/th: log2 of the sheet's size
            float u0, v0, u1, v1; // texels
        };
        // The middle of the map screens' footer bar, a flat slice 4 texels wide stretched along it. Its right end cap lies
        // mostly past the screen's edge, so the narrowed bar is carried on to the screen's right side instead of being
        // mirrored, and the cap is not drawn.
        constexpr BarPiece kFooter = {0x2fc0, 8, 8, 110.5f, 224.5f, 114.5f, 256.5f};
        constexpr BarPiece kFooterCap = {0x2fc0, 8, 8, 114.5f, 224.5f, 224.5f, 256.5f};

        constexpr BarPiece kBarPieces[] = {
            {0x3420, 10, 8, 756.5f, 0.5f, 768.5f, 80.5f},    {0x3420, 10, 8, 756.5f, 80.5f, 768.5f, 200.5f},
            {0x3420, 10, 8, 0.5f, 80.5f, 520.5f, 160.5f},    {0x3420, 10, 8, 0.5f, 160.5f, 328.5f, 204.5f},
            {0x3420, 10, 8, 0.5f, 0.5f, 344.5f, 80.5f},      {0x3420, 10, 8, 536.5f, 40.5f, 748.5f, 112.5f},
            {0x3420, 10, 8, 328.5f, 160.5f, 616.5f, 192.5f}, {0x3420, 10, 8, 344.5f, 40.5f, 536.5f, 80.5f},
            {0x2fc0, 8, 8, 64.5f, 172.5f, 128.5f, 212.5f},   {0x2fc0, 8, 8, 128.5f, 172.5f, 192.5f, 212.5f}};

        bool isPiece(const uint8_t *data, const Scratch &s, const Draw &d, const BarPiece &p)
        {
            // A textured, unfogged sprite with UVs.
            if ((d.prim & 7u) != 6u || !(d.prim & 0x10u) || (d.prim & 0x20u) || !(d.prim & 0x100u) || d.count != 2u)
                return false;
            const Vertex &a = s.vertices[d.first], &b = s.vertices[d.first + 1u];
            if (!a.uvAt || !b.uvAt)
                return false;
            const uint64_t ta = read64(data + a.uvAt), tb = read64(data + b.uvAt);
            return (b.tex & 0x3FFFu) == p.tbp && ((b.tex >> 26) & 15u) == p.tw && ((b.tex >> 30) & 15u) == p.th &&
                   (ta & 0x3FFFu) == p.u0 * 16.0f && ((ta >> 16) & 0x3FFFu) == p.v0 * 16.0f &&
                   (tb & 0x3FFFu) == p.u1 * 16.0f && ((tb >> 16) & 0x3FFFu) == p.v1 * 16.0f;
        }

        bool isBarPiece(const uint8_t *data, const Scratch &s, const Draw &d)
        {
            for (const BarPiece &p : kBarPieces)
                if (isPiece(data, s, d, p))
                    return true;
            return false;
        }

        // One more PACKED tag of A+D writes (value, address pairs) on the end of the packet.
        void appendVertices(std::vector<uint8_t> &out, std::vector<uint64_t> &add)
        {
            if (add.empty())
                return;
            const uint64_t nloop = add.size() / 2u;
            add.insert(add.begin(), {nloop | (1ull << 15) | (1ull << 60), 0xEu}); // PACKED, A+D, end of packet
            const size_t at = out.size();
            out.resize(at + add.size() * 8u);
            std::memcpy(out.data() + at, add.data(), add.size() * 8u);
        }

        // Fills the sides beside a narrowed bar piece with its reflection in the 4:3 edges (`left` and `right`: where
        // narrow() puts the screen's own edges), cut at the screen's edge. The copies go on the end of the packet as two
        // more vertices each of the sprite that is still set up there, so no state but the UV register changes, and
        // every textured vertex that follows writes its own. `out` is the narrowed packet; `d` must be its last shape.
        void mirrorBar(std::vector<uint8_t> &out, const Scratch &s, const Draw &d, float left, float right)
        {
            struct End
            {
                float x, u;
                uint64_t uv, xyz;
                float placed;
            };
            End ends[2]{};
            for (int i = 0; i < 2; ++i)
            {
                const Vertex &v = s.vertices[d.first + i];
                End &e = ends[i];
                e.uv = read64(out.data() + v.uvAt);
                e.xyz = read64(out.data() + v.xyzAt);
                e.u = static_cast<float>(e.uv & 0x3FFFu);
                // Where narrowing put it: the game's place plus how far the register moved.
                const long moved = static_cast<long>(e.xyz & 0xFFFFu) - static_cast<long>(v.raw);
                e.placed = v.x + moved / 16.0f;
            }
            std::vector<uint64_t> add; // value, register address, ...
            for (const float edge : {left, right})
            {
                End m[2] = {ends[0], ends[1]};
                for (End &e : m)
                    e.x = 2.0f * edge - e.placed;
                const float lo = edge < kWidth / 2.0f ? 0.0f : edge, hi = edge < kWidth / 2.0f ? edge : kWidth;
                if (std::min(m[0].x, m[1].x) >= hi - 0.5f || std::max(m[0].x, m[1].x) <= lo + 0.5f)
                    continue;
                for (int i = 0; i < 2; ++i)
                {
                    const float x = std::clamp(m[i].x, lo, hi);
                    const float u = m[0].u + (m[1].u - m[0].u) * (x - m[0].x) / (m[1].x - m[0].x);
                    const Vertex &v = s.vertices[d.first + i];
                    const long raw = static_cast<long>(v.raw) + std::lround((x - v.x) * 16.0f);
                    add.push_back((m[i].uv & ~0x3FFFull) | static_cast<uint64_t>(std::clamp(std::lround(u), 0l, 0x3FFFl)));
                    add.push_back(0x03u); // UV
                    add.push_back((m[i].xyz & ~0xFFFFull) | static_cast<uint64_t>(std::clamp(raw, 0l, 0xFFFFl)));
                    add.push_back(v.reg);
                }
            }
            appendVertices(out, add);
        }

        // The footer bar again from where narrowing left its right end out to the screen's side. `out` as for mirrorBar.
        void extendBar(std::vector<uint8_t> &out, const Scratch &s, const Draw &d)
        {
            const Vertex &a = s.vertices[d.first], &b = s.vertices[d.first + 1u];
            const Vertex &right = a.x > b.x ? a : b;
            const long moved = static_cast<long>(read64(out.data() + right.xyzAt) & 0xFFFFu) - right.raw;
            const float from = right.x + moved / 16.0f;
            if (from >= kWidth)
                return;
            std::vector<uint64_t> add;
            for (const Vertex *v : {&a, &b})
            {
                const uint64_t xyz = read64(out.data() + v->xyzAt);
                const long raw = static_cast<long>(v->raw) + std::lround(((v == &right ? kWidth : from) - v->x) * 16.0f);
                add.push_back(read64(out.data() + v->uvAt));
                add.push_back(0x03u); // UV
                add.push_back((xyz & ~0xFFFFull) | static_cast<uint64_t>(std::clamp(raw, 0l, 0xFFFFl)));
                add.push_back(v->reg);
            }
            appendVertices(out, add);
        }

        // Where a draw is narrowed to. Outside battle: the centre, so map and menus keep their 4:3 layout in the
        // middle. In a battle the corner HUD goes to the edges, judged draw by draw (they come one to a packet), and
        // the rest keeps its group's centre: a unit's name tag is already placed over it by the widened 3D view.
        // `battle` is read once per packet: draws of one group must not split because a VBlank ticked between them.
        float anchorFor(bool battle, bool dimmed, float x0, float x1, float y0, float y1, bool drawn = true)
        {
            // Under the dimming it is a pop-up, placed as a menu is, from its first frame: its corner tile lies
            // where the banner does.
            if (!battle || dimmed)
                return kWidth / 2.0f;
            // The unit banner and the unit card under it (top left).
            if (x1 <= 230.0f && y1 <= 120.0f)
                return 0.0f;
            // The enemy officer's card (top right, mirrors the banner; above the minimap).
            if (x0 >= 500.0f && y1 <= 66.0f)
                return kWidth;
            // The battle clock (bottom right). The minimap is known by its picture (rewrite), not by its place.
            if (x0 >= 528.0f && y0 >= 360.0f && y1 <= 404.0f)
                return kWidth;
            const Box box{x0, x1, y0, y1};
            if (drawn) // a clip rectangle is no part of a tag
                addBox(g_state.groups, box);
            for (const Box &g : g_state.lastGroups)
                if (touches(g, box, 0.0f))
                    return (g.x0 + g.x1) / 2.0f;
            return (x0 + x1) / 2.0f;
        }

        // Collect the draws of one packet (REGLIST, and XYZ written as A+D data), noting state writes on the way.
        void parse(int path, const uint8_t *data, uint32_t size, Scratch &s)
        {
            uint32_t i = static_cast<uint32_t>(std::min<uint64_t>(g_state.pending[path], size));
            g_state.pending[path] -= i;
            uint32_t &prim = g_state.prim;
            uint64_t(&tex0)[2] = g_state.tex0;
            while (i + 16u <= size)
            {
                const uint64_t lo = read64(data + i), hi = read64(data + i + 8);
                i += 16;
                const uint32_t nloop = lo & 0x7FFFu, flg = (lo >> 58) & 3u;
                const uint32_t nreg = (lo >> 60) ? static_cast<uint32_t>(lo >> 60) : 16u;
                if (((lo >> 46) & 1u) && nloop && flg == 0u)
                    prim = (lo >> 47) & 0x7FFu;
                const uint64_t regs = static_cast<uint64_t>(nloop) * nreg;
                const uint64_t bytes = flg == 0u ? regs * 16u : flg == 1u ? (regs + (regs & 1u)) * 8u : nloop * 16ull;
                if (i + bytes > size)
                    g_state.pending[path] = i + bytes - size;
                uint32_t first = static_cast<uint32_t>(s.vertices.size());
                uint32_t uvAt = 0, stAt = 0;
                // One placement per shape: a tag may hold several sprites far apart. Strips and fans stay whole.
                // A PRIM write starts the GS's vertex queue again, so it ends the run of shapes too.
                const auto emit = [&] {
                    const uint32_t count = static_cast<uint32_t>(s.vertices.size()) - first;
                    const uint32_t type = prim & 7u;
                    const uint32_t step = type == 1u || type == 6u ? 2u : type == 3u ? 3u : count;
                    // A tag cut short by the end of the packet is left alone: half a strip must not move on its own.
                    // So are draws into a buffer that is not the screen.
                    if (path == 2 && count != 0u && g_state.pending[path] == 0u)
                        for (uint32_t at = first; at + step <= first + count; at += step)
                        {
                            Draw d{at, step, 1e9f, -1e9f, 1e9f, -1e9f, prim};
                            for (uint32_t k = at; k < at + step; ++k)
                            {
                                d.x0 = std::min(d.x0, s.vertices[k].x);
                                d.x1 = std::max(d.x1, s.vertices[k].x);
                                d.y0 = std::min(d.y0, s.vertices[k].y);
                                d.y1 = std::max(d.y1, s.vertices[k].y);
                            }
                            bool left = false;
                            for (uint32_t k = at; k < at + step; ++k)
                            {
                                const uint8_t f = s.vertices[k].flags;
                                const bool textured = (prim >> 4) & 1u;
                                d.clipped = d.clipped || (f & kClipped);
                                d.rgba = s.vertices[k].rgba; // the last one's
                                left = left || !(f & kOnScreen) || (textured && isScreenEffect(d, f));
                                // The minimap: a turned picture (a strip with ST) from where an off-screen buffer was.
                                d.offscreenTex = d.offscreenTex || (textured && (prim & 7u) == 4u && !((prim >> 8) & 1u) &&
                                                                    (f & kFromOffscreen));
                                d.iconTex = d.iconTex || (textured && (f & kFromFrame));
                            }
                            if (left)
                                continue;
                            s.draws.push_back(d);
                        }
                    first = static_cast<uint32_t>(s.vertices.size());
                };
                const auto xyz = [&](uint32_t at, uint64_t v, uint32_t reg) {
                    const uint32_t ctx = (prim >> 9) & 1u, off = g_state.offset[ctx];
                    const uint32_t tbp = tex0[ctx] & 0x3FFFu;
                    const uint8_t flags = static_cast<uint8_t>(
                        (g_state.fbw[ctx] == kScreenFbw ? kOnScreen : 0) | (baseIn(g_state.copyBases, tbp) ? kFromCopy : 0) |
                        (baseIn(g_state.frameBases, tbp) ? kFromFrame : 0) |
                        (baseIn(g_state.offscreenBases, tbp) ? kFromOffscreen : 0) | (g_state.clipped[ctx] ? kClipped : 0));
                    s.vertices.push_back(
                        {at, uvAt, stAt, tex0[ctx], (static_cast<int>(v & 0xFFFFu) - static_cast<int>(off & 0xFFFFu)) / 16.0f,
                         (static_cast<int>((v >> 16) & 0xFFFFu) - static_cast<int>(off >> 16)) / 16.0f, flags});
                    s.vertices.back().rgba = g_state.rgba;
                    s.vertices.back().raw = static_cast<uint16_t>(v & 0xFFFFu);
                    s.vertices.back().reg = static_cast<uint8_t>(reg);
                };
                if (flg == 0u) // packed: state, and vertices written as A+D data (the march arrows)
                {
                    for (uint32_t k = 0; k < nloop * nreg && i + 16u <= size; ++k, i += 16)
                    {
                        const uint32_t r = (hi >> (4 * (k % nreg))) & 15u;
                        const uint64_t a = read64(data + i);
                        if (r == 14u)
                        {
                            const uint32_t reg = data[i + 8] & 0x7Fu;
                            if (reg == 0u)
                            {
                                emit();
                                prim = a & 0x7FFu;
                            }
                            else if (reg == 2u) // ST
                                stAt = i;
                            else if (reg == 3u) // UV
                                uvAt = i;
                            else if (reg == 4u || reg == 5u || reg == 12u || reg == 13u)
                                xyz(i, a, reg);
                            else if (reg == 6u || reg == 7u)
                                tex0[reg - 6u] = a;
                            else if (reg == 0x40u || reg == 0x41u) // SCISSOR_1 / _2
                            {
                                g_state.clipped[reg - 0x40u] =
                                    (a & 0x7FFu) > 0u || ((a >> 16) & 0x7FFu) + 1u < static_cast<uint32_t>(kWidth) ||
                                    ((a >> 32) & 0x7FFu) > 0u || ((a >> 48) & 0x7FFu) + 1u < 448u;
                                if (path != 2 || g_state.fbw[reg - 0x40u] != kScreenFbw)
                                    ; // an off-screen buffer's clip rectangle, or not PATH2's to move
                                else if ((a & 0x7FFu) > 0u || ((a >> 16) & 0x7FFu) + 1u < static_cast<uint32_t>(kWidth))
                                    s.scissors.push_back(i);
                            }
                            else
                                noteState(reg, a);
                        }
                        else if (r == 1u) // RGBAQ, a byte in each word
                            g_state.rgba = data[i] | (data[i + 4] << 8) | (data[i + 8] << 16) |
                                           (static_cast<uint32_t>(data[i + 12]) << 24);
                        else if (r == 0u)
                        {
                            emit();
                            prim = a & 0x7FFu;
                        }
                        else if (r == 6u || r == 7u)
                            tex0[r - 6u] = a;
                    }
                    emit();
                }
                else if (flg == 1u)
                {
                    for (uint32_t k = 0; k < nloop * nreg && i + 8u <= size; ++k, i += 8)
                    {
                        const uint32_t r = (hi >> (4 * (k % nreg))) & 15u;
                        const uint64_t v = read64(data + i);
                        if (r == 0u)
                        {
                            emit();
                            prim = v & 0x7FFu;
                        }
                        else if (r == 2u) // ST
                            stAt = i;
                        else if (r == 3u) // UV
                            uvAt = i;
                        else if (r == 6u || r == 7u)
                            tex0[r - 6u] = v;
                        else if (r == 4u || r == 5u || r == 12u || r == 13u) // XYZF2, XYZ2, XYZF3, XYZ3
                            xyz(i, v, r);
                        else if (r != 14u)
                            noteState(r, v);
                    }
                    if ((nloop * nreg) & 1u)
                        i += 8;
                    emit();
                }
                else // IMAGE
                {
                    i = static_cast<uint32_t>(std::min<uint64_t>(size, i + bytes));
                }
            }
        }
    }

    void setEnabled(bool on) { g_enabled.store(on); }

    void vsync() { g_vsync.fetch_add(1u, std::memory_order_relaxed); }

    void setShownAspect(float aspect)
    {
        g_scale.store(aspect > 4.0f / 3.0f + 0.001f ? (4.0f / 3.0f) / aspect : 1.0f);
    }

    const uint8_t *rewrite(int path, const uint8_t *data, uint32_t &sizeBytes)
    {
        const float scale = g_scale.load();
        // PATH1 is the 3D world. PATH3 is only read, for the registers.
        if (!g_enabled.load(std::memory_order_relaxed) || path < 2 || path > 3)
            return data;
        thread_local Scratch s;
        s.vertices.clear();
        s.draws.clear();
        s.scissors.clear();
        const std::lock_guard<std::mutex> lock(g_mutex);
        parse(path, data, sizeBytes, s); // also while nothing is narrowed (a movie): the state must stay current
        if (scale == 1.0f || (s.draws.empty() && s.scissors.empty()))
            return data;

        s.out.assign(data, data + sizeBytes);
        uint8_t *out = s.out.data();
        // Sort the draws: unit markers (narrowed in place), left alone, background tiles (centred), the rest (grouped).
        size_t kept = 0;
        size_t dimAt = SIZE_MAX; // how many of the kept draws come before the dimming, if this packet has it
        uint32_t dimByte = UINT32_MAX;
        bool dimmed = false; // at this place in the packet; read once, so a VBlank inside it changes nothing
        const auto dim = [&dimmed] {
            dimmed = true;
            g_state.dimSet = true;
            g_state.dimVsync = g_vsync.load(std::memory_order_relaxed);
        };
        std::vector<Draw> tiles, arrows, cut;
        for (Draw d : s.draws)
        {
            if (isUnitMarker(s, d))
            {
                const float centre = (d.x0 + d.x1) / 2.0f;
                for (uint32_t k = d.first; k < d.first + d.count; ++k)
                    writeX(out, s.vertices[k], centre + (s.vertices[k].x - centre) * scale);
                continue;
            }
            const bool screenWide = d.x0 <= 1.0f && d.x1 >= kWidth - 1.0f;
            const bool fade = screenWide && d.count <= 4u && d.y0 <= 1.0f && d.y1 >= 447.0f;
            if (isMapArrow(d) && !fade && !isSmallMark(s, d)) // a mark's picture is cut, not squeezed
            {
                arrows.push_back(d); // placed below, once this packet's HUD says whether it is a battle
                continue;
            }
            // A sprite reaching past the screen is the scrolling map: it is cut at the edges below, so that the marks
            // on it stay in place.
            if (screenWide && d.y1 - d.y0 >= kBarTall &&
                ((d.prim & 7u) != 6u || (d.x0 >= -1.0f && d.x1 <= kWidth + 1.0f)))
            {
                // A flat, blended sprite over the whole screen in a battle: the dimming under a pop-up.
                if (fade && !d.clipped && (d.prim & 0x57u) == 0x46u && isDimming(d.rgba) && dimAt == SIZE_MAX)
                {
                    dimAt = kept; // takes effect at this place in the packet, below
                    dimByte = s.vertices[d.first].xyzAt;
                }
                continue; // clears, fades, movie frames, backgrounds
            }
            const bool tall = d.y1 - d.y0 >= kTall;
            if (!tall && (d.x0 < 0.0f || d.x1 > kWidth) && (isFlatArt(data, s, d) || isSmallMark(s, d)))
            {
                cut.push_back(d); // placed below, like the arrows
                continue;
            }
            if (d.x0 < -1.0f || d.x1 > kWidth + 1.0f)
            {
                if (!tall || (d.prim & 7u) != 6u || !clampSprite(out, s, d))
                    continue; // zooming effects that start off screen
            }
            if (tall)
                tiles.push_back(d);
            else
                s.draws[kept++] = d;
        }
        s.draws.resize(kept);

        const auto narrow = [&](const Draw &d, float anchor) {
            const bool exact = isRibbon(d);
            const auto place = [&](float x) {
                const float to = anchor + (x - anchor) * scale;
                return exact ? to : std::round(to);
            };
            for (uint32_t k = d.first; k < d.first + d.count; ++k)
            {
                const Vertex &v = s.vertices[k];
                // Whole pixels: a sprite edge a quarter pixel past one samples the neighbouring texel (a stray line
                // at the end of the strength bar).
                float x = place(v.x);
                if (d.count == 2u) // a sprite one pixel wide must not round away
                {
                    const Vertex &other = s.vertices[k == d.first ? k + 1u : d.first];
                    if (v.x > other.x && x == place(other.x))
                        x += 1.0f;
                }
                writeX(out, v, x);
            }
        };
        for (const Draw &d : tiles)
            narrow(d, kWidth / 2.0f);

        const int n = static_cast<int>(s.draws.size());
        s.parent.resize(n);
        for (int i = 0; i < n; ++i)
            s.parent[i] = i;
        if (s.draws.size() <= kMaxClustered)
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j)
                {
                    const Draw &a = s.draws[i], &b = s.draws[j];
                    // Not across the dimming: a pop-up's tile over the banner is no part of the banner's group.
                    if ((static_cast<size_t>(i) < dimAt) != (static_cast<size_t>(j) < dimAt))
                        continue;
                    if (a.x0 <= b.x1 && b.x0 <= a.x1 && a.y0 <= b.y1 && b.y0 <= a.y1)
                        s.parent[root(s.parent, j)] = root(s.parent, i);
                }
        std::vector<Draw> boxes(s.draws);
        for (int i = 0; i < n; ++i)
        {
            Draw &g = boxes[root(s.parent, i)];
            g.x0 = std::min(g.x0, s.draws[i].x0);
            g.x1 = std::max(g.x1, s.draws[i].x1);
            g.y0 = std::min(g.y0, s.draws[i].y0);
            g.y1 = std::max(g.y1, s.draws[i].y1);
        }
        // First, so the banner's own packet is already placed as a battle's. It is drawn once a frame, so it also
        // closes the frame's groups.
        for (int i = 0; i < n; ++i)
        {
            const Draw &g = boxes[root(s.parent, i)];
            if (isUnitBanner(g.x0, g.x1, g.y0, g.y1))
            {
                g_state.hudSeen = true;
                g_state.hudVsync = g_vsync.load(std::memory_order_relaxed);
                g_state.bannerVsync = g_state.hudVsync;
                g_state.dimSet = false; // the banner starts the HUD: nothing has dimmed it yet
                closeGroups(g_state.hudVsync);
                break; // every draw of the banner's group shares its box: once a frame
            }
        }
        // A battle menu can hide the banner (seen in Kessen II): the minimap, top right, says "battle" too. It then also
        // closes the frame's groups.
        for (int i = 0; i < n; ++i)
        {
            const Draw &d = s.draws[i];
            if (!d.offscreenTex || d.x0 < 440.0f || d.y1 > 290.0f)
                continue;
            const uint32_t now = g_vsync.load(std::memory_order_relaxed);
            if (!g_state.hudSeen || now - g_state.bannerVsync > 2u) // a frame passed without the banner
                closeGroups(now);
            g_state.hudSeen = true;
            g_state.hudVsync = now;
            break;
        }
        const bool battle = inBattle();
        if (!battle)
        {
            g_state.groups.clear();
            g_state.lastGroups.clear();
            g_state.map = {0.0f, -1.0f, 0.0f, -1.0f}; // the next battle's map is not this one's
        }
        const bool dimmedBefore = battle && isDimmed(); // by an earlier packet of this frame
        dimmed = dimmedBefore;
        for (int i = 0; i < n; ++i)
        {
            const Draw &g = boxes[root(s.parent, i)];
            float anchor = kWidth / 2.0f;
            const Draw &d = s.draws[i];
            const Box &map = g_state.map;
            if (battle && static_cast<size_t>(i) == dimAt)
                dim();
            if (battle && !dimmed && d.offscreenTex)
            {
                anchor = kWidth; // the minimap
                g_state.map = {d.x0, d.x1, d.y0, d.y1};
            }
            else if (battle && !dimmed && d.iconTex && map.x1 >= map.x0 && d.x0 >= map.x0 - kMapMargin && d.x1 <= map.x1 + kMapMargin &&
                     d.y0 >= map.y0 - kMapMargin && d.y1 <= map.y1 + kMapMargin)
                anchor = kWidth; // a mark on it
            else if (s.draws.size() <= kMaxClustered)
                anchor = anchorFor(battle, dimmed, g.x0, g.x1, g.y0, g.y1);
            narrow(s.draws[i], anchor);
        }
        if (battle && dimAt == static_cast<size_t>(n)) // the dimming came last
            dim();
        if (!battle) // in a battle they are left alone, like any other draw that starts off screen
            for (const Draw &d : arrows)
                placeArrow(out, s, d, scale);
        if (!battle)
            for (Draw &d : cut)
            {
                if (isPiece(data, s, d, kFooterCap)) // the bar is carried on in its place (extendBar)
                {
                    for (uint32_t k = d.first; k < d.first + d.count; ++k)
                        writeX(out, s.vertices[k], kWidth);
                    continue;
                }
                if ((d.prim & 7u) == 6u)
                {
                    if (!clampSprite(out, s, d))
                        continue;
                }
                else
                    cutStrip(data, out, s, d);
                narrow(d, kWidth / 2.0f);
            }
        // A clip rectangle (a panel filled by a screen-wide draw inside it) moves like the draws it holds.
        for (uint32_t at : s.scissors)
        {
            const uint64_t v = read64(data + at);
            const float x0 = static_cast<float>(v & 0x7FFu), x1 = static_cast<float>((v >> 16) & 0x7FFu) + 1.0f;
            const float y0 = static_cast<float>((v >> 32) & 0x7FFu), y1 = static_cast<float>((v >> 48) & 0x7FFu) + 1.0f;
            if (y1 > 448.0f) // taller than the screen: an off-screen buffer's (the minimap's 512x512)
                continue;
            const bool under = dimmedBefore || (battle && at > dimByte);
            const float anchor = anchorFor(battle, under, x0, x1, y0, y1, false);
            const long n0 = std::clamp(static_cast<long>(std::floor(anchor + (x0 - anchor) * scale)), 0l, 0x7FFl);
            const long n1 = std::clamp(static_cast<long>(std::ceil(anchor + (x1 - anchor) * scale)) - 1, n0, 0x7FFl);
            write64(out + at, (v & ~0x07FF07FFull) | static_cast<uint64_t>(n0) | (static_cast<uint64_t>(n1) << 16));
        }
        // Last, as it can grow the packet: the game sends each piece of the bars as a packet of its own.
        if (!battle && path == 2 && g_state.pending[2] == 0u && n > 0)
        {
            const Draw &d = s.draws[n - 1];
            if (d.first + d.count == s.vertices.size() && d.prim == g_state.prim &&
                s.vertices.back().tex == g_state.tex0[(d.prim >> 9) & 1u])
            {
                if (isBarPiece(data, s, d))
                    {
                    constexpr float centre = kWidth / 2.0f; // the two edges computed exactly as narrow() does
                    mirrorBar(s.out, s, d, std::round(centre + (0.0f - centre) * scale),
                              std::round(centre + (kWidth - centre) * scale));
                }
                else if (isPiece(data, s, d, kFooter))
                    extendBar(s.out, s, d);
                sizeBytes = static_cast<uint32_t>(s.out.size());
                return s.out.data();
            }
        }
        return out;
    }
}
