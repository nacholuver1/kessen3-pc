// Sharper movies (opt-in, setting ai_movies): the player's own PC makes AI-sharpened 2x copies of the game's movies,
// and the game draws them over the originals. Nothing made is shipped or committed (derived game data).
// From Kessen II PC (GPL-3.0), with the AI upscaler the user chose for Kessen III (2026-12-26).
//   Making (ai_movies.cpp): `kessen3 --make-ai-movies --iso <disc>`. Each movie off the disc image: FFmpeg (beside the
//   exe) to frames, Real-ESRGAN realesr-animevideov3 x2, FFmpeg (h264_mf) into movies\ai\<start sector>.mp4.
//   Playing (ai_movies_play.cpp): see aiMoviesDraw.
#pragma once

#include <filesystem>

namespace kessen2
{
    std::filesystem::path aiMoviesDir();                 // exeDir()/movies/ai
    int aiMoviesMake(const std::filesystem::path &iso);  // the step itself; "progress <0-1> <text>" lines; exit code
    bool aiMoviesCurrent();                              // the folder holds the current recipe's movies (maybe not all)
    bool aiMoviesMade(bool fresh = false);               // every movie made and still there (re-read once a second)

    // In game, from the present callback (between BeginDrawing and EndDrawing, after the frame is drawn): while a
    // movie plays whose copy exists, draws the copy's frame over it when it matches what the game shows. The game
    // keeps the timing and the sound; any mismatch leaves the original on screen.
    void aiMoviesDraw(bool movieOn);
    void aiMoviesShutdown();
}
