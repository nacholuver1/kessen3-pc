// Kessen III's paletted textures as they lie on the player's disc, and the names the renderer (PCSX2's texture
// replacement) gives them. Plain C++ with no platform or renderer dependencies, so it can be tested alone.
// Naming and palette code from Kessen II PC (GPL-3.0); the record layout is Kessen III's.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace kessen2
{
    struct DiscTexture // where one is, not its pixels: the list for the whole disc stays small
    {
        std::string name;          // "<texture hash>-<palette hash>-<format and size>", as the renderer names it
        int width = 0, height = 0; // of the texture the game declares (powers of two)
        int rows = 0;              // the disc has (384 of 512 for the officers' bodies, otherwise = height)
        int colours = 0;           // 16 or 256
        bool palette16 = false;    // 16-bit palette entries
        int paletteIndex = 0;      // which of the picture's palettes
        size_t pixels = 0, palette = 0; // offsets in the scanned data
    };

    // Every texture in one archive (data, size) that fills its declared size, and the officers' bodies (256x384 in a
    // 256x512 texture: named by the rows the disc has, tools/patches/pcsx2-short-textures.patch). A name can come up more
    // than once. Returns the number reported.
    size_t scanDiscTextures(const uint8_t *data, size_t size, const std::function<void(const DiscTexture &)> &found);

    // width * rows * 4, alpha as the disc has it (0x80 is opaque).
    void decodeDiscTexture(const uint8_t *data, const DiscTexture &t, std::vector<uint8_t> &rgba);

    std::string fingerprint(const void *data, size_t size); // XXH3, to know a file again (not against tampering)
}
