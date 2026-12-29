// The pre-game launcher: a themed window where the player picks the settings that apply at start.
#pragma once

#include <filesystem>

namespace kessen2
{
    struct Settings;

    // Runs its own raylib window until the player starts (true) or quits (false). Saves on every change, so `settings`
    // must be the file's own (no command-line overrides). `iso`: the disc image the making steps read.
    // `overridden`: this start has settings from the command line, which the window says.
    // `card`: the memory card folder "Import Save" writes to.
    // `unsaved`: set when the player starts although the file could not be written: `settings` then holds the choices.
    bool runLauncher(Settings &settings, const std::filesystem::path &iso, bool overridden, bool &unsaved,
                     const std::filesystem::path &card);
}
