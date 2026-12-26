// See hd_textures_disc.h. One record (worked out from the US disc, 16-byte aligned):
//   u16 0, u16 palettes; u16 PSM, u16 CPSM; u16 width, u16 height; u32 ?
//   n x {u64 value, u32 GS register, u32 0}   (TEX1, TEX0, MIPTBP1, ...: TEX0 has the declared size)
//   some quadwords of upload sizes, a GIF IMAGE tag, the pixel indices
//   palettes x {GIF IMAGE tag, the palette}
//
// The name is PCSX2's (GSTextureCache::HashCacheKey): XXH3 over the texture as it sits in the chip's memory (whole
// blocks, row by row, each in the chip's own texel order; textures smaller than a block as plain indices, one byte a
// texel), XXH3 over the palette as the 32-bit colours the chip would load, and PSM | TW << 6 | TH << 10.
#include "hd_textures_disc.h"
#include "gs_column_tables.h"

#define XXH_INLINE_ALL
#include "xxhash.h"

#include <cstdio>
#include <cstring>

namespace kessen2
{
    namespace
    {
        uint16_t u16(const uint8_t *p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
        uint32_t u32(const uint8_t *p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
        uint64_t u64(const uint8_t *p) { uint64_t v; std::memcpy(&v, p, 8); return v; }

        // A 16-byte GIF tag in IMAGE mode: its length in bytes, else 0. Only the length, the end bit and the mode mean
        // anything in such a tag.
        size_t imageTag(const uint8_t *p) { return p[7] == 0x08 ? size_t(u16(p) & 0x7fff) * 16 : 0; }

        // The pixels as the chip stores them: 256-byte blocks (16x16 at 8 bits, 32x16 at 4), left to right, top down.
        void asStored(const uint8_t *indices, int w, int h, bool four, std::vector<uint8_t> &out)
        {
            const int bw = four ? 32 : 16, bh = 16;
            out.assign(size_t(w) * size_t(h) / (four ? 2 : 1), 0);
            size_t block = 0;
            for (int by = 0; by < h; by += bh)
                for (int bx = 0; bx < w; bx += bw, block += 256)
                    for (int y = 0; y < bh; ++y)
                        for (int x = 0; x < bw; ++x)
                        {
                            const uint8_t v = indices[size_t(by + y) * size_t(w) + size_t(bx + x)];
                            if (four)
                            {
                                const int n = gs::columnTable4[y][x];
                                out[block + size_t(n / 2)] |= uint8_t(v << (4 * (n & 1)));
                            }
                            else
                                out[block + gs::columnTable8[y][x]] = v;
                        }
        }

        void unpack(const uint8_t *pixels, size_t texels, bool four, std::vector<uint8_t> &indices)
        {
            indices.resize(texels);
            if (four)
                for (size_t i = 0; i < texels; ++i)
                    indices[i] = (pixels[i / 2] >> (4 * (i & 1))) & 15;
            else
                std::memcpy(indices.data(), pixels, texels);
        }

        // The palette in the order the chip looks it up, as 32-bit colours.
        void palette(const uint8_t *src, int colours, bool is16, uint32_t *out)
        {
            for (int i = 0; i < colours; ++i)
            {
                const int j = colours == 256 ? (i & 0xe7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1) : i;
                if (is16)
                {
                    const uint16_t c = u16(src + j * 2);
                    out[i] = uint32_t((c & 0x1f) << 3) | uint32_t((c & 0x3e0) << 6) | uint32_t((c & 0x7c00) << 9) |
                             (c ? 0x80000000u : 0u);
                }
                else
                    out[i] = u32(src + j * 4);
            }
        }
    }

    std::string fingerprint(const void *data, size_t size)
    {
        char hex[17];
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(XXH3_64bits(data, size)));
        return hex;
    }

    size_t scanDiscTextures(const uint8_t *data, size_t size, const std::function<void(const DiscTexture &)> &found)
    {
        std::vector<uint8_t> indices, stored;
        size_t count = 0;
        for (size_t o = 0; o + 0x200 < size; o += 16)
        {
            const uint8_t *p = data + o;
            const int palettes = u16(p + 2), psm = u16(p + 4), cpsm = u16(p + 6), w = u16(p + 8), h = u16(p + 10);
            if (u16(p) || palettes < 1 || palettes > 16 || (psm != 0x13 && psm != 0x14) || cpsm > 10 || !w || !h || w > 1024 || h > 1024)
                continue;
            // Everything below reads at most 24 quadwords past the header: inside the 0x200 bytes checked above.
            size_t at = o + 16;
            uint64_t tex0 = 0;
            for (int n = 0; n < 12 && u32(data + at + 12) == 0 && u32(data + at + 8) >= 6 && u32(data + at + 8) <= 0x37 &&
                            u32(data + at + 4) != 0x08000000; ++n, at += 16)
                if (const uint32_t reg = u32(data + at + 8); reg == 6 || reg == 7) // TEX0_1, TEX0_2
                    tex0 = u64(data + at);
            if (!tex0)
                continue;
            int skipped = 0;
            for (; skipped < 12 && !imageTag(data + at); ++skipped)
                at += 16;
            const bool four = psm == 0x14;
            const size_t texels = size_t(w) * size_t(h), bytes = texels / (four ? 2 : 1);
            if (!skipped || skipped == 12 || imageTag(data + at) != bytes || bytes > size - at - 16)
                continue;
            const size_t pixels = at + 16;
            at = pixels + bytes;

            const int tw = int(tex0 >> 26) & 15, th = int(tex0 >> 30) & 15;
            const bool whole = 1 << tw == w && 1 << th == h, body = !four && w == 256 && h == 384 && tw == 8 && th == 9;
            const int bw = four ? 32 : 16, bh = 16;
            if (!whole && !body) // the renderer's name depends on memory the picture does not fill
                continue;
            unpack(data + pixels, texels, four, indices);
            const bool small = w < bw || h < bh;
            if (!small)
                asStored(indices.data(), w, h, four, stored);
            const std::vector<uint8_t> &hashed = small ? indices : stored;
            const uint64_t pixelHash = XXH3_64bits(hashed.data(), hashed.size());

            const int colours = four ? 16 : 256;
            const size_t paletteBytes = size_t(colours) * (cpsm ? 2 : 4);
            for (int n = 0; n < palettes && at + 16 + paletteBytes <= size && imageTag(data + at) == paletteBytes; ++n, at += 16 + paletteBytes)
            {
                uint32_t pal[256];
                palette(data + at + 16, colours, cpsm != 0, pal);
                char name[64];
                std::snprintf(name, sizeof name, "%llx-%llx-%08x", static_cast<unsigned long long>(pixelHash),
                              static_cast<unsigned long long>(XXH3_64bits(pal, size_t(colours) * 4)),
                              unsigned(psm | (tw << 6) | (th << 10)));
                DiscTexture t;
                t.name = name;
                t.width = 1 << tw;
                t.height = 1 << th;
                t.rows = h;
                t.colours = colours;
                t.palette16 = cpsm != 0;
                t.paletteIndex = n;
                t.pixels = pixels;
                t.palette = at + 16;
                ++count;
                found(t);
            }
        }
        return count;
    }

    void decodeDiscTexture(const uint8_t *data, const DiscTexture &t, std::vector<uint8_t> &rgba)
    {
        uint32_t pal[256];
        palette(data + t.palette, t.colours, t.palette16, pal);
        std::vector<uint8_t> indices;
        unpack(data + t.pixels, size_t(t.width) * size_t(t.rows), t.colours == 16, indices);
        rgba.resize(indices.size() * 4);
        for (size_t i = 0; i < indices.size(); ++i)
            std::memcpy(&rgba[i * 4], &pal[indices[i]], 4);
    }
}
