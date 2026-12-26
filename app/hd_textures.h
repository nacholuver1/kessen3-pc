// Sharper textures (setting hd_textures, off by default): the player's own PC makes 4x copies of the ground, scenery and
// character textures from their disc with Real-ESRGAN, and the renderer draws them in place of the originals. Nothing made is
// shipped or committed (derived game data).
//   Making them: `kessen3 --make-hd-textures --iso <disc>`. They go to textures\SCUS-97402\replacements, the folder and names
//   PCSX2's texture replacement reads (the serial is the one external/kzgs reports).
//   Left as they are: menus, lettering, maps, movies and title backgrounds, light effects, the far soldiers' sprite sheets,
//   single-colour textures and anything under 16 texels a side; also textures whose fine grain (grass, earth) the upscaler
//   would wipe flat: those are listed in originals.txt and get no copy.
#pragma once

#include <filesystem>

namespace kessen2
{
    int hdTexturesMake(const std::filesystem::path &iso); // the step itself; "progress <0-1> <text>" lines; exit code
    bool hdTexturesMade();                                // every texture made with the current recipe
}
