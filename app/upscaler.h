// Real-ESRGAN (ncnn Vulkan), the program that enlarges the game's textures on the player's PC. Not shipped: downloaded when
// the player asks for sharper textures (45 MB, SHA-256 pinned) into tools\realesrgan beside the exe.
#pragma once

#include <filesystem>
#include <string>

namespace kessen2
{
    bool upscalerGet(std::string &why);             // there, or downloaded; false: `why` says what went wrong
    bool upscalerRun(const std::wstring &args);     // one run, hidden and at low priority, waited for; ends with this program
    // The same for any other tool (FFmpeg for the movies).
    bool toolRun(const std::filesystem::path &exe, const std::wstring &args, const std::filesystem::path &cwd);
}
