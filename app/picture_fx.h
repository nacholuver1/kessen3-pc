// Player picture options applied when the window draws the game picture: old TV looks, brightness / contrast /
// saturation and the scaling style. All three are off / neutral by default, and then nothing here is used.
#pragma once

#include <string>

namespace kessen2
{
    struct PictureFx
    {
        std::string tvLook = "off";      // off, scanlines, diagonal, triangular, wave, crt
        std::string scaling = "smooth";  // smooth, sharp, pixels
        int brightness = 50;             // 0..100, 50 = as the game draws it (PCSX2's ShadeBoost scale)
        int contrast = 50;
        int saturation = 50;
    };

    // Window thread, with the window open. Loads the shader only when a setting differs from the defaults; false when
    // nothing is to be done (or the shader did not build, which is logged).
    bool pictureFxInit(const PictureFx &fx);
    bool pictureFxActive();

    // Around a draw of a texture: src4 = the source rectangle in texture pixels, dst4 = where it goes on screen,
    // box4 = the whole game picture on screen (x, y, w, h). The TV pattern and position follow box4, so a copy drawn
    // over part of the picture (the sharper movies, overlay = true) lines up with it. Nothing when not active.
    void pictureFxBegin(int texW, int texH, const float *src4, const float *dst4, const float *box4, bool overlay = false);
    void pictureFxEnd();
    void pictureFxShutdown(); // forgets the shader (safe after the window closed)
}
