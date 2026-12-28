// Kessen III, setting soft_shadows (off by default): a smoother, slightly larger blob under the soldiers. The game's
// shadow is one 32 x 32 paletted texture (black, shape in the palette's alpha) laid on a ground patch whose half
// sizes are two pairs of floats (foot, mounted). Both are data in guest RAM, so this works with any renderer and
// without the sharper textures. The new picture is computed here; nothing from the game is stored.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace kessen3::shadow
{
    constexpr uint32_t kTexture = 0x4FC110u; // K3-ADDR-OK: texture header, loaded from the disc
    constexpr uint32_t kPixels = kTexture + 0x70u, kPalette = kTexture + 0x470u;
    constexpr uint32_t kSizes = 0x5968A0u;   // K3-ADDR-OK: foot half width, half length, mounted the same
    constexpr uint32_t kGamesPixels = 0x7EDC2773u, kGamesPalette = 0x79EF4954u; // FNV-1a

    // Half sizes, the game's and ours. The patch of ground covers 250 units each way, so no value goes above that.
    constexpr float kGamesSizes[4] = {80.0f, 100.0f, 100.0f, 250.0f};
    constexpr float kOurSizes[4] = {92.0f, 115.0f, 115.0f, 250.0f};

    inline uint32_t fnv1a(const uint8_t *p, size_t n)
    {
        uint32_t h = 0x811C9DC5u;
        for (size_t i = 0; i < n; ++i)
            h = (h ^ p[i]) * 0x01000193u;
        return h;
    }

    // Our blob: an even round core (no darker spots) with a soft rim, nothing at the border. Alpha on the PS2's scale (128 = opaque).
    inline int blobAlpha(int x, int y)
    {
        const float dx = (x - 15.5f) / 15.5f, dy = (y - 15.5f) / 15.5f;
        const float t = std::clamp((std::sqrt(dx * dx + dy * dy) - 0.3f) / 0.62f, 0.0f, 1.0f);
        return static_cast<int>(94.0f * (1.0f - t * t * (3.0f - 2.0f * t)) + 0.5f);
    }

    enum class Result
    {
        Written,   // the game's blob was there: replaced
        Already,   // ours is there
        NotTheBlob // anything else: nothing is touched
    };

    // The palette is the game's: each texel gets the black entry whose alpha is nearest to the wanted one.
    inline Result writeBlob(uint8_t *ram, uint32_t &ourHash)
    {
        uint8_t *const pixels = ram + kPixels;
        const uint8_t *const palette = ram + kPalette;
        const uint32_t now = fnv1a(pixels, 1024);
        if (ourHash && now == ourHash && fnv1a(palette, 1024) == kGamesPalette)
            return Result::Already;
        if (now != kGamesPixels || fnv1a(palette, 1024) != kGamesPalette)
            return Result::NotTheBlob;
        uint8_t nearest[129];
        for (int want = 0; want <= 128; ++want)
        {
            int best = 1000, index = 0;
            for (int i = 0; i < 256; ++i)
            {
                const int at = (i & 0xE7) | ((i & 8) << 1) | ((i & 16) >> 1); // the GS's 8-bit palette order
                const uint8_t *c = palette + 4 * at;
                if (c[0] || c[1] || c[2] || std::abs(c[3] - want) >= best)
                    continue;
                best = std::abs(c[3] - want);
                index = i;
            }
            nearest[want] = static_cast<uint8_t>(index);
        }
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x)
                pixels[y * 32 + x] = nearest[blobAlpha(x, y)];
        ourHash = fnv1a(pixels, 1024);
        return Result::Written;
    }

    inline void restoreSizes(uint8_t *ram)
    {
        if (std::memcmp(ram + kSizes, kOurSizes, sizeof(kOurSizes)) == 0)
            std::memcpy(ram + kSizes, kGamesSizes, sizeof(kGamesSizes));
    }

    // True if the sizes are ours afterwards.
    inline bool writeSizes(uint8_t *ram)
    {
        if (std::memcmp(ram + kSizes, kGamesSizes, sizeof(kGamesSizes)) == 0)
            std::memcpy(ram + kSizes, kOurSizes, sizeof(kOurSizes));
        return std::memcmp(ram + kSizes, kOurSizes, sizeof(kOurSizes)) == 0;
    }
}
