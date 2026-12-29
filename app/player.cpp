// In-game player features. Runs on the host window thread (playerFrame, playerWindowInit) and, for bindings and
// rumble, on the game thread that reads the pad (raylib's input state is read the same way by the pad backend).
#include "player.h"
#include "ai_movies.h"
#include "fig_present.h"

#include "gs_pcsx2.h"
#include "input_record.h"
#include "mouse_pad.h"
#include "picture_fx.h"
#include "kessen2_overrides.h"
#include "settings.h"
#include "wide2d.h"
#include "win_platform.h"

#include "ps2_runtime.h"
#include "raylib.h"
#include "rlgl.h"

#include <cstdlib>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <string>
#include <vector>

void ps2SetDisplayAspect(float aspect);                          // fork, ps2_runtime.cpp
void ps2SetDisplayCrop(float visibleHeight);                     // fork, ps2_runtime.cpp
void ps2SetHostReadsMouse(bool reads);                           // fork, ps2_runtime.cpp
void ps2SetPresentDrawHooks(void (*begin)(int, int, const float *, const float *), void (*end)()); // fork, ps2_runtime.cpp
uint64_t ps2MpegPictureCount();                                  // fork, Kernel/Stubs/MPEG.cpp
extern void (*g_ps2xPadActDirect)(int port, const uint8_t *act); // fork, Kernel/Stubs/Pad.cpp

namespace kessen2
{
    namespace
    {
        bool g_active = false;
        bool g_persist = false; // false in test runs: hotkeys never write the player's file
        float g_aspect = 4.0f / 3.0f;

        // The runtime presents a 640x448 frame into a box of the display aspect, centred (ps2_runtime.cpp).
        constexpr float kSrcHeight = 448.0f;
        float g_shownAspect = 0.0f;

        Rectangle pictureBox()
        {
            const float sw = float(GetScreenWidth()), sh = float(GetScreenHeight());
            const float boxW = kSrcHeight * g_shownAspect;
            const float scale = std::min(sw / boxW, sh / kSrcHeight);
            const float w = boxW * scale, h = kSrcHeight * scale;
            return {(sw - w) * 0.5f, (sh - h) * 0.5f, w, h};
        }

        // A hotkey's change goes into the file alone: this run's other overrides and defaults stay out of it.
        template <class T> void persist(T Settings::*key, T value)
        {
            if (!g_persist)
                return;
            // A file that is there but cannot be read would load as defaults and then be overwritten.
            if (std::error_code ec; std::filesystem::exists(settingsPath(), ec) && !std::ifstream(settingsPath()))
                return;
            Settings file = loadSettings();
            file.*key = value;
            saveSettings(file);
        }

        // ---- display mode ----
        void setWindowed()
        {
            const int m = GetCurrentMonitor();
            const int mw = GetMonitorWidth(m), mh = GetMonitorHeight(m);
            const Settings &s = activeSettings();
            int w = s.resWidth, h = s.resHeight;
            if (w <= 0 || h <= 0) // "Desktop": the native 640x448 window the runtime opens (widened with a wide aspect)
                w = g_aspect > 4.0f / 3.0f + 0.001f ? int(kSrcHeight * g_aspect + 0.5f) : 640, h = 448;
            if (w > mw || h > mh - 40) // never larger than the screen
            {
                const float k = std::min(float(mw) / w, float(mh - 40) / h);
                w = int(w * k);
                h = int(h * k);
            }
            SetWindowSize(w, h);
            const Vector2 mp = GetMonitorPosition(m);
            SetWindowPosition(int(mp.x) + (mw - w) / 2, int(mp.y) + (mh - h) / 2);
        }

        void setFullscreen(DisplayMode mode)
        {
            if (mode == DisplayMode::Fullscreen)
            {
                // The chosen display mode, or the desktop's: ToggleFullscreen switches to the window's size.
                const Settings &s = activeSettings();
                const int m = GetCurrentMonitor();
                if (s.resWidth > 0 && s.resHeight > 0)
                    SetWindowSize(s.resWidth, s.resHeight);
                else
                    SetWindowSize(GetMonitorWidth(m), GetMonitorHeight(m));
                ToggleFullscreen();
            }
            else
            {
                ToggleBorderlessWindowed();
            }
        }

        void toggleDisplay() // Alt+Enter: a window <-> the chosen full-screen mode (borderless when windowed was chosen)
        {
            if (IsWindowFullscreen())
            {
                ToggleFullscreen();
                setWindowed();
            }
            else if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE))
            {
                ToggleBorderlessWindowed();
                setWindowed();
            }
            else
            {
                const DisplayMode chosen = activeSettings().display;
                setFullscreen(chosen == DisplayMode::Windowed ? DisplayMode::Borderless : chosen);
            }
        }

        // ---- F1, F12 ----
        bool g_fps = false;
        double g_fpsTime = 0.0;
        uint64_t g_fpsShown = 0, g_frameNo = 0; // g_frameNo: pictures the window has presented
        double g_displayValue = 0.0;
        std::string g_note;
        double g_noteUntil = 0.0;

        void note(const std::string &text)
        {
            g_note = text;
            g_noteUntil = GetTime() + 2.5;
        }

        void screenshot()
        {
            rlDrawRenderBatchActive(); // the picture just drawn must be in the framebuffer we read
            Image image = LoadImageFromScreen();
            const Rectangle box = pictureBox();
            // LoadImageFromScreen reads the render size, which can differ from the screen size (high DPI).
            const float sx = float(image.width) / float(GetScreenWidth()), sy = float(image.height) / float(GetScreenHeight());
            ImageCrop(&image, {box.x * sx, box.y * sy, box.width * sx, box.height * sy});
            const std::filesystem::path dir = exeDir() / "Screenshots";
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            const std::time_t t = std::time(nullptr);
            std::tm tm{};
            localtime_s(&tm, &t);
            char base[64];
            std::strftime(base, sizeof(base), "Kessen3_%Y-%m-%d_%H-%M-%S", &tm);
            std::filesystem::path file = dir / (std::string(base) + ".png");
            for (int i = 2; std::filesystem::exists(file, ec); ++i)
                file = dir / (std::string(base) + "_" + std::to_string(i) + ".png");
            const bool ok = ExportImage(image, file.string().c_str());
            UnloadImage(image);
            std::cout << "[player] screenshot " << (ok ? "saved: " : "FAILED: ") << file.string() << std::endl;
            note(ok ? "Screenshot saved" : "Screenshot failed");
        }

        // ---- F8: the keys ----
        bool g_help = false;
        double g_quitSince = 0.0; // Back + Start held together on the controller; 0 = not held
        bool g_quitSent = false;

        // Holding Back and Start for three seconds closes the game, as the window's close button would.
        void updateQuitHold()
        {
            const bool held = IsGamepadAvailable(0) && IsGamepadButtonDown(0, GAMEPAD_BUTTON_MIDDLE_LEFT) &&
                              IsGamepadButtonDown(0, GAMEPAD_BUTTON_MIDDLE_RIGHT);
            if (!held)
            {
                g_quitSince = 0.0;
                g_quitSent = false;
                return;
            }
            const double now = GetTime();
            if (g_quitSince == 0.0)
                g_quitSince = now;
            const double left = 3.0 - (now - g_quitSince);
            if (left > 0.0)
                note("Keep holding to quit: " + std::to_string(static_cast<int>(std::ceil(left))) + " (unsaved progress is lost)");
            else if (!g_quitSent)
            {
                g_quitSent = true;
                std::cout << "[player] quit: Back + Start held" << std::endl;
                winRequestClose(GetWindowHandle());
            }
        }

        void drawOverlay()
        {
            const Rectangle box = pictureBox();
            const int size = std::max(14, int(box.height / 28));
            const int x = int(box.x) + size / 2, y = int(box.y) + size / 2;
            auto text = [&](const char *s, int row)
            {
                const int ty = y + row * (size + size / 3);
                DrawText(s, x + 2, ty + 2, size, Color{0, 0, 0, 200});
                DrawText(s, x, ty, size, Color{232, 196, 112, 255});
            };
            int row = 0;
            if (g_fps)
            {
                // Half the size of the notes, to stay out of the way.
                const int small = std::max(10, size / 2);
                char f[32];
                std::snprintf(f, sizeof(f), "%.0f FPS", g_displayValue);
                DrawText(f, x + 1, y + 1, small, Color{0, 0, 0, 200});
                DrawText(f, x, y, small, Color{232, 196, 112, 255});
                row = 1;
            }
            if (GetTime() < g_noteUntil)
                text(g_note.c_str(), row++);
            if (g_help)
                for (const char *line : {"F1   frame counter", "F2   use or release the mouse", "F3 / F4   internal resolution down / up",
                                         "F8   this list", "F9   screenshot and bug capture", "F12   screenshot",
                                         "Alt + Enter   window or full screen", "Controller: hold Back + Start for 3 seconds to quit"})
                    text(line, row++);
        }

        // ---- movies ----
        uint64_t g_lastPictures = 0;
        double g_lastMovieTime = 0.0;
        bool g_sawMovie = false;
        bool g_movieOn = false; // for the sharper movies, drawn in the overlay step
        float g_shownCrop = 1.0f;

        // The mouse as the window thread last saw it, for the game thread's pad reads:
        // Bits 0-15 inputs, 16-23 x, 24-31 y, 32 stick moving, 33 right stick.
        std::atomic<uint64_t> g_mouseState{0};

        // ---- bindings (game thread) ----
        constexpr uint16_t kMask[kPadButtonInputs] = {0x0010, 0x0040, 0x0080, 0x0020, 0x4000, 0x2000, 0x8000, 0x1000,
                                                      0x0400, 0x0800, 0x0100, 0x0200, 0x0008, 0x0001, 0x0002, 0x0004};

        // Second keys, as the toolkit's own pad reading has them. Each works while its input keeps its default key and
        // the player has not given the second key to something else.
        constexpr struct { int key, input; } kSecondKeys[] = {
            {KEY_W, kInUp}, {KEY_S, kInDown}, {KEY_A, kInLeft}, {KEY_D, kInRight},
            {KEY_SPACE, kInCross}, {KEY_ESCAPE, kInCircle}, {KEY_KP_0, kInSquare}, {KEY_KP_1, kInTriangle}};

        void mapInput(int, uint16_t &pressed, uint32_t &sticks)
        {
            const Settings &s = activeSettings();
            uint16_t p = 0;
            if (IsGamepadAvailable(0))
            {
                for (int i = 0; i < kPadButtonInputs; ++i)
                    if (s.pad[i] > 0 && IsGamepadButtonDown(0, s.pad[i]))
                        p |= kMask[i];
            }
            // The keyboard works beside a controller.
            {
                // Alt held: Alt+Enter is the display toggle and Alt+Tab leaves the window; neither is a game press.
                const bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
                auto down = [alt](int key) { return key > 0 && IsKeyDown(key) && !(alt && (key == KEY_ENTER || key == KEY_TAB)); };
                for (int i = 0; i < kPadButtonInputs; ++i)
                    if (down(s.keys[i]))
                        p |= kMask[i];
                static const Settings d = defaultSettings();
                for (const auto &second : kSecondKeys)
                    if (s.keys[second.input] == d.keys[second.input] &&
                        std::find(s.keys.begin(), s.keys.end(), second.key) == s.keys.end() && down(second.key))
                        p |= kMask[second.input];
                auto setAxis = [&sticks](int byte, int value)
                { sticks = (sticks & ~(0xFFu << (8 * byte))) | (uint32_t(value) << (8 * byte)); };
                auto held = [&s, &down](int input) { return down(s.keys[input]); };
                // Sticks are packed lx, ly, rx, ry: each stick takes four inputs (up, down, left, right).
                for (int stick = 0; stick < 2; ++stick)
                {
                    const int first = stick == 0 ? kInStickUp : kInRStickUp;
                    const bool up = held(first), down = held(first + 1), left = held(first + 2), right = held(first + 3);
                    if (left != right)
                        setAxis(2 * stick, left ? 0x00 : 0xFF);
                    if (up != down)
                        setAxis(2 * stick + 1, up ? 0x00 : 0xFF);
                }
            }
            // The mouse: its buttons add to the others; a moving mouse takes its stick over.
            const uint64_t m = g_mouseState.load(std::memory_order_relaxed);
            for (int i = 0; i < kPadButtonInputs; ++i)
                if (m & (uint64_t(1) << i))
                    p |= kMask[i];
            if (m & (uint64_t(1) << 32))
            {
                const int shift = (m & (uint64_t(1) << 33)) ? 16 : 0; // sticks: lx, ly, rx, ry
                sticks = (sticks & ~(0xFFFFu << shift)) | (uint32_t((m >> 16) & 0xFFFFu) << shift);
            }
            pressed = p;
        }

        std::atomic<bool> g_rumbleOn{false};

        // ---- mouse ----
        // The window thread turns the mouse into g_mouseState each frame (declared above, with the bindings).
        MousePad g_mousePad;
        bool g_mouseCaptured = false, g_mouseSwallow = false, g_leftWasDown = false;
        Vector2 g_mouseLast{};
        int g_mouseSettle = 0; // frames after a capture in which the cursor's jump to the centre is not movement
        double g_mouseTime = 0.0;

        void captureMouse(bool capture)
        {
            g_mouseCaptured = capture;
            g_mousePad.reset();
            g_mouseState.store(0, std::memory_order_relaxed);
            if (capture)
            {
                DisableCursor();
                g_mouseSettle = 2;
                note("Mouse in use: F2 releases it");
            }
            else
            {
                EnableCursor();
                note("Mouse released: click to use it");
            }
        }

        void updateMouse()
        {
            const Settings &s = activeSettings();
            if (!s.mouse)
                return;
            const double now = GetTime();
            const double dt = std::clamp(now - g_mouseTime, 0.0, 0.1);
            g_mouseTime = now;
            const bool focused = IsWindowFocused();
            const bool leftDown = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
            const bool clicked = leftDown && !g_leftWasDown && IsCursorOnScreen(); // not IsMouseButtonPressed: see below
            g_leftWasDown = leftDown;
            if (g_mouseCaptured && (!focused || IsKeyPressed(KEY_F2)))
                captureMouse(false);
            else if (!g_mouseCaptured && focused && (clicked || IsKeyPressed(KEY_F2)))
            {
                captureMouse(true);
                g_mouseSwallow = clicked;
            }
            if (!g_mouseCaptured)
                return;

            // Movement from the position, not GetMouseDelta: an extra input poll between frames (Lossless Scaling
            // mode) would drop the delta.
            const Vector2 pos = GetMousePosition();
            MouseFrame f;
            if (g_mouseSettle > 0)
                --g_mouseSettle;
            else
                f.dx = pos.x - g_mouseLast.x, f.dy = pos.y - g_mouseLast.y;
            g_mouseLast = pos;
            f.dt = dt;
            constexpr int kButtons[] = {MOUSE_BUTTON_LEFT, MOUSE_BUTTON_RIGHT, MOUSE_BUTTON_MIDDLE, MOUSE_BUTTON_SIDE,
                                        MOUSE_BUTTON_EXTRA};
            for (int i = 0; i < kMouseWheelUp; ++i)
                f.down[i] = IsMouseButtonDown(kButtons[i]);
            if (g_mouseSwallow) // the left click that captured the mouse is not a game press
            {
                g_mouseSwallow = f.down[kMouseLeft];
                f.down[kMouseLeft] = false;
            }
            const float wheel = GetMouseWheelMove();
            f.wheel = wheel > 0.0f ? std::max(1, int(wheel)) : wheel < 0.0f ? std::min(-1, int(wheel)) : 0;

            const MouseState m = g_mousePad.step(f, s);
            g_mouseState.store(uint64_t(m.inputs & 0xFFFFu) | uint64_t(m.x) << 16 | uint64_t(m.y) << 24 |
                                   uint64_t(m.stickActive) << 32 | uint64_t(m.rightStick) << 33,
                               std::memory_order_relaxed);
        }

        // The pictures that match what the player holds. Auto: Xbox for an Xbox-style pad, PlayStation for a Sony one
        // and for the keyboard (the game's prompts and the keyboard list both use PlayStation names).
        int buttonIconStyle()
        {
            const std::string &choice = activeSettings().buttonIcons;
            if (choice == "original")
                return 0;
            if (choice == "playstation")
                return 1;
            if (choice == "xbox")
                return 2;
            if (!IsGamepadAvailable(0))
                return 1;
            const char *raw = GetGamepadName(0);
            std::string name = raw ? raw : "";
            for (char &c : name)
                c = char(std::tolower(static_cast<unsigned char>(c)));
            const auto has = [&name](const char *part) { return name.find(part) != std::string::npos; };
            if (has("xbox") || has("xinput"))
                return 2;
            // "Wireless Controller" is what a DualShock 4 or DualSense calls itself.
            for (const char *sony : {"ps2", "ps3", "ps4", "ps5", "playstation", "dualshock", "dualsense", "sony", "wireless controller"})
                if (has(sony))
                    return 1;
            return 2; // most other PC pads use the Xbox layout and names
        }

        void actDirect(int port, const uint8_t *act)
        {
            if (port != 0 || !activeSettings().rumble)
                return;
            const float small = act[0] ? 1.0f : 0.0f, large = act[1] / 255.0f;
            winRumble(0, small, large);
            g_rumbleOn.store(small > 0.0f || large > 0.0f, std::memory_order_relaxed);
        }
    }

    void playerConfigure(float aspect, bool persistHotkeys)
    {
        g_active = true;
        g_persist = persistHotkeys;
        g_aspect = aspect;
        g_shownAspect = aspect;
        g_fps = activeSettings().fpsCounter;
        // Always: the toolkit's own pad reading has no keys for the sticks, L3 or R3, and no keyboard beside a controller.
        setInputMapper(mapInput);
        g_ps2xPadActDirect = actDirect;
    }

    void playerSetAspect(float aspect)
    {
        g_aspect = g_shownAspect = aspect;
        // The window is already open (the runtime opens it before the ELF loads): reshape a windowed one.
        if (g_active && IsWindowReady() && activeSettings().display == DisplayMode::Windowed)
            setWindowed();
    }

    bool playerActive() { return g_active; }

    void playerWindowInit()
    {
        if (!g_active)
            return;
        SetExitKey(KEY_NULL); // Esc is a game button, never "close the window"
        ps2SetHostReadsMouse(activeSettings().mouse);
        SetMasterVolume(std::clamp(activeSettings().volume, 0, 100) / 100.0f);
        SetWindowTitle("Kessen III PC");
        if (activeSettings().display == DisplayMode::Windowed)
            setWindowed();
        else
            setFullscreen(activeSettings().display);
        // Set both ways: raylib keeps the launcher window's VSync flag for the game window. After the display mode,
        // which may re-apply the flag; it then holds across Alt+Enter. The 60 fps timer stays.
        if (activeSettings().vsync) // with the fullscreen bit as it is: left out, raylib 5.5 toggles fullscreen off
            SetWindowState(FLAG_VSYNC_HINT | (IsWindowFullscreen() ? FLAG_FULLSCREEN_MODE : 0));
        else
            ClearWindowState(FLAG_VSYNC_HINT);
        // Old TV looks, colour and scaling (picture_fx.h): the draw is only wrapped when one of them is set.
        const Settings &s = activeSettings();
        if (pictureFxInit({s.tvLook, s.pictureScaling, s.brightness, s.contrast, s.saturation}))
            ps2SetPresentDrawHooks([](int w, int h, const float *src4, const float *dst4) { pictureFxBegin(w, h, src4, dst4, dst4); },
                                   &pictureFxEnd);
    }

    void playerFrame(PS2Runtime &)
    {
        if (!g_active)
            return;
        ++g_frameNo;
        // Movies at 4:3: a movie is on while the game keeps taking pictures from the MPEG decoder.
        const uint64_t pictures = ps2MpegPictureCount();
        if (pictures != g_lastPictures)
        {
            g_lastPictures = pictures;
            g_lastMovieTime = GetTime();
            g_sawMovie = true;
        }
        const bool movie = g_sawMovie && GetTime() - g_lastMovieTime < 0.34;
        // 4:3: the movie at its frame's own shape, black bars at the sides. Zoom: the 4:3 frame fills the screen's
        // width and its top and bottom are cut (the game's movies are 640x352 letterboxed in 640x448, so at 16:9 only
        // the letterbox bars go).
        float shown = g_aspect, crop = 1.0f;
        if (movie && activeSettings().movies == "zoom" && g_aspect > 4.0f / 3.0f)
            crop = (4.0f / 3.0f) / g_aspect;
        else if (movie)
            shown = 4.0f / 3.0f;
        if (shown != g_shownAspect || crop != g_shownCrop)
        {
            g_shownAspect = shown;
            g_shownCrop = crop;
            ps2SetDisplayAspect(shown); // from the next presented frame
            wide2d::setShownAspect(shown);
            ps2SetDisplayCrop(crop);
        }
        updateMouse();
        g_movieOn = movie;
        setGsButtonIcons(buttonIconStyle()); // each frame: a pad can be plugged in or swapped at any time
        setGsMenuFont(activeSettings().menuFont == "sharp");
        setGsBattleHud(battleHudMode(activeSettings()));

        if ((IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT)) && IsKeyPressed(KEY_ENTER))
            toggleDisplay();
        if (IsKeyPressed(KEY_F1))
        {
            g_fps = !g_fps;
            activeSettings().fpsCounter = g_fps;
            persist(&Settings::fpsCounter, g_fps);
        }
        // F3 / F4: internal resolution down / up, live (saved for the next start too).
        if (IsKeyPressed(KEY_F3) || IsKeyPressed(KEY_F4))
        {
            Settings &s = activeSettings();
            const int wanted = std::clamp(s.upscale + (IsKeyPressed(KEY_F4) ? 1 : -1), 1, 8);
            if (const int applied = setGsUpscale(wanted); applied > 0)
            {
                s.upscale = applied;
                persist(&Settings::upscale, applied);
                note("Internal resolution " + std::to_string(applied) + "x (" + std::to_string(640 * applied) + " x " +
                     std::to_string(448 * applied) + ")");
            }
            else
                note("Internal resolution needs the PCSX2 renderer");
        }
        if (IsKeyPressed(KEY_F8))
            g_help = !g_help;
        updateQuitHold();
        aiMoviesDraw(g_movieOn); // the sharper copy over the movie, under the notes (and in screenshots)
        // F12: screenshot. F9, or F12 with Diagnostics on: a bug capture too (memory and a few frames of drawing data).
        const bool f9 = IsKeyPressed(KEY_F9);
        if (f9 || IsKeyPressed(KEY_F12))
        {
            const std::string pictures = gsRecentPictures();
            screenshot(); // before the overlay is drawn: screenshots never show it
            if (f9 || std::getenv("PS2X_PERF_LOG"))
            {
                const std::filesystem::path dir = exeDir() / "bugcaptures";
                std::error_code ec;
                std::filesystem::create_directories(dir, ec);
                const std::string prefix = (dir / std::to_string(std::time(nullptr))).string();
                const bool ok = gsBugCapture(prefix);
                std::cout << "[player] bug capture " << (ok ? "saved: " : "FAILED: ") << prefix
                          << " | last pictures (R real, I in-between): " << pictures << std::endl;
                note(ok ? "Screenshot and bug capture saved" : "Screenshot saved (no new capture)");
            }
        }

        const double now = GetTime();
        if (now - g_fpsTime >= 1.0)
        {
            g_displayValue = g_fpsTime > 0.0 ? double(g_frameNo - g_fpsShown) / (now - g_fpsTime) : 0.0;
            g_fpsShown = g_frameNo;
            g_fpsTime = now;
        }
        drawOverlay();
    }

    void playerShutdown()
    {
        aiMoviesShutdown();
        ps2SetPresentDrawHooks(nullptr, nullptr);
        pictureFxShutdown(); // the shader goes with the window's GL context
        if (g_rumbleOn.load())
            winRumble(0, 0.0f, 0.0f);
    }

    void backupMemoryCard(const std::filesystem::path &cardDir)
    {
        std::error_code ec;
        if (!std::filesystem::is_directory(cardDir, ec) || std::filesystem::is_empty(cardDir, ec))
            return;
        const std::filesystem::path root = exeDir() / "backups";
        const std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_s(&tm, &t);
        char stamp[32];
        std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
        const std::string prefix = cardDir.filename().string() + "-";
        std::filesystem::create_directories(root, ec);
        // create_directory is the check: it fails when the folder already exists, so two starts never share one.
        std::filesystem::path dest = root / (prefix + stamp);
        for (int i = 2; !std::filesystem::create_directory(dest, ec) && i < 100; ++i)
            dest = root / (prefix + stamp + "-" + std::to_string(i));
        std::filesystem::copy(cardDir, dest, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
        std::cout << "[player] memory card backup " << (ec ? "FAILED (" + ec.message() + ")" : "to " + dest.string()) << std::endl;
        // Keep the newest five of this card (names sort by date).
        std::vector<std::filesystem::path> old;
        for (const auto &e : std::filesystem::directory_iterator(root, ec))
            if (e.is_directory() && e.path().filename().string().rfind(prefix, 0) == 0)
                old.push_back(e.path());
        std::sort(old.begin(), old.end());
        for (size_t i = 0; i + 5 < old.size(); ++i)
            std::filesystem::remove_all(old[i], ec);
    }
}
