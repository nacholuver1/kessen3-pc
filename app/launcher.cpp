// Pre-game launcher, drawn with raylib in a window of its own that closes before the game's opens.
//
// Ported from Kessen II PC's launcher (GPL-3.0), whose layout and controls follow our Crimson Skies launcher
// (src/common/launcher.cpp, MIT, itself after the Blitz recomps' launcher and darkuni's recomp menus,
// https://github.com/darkuni/outrun-arcade-recomp, MIT): a centred panel of "Label  < value >" rows, a note line for
// the selected row, Up/Down to pick, Left/Right/Enter or a click to change; keyboard, mouse or controller. The look is
// the one made for Kessen II (dark lacquer, gold serif titles, parchment tones, ringed astrolabe), all drawn: no game art.
// Only settings that Kessen III's code reads have a row.
#include "launcher.h"
#include "card_import.h"
#include "disc_finder.h"
#include "ai_movies.h"
#include "hd_textures.h"
#include "launcher_step.h"
#include "settings.h"
#include "win_platform.h"

#include "raylib.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace kessen2
{
    namespace
    {
        // palette, from the game's title cards and campaign map
        const Color kGold{226, 184, 104, 255};      // titles, borders, arrows
        const Color kGoldDim{150, 112, 58, 255};
        const Color kCream{244, 230, 198, 255};     // the selected row
        const Color kTan{186, 164, 128, 255};       // the other rows
        const Color kFaded{112, 98, 80, 255};       // rows that do not apply
        const Color kLacquer{142, 28, 20, 255};     // the selection bar, warnings
        const Color kInk{14, 10, 8, 255};

        Font g_font{}, g_title{}, g_italic{};

        Font loadFont(const char *file, int px)
        {
            const std::string path = std::string("C:/Windows/Fonts/") + file;
            if (FileExists(path.c_str()))
            {
                Font f = LoadFontEx(path.c_str(), px, nullptr, 0);
                if (f.texture.id != 0)
                {
                    GenTextureMipmaps(&f.texture);
                    SetTextureFilter(f.texture, TEXTURE_FILTER_TRILINEAR);
                    return f;
                }
            }
            return GetFontDefault();
        }

        void loadFonts()
        {
            // Palatino Linotype ships with every Windows since XP; Georgia, then raylib's own font, if it is missing.
            g_font = loadFont(FileExists("C:/Windows/Fonts/pala.ttf") ? "pala.ttf" : "georgia.ttf", 48);
            g_title = loadFont(FileExists("C:/Windows/Fonts/palab.ttf") ? "palab.ttf" : "georgiab.ttf", 128);
            g_italic = loadFont(FileExists("C:/Windows/Fonts/palai.ttf") ? "palai.ttf" : "georgiai.ttf", 48);
        }

        void unloadFonts()
        {
            const Font def = GetFontDefault();
            for (Font *f : {&g_font, &g_title, &g_italic})
                if (f->texture.id != def.texture.id)
                    UnloadFont(*f);
        }

        float textWidth(const Font &f, const std::string &s, float size, float spacing = 0.0f)
        {
            return MeasureTextEx(f, s.c_str(), size, spacing).x;
        }

        void text(const Font &f, const std::string &s, float x, float y, float size, Color c, float spacing = 0.0f)
        {
            DrawTextEx(f, s.c_str(), {x, y}, size, spacing, c);
        }

        void textCentred(const Font &f, const std::string &s, float cx, float y, float size, Color c, float spacing = 0.0f)
        {
            text(f, s, cx - textWidth(f, s, size, spacing) * 0.5f, y, size, c, spacing);
        }

        // Gold title with the soft halo of the game's title cards.
        void glowTitle(const std::string &s, float cx, float y, float size)
        {
            const float spacing = size * 0.12f;
            const float w = textWidth(g_title, s, size, spacing);
            for (int r = 3; r >= 1; --r)
                for (int k = 0; k < 8; ++k)
                {
                    const float a = k * PI / 4.0f, d = r * size * 0.018f;
                    text(g_title, s, cx - w * 0.5f + std::cos(a) * d, y + std::sin(a) * d, size,
                         Color{255, 214, 150, (unsigned char)(26 / r)}, spacing);
                }
            text(g_title, s, cx - w * 0.5f + size * 0.03f, y + size * 0.04f, size, Color{0, 0, 0, 190}, spacing);
            text(g_title, s, cx - w * 0.5f, y, size, kGold, spacing);
        }

        // Ink-wash hills: layered ridges from a fixed sum of sines, darker toward the front.
        void hills(float w, float h, float base, float amp, float seed, Color c)
        {
            const int n = 96;
            float px = 0.0f, py = 0.0f;
            for (int i = 0; i <= n; ++i)
            {
                const float x = w * i / n;
                const float t = x / w * 6.2831f;
                const float y = base - amp * (0.55f * std::sin(t * 1.3f + seed) + 0.3f * std::sin(t * 3.1f + seed * 2.0f) +
                                              0.15f * std::sin(t * 7.7f + seed * 3.0f) + 0.6f);
                if (i > 0)
                {
                    DrawTriangle({px, py}, {px, h}, {x, y}, c);
                    DrawTriangle({x, y}, {px, h}, {x, h}, c);
                }
                px = x;
                py = y;
            }
        }

        void backdrop(float w, float h, float t)
        {
            DrawRectangleGradientV(0, 0, int(w), int(h * 0.6f), Color{40, 26, 18, 255}, Color{22, 15, 11, 255});
            DrawRectangleGradientV(0, int(h * 0.6f), int(w), int(h * 0.4f) + 1, Color{22, 15, 11, 255}, kInk);
            // the astrolabe: concentric rings with tick marks, turning slowly
            const Vector2 c{w * 0.5f, h * 0.58f};
            const float R = std::max(w, h) * 0.62f;
            const Color ring{200, 160, 96, 22};
            for (int i = 1; i <= 7; ++i)
                DrawRing(c, R * i / 7.0f - 1.0f, R * i / 7.0f + 0.6f, 0.0f, 360.0f, 180, ring);
            for (int i = 2; i <= 7; i += 2)
            {
                const float r0 = R * (i - 1) / 7.0f, r1 = R * i / 7.0f;
                const float turn = t * (i % 4 == 0 ? 1.5f : -1.0f);
                const int ticks = 24 * i;
                for (int k = 0; k < ticks; ++k)
                {
                    const float a = (k * 360.0f / ticks + turn) * DEG2RAD;
                    const float len = (k % 4 == 0) ? 0.45f : 0.2f;
                    DrawLineEx({c.x + std::cos(a) * r1, c.y + std::sin(a) * r1},
                               {c.x + std::cos(a) * (r1 - (r1 - r0) * len), c.y + std::sin(a) * (r1 - (r1 - r0) * len)},
                               1.0f, Color{200, 160, 96, 18});
                }
            }
            hills(w, h, h * 0.80f, h * 0.16f, 0.7f, Color{30, 22, 17, 200});
            hills(w, h, h * 0.88f, h * 0.12f, 2.3f, Color{20, 15, 12, 230});
            hills(w, h, h * 0.95f, h * 0.08f, 4.1f, Color{12, 9, 7, 255});
            // vignette
            const float e = w * 0.2f;
            DrawRectangleGradientH(0, 0, int(e), int(h), Color{0, 0, 0, 160}, Color{0, 0, 0, 0});
            DrawRectangleGradientH(int(w - e), 0, int(e) + 1, int(h), Color{0, 0, 0, 0}, Color{0, 0, 0, 160});
        }

        void diamond(float x, float y, float r, Color c)
        {
            DrawTriangle({x, y - r}, {x - r, y}, {x + r, y}, c);
            DrawTriangle({x - r, y}, {x, y + r}, {x + r, y}, c);
        }

        void panelFrame(Rectangle p)
        {
            DrawRectangleRec(p, Color{8, 6, 5, 190});
            DrawRectangleLinesEx(p, 2.0f, kGoldDim);
            const Rectangle in{p.x + 6, p.y + 6, p.width - 12, p.height - 12};
            DrawRectangleLinesEx(in, 1.0f, Color{kGoldDim.r, kGoldDim.g, kGoldDim.b, 120});
            for (const Vector2 v : {Vector2{p.x, p.y}, Vector2{p.x + p.width, p.y}, Vector2{p.x, p.y + p.height},
                                    Vector2{p.x + p.width, p.y + p.height}})
                diamond(v.x, v.y, 7.0f, kGold);
        }

        // ---- rows ----
        enum Page { kMain, kKeys, kPad, kGfx, kMouse, kCheats };

        enum MainRow { kStart, kAspect, kWide2d, kDisplay, kResolution, kGraphics, kMovies, kAiMovies, kHdTextures, kFps, kVsync, kFrameGen, kDiag,
                       kVolume, kSoundEngine, kKeyboard, kController, kMouseRow, kRumble, kCheatsRow, kImportSave, kLauncherRow, kUpdates, kUiScale, kLogs, kShots, kReset, kQuit,
                       kMainRows };
        enum GfxRow { gUpscale, gRenderer, gAntiAliasing, gFilter, gAniso, gEdgeAA, gSharpen, gScaling, gTvLook, gBrightness,
                      gContrast, gSaturation, gViewDistance, gBattleDetail, gSoftShadows, gButtonIcons, gMenuFont, gBack, kGfxRows };

        // The sharper movies and textures are made by this program run again with a flag, watched from here.
        LauncherStep g_movieStep{L"--make-ai-movies", "sharper movies"};
        LauncherStep g_textureStep{L"--make-hd-textures", "sharper textures"};

        // The mouse page: three settings, one row per mouse button or wheel direction, Back.
        enum MouseRows { mOn, mStick, mSens, mFirstButton, mBack = mFirstButton + kMouseSourceCount, kMouseRowCount };

        std::string mouseLabel(int r)
        {
            if (r == mOn) return "Mouse";
            if (r == mStick) return "Movement Drives";
            if (r == mSens) return "Sensitivity";
            return r < mBack ? mouseSourceName(r - mFirstButton) : "Back";
        }

        std::string mouseValue(const Settings &s, int r)
        {
            if (r == mOn) return s.mouse ? "On" : "Off";
            if (r == mStick) return s.mouseRightStick ? "Right stick" : "Left stick";
            if (r == mSens) return std::to_string(s.mouseSensitivity);
            return r < mBack ? mouseActionName(s.mouseButtons[r - mFirstButton]) : "";
        }

        const char *mouseNote(int r)
        {
            if (r == mOn) return "Click in the game to use the mouse; F2 gives it back. The keyboard and a controller keep working.";
            if (r == mStick) return "The stick the movement pushes. A button set to Other stick switches while held.";
            if (r == mSens) return "Higher: the stick reaches full push with slower movement.";
            return r < mBack ? "The PS2 button this presses." : "Back to the main page.";
        }

        // A settings file that cannot be written (read-only, disk full) must be said: the game reads it again.
        bool g_saveFailed = false;
        void save(const Settings &s) { g_saveFailed = !saveSettings(s); }

        // One step along a range. Past an end it goes round to the other: a click or Enter only goes up, and must not
        // leave a row stuck at its top.
        int stepRound(int v, int dir, int inc, int lo, int hi)
        {
            const int n = v + inc * dir;
            if (n > hi)
                return v < hi ? hi : lo;
            if (n < lo)
                return v > lo ? lo : hi;
            return n;
        }

        void changeMouse(Settings &s, int r, int dir)
        {
            if (r == mOn) s.mouse = !s.mouse;
            else if (r == mStick) s.mouseRightStick = !s.mouseRightStick;
            else if (r == mSens) s.mouseSensitivity = stepRound(s.mouseSensitivity, dir, 1, 1, 10);
            else if (r < mBack)
            {
                const int source = r - mFirstButton;
                int &a = s.mouseButtons[source];
                // Other stick (buttons only: a wheel notch cannot be held), none, then the PS2 buttons.
                const int lowest = source < kMouseWheelUp ? kMouseOtherStick : kMouseNone;
                const int n = kPadButtonInputs - lowest;
                a = (std::max(a, lowest) - lowest + dir + n) % n + lowest;
            }
            else
                return;
            save(s);
        }

        const char *const kRenderers[] = {"d3d11", "d3d12", "vulkan"};
        const char *const kAAs[] = {"off", "fxaa", "smaa"};
        const char *const kFilters[] = {"ps2", "forced", "forced_sprites", "nearest"};
        const int kAnisos[] = {0, 2, 4, 8, 16};
        const char *const kScalings[] = {"smooth", "sharp", "pixels"};
        const char *const kTvLooks[] = {"off", "scanlines", "diagonal", "triangular", "wave", "crt"};
        const char *const kTvNames[] = {"Off", "Scanlines", "Diagonal mask", "Triangular mask", "Wave lines", "CRT screen"};

        template <typename T, size_t N>
        int indexIn(const T (&arr)[N], const T &v)
        {
            for (size_t i = 0; i < N; ++i)
                if (arr[i] == v)
                    return int(i);
            return 0;
        }
        int indexIn(const char *const (&arr)[3], const std::string &v) { for (int i = 0; i < 3; ++i) if (v == arr[i]) return i; return 0; }
        int indexIn(const char *const (&arr)[4], const std::string &v) { for (int i = 0; i < 4; ++i) if (v == arr[i]) return i; return 0; }

        // The cheats page: every cheat switch, Back.
        enum CheatRows { cGold, cGodMode, cBack, kCheatRows };

        std::string cheatLabel(int r)
        {
            switch (r)
            {
            case cGold: return "Max Gold";
            case cGodMode: return "God Mode";
            default: return "Back";
            }
        }

        std::string cheatValue(const Settings &s, int r)
        {
            switch (r)
            {
            case cGold: return s.cheatGold ? "On" : "Off";
            case cGodMode: return s.cheatGodMode ? "On" : "Off";
            default: return "";
            }
        }

        const char *cheatNote(int r)
        {
            switch (r)
            {
            case cGold: return "Gold shows 999,999 and purchases cost nothing. Off brings your real amount back.";
            case cGodMode: return "Experimental: your soldiers and officer do not weaken. A save made mid-battle may keep the numbers.";
            default: return "Back to the main page.";
            }
        }

        void changeCheat(Settings &s, int r)
        {
            if (r == cGold)
                s.cheatGold = !s.cheatGold;
            else if (r == cGodMode)
                s.cheatGodMode = !s.cheatGodMode;
            else
                return;
            save(s);
        }

        std::string gfxLabel(int r)
        {
            switch (r)
            {
            case gUpscale: return "Internal Resolution";
            case gRenderer: return "Renderer";
            case gAntiAliasing: return "Anti-Aliasing";
            case gFilter: return "Texture Filtering";
            case gAniso: return "Anisotropic Filtering";
            case gEdgeAA: return "Edge Anti-Aliasing";
            case gSharpen: return "Sharpening";
            case gScaling: return "Screen Scaling";
            case gTvLook: return "Old TV Look";
            case gBrightness: return "Brightness";
            case gContrast: return "Contrast";
            case gSaturation: return "Colour Saturation";
            case gViewDistance: return "View Distance";
            case gBattleDetail: return "Battle Detail";
            case gSoftShadows: return "Soft Shadows";
            case gButtonIcons: return "Button Icons";
            case gMenuFont: return "Menu Text";
            default: return "Back";
            }
        }

        std::string gfxValue(const Settings &s, int r)
        {
            switch (r)
            {
            case gUpscale: return std::to_string(s.upscale) + "x  (" + std::to_string(640 * s.upscale) + " x " + std::to_string(448 * s.upscale) + ")";
            case gRenderer: return s.renderer == "d3d12" ? "Direct3D 12" : s.renderer == "vulkan" ? "Vulkan" : "Direct3D 11";
            case gAntiAliasing: return s.antiAliasing == "fxaa" ? "FXAA" : s.antiAliasing == "smaa" ? "SMAA" : "Off";
            case gFilter:
                return s.textureFilter == "forced" ? "Bilinear (forced)" : s.textureFilter == "forced_sprites" ? "Bilinear (except sprites)"
                       : s.textureFilter == "nearest" ? "Nearest" : "As the PS2 (default)";
            case gAniso: return s.anisotropy ? std::to_string(s.anisotropy) + "x" : "Off";
            case gEdgeAA: return s.edgeAA ? "On" : "Off";
            case gSharpen: return s.sharpening ? "On" : "Off";
            case gScaling: return s.pictureScaling == "sharp" ? "Sharp" : s.pictureScaling == "pixels" ? "Hard pixels" : "Smooth (default)";
            case gTvLook:
                for (int i = 0; i < 6; ++i)
                    if (s.tvLook == kTvLooks[i])
                        return kTvNames[i];
                return "Off";
            case gBrightness: return std::to_string(s.brightness * 2) + "%";
            case gContrast: return std::to_string(s.contrast * 2) + "%";
            case gSaturation: return std::to_string(s.saturation * 2) + "%";
            case gViewDistance: return s.viewDistance ? "Farther" : "Original";
            case gBattleDetail: return s.battleDetail ? "On" : "Off";
            case gSoftShadows: return s.softShadows ? "On" : "Off";
            case gButtonIcons:
                return s.buttonIcons == "xbox" ? "Xbox" : s.buttonIcons == "playstation" ? "PlayStation"
                       : s.buttonIcons == "original" ? "Original" : "Auto";
            case gMenuFont: return s.menuFont == "original" ? "Original" : "Sharp";
            default: return "";
            }
        }

        const char *gfxNote(const Settings &s, int r)
        {
            switch (r)
            {
            case gUpscale: return "Draws the game at a higher resolution. Sharper, costs graphics card time. F3 / F4 in game.";
            case gRenderer: return "Direct3D 11 is the tested one. 12 and Vulkan are untested in this game.";
            case gAntiAliasing:
                return s.antiAliasing == "smaa" && s.renderer != "d3d11" ? "SMAA works with Direct3D 11 only."
                                                                          : "Smooths jagged edges. SMAA is sharper, FXAA is cheaper.";
            case gFilter: return "Smoothing of textures. As the PS2 is accurate; Forced smooths everything; Nearest is crisp.";
            case gAniso: return "Keeps the battlefield ground sharp at low viewing angles.";
            case gEdgeAA: return "The PS2's own edge smoothing (AA1), where the game asks for it.";
            case gSharpen: return "A little extra crispness for the game picture. Off draws it as before.";
            case gScaling:
                return "For a picture smaller than the window (low internal resolution). Sharp or hard pixels keep edges crisp.";
            case gTvLook:
                return s.tvLook == "crt" ? "An imitation of a tube TV screen (no curve). The heaviest look for the graphics card."
                                         : "Imitates an old TV screen. Off shows the plain picture.";
            case gBrightness: return "100% is the game's own picture. With high contrast, very low values are lifted.";
            case gContrast: return "100% is the game's own picture.";
            case gSaturation: return "100% is the game's own colour; 0% is black and white.";
            case gViewDistance: return "Experimental: see farther on some battlefields; the first battle is unchanged. May slow battles.";
            case gBattleDetail: return "Experimental: detailed soldiers and horses farther out, 96 in 3D. May slow big battles.";
            case gSoftShadows: return "A smoother, slightly larger round shadow under soldiers. A small change, not a real shadow.";
            case gButtonIcons: return "Redrawn button pictures in game. Auto matches your controller; Original keeps the game's own.";
            case gMenuFont: return "Smooth redrawn letters in dialog boxes and captions. Original keeps the game's own.";
            default: return "Back to the main page.";
            }
        }

        void changeGfx(Settings &s, int r, int dir)
        {
            auto cycle = [dir](int v, int n) { return (v + dir + n) % n; };
            switch (r)
            {
            case gUpscale: s.upscale = stepRound(s.upscale, dir, 1, 1, 8); break;
            case gRenderer:
                s.renderer = kRenderers[cycle(indexIn(kRenderers, s.renderer), 3)];
                if (s.renderer != "d3d11" && s.antiAliasing == "smaa") // SMAA draws with Direct3D 11 only
                    s.antiAliasing = "fxaa";
                break;
            case gAntiAliasing: s.antiAliasing = kAAs[cycle(indexIn(kAAs, s.antiAliasing), s.renderer == "d3d11" ? 3 : 2)]; break;
            case gFilter: s.textureFilter = kFilters[cycle(indexIn(kFilters, s.textureFilter), 4)]; break;
            case gAniso: s.anisotropy = kAnisos[cycle(indexIn(kAnisos, s.anisotropy), 5)]; break;
            case gEdgeAA: s.edgeAA = !s.edgeAA; break;
            case gSharpen: s.sharpening = !s.sharpening; break;
            case gViewDistance: s.viewDistance = !s.viewDistance; break;
            case gBattleDetail: s.battleDetail = !s.battleDetail; break;
            case gSoftShadows: s.softShadows = !s.softShadows; break;
            case gButtonIcons:
            {
                const char *const kStyles[] = {"auto", "playstation", "xbox", "original"};
                s.buttonIcons = kStyles[cycle(indexIn(kStyles, s.buttonIcons), 4)];
                break;
            }
            case gMenuFont: s.menuFont = s.menuFont == "original" ? "sharp" : "original"; break;
            case gScaling: s.pictureScaling = kScalings[cycle(indexIn(kScalings, s.pictureScaling), 3)]; break;
            case gTvLook:
            {
                int i = 0;
                for (int k = 0; k < 6; ++k)
                    if (s.tvLook == kTvLooks[k])
                        i = k;
                s.tvLook = kTvLooks[cycle(i, 6)];
                break;
            }
            // Steps of 5 (10% as shown); brightness and contrast stop short of a black screen.
            case gBrightness: s.brightness = stepRound(s.brightness, dir, 5, 10, 100); break;
            case gContrast: s.contrast = stepRound(s.contrast, dir, 5, 10, 100); break;
            case gSaturation: s.saturation = stepRound(s.saturation, dir, 5, 0, 100); break;
            default: return;
            }
            save(s);
        }

        const char *const kAspects[] = {"auto", "4:3", "16:10", "16:9", "21:9", "32:9"};
        constexpr int kAspectCount = 6;
        // "Desktop" (0 x 0) and the display's own modes, read once when the launcher opens.
        std::vector<std::pair<int, int>> g_modes;

        std::string modeText(int w, int h)
        {
            return std::to_string(w) + " x " + std::to_string(h) + "  (" + aspectLabel(float(w) / float(h)) + ")";
        }

        std::filesystem::path g_card; // where Import Save writes

        struct State
        {
            Page page = kMain;
            int sel = 0;
            int capture = -1;      // binding row waiting for a key or button
            double captureStart = 0.0;
            bool resetArmed = false;
            std::string flash;      // a short message under the panel
            double flashUntil = 0.0;
            int scroll = 0;        // first row shown when the rows do not all fit
            bool dirArmed = false; // Left / Right was pressed on this page: only then does a held key repeat
            int heldButton = 0;    // controller capture: the button being held
            double heldSince = 0.0;
            struct Arrows { int row; float left0, left1, right0, right1; };
            std::vector<Arrows> arrows; // the < > of the rows as last drawn, for clicks
        };

        // The sharper textures and movies, as the rows show them. Movies can be part made (a stopped run): the made ones
        // are shown, and Enter makes the rest.
        bool stepRow(int r) { return r == kAiMovies || r == kHdTextures; }

        std::string mainLabel(int r)
        {
            switch (r)
            {
            case kStart: return "Start Game";
            case kAspect: return "Aspect Ratio";
            case kWide2d: return "Widescreen Menus";
            case kDisplay: return "Display Mode";
            case kResolution: return "Resolution";
            case kGraphics: return "Graphics";
            case kMovies: return "Movies";
            case kAiMovies: return "Sharper Movies";
            case kHdTextures: return "Sharper Textures";
            case kFps: return "FPS Counter";
            case kVsync: return "VSync";
            case kFrameGen: return "Lossless Scaling Mode";
            case kDiag: return "Diagnostics";
            case kVolume: return "Volume";
            case kSoundEngine: return "Sound Engine";
            case kKeyboard: return "Keyboard Bindings";
            case kController: return "Controller Bindings";
            case kMouseRow: return "Mouse";
            case kRumble: return "Rumble";
            case kCheatsRow: return "Cheats";
            case kImportSave: return "Import Save";
            case kLauncherRow: return "Show Launcher at Start";
            case kUpdates: return "Check for Updates";
            case kUiScale: return "Launcher Text Size";
            case kLogs: return "Open Logs Folder";
            case kShots: return "Open Screenshots Folder";
            case kReset: return "Reset Settings";
            default: return "Quit";
            }
        }

        std::string makingText(const LauncherStep &step) { return "Making " + std::to_string(int(step.progress() * 100.0)) + "%"; }

        std::string mainValue(const Settings &s, int r)
        {
            switch (r)
            {
            case kAspect:
                return s.aspect == "auto" ? "Auto  (" + aspectLabel(std::max(4.0f / 3.0f, effectiveAspect(s))) + ")" // as main.cpp
                       : s.aspect == "4:3" ? "4:3 (original)" : s.aspect;
            case kWide2d: return s.wide2d ? "On" : "Off";
            case kDisplay: return s.display == DisplayMode::Borderless ? "Borderless" : s.display == DisplayMode::Fullscreen ? "Fullscreen" : "Windowed";
            case kResolution:
            {
                if (s.display != DisplayMode::Borderless && s.resWidth > 0 && s.resHeight > 0)
                    return modeText(s.resWidth, s.resHeight);
                if (s.display == DisplayMode::Windowed) // the game's own size, widened with a wide aspect (player.cpp)
                {
                    const float a = std::max(4.0f / 3.0f, effectiveAspect(s));
                    const int width = a > 4.0f / 3.0f + 0.001f ? int(448.0f * a + 0.5f) : 640;
                    return "Original size  (" + std::to_string(width) + " x 448)";
                }
                int w = 0, h = 0;
                winDesktopSize(w, h);
                return "Desktop  (" + std::to_string(w) + " x " + std::to_string(h) + ")";
            }
            case kMovies: return s.movies == "zoom" ? "Zoom to fill" : "4:3 with black bars";
            case kAiMovies:
                if (g_movieStep.running())
                    return makingText(g_movieStep);
                if (!aiMoviesCurrent())
                    return "Not made";
                return std::string(s.aiMovies ? "On" : "Off") + (aiMoviesMade() ? "" : "  (not all made)");
            case kHdTextures:
                if (g_textureStep.running())
                    return makingText(g_textureStep);
                if (!hdTexturesMade())
                    return "Not made";
                return s.hdTextures ? "On" : "Off";
            case kFps: return s.fpsCounter ? "On" : "Off";
            case kVsync: return s.vsync ? "On" : "Off";
            case kFrameGen: return s.presentNewOnly ? "On" : "Off";
            case kDiag: return s.diagnostics ? "On" : "Off";
            case kVolume: return std::to_string(s.volume) + "%";
            case kSoundEngine: return s.soundEngine == "pcsx2" ? "PCSX2" : "Standard";
            case kRumble: return s.rumble ? "On" : "Off";
            case kLauncherRow: return s.launcher ? "On" : "Off";
            case kUpdates: return s.checkUpdates ? "On" : "Off";
            case kUiScale: return std::to_string(s.uiScale) + "%";
            case kKeyboard: case kController: case kGraphics: case kMouseRow: case kCheatsRow: case kImportSave: return ">";
            default: return "";
            }
        }

        // A step's message while it runs or after it failed; empty otherwise.
        std::string stepNote(const LauncherStep &step)
        {
            if (step.running())
                return step.message() + ". Enter stops (what is made is kept).";
            if (step.failed())
                return step.message();
            return {};
        }

        std::string mainNote(const Settings &s, int r, const State &st)
        {
            switch (r)
            {
            case kStart:
                return g_movieStep.running() || g_textureStep.running() ? "Starting the game stops the making (what is made is kept)."
                                                                        : "Start the game with these settings.";
            case kAspect:
                return s.aspect == "4:3" ? "The game's own shape. Wider shapes widen the 3D view."
                                         : "Widens the 3D view (experimental).";
            case kWide2d:
                return "Keeps menus and the battle display in shape at wide shapes. Experimental: duel and later screens unchecked.";
            case kDisplay: return "Borderless fills the screen as a window; Fullscreen takes the display. Alt+Enter switches in game.";
            case kResolution:
                return s.display == DisplayMode::Fullscreen ? "The display mode Fullscreen switches to."
                       : s.display == DisplayMode::Windowed ? "The window's size. It is never larger than the screen."
                                                            : "Borderless always uses the desktop resolution.";
            case kGraphics: return "Internal resolution, renderer, anti-aliasing and texture filtering.";
            case kMovies:
                return "Wider than 4:3 only. Zoom fills the width but cuts movies' top and bottom (maybe subtitles); untested.";
            case kAiMovies:
                if (std::string m = stepNote(g_movieStep); !m.empty())
                {
                    if (g_movieStep.failed() && aiMoviesCurrent() && !aiMoviesMade())
                        m += " Left / Right: made ones or originals. Enter tries again.";
                    return m;
                }
                if (!aiMoviesCurrent())
                    return "Enter makes them from your disc: several hours, 25 GB free, strong graphics card, 45 MB download.";
                if (!aiMoviesMade())
                    return "Enter makes the rest (hours). Left / Right: show the made ones or the originals.";
                return "Sharpened copies of the movies, made on this PC. Off shows the originals.";
            case kHdTextures:
                if (std::string m = stepNote(g_textureStep); !m.empty())
                    return m;
                if (!hdTexturesMade())
                    return "Enter makes them from your disc with AI. Needs a graphics card with Vulkan; 45 MB download.";
                return "Ground, scenery and characters at 4x, made on this PC. Off shows the originals.";
            case kFps: return "Frames per second in the corner. F1 switches it in game; F12 saves a screenshot.";
            case kVsync: return "Waits for the monitor's refresh, against tearing. Off can cut a little input delay.";
            case kFrameGen: return "For Lossless Scaling (a separate app): each new picture is shown once. Not with Fullscreen.";
            case kDiag: return "Writes frame timing lines to the log, to find slowdowns. Off for normal play. Takes effect next start.";
            case kVolume: return "The game's sound and music.";
            case kSoundEngine: return "PCSX2 has the PS2's reverb and noise effects. Standard is the default.";
            case kKeyboard: return "Choose the keys for each PS2 button and both sticks.";
            case kController: return "Choose the controller button for each PS2 button.";
            case kMouseRow: return "Use the mouse as a stick and buttons, beside the keyboard.";
            case kRumble: return "Controller vibration (Xbox-style controllers).";
            case kCheatsRow:
                return s.cheatGold || s.cheatGodMode ? "Max gold and god mode. At least one is on." : "Max gold and god mode. All off.";
            case kImportSave: return "Brings your save over from a PS2 memory card image (PCSX2 .ps2) or a PSU file. US release only.";
            case kLauncherRow: return "Off: the game starts at once. Start with --launcher to see this screen again.";
            case kUpdates: return "Ask GitHub at start whether there is a newer version. You are asked before anything changes.";
            case kUiScale: return "Bigger text for small or far screens; the list then scrolls. Only this screen changes.";
            case kLogs: return "The game's log files, for bug reports.";
            case kShots: return "Where F12 screenshots are saved.";
            case kReset: return st.resetArmed ? "Press again to put every setting back to its default." : "Put every setting back to its default.";
            default: return "Close without starting the game.";
            }
        }

        bool mainApplies(const Settings &s, int r)
        {
            if (r == kResolution)
                return s.display != DisplayMode::Borderless;
            if (r == kMovies || r == kWide2d)
                return effectiveAspect(s) > 4.0f / 3.0f + 0.001f;
            return true;
        }

        // Left (-1) or right / Enter (+1) on a main row. Returns 1 to start, -1 to quit, 0 otherwise.
        int changeMain(Settings &s, State &st, int r, int dir, bool enter)
        {
            auto cycle = [dir](int v, int n) { return (v + dir + n) % n; };
            if (r != kReset)
                st.resetArmed = false;
            switch (r)
            {
            case kStart: return enter ? 1 : 0;
            case kQuit: return enter ? -1 : 0;
            case kAspect:
            {
                int i = 0;
                for (int k = 0; k < kAspectCount; ++k)
                    if (s.aspect == kAspects[k])
                        i = k;
                s.aspect = kAspects[cycle(i, kAspectCount)];
                break;
            }
            case kWide2d: s.wide2d = !s.wide2d; break;
            case kDisplay: s.display = DisplayMode(cycle(int(s.display), 3)); break;
            case kResolution:
            {
                const int n = int(g_modes.size());
                int i = 0;
                for (int k = 0; k < n; ++k)
                    if (g_modes[k].first == s.resWidth && g_modes[k].second == s.resHeight)
                        i = k;
                const std::pair<int, int> m = g_modes[cycle(i, n)];
                s.resWidth = m.first;
                s.resHeight = m.second;
                break;
            }
            case kVolume: s.volume = stepRound(s.volume, dir, 10, 0, 100); break;
            case kSoundEngine: s.soundEngine = s.soundEngine == "pcsx2" ? "standard" : "pcsx2"; break;
            case kGraphics: if (enter || dir > 0) { st.page = kGfx; st.sel = 0; } return 0;
            case kMovies: s.movies = s.movies == "zoom" ? "4:3" : "zoom"; break;
            case kAiMovies:
                if (g_movieStep.running())
                {
                    if (enter)
                        g_movieStep.stop();
                    return 0;
                }
                // Nothing made, or part made and Enter: make (the step skips what is there).
                if (!aiMoviesCurrent() || (enter && !aiMoviesMade()))
                {
                    if (enter)
                        g_movieStep.start();
                    return 0;
                }
                s.aiMovies = !s.aiMovies;
                break;
            case kHdTextures:
                if (g_textureStep.running())
                {
                    if (enter)
                        g_textureStep.stop();
                    return 0;
                }
                if (!hdTexturesMade())
                {
                    if (enter)
                        g_textureStep.start();
                    return 0;
                }
                s.hdTextures = !s.hdTextures;
                break;
            case kFps: s.fpsCounter = !s.fpsCounter; break;
            case kDiag: s.diagnostics = !s.diagnostics; break;
            case kVsync: s.vsync = !s.vsync; break;
            case kFrameGen: s.presentNewOnly = !s.presentNewOnly; break;
            case kRumble: s.rumble = !s.rumble; break;
            case kCheatsRow: if (enter || dir > 0) { st.page = kCheats; st.sel = 0; } return 0;
            case kLauncherRow: s.launcher = !s.launcher; break;
            case kUpdates: s.checkUpdates = !s.checkUpdates; break;
            case kUiScale:
            {
                const int kSteps[] = {100, 125, 150, 175, 200};
                int i = 0;
                for (int k = 0; k < 5; ++k)
                    if (kSteps[k] <= s.uiScale)
                        i = k;
                s.uiScale = kSteps[(i + (dir < 0 ? 4 : 1)) % 5];
                break;
            }
            case kKeyboard: if (enter || dir > 0) { st.page = kKeys; st.sel = 0; } return 0;
            case kController: if (enter || dir > 0) { st.page = kPad; st.sel = 0; } return 0;
            case kMouseRow: if (enter || dir > 0) { st.page = kMouse; st.sel = 0; } return 0;
            case kImportSave:
                if (enter)
                {
                    std::filesystem::path file;
                    if (!pickSaveFile(file))
                        return 0;
                    ImportOptions io;
                    io.backupRoot = exeDir() / "backups";
                    const std::filesystem::path &card = g_card;
                    std::string msg, err;
                    if (!importCard(file, card, io, msg, err) && err.rfind(kImportExists, 0) == 0 &&
                        askYesNo("Your memory card already holds this save. Replace it with the one from the file?\n\nThe memory card is backed up to the backups folder first."))
                    {
                        io.overwrite = true;
                        err.clear();
                        importCard(file, card, io, msg, err);
                    }
                    showMessage(err.empty() ? msg : "The save was not imported: " + err, !err.empty());
                }
                return 0;
            case kLogs: if (enter) winOpenFolder(exeDir() / "logs"); return 0;
            case kShots: if (enter) winOpenFolder(exeDir() / "Screenshots"); return 0;
            case kReset:
                if (!enter)
                    return 0;
                if (!st.resetArmed)
                {
                    st.resetArmed = true;
                    return 0;
                }
                {
                    // the remembered disc images are not settings to reset
                    const std::string disc = s.iso, japanese = s.japaneseDisc;
                    s = defaultSettings();
                    s.iso = disc;
                    s.japaneseDisc = japanese;
                }
                st.resetArmed = false;
                st.flash = "Settings reset";
                st.flashUntil = GetTime() + 2.0;
                break;
            }
            save(s);
            return 0;
        }

        int rowCount(const State &st)
        {
            return st.page == kMain ? kMainRows : st.page == kGfx ? kGfxRows : st.page == kCheats ? kCheatRows : st.page == kMouse ? kMouseRowCount : st.page == kKeys ? kInCount + 2 : kPadButtonInputs + 2;
        }

        // A key or button pressed this frame for a binding capture; 0 none.
        int capturedKey()
        {
            for (int k = GetKeyPressed(); k != 0; k = GetKeyPressed())
                return k;
            return 0;
        }

        int capturedPadButton()
        {
            if (!IsGamepadAvailable(0))
                return 0;
            for (int b = GAMEPAD_BUTTON_LEFT_FACE_UP; b <= GAMEPAD_BUTTON_RIGHT_THUMB; ++b)
                if (b != GAMEPAD_BUTTON_MIDDLE && IsGamepadButtonPressed(0, b))
                    return b;
            return 0;
        }

        bool gameHotkey(int key) // player.cpp acts on these itself
        {
            return key == KEY_F1 || key == KEY_F2 || key == KEY_F3 || key == KEY_F4 || key == KEY_F8 || key == KEY_F9 || key == KEY_F12;
        }

        // How many bytes of `s` fit in `width`, cut at a space where there is one and never inside a UTF-8 character.
        size_t fitLength(const Font &f, const std::string &s, float size, float width)
        {
            size_t n = s.size();
            while (n > 0 && textWidth(f, s.substr(0, n), size, 0.3f) > width)
                do
                    --n;
                while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80);
            if (n < s.size())
                if (const size_t space = s.rfind(' ', n); space != std::string::npos && space > n / 2)
                    n = space;
            return n;
        }

        // The note under the panel: one line, or two smaller ones with the middle left out if it is still too long (a
        // child process's error keeps both its start and its reason).
        void drawNote(const std::string &note, float cx, float y, float width, float u)
        {
            if (textWidth(g_italic, note, 21.0f * u, 0.3f) <= width)
                return textCentred(g_italic, note, cx, y, 21.0f * u, kTan, 0.3f);
            const float size = 16.5f * u;
            const size_t n = fitLength(g_italic, note, size, width);
            std::string rest = note.substr(n);
            if (textWidth(g_italic, rest, size, 0.3f) > width)
                while (!rest.empty() && textWidth(g_italic, "..." + rest, size, 0.3f) > width)
                    do
                        rest.erase(0, 1);
                    while (!rest.empty() && (static_cast<unsigned char>(rest[0]) & 0xC0) == 0x80);
            if (rest.size() != note.size() - n)
                rest = "..." + rest;
            textCentred(g_italic, note.substr(0, n), cx, y - 4.0f * u, size, kTan, 0.3f);
            textCentred(g_italic, rest, cx, y + 14.0f * u, size, kTan, 0.3f);
        }

        // The left stick moves through the menu like the d-pad: one step each time it is pushed past half way.
        bool g_stick[4]{}, g_stickStep[4]{}; // up, right, down, left
        void readStick()
        {
            const bool have = IsGamepadAvailable(0);
            const float x = have ? GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_X) : 0.0f;
            const float y = have ? GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_Y) : 0.0f;
            const float toward[4] = {-y, x, y, -x};
            for (int i = 0; i < 4; ++i)
            {
                const bool held = toward[i] > (g_stick[i] ? 0.3f : 0.5f); // let go lower, so it cannot chatter
                g_stickStep[i] = held && !g_stick[i];
                g_stick[i] = held;
            }
        }

        bool padPressed(int padButton)
        {
            if (!IsGamepadAvailable(0))
                return false;
            const bool stick = (padButton == GAMEPAD_BUTTON_LEFT_FACE_UP && g_stickStep[0]) ||
                               (padButton == GAMEPAD_BUTTON_LEFT_FACE_RIGHT && g_stickStep[1]) ||
                               (padButton == GAMEPAD_BUTTON_LEFT_FACE_DOWN && g_stickStep[2]) ||
                               (padButton == GAMEPAD_BUTTON_LEFT_FACE_LEFT && g_stickStep[3]);
            return stick || IsGamepadButtonPressed(0, padButton);
        }

        bool pressedAny(int key, int padButton) { return IsKeyPressed(key) || padPressed(padButton); }
        bool repeatAny(int key, int padButton) { return IsKeyPressed(key) || IsKeyPressedRepeat(key) || padPressed(padButton); }
    }

    bool runLauncher(Settings &s, const std::filesystem::path &iso, bool overridden, bool &unsaved, const std::filesystem::path &card)
    {
        g_card = card;
        SetTraceLogLevel(LOG_WARNING);
        g_movieStep.setIso(iso);
        g_textureStep.setIso(iso);
        g_modes = {{0, 0}};
        for (const auto &m : winDisplayModes())
            g_modes.push_back(m);
        if (s.resWidth > 0 && std::find(g_modes.begin(), g_modes.end(), std::make_pair(s.resWidth, s.resHeight)) == g_modes.end())
        {
            g_modes.push_back({s.resWidth, s.resHeight}); // a size from the file or an older version stays choosable
            std::sort(g_modes.begin() + 1, g_modes.end()); // "Desktop" stays first
        }
        SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT); // no MSAA: raylib would keep it for the game window
        // K3_LAUNCHER_SIZE=WxH and K3_LAUNCHER_SEL=row: for the screenshot checks (docs and tests) only.
        int winW = 1280, winH = 800;
        if (const char *size = std::getenv("K3_LAUNCHER_SIZE"); size && std::sscanf(size, "%dx%d", &winW, &winH) != 2)
            winW = 1280, winH = 800;
        InitWindow(std::clamp(winW, 800, 7680), std::clamp(winH, 560, 4320), "Kessen III PC");
        SetWindowMinSize(800, 560);
        SetExitKey(KEY_NULL);
        SetTargetFPS(60);
        loadFonts();

        State st;
        bool fixedSel = false;
        if (const char *sel = std::getenv("K3_LAUNCHER_SEL"); sel && *sel)
            st.sel = std::clamp(std::atoi(sel), 0, kMainRows - 1), fixedSel = true;
        int result = 0;
        // K3_LAUNCHER_SHOT=<file.png>: save a picture of the launcher after 30 frames and close (docs and checks).
        const char *shotFile = std::getenv("K3_LAUNCHER_SHOT");
        int frame = 0;
        const auto takeCompletions = [&s]
        {
            if (g_textureStep.takeFinished() && !g_textureStep.failed() && hdTexturesMade())
            {
                s.hdTextures = true;
                save(s);
            }
            if (g_movieStep.takeFinished() && !g_movieStep.failed() && aiMoviesMade(true))
            {
                s.aiMovies = true;
                save(s);
            }
        };
        while (result == 0)
        {
            if (shotFile && *shotFile && ++frame == 31)
            {
                TakeScreenshot(shotFile);
                result = -1;
                break;
            }
            if (WindowShouldClose())
            {
                result = -1;
                break;
            }
            const float W = float(GetScreenWidth()), H = float(GetScreenHeight());
            const float u = std::min(W / 1280.0f, H / 800.0f); // layout scale
            const int rows = rowCount(st);
            const auto pageAtStart = st.page;
            // Row layout. A row is as tall as before (40 px at 1280x800, squeezed so all rows fit) times the text-size
            // setting; when the scaled rows no longer fit, the list shows a window of them and scrolls with the selection.
            // `u` already follows the window, so the setting is the only extra factor (never applied twice).
            const float uiMul = float(std::clamp(s.uiScale, 100, 200)) / 100.0f;
            const float titleH = 190.0f * u, noteH = 70.0f * u;
            const float panelW = std::min(760.0f * u * uiMul, W - 24.0f);
            const float availH = H - titleH - noteH - 40.0f * u;
            const float rowH = std::min(40.0f * u, availH / rows) * uiMul;
            // At 100% every row is shown (a small tolerance: float rounding hid the last row at some window heights).
            const int vis = rowH * rows <= availH + 1.0f ? rows : std::clamp(int(availH / rowH), std::min(4, rows), rows);
            const float px = (W - panelW) * 0.5f, py = titleH;
            const auto fitScroll = [&]
            {
                if (st.sel < st.scroll)
                    st.scroll = st.sel;
                if (st.sel >= st.scroll + vis)
                    st.scroll = st.sel - vis + 1;
                st.scroll = std::clamp(st.scroll, 0, rows - vis);
            };
            // The mouse wheel moves through a list that scrolls (hover then picks among the visible rows).
            if (const float wheel = GetMouseWheelMove(); wheel != 0.0f && vis < rows && st.capture < 0)
            {
                st.scroll = std::clamp(st.scroll - int(wheel * 3.0f), 0, rows - vis);
                st.sel = std::clamp(st.sel, st.scroll, st.scroll + vis - 1);
            }
            fitScroll();

            // A making step finished: what it made is used from now on. Before the input, so that a choice made on the
            // finished row stands.
            takeCompletions();

            // ---- input ----
            readStick(); // every frame, so that a stick held through a binding capture is not a new push after it
            const bool hdBefore = s.hdTextures, aiBefore = s.aiMovies;
            const bool capturing = st.capture >= 0;
            if (capturing)
            {
                const bool keys = st.page == kKeys;
                int &slot = keys ? s.keys[st.capture] : s.pad[st.capture];
                if (IsKeyPressed(KEY_ESCAPE) || GetTime() - st.captureStart > 8.0)
                    st.capture = -1;
                else if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_DELETE))
                {
                    slot = 0;
                    st.capture = -1;
                    save(s);
                }
                else if (keys)
                {
                    if (const int k = capturedKey(); gameHotkey(k))
                    {
                        st.flash = keyName(k) + " is one of the game's own shortcuts: press another key";
                        st.flashUntil = GetTime() + 2.5;
                        st.captureStart = GetTime();
                    }
                    else if (k != 0)
                    {
                        slot = k;
                        st.capture = -1;
                        st.flashUntil = 0.0; // a refusal shown a moment ago no longer applies
                        save(s);
                    }
                }
                // Controller: bound when let go, so that holding B / Circle or Back / Select can cancel or clear.
                else if (st.heldButton == 0 || !IsGamepadAvailable(0))
                {
                    st.heldButton = capturedPadButton();
                    st.heldSince = GetTime();
                }
                else if (!IsGamepadButtonDown(0, st.heldButton))
                {
                    slot = st.heldButton;
                    st.capture = -1;
                    save(s);
                }
                else if (GetTime() - st.heldSince >= 1.0 && st.heldButton == GAMEPAD_BUTTON_RIGHT_FACE_RIGHT)
                    st.capture = -1;
                else if (GetTime() - st.heldSince >= 1.0 && st.heldButton == GAMEPAD_BUTTON_MIDDLE_LEFT)
                {
                    slot = 0;
                    st.capture = -1;
                    save(s);
                }
            }
            else
            {
                if (repeatAny(KEY_UP, GAMEPAD_BUTTON_LEFT_FACE_UP))
                    st.sel = (st.sel + rows - 1) % rows;
                if (repeatAny(KEY_DOWN, GAMEPAD_BUTTON_LEFT_FACE_DOWN))
                    st.sel = (st.sel + 1) % rows;
                int dir = 0;
                bool enter = false;
                if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT))
                    st.dirArmed = true;
                const auto turn = [&st](int key, int padButton)
                { return pressedAny(key, padButton) || (st.dirArmed && IsKeyPressedRepeat(key)); };
                if (turn(KEY_LEFT, GAMEPAD_BUTTON_LEFT_FACE_LEFT)) dir = -1;
                if (turn(KEY_RIGHT, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) dir = 1;
                if (pressedAny(KEY_ENTER, GAMEPAD_BUTTON_RIGHT_FACE_DOWN) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE))
                    enter = true, dir = 1;
                const bool back = pressedAny(KEY_ESCAPE, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);

                // mouse: hover picks a row, a click changes it (right click: the other way)
                const Vector2 m = GetMousePosition();
                static Vector2 lastMouse{-1, -1};
                const bool moved = m.x != lastMouse.x || m.y != lastMouse.y;
                lastMouse = m;
                if (m.x >= px && m.x < px + panelW && m.y >= py + 14.0f * u && m.y < py + 14.0f * u + rowH * vis)
                {
                    const int r = st.scroll + int((m.y - py - 14.0f * u) / rowH);
                    if (moved && !fixedSel)
                        st.sel = r;
                    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
                    {
                        // On < or >: as Left or Right. Anywhere else on the row: as Enter.
                        int side = 0;
                        for (const State::Arrows &a : st.arrows)
                            if (a.row == r)
                                side = m.x >= a.left0 && m.x < a.left1 ? -1 : m.x >= a.right0 && m.x < a.right1 ? 1 : 0;
                        st.sel = r;
                        if (side)
                            dir = side;
                        else
                            enter = true, dir = 1;
                    }
                    else if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
                        st.sel = r, dir = -1;
                }

                if (st.page == kMain)
                {
                    if (back)
                        st.sel = kQuit;
                    else if ((dir != 0 || enter) && mainApplies(s, st.sel))
                        result = changeMain(s, st, st.sel, dir, enter);
                }
                else if (st.page == kGfx)
                {
                    if (back || (enter && st.sel == gBack))
                    {
                        st.page = kMain;
                        st.sel = kGraphics;
                    }
                    else if (dir != 0)
                        changeGfx(s, st.sel, dir);
                }
                else if (st.page == kCheats)
                {
                    if (back || (enter && st.sel == cBack))
                    {
                        st.page = kMain;
                        st.sel = kCheatsRow;
                    }
                    else if (dir != 0)
                        changeCheat(s, st.sel);
                }
                else if (st.page == kMouse)
                {
                    if (back || (enter && st.sel == mBack))
                    {
                        st.page = kMain;
                        st.sel = kMouseRow;
                    }
                    else if (dir != 0)
                        changeMouse(s, st.sel, dir);
                }
                else
                {
                    const int n = st.page == kKeys ? kInCount : kPadButtonInputs;
                    if (back || (enter && st.sel == n + 1))
                    {
                        st.sel = st.page == kKeys ? kKeyboard : kController;
                        st.page = kMain;
                    }
                    else if (enter && st.sel == n)
                    {
                        const Settings d = defaultSettings();
                        if (st.page == kKeys) s.keys = d.keys; else s.pad = d.pad;
                        save(s);
                        st.flash = "Default bindings restored";
                        st.flashUntil = GetTime() + 2.0;
                    }
                    else if (enter && st.sel < n)
                    {
                        st.capture = st.sel;
                        st.captureStart = GetTime();
                        st.heldButton = 0;
                        while (GetKeyPressed() != 0) {} // drop the Enter that opened the capture
                    }
                }
            }

            // A choice made on a row this frame stands over a run that ended during it.
            if (s.hdTextures != hdBefore)
                g_textureStep.takeFinished();
            if (s.aiMovies != aiBefore)
                g_movieStep.takeFinished();

            if (st.page != kMain || st.sel != kReset) // left the row (keys, hover, wheel, Esc): ask again
                st.resetArmed = false;

            if (capturing && st.capture < 0)
                st.flashUntil = 0.0; // however it ended, a refusal shown during it no longer applies

            // ---- draw ----
            if (st.page != pageAtStart) // a page change this frame: lay the new page out first, draw next frame
            {
                st.dirArmed = false;
                st.arrows.clear();
                PollInputEvents(); // EndDrawing is skipped: without this the same press acts again on the new page
                continue;
            }
            BeginDrawing();
            ClearBackground(kInk);
            backdrop(W, H, float(GetTime()));

            const float cx = W * 0.5f;
            glowTitle("KESSEN III", cx, 34.0f * u, 92.0f * u);
            const float subY = 132.0f * u;
            const std::string sub = st.page == kMain ? "P C" : st.page == kGfx ? "G R A P H I C S"
                                    : st.page == kCheats ? "C H E A T S" : st.page == kKeys ? "K E Y B O A R D" : st.page == kMouse ? "M O U S E" : "C O N T R O L L E R";
            const float subW = textWidth(g_font, sub, 24.0f * u, 2.0f * u);
            text(g_font, sub, cx - subW * 0.5f, subY, 24.0f * u, kCream, 2.0f * u);
            DrawLineEx({cx - subW * 0.5f - 150.0f * u, subY + 13.0f * u}, {cx - subW * 0.5f - 18.0f * u, subY + 13.0f * u}, 1.5f, kGoldDim);
            DrawLineEx({cx + subW * 0.5f + 18.0f * u, subY + 13.0f * u}, {cx + subW * 0.5f + 150.0f * u, subY + 13.0f * u}, 1.5f, kGoldDim);
            diamond(cx - subW * 0.5f - 155.0f * u, subY + 13.0f * u, 4.0f * u, kGold);
            diamond(cx + subW * 0.5f + 155.0f * u, subY + 13.0f * u, 4.0f * u, kGold);

            if (overridden && !g_saveFailed) // one line of room above the rows: a failed save matters more
                textCentred(g_italic, "Options given on the command line override these rows for this start.", cx, 166.0f * u,
                            18.0f * u, kGold, 0.3f);

            if (g_saveFailed)
                textCentred(g_italic, "Could not save your settings (is kessen3.ini read-only, or the disk full?)", cx,
                            166.0f * u, 18.0f * u, kGold, 0.3f);

            fitScroll(); // the selection may have moved this frame
            const Rectangle panel{px, py, panelW, rowH * vis + 28.0f * u};
            panelFrame(panel);
            const float fs = std::min(rowH * 0.62f, 26.0f * u * uiMul);
            if (st.scroll > 0) // more rows above / below
                DrawTriangle({cx, py + 3.0f * u}, {cx - 7.0f * u, py + 11.0f * u}, {cx + 7.0f * u, py + 11.0f * u}, kGoldDim);
            if (st.scroll + vis < rows)
                DrawTriangle({cx - 7.0f * u, py + panel.height - 11.0f * u}, {cx, py + panel.height - 3.0f * u},
                             {cx + 7.0f * u, py + panel.height - 11.0f * u}, kGoldDim);
            st.arrows.clear();
            for (int r = st.scroll; r < st.scroll + vis; ++r)
            {
                const float y = py + 14.0f * u + rowH * (r - st.scroll);
                const bool selected = r == st.sel;
                std::string label, value;
                bool applies = true, arrows = false;
                if (st.page == kMain)
                {
                    label = mainLabel(r);
                    value = mainValue(s, r);
                    applies = mainApplies(s, r);
                    arrows = !value.empty() && value != ">";
                    // Nothing to choose while a set is being made or before there is one: a click there is Enter.
                    if (stepRow(r) && (r == kAiMovies ? g_movieStep.running() || !aiMoviesCurrent()
                                                      : g_textureStep.running() || !hdTexturesMade()))
                        arrows = false;
                }
                else if (st.page == kGfx)
                {
                    label = gfxLabel(r);
                    value = gfxValue(s, r);
                    arrows = !value.empty();
                }
                else if (st.page == kCheats)
                {
                    label = cheatLabel(r);
                    value = cheatValue(s, r);
                    arrows = !value.empty();
                }
                else if (st.page == kMouse)
                {
                    label = mouseLabel(r);
                    value = mouseValue(s, r);
                    arrows = !value.empty();
                }
                else
                {
                    const int n = st.page == kKeys ? kInCount : kPadButtonInputs;
                    if (r < n)
                    {
                        label = inputName(r);
                        value = (st.capture == r) ? (st.page == kKeys ? "press a key..." : "press a button...")
                                : st.page == kKeys ? keyName(s.keys[r]) : padButtonName(s.pad[r]);
                    }
                    else
                        label = r == n ? "Restore Defaults" : "Back";
                }
                if (selected)
                {
                    DrawRectangleGradientH(int(px + 10.0f * u), int(y), int(panelW - 20.0f * u), int(rowH),
                                           Color{kLacquer.r, kLacquer.g, kLacquer.b, 200}, Color{60, 12, 10, 60});
                    diamond(px + 24.0f * u, y + rowH * 0.5f, 5.0f * u, kGold);
                }
                const Color lc = !applies ? kFaded : selected ? kCream : kTan;
                const bool action = (st.page == kMain && (r == kStart || r == kQuit));
                const float lx = px + 42.0f * u, ty = y + (rowH - fs) * 0.5f;
                text(action ? g_title : g_font, label, lx, ty, fs, action && selected ? kGold : lc, 0.5f);
                if (!value.empty())
                {
                    const float vx = px + panelW - 40.0f * u;
                    const float vw = textWidth(g_font, value, fs, 0.5f);
                    const Color vc = !applies ? kFaded : st.capture == r ? kLacquer : selected ? kCream : kTan;
                    if (value == ">")
                        text(g_font, ">", vx - textWidth(g_font, ">", fs), ty, fs, selected ? kGold : kGoldDim);
                    else if (arrows)
                    {
                        const float aw = textWidth(g_font, "<", fs);
                        text(g_font, ">", vx - aw, ty, fs, selected && applies ? kGold : kGoldDim);
                        text(g_font, value, vx - aw - 14.0f * u - vw, ty, fs, vc, 0.5f);
                        text(g_font, "<", vx - aw - 28.0f * u - vw - aw, ty, fs, selected && applies ? kGold : kGoldDim);
                        const float leftX = vx - aw - 28.0f * u - vw - aw;
                        st.arrows.push_back({r, leftX - 14.0f * u, leftX + aw + 7.0f * u, vx - aw - 7.0f * u, px + panelW});
                    }
                    else
                        text(g_font, value, vx - vw, ty, fs, vc, 0.5f);
                }
            }

            // note line, then the controls hint
            std::string note;
            if (st.page == kMain)
                note = mainNote(s, st.sel, st);
            else if (st.page == kGfx)
                note = gfxNote(s, st.sel);
            else if (st.page == kCheats)
                note = cheatNote(st.sel);
            else if (st.page == kMouse)
                note = mouseNote(st.sel);
            else if (st.capture >= 0)
                note = st.page == kKeys ? "Esc cancels, Backspace clears this binding."
                                        : "Hold B / Circle to cancel, Back / Select to clear (Esc, Backspace on the keyboard).";
            else
                note = st.page == kKeys ? "Enter, then press the new key. Stick keys push the stick fully."
                                        : "Enter, then press the new button on the controller.";
            if (GetTime() < st.flashUntil)
                note = st.flash;
            const float ny = panel.y + panel.height + 16.0f * u;
            drawNote(note, cx, ny, W - 40.0f * u, u);
            textCentred(g_font, "Up / Down  select      Left / Right  change      Enter  confirm      Esc  back", cx,
                        H - 30.0f * u, 16.0f * u, kGoldDim, 1.0f);
            EndDrawing();
        }

        g_textureStep.stop();
        g_movieStep.stop(); // the steps need the graphics card the game is about to use
        takeCompletions();  // one that ended since the last frame
        if (result > 0 && g_saveFailed)
            save(s); // once more: the game reads the file
        unsaved = result > 0 && g_saveFailed;
        unloadFonts();
        CloseWindow();
        SetTraceLogLevel(LOG_INFO); // the game window's lines belong in bug reports
        return result > 0;
    }
}
