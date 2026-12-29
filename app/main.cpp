// Kessen III PC: entry point. A normal start needs only the player's disc image: it is found (or picked), the boot
// program and drivers are copied out of it into game\disc, and in an unpacked release (compiler\ present) the game
// code is built into game\code on the first start (app/first_start_build.cpp). A developer build uses the DLL made by
// tools/build_game_clang.py. A normal start opens the launcher (app/launcher.cpp) first.
// No updater yet (docs/port-stage1.md lists what was left out).
// Adapted from Kessen I's and Kessen II's main.cpp.
//
//   kessen3 [--iso <disc.iso>] [--elf <SLUS_211.19>] [--seconds N] [--no-idle-skip] [--no-host-catchup]
//           [--probe LIST] [--vu1 microvu|pcsx2interp|interp] [--gs pcsx2|cpu (default pcsx2)] [--spu2 toolkit|pcsx2]
//           [--input SCRIPT] [--record FILE] [--replay FILE] [--shots-dir DIR [--shot-every N]] [--selftest]
//           [--launcher | --no-launcher]     (test runs never show the launcher, whatever these or the file say)
//           [--<setting> VALUE]  (kSettingFlags below; this run only)
//   kessen3 --build-game-code --iso <disc.iso>    builds game\code from the disc (release folders only), then exits
//   kessen3 --make-hd-textures --iso <disc.iso>   makes the sharper textures (app/hd_textures.h), then exits; the game does not start
//   kessen3 --make-ai-movies --iso <disc.iso>     the same for the sharper movies (app/ai_movies.h)
//
// A normal run reads kessen3.ini beside the exe. Test runs (--seconds, --input, --replay, --selftest) ignore it.
//
// --selftest calls recompiled game library functions on the host and compares bound handlers with the game's own
// copies (app/selftest.cpp, app/hle_audit.cpp); it exits before the game starts.
#include "game_code.h"
#include "ps2_runtime.h"

#include "async_log.h"
#include "boot_elf.h"
#include "card_import.h"
#include "disc_finder.h"
#include "first_start_build.h"
#include "updater.h"
#include "ee_sampler.h"
#include "gs_pcsx2.h"
#include "ai_movies.h"
#include "hd_textures.h"
#include "input_record.h"
#include "input_script.h"
#include "kessen2_overrides.h"
#include "launcher.h"
#include "perf_split.h"
#include "player.h"
#include "probes.h"
#include "runtime/ee_scheduler.h"
#include "screenshots.h"
#include "selftest.h"
#include "settings.h"
#include "spu2_pcsx2.h"
#include "sysinfo.h"
#include "vu1_microvu.h"
#include "wide2d.h"
#include "win_platform.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

uint64_t ps2xIopEeCyclesGiven() noexcept; // fork: ps2_runtime.cpp (diagnostics)

namespace
{
    struct Options
    {
        std::filesystem::path iso;
        std::filesystem::path elf; // empty: <program folder>/game/disc, filled from the disc image
        bool buildGameCode = false;
        int seconds = 0;
        bool idleSkip = true;
        bool hostCatchUp = true;
        bool selfTest = false;
        bool makeAiMovies = false;
        bool makeHdTextures = false;
        kessen2::Vu1Engine vu1 = kessen2::Vu1Engine::MicroVU;
        kessen2::GsRenderer gs = kessen2::GsRenderer::Pcsx2;
        kessen2::Spu2Engine spu2 = kessen2::Spu2Engine::Toolkit;
        std::string shotsDir;
        int shotEvery = 10;
        bool replay = false;
        bool spu2Set = false;
        int launcher = -1; // -1 as the settings say, 0 --no-launcher, 1 --launcher
        std::vector<std::string> overrides; // "name = value" lines, on top of kessen3.ini
        std::filesystem::path importCard;   // --import-card FILE: a PS2 card image or PSU into mc0, then exit
        bool overwriteSave = false;         // --overwrite: with --import-card, replace a save already there
    };

    // Command-line forms of the ini settings that work in Kessen III.
    const char *const kSettingFlags[] = {
        "--display", "--resolution", "--internal-resolution", "--renderer", "--anti-aliasing", "--texture-filtering",
        "--anisotropic-filtering", "--edge-aa", "--sharpening", "--volume", "--sound-engine", "--vsync", "--fps-counter",
        "--present-new-only", "--rumble", "--ee-loop-cycles", "--aspect", "--wide-2d", "--hd-textures", "--ai-movies", "--movies",
        "--tv-look", "--picture-scaling", "--brightness", "--contrast", "--saturation", "--battle-detail", "--soft-shadows", "--view-distance", "--check-updates"};

    struct WideArgs
    {
        std::vector<std::filesystem::path> v;
        explicit WideArgs(int argc)
        {
#ifdef _WIN32
            int n = 0;
            if (wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n))
            {
                if (n == argc)
                    for (int k = 0; k < n; ++k)
                        v.emplace_back(std::wstring(w[k]));
                LocalFree(w);
            }
#endif
        }
        std::filesystem::path path(int i, const char *narrow) const
        {
            return (i >= 0 && i < static_cast<int>(v.size())) ? v[i] : std::filesystem::path(narrow);
        }
    };

    bool parseCount(const char *v, long max, int &out)
    {
        char *end = nullptr;
        const long s = std::strtol(v, &end, 10);
        if (end == v || *end != '\0' || s <= 0 || s > max)
            return false;
        out = static_cast<int>(s);
        return true;
    }

    bool parseArgs(int argc, char *argv[], Options &opt)
    {
        const WideArgs wide(argc);
        for (int i = 1; i < argc; ++i)
        {
            const std::string a = argv[i];
            auto next = [&]() -> const char * { return (i + 1 < argc) ? argv[++i] : nullptr; };
            if (std::find(std::begin(kSettingFlags), std::end(kSettingFlags), a) != std::end(kSettingFlags))
            {
                const char *v = next();
                std::string name = a.substr(2);
                std::replace(name.begin(), name.end(), '-', '_');
                const std::string line = name + " = " + (v ? v : "");
                // Accepted if the settings file would then say exactly this (a bad value leaves the default).
                const std::string text = kessen2::settingsText(kessen2::loadSettings(false, {line}));
                if (!v || (text.find("\n" + line + " ") == std::string::npos && text.find("\n" + line + "\n") == std::string::npos))
                {
                    std::cerr << "[kessen3] " << a << ": missing or bad value (see the comments in kessen3.ini)\n";
                    return false;
                }
                opt.overrides.push_back(line);
            }
            else if (a == "--no-idle-skip")
                opt.idleSkip = false;
            else if (a == "--no-host-catchup")
                opt.hostCatchUp = false;
            else if (a == "--selftest")
                opt.selfTest = true;
            else if (a == "--launcher" || a == "--no-launcher")
                opt.launcher = a == "--launcher" ? 1 : 0;
            else if (a == "--no-update-check")
                opt.overrides.push_back("check_updates = off");
            else if (a == "--overwrite")
                opt.overwriteSave = true;
            else if (a == "--build-game-code")
                opt.buildGameCode = true;
            else if (a == "--make-ai-movies")
                opt.makeAiMovies = true;
            else if (a == "--make-hd-textures")
                opt.makeHdTextures = true;
            else if (a == "--iso" || a == "--elf" || a == "--seconds" || a == "--shots-dir" || a == "--shot-every" || a == "--probe" ||
                     a == "--input" || a == "--record" || a == "--replay" || a == "--import-card" || a == "--vu1" || a == "--gs" || a == "--spu2")
            {
                const char *v = next();
                if (!v)
                {
                    std::cerr << "[kessen3] missing value for " << a << "\n";
                    return false;
                }
                if (a == "--iso")
                    opt.iso = wide.path(i, v);
                else if (a == "--import-card")
                    opt.importCard = wide.path(i, v);
                else if (a == "--elf")
                {
                    opt.elf = wide.path(i, v);
                    if (opt.elf.empty()) // not the same as no --elf: --import-card would write the default card
                    {
                        std::cerr << "[kessen3] --elf: empty path" << std::endl;
                        return false;
                    }
                }
                else if (a == "--shots-dir")
                    opt.shotsDir = v;
                else if (a == "--input")
                {
                    if (!kessen2::parseInputScript(v))
                    {
                        std::cerr << "[kessen3] --input: bad script (expected e.g. \"8:cross 20:start 25:cross*10\")" << std::endl;
                        return false;
                    }
                }
                else if (a == "--record")
                {
                    if (!kessen2::openInputRecording(v))
                    {
                        std::cerr << "[kessen3] --record: cannot write " << v << std::endl;
                        return false;
                    }
                }
                else if (a == "--replay")
                {
                    opt.replay = true;
                    if (!kessen2::loadInputReplay(v))
                    {
                        std::cerr << "[kessen3] --replay: cannot read " << v << " (missing, empty or malformed)" << std::endl;
                        return false;
                    }
                }
                else if (a == "--vu1")
                {
                    if (!kessen2::parseVu1Engine(v, opt.vu1))
                    {
                        std::cerr << "[kessen3] --vu1 takes microvu, pcsx2interp or interp" << std::endl;
                        return false;
                    }
                }
                else if (a == "--gs")
                {
                    if (!kessen2::parseGsRenderer(v, opt.gs))
                    {
                        std::cerr << "[kessen3] --gs takes cpu or pcsx2" << std::endl;
                        return false;
                    }
                }
                else if (a == "--spu2")
                {
                    opt.spu2Set = true;
                    if (!kessen2::parseSpu2Engine(v, opt.spu2))
                    {
                        std::cerr << "[kessen3] --spu2 takes toolkit or pcsx2" << std::endl;
                        return false;
                    }
                }
                else if (a == "--probe")
                {
                    if (!kessen2::requestProbes(v))
                    {
                        std::cerr << "[kessen3] --probe needs up to 16 hex addresses separated by commas" << std::endl;
                        return false;
                    }
                }
                else if (!parseCount(v, 86400, a == "--seconds" ? opt.seconds : opt.shotEvery))
                {
                    std::cerr << "[kessen3] " << a << " needs a whole number from 1 to 86400\n";
                    return false;
                }
            }
            else
            {
                std::cerr << "[kessen3] unknown argument " << a
                          << "\nusage: kessen3 [--iso <disc.iso>] [--elf <SLUS_211.19>] [--seconds N] [--no-idle-skip] [--no-host-catchup] [--probe LIST] "
                             "[--vu1 microvu|pcsx2interp|interp] [--gs pcsx2|cpu] [--spu2 toolkit|pcsx2] [--input SCRIPT] [--record FILE] [--replay FILE] "
                             "[--shots-dir <folder> [--shot-every N]] [--selftest] [--launcher|--no-launcher] | --build-game-code --iso <disc.iso> | --make-hd-textures --iso <disc.iso> | --make-ai-movies --iso <disc.iso>\nsettings for this run:";
                for (const char *f : kSettingFlags)
                    std::cerr << " " << f;
                std::cerr << "\n(--wide-2d is not working yet on this game)\n";
                return false;
            }
        }
        return true;
    }
}

// One line with every guest thread (where it is and what it waits on) and every semaphore.
static void dumpThreads(PS2Runtime &runtime)
{
    const EeKernelSnapshot s = runtime.eeScheduler().snapshot();
    static uint64_t lastVsync = 0;
    static auto lastTime = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::chrono::duration<double>(now - lastTime).count();
    const uint64_t vsync = runtime.eeScheduler().currentVSyncTick();
    std::ostringstream o;
    if (dt > 0.5)
        o << "[kessen3] rate vblank/s=" << (vsync - lastVsync) / dt << " vsync=" << vsync << " game_time=" << vsync / 59.94 << "\n";
    lastVsync = vsync;
    lastTime = now;
    o << "[kessen3] threads running=" << s.runningThreadId;
    for (const EeThreadSnapshot &t : s.threads)
    {
        o << " | id=" << std::dec << t.id << std::hex << " pc=0x" << t.pc << " ra=0x" << t.ra << " entry=0x" << t.entry << std::dec
          << " status=" << static_cast<int>(t.status) << " wait=" << static_cast<int>(t.waitReason) << ":" << t.waitId
          << " prio=" << t.currentPriority;
    }
    o << " | sema(id=count/max,waiters):";
    for (const EeSemaphoreSnapshot &m : s.semaphores)
        o << " " << m.id << "=" << m.count << "/" << m.maxCount << "," << m.waiters;
    // PS2X_WATCH=0xADDR[,0xADDR...]: guest RAM words printed with each thread line.
    static const std::vector<uint32_t> watch = []
    {
        std::vector<uint32_t> list;
        if (const char *v = std::getenv("PS2X_WATCH"))
        {
            std::string text(v);
            size_t pos = 0;
            while (pos < text.size())
            {
                const size_t end = text.find(',', pos);
                list.push_back(static_cast<uint32_t>(std::stoul(text.substr(pos, end - pos), nullptr, 16)));
                if (end == std::string::npos)
                    break;
                pos = end + 1;
            }
        }
        return list;
    }();
    if (!watch.empty())
    {
        const uint8_t *ram = runtime.memory().getRDRAM();
        o << "\n[kessen3] watch iop_s=" << static_cast<double>(ps2xIopEeCyclesGiven()) / 294912000.0;
        for (const uint32_t address : watch)
        {
            uint32_t value = 0;
            std::memcpy(&value, ram + (address & (PS2_RAM_SIZE - 1u) & ~3u), 4);
            o << " 0x" << std::hex << address << "=0x" << value << std::dec;
        }
    }
    std::cout << o.str() << std::endl;
}

namespace
{
    std::string utf8Of(const std::filesystem::path &p)
    {
        const auto t = p.u8string();
        return std::string(t.begin(), t.end());
    }

    // A start that cannot go on: said on stderr, kept in logs\start-error.txt, and in a message box for a player
    // (who would otherwise see a window flash and nothing else).
    int startFailed(const std::string &why, bool box, int code = 2)
    {
        std::cerr << "[kessen3] " << why << std::endl;
        std::error_code ec;
        std::filesystem::create_directories(kessen2::exeDir() / "logs", ec);
        if (std::ofstream f(kessen2::exeDir() / "logs" / "start-error.txt", std::ios::trunc); f)
            f << why << "\n";
        if (box)
            kessen2::showMessage("Kessen III PC could not start:\n\n" + why, true);
        return code;
    }

    // The drivers the game loads from the disc; without any of them it stops at once with nothing on screen.
    constexpr const char *kModules[] = {"SIO2MAN.IRX", "PADMAN.IRX", "MCMAN.IRX", "MCSERV.IRX", "CDVDSTM.IRX",
                                        "LIBSD.IRX", "SDHD.IRX", "KOEISND.IRX"};

    // The boot program, SYSTEM.CNF and the MODULES folder (the console's drivers, which the game loads at start) from
    // the disc image into <program folder>\game\disc. Done at every start: they are a few small files, and a saved copy
    // could be from another image or cut short.
    bool prepareDiscFiles(const std::filesystem::path &iso, const std::filesystem::path &dest, std::string &error)
    {
        // The last start's drivers go first, so one that this image lacks is reported, not silently reused.
        std::error_code ec;
        for (const char *module : kModules)
        {
            std::filesystem::remove(dest.parent_path() / "MODULES" / module, ec);
            if (ec)
                return error = std::string("cannot replace game\\disc\\MODULES\\") + module + ": " + ec.message(), false;
        }
        std::string warning;
        if (!kessen2::extractBootElf(iso, dest, error, warning))
            return false;
        std::cout << "[kessen3] boot program and drivers read from the disc image" << std::endl;
        if (!warning.empty())
            std::cout << "[kessen3] WARNING: " << warning << std::endl;
        return true;
    }
    // The memory card folder the game run with this --elf (empty: none) uses: mc0 beside its boot ELF.
    std::filesystem::path cardFolder(const std::filesystem::path &elf)
    {
        return (elf.empty() ? kessen2::exeDir() / "game" / "disc" : std::filesystem::absolute(elf).parent_path()) / "mc0";
    }
}

int main(int argc, char *argv[])
{
    kessen2::asyncLogStart(); // before any output
    Options opt;
    if (!parseArgs(argc, argv, opt))
    {
        // A player's shortcut with a mistyped option would otherwise just do nothing.
        bool helper = false;
        for (int i = 1; i < argc; ++i)
            for (const char *h : {"--build-game-code", "--make-hd-textures", "--make-ai-movies", "--import-card", "--seconds", "--replay",
                                  "--selftest", "--input"})
                helper = helper || std::strcmp(argv[i], h) == 0;
        return startFailed("the command line is not valid", !helper && kessen2::playerInstall());
    }
    const auto u8 = [](const std::filesystem::path &p)
    {
        const auto t = p.u8string();
        return std::string(t.begin(), t.end());
    };
    std::error_code ec;
    kessen2::wide2d::setEnabled(false); // until the settings are read

    if (!opt.importCard.empty()) // needs no disc: mc0 beside the boot ELF, a verified backup before any overwrite
    {
        kessen2::ImportOptions io;
        io.overwrite = opt.overwriteSave;
        io.backupRoot = kessen2::exeDir() / "backups";
        if (!opt.elf.empty() && !std::filesystem::is_regular_file(opt.elf, ec)) // never the default card by mistake
        {
            std::cout << "The save was not imported: --elf names no file." << std::endl;
            kessen2::asyncLogFinish();
            return 1;
        }
        const std::filesystem::path card = cardFolder(opt.elf);
        std::string message, error;
        const bool ok = kessen2::importCard(opt.importCard, card, io, message, error);
        std::cout << (ok ? message : "The save was not imported: " + error) << std::endl;
        std::cout.flush();
        kessen2::asyncLogFinish();
        return ok ? 0 : 1;
    }

    if (opt.makeAiMovies) // a step of its own, as the textures below
    {
        int rc = 1;
        try
        {
            rc = kessen2::aiMoviesMake(opt.iso);
        }
        catch (const std::exception &e)
        {
            std::cout << "The sharper movies could not be made: " << e.what() << std::endl;
        }
        std::cout.flush();
        kessen2::asyncLogFinish();
        std::_Exit(rc);
    }

    if (opt.makeHdTextures) // a step of its own: no game, no window
    {
        int rc = 1;
        try
        {
            rc = kessen2::hdTexturesMake(opt.iso);
        }
        catch (const std::exception &e)
        {
            std::cout << "The sharper textures could not be made: " << e.what() << std::endl;
        }
        std::cout.flush();
        kessen2::asyncLogFinish();
        std::_Exit(rc);
    }

    const bool testRun = opt.seconds > 0 || opt.replay || opt.selfTest || kessen2::hasInputScript();
    const bool playerMode = !testRun && !opt.buildGameCode;
    // Where is the disc? As given, else (a normal start) the remembered path, beside the program, and last a file
    // picker whose choice is checked and remembered.
    if (opt.iso.empty() && playerMode)
    {
        std::filesystem::path found;
        std::string how, message;
        std::vector<std::string> notes;
        const bool ok = kessen2::findDisc(kessen2::readRememberedIso(), found, how, notes);
        for (const std::string &n : notes)
            std::cout << "[kessen3] " << n << std::endl;
        if (ok)
        {
            opt.iso = found;
            std::cout << "[kessen3] disc image (" << how << "): " << u8(found) << std::endl;
        }
        else if (kessen2::askForDisc(found, message))
        {
            opt.iso = found;
            kessen2::Settings chosen = kessen2::loadSettings();
            chosen.iso = u8(std::filesystem::absolute(found, ec));
            const bool saved = kessen2::saveSettings(chosen);
            std::cout << "[kessen3] disc image (chosen" << (saved ? ", remembered" : ", NOT remembered: kessen3.ini cannot be written")
                      << "): " << u8(found) << std::endl;
        }
        else
            return startFailed(message + " Put your US Kessen III disc image (.iso) beside kessen3.exe, or start it again "
                                         "and choose it.",
                               true);
    }
    if (opt.iso.empty() || !std::filesystem::is_regular_file(opt.iso, ec))
        return startFailed("the disc image was not found: " + u8(opt.iso), playerMode,
                           opt.buildGameCode ? kessen2::kBuildWrongDisc : 2);
    opt.iso = std::filesystem::absolute(opt.iso, ec);
    if (opt.buildGameCode)
    {
        // Checked even when the code is already built: the exit code must tell a wrong disc apart.
        if (std::string why; !kessen2::checkUsDisc(opt.iso, why))
            return startFailed("the disc image " + u8(opt.iso) + " cannot be used: " + why + ".", false,
                               kessen2::kBuildWrongDisc);
        if (!kessen2::playerInstall())
        {
            std::cout << "progress 1 This folder has no compiler\\: nothing to build" << std::endl;
            return 0;
        }
        const int rc = kessen2::buildGameCodeConsole(opt.iso);
        std::cout.flush();
        return rc;
    }
    if (playerMode)
    {
        std::string why;
        if (!kessen2::checkUsDisc(opt.iso, why))
            return startFailed("the disc image " + u8(opt.iso) + " cannot be used: " + why + ".", true);
    }
    if (opt.elf.empty())
    {
        opt.elf = kessen2::exeDir() / "game" / "disc" / "SLUS_211.19";
        std::string error;
        if (!prepareDiscFiles(opt.iso, opt.elf, error))
            return startFailed(error, playerMode);
    }
    if (!std::filesystem::is_regular_file(opt.elf, ec))
        return startFailed("the boot program was not found: " + u8(opt.elf), playerMode);
    // Without these the game stops at once with nothing on screen.
    for (const char *module : kModules)
        if (const auto size = std::filesystem::file_size(opt.elf.parent_path() / "MODULES" / module, ec); ec || size == 0)
            return startFailed(std::string("the disc's driver file MODULES\\") + module + " is missing beside " +
                                   u8(opt.elf) + ".",
                               playerMode);
    // Past the disc: a normal start writes its output to logs\kessen3.log (and closes its own console window).
    if (playerMode && kessen2::playerInstall() && kessen2::winStdoutIsConsole())
    {
        std::filesystem::create_directories(kessen2::exeDir() / "logs", ec);
        kessen2::winRedirectLog(kessen2::exeDir() / "logs" / "kessen3.log");
    }
    std::filesystem::remove(kessen2::exeDir() / "logs" / "start-error.txt", ec); // a stale reason would mislead
    if (playerMode)
        kessen2::logSystemInfo(); // the head of every bug report's log
    // A newer release on GitHub? Asked before the game code is built, so that an update is not built twice.
    // Releases only (a developer folder has no compiler\), and never in a test run.
    if (playerMode && kessen2::playerInstall())
    {
        kessen2::updaterCleanup();
        if (kessen2::updaterCheckAndApply(kessen2::loadSettings(false, opt.overrides).checkUpdates))
        {
            std::cout << "[kessen3] update: this start ends here" << std::endl;
            std::cout.flush();
            kessen2::asyncLogFinish();
            return 0;
        }
    }
    // First start (or a new version) of a release: build game\code from the disc.
    if (std::string why; kessen2::playerInstall() && !kessen2::gameCodeCurrent(why))
    {
        std::cout << "[kessen3] building the game code: " << why << std::endl;
        const int rc = testRun ? kessen2::buildGameCodeConsole(opt.iso) : kessen2::buildGameCodeWindow(opt.iso);
        if (rc != kessen2::kBuildOk)
        {
            std::cerr << "[kessen3] " << kessen2::buildGameCodeMessage(rc) << std::endl;
            std::cout.flush();
            kessen2::asyncLogFinish();
            return rc;
        }
    }
    // Every K2_FIG_* switch (Kessen II's interpolated pictures) is cleared: its figure layout is another game's.
    for (char **e = _environ; e && *e;)
    {
        if (std::strncmp(*e, "K2_FIG_", 7) == 0)
        {
            std::string name(*e, std::strchr(*e, '=') ? static_cast<size_t>(std::strchr(*e, '=') - *e) : std::strlen(*e));
            std::cout << "[kessen3] ignoring " << name << " (the interpolation layer is not used in stage 1)" << std::endl;
            _putenv_s(name.c_str(), "");
            e = _environ; // the block changed
            continue;
        }
        ++e;
    }

    // The launcher: a player's start only, never a test run. It edits the file's own settings; this run's command-line
    // overrides are applied afterwards, by the load below, and are never saved by it.
    std::vector<std::string> unsavedLines; // the launcher's choices, when the file could not take them
    if (playerMode && opt.launcher != 0)
    {
        kessen2::Settings saved = kessen2::loadSettings();
        bool unsaved = false;
        if ((opt.launcher == 1 || saved.launcher) &&
            !kessen2::runLauncher(saved, opt.iso, !opt.overrides.empty() || opt.spu2Set, unsaved, cardFolder(opt.elf)))
        {
            std::cout << "[kessen3] launcher: quit" << std::endl;
            std::cout.flush();
            kessen2::asyncLogFinish();
            return 0;
        }
        if (unsaved)
        {
            std::cout << "[kessen3] WARNING: the settings could not be saved; this run uses them as chosen" << std::endl;
            std::istringstream text(kessen2::settingsText(saved));
            for (std::string line; std::getline(text, line);)
                unsavedLines.push_back(line);
            unsavedLines.insert(unsavedLines.end(), opt.overrides.begin(), opt.overrides.end());
        }
    }

    kessen2::Settings s = unsavedLines.empty() ? kessen2::loadSettings(!testRun, opt.overrides)
                                               : kessen2::loadSettings(false, unsavedLines);
    // Kessen II's redrawn battle HUD is keyed to its textures: it stays off, whatever the file says.
    s.battleHud = "original";
    kessen2::activeSettings() = s;
    // Sharper textures: the setting alone decides, and only a pack made to the end is used.
    const bool hdMade = s.hdTextures && kessen2::hdTexturesMade();
    _putenv_s("K2_GS_HD_TEXTURES", hdMade ? "1" : "0");
    if (s.hdTextures)
        std::cout << "[kessen3] sharper textures: " << (hdMade ? "on" : "not made yet, so off (run kessen3 --make-hd-textures --iso <disc.iso> once)") << std::endl;
    if (s.aiMovies)
        std::cout << "[kessen3] sharper movies: " << (kessen2::aiMoviesCurrent() ? "on" : "not made yet, so off (run kessen3 --make-ai-movies --iso <disc.iso> once)") << std::endl;
    // Environment switches, set only for non-default values; a switch set by hand wins.
    const kessen2::Settings d = kessen2::defaultSettings();
    auto setEnv = [](bool changed, const char *name, const std::string &value)
    {
        if (changed && !std::getenv(name))
            _putenv_s(name, value.c_str());
    };
    setEnv(s.upscale != d.upscale, "K2_GS_UPSCALE", std::to_string(s.upscale));
    setEnv(s.renderer != d.renderer, "K2_GS_RENDERER", s.renderer);
    setEnv(s.antiAliasing != d.antiAliasing, "K2_GS_AA", s.antiAliasing);
    setEnv(s.textureFilter != d.textureFilter, "K2_GS_FILTER", s.textureFilter);
    setEnv(s.anisotropy != d.anisotropy, "K2_GS_ANISO", std::to_string(s.anisotropy));
    setEnv(s.edgeAA, "K2_GS_EDGEAA", "1");
    setEnv(s.battleDetail, "K3_BATTLE_DETAIL", "1"); // read when the game's overrides are installed
    setEnv(s.softShadows, "K3_SOFT_SHADOWS", "1");
    setEnv(s.viewDistance, "K3_VIEW_DISTANCE", "1");
    setEnv(s.cheatGold, "K3_CHEAT_GOLD", "1");
    setEnv(s.cheatGodMode, "K3_CHEAT_GOD_MODE", "1");
    setEnv(s.sharpening, "K2_GS_SHARPEN", "1");
    setEnv(s.presentNewOnly, "PS2X_PRESENT_NEW_ONLY", "1");
    setEnv(s.diagnostics, "PS2X_PERF_LOG", "1"); // early_env.cpp has already done this for the parts that read it at load
    setEnv(s.eeLoopCycles != d.eeLoopCycles, "PS2X_LOOP_CYCLES", std::to_string(s.eeLoopCycles));
    if (!opt.spu2Set && s.soundEngine == "pcsx2")
        opt.spu2 = kessen2::Spu2Engine::Pcsx2;
    // Widescreen: never narrower than the game's own 4:3 (also the default and every unknown value).
    const float aspect = std::max(4.0f / 3.0f, kessen2::effectiveAspect(s));
    const bool wide = aspect > 4.0f / 3.0f + 0.001f;
    // Flat 2D kept in shape at a wide aspect (setting wide_2d, off by default; docs/widescreen.md).
    kessen2::wide2d::setEnabled(wide && s.wide2d);
    // The window features (display mode, volume, F1/F12, ...): normal runs, and test runs that ask for a setting.
    if (!testRun || !opt.overrides.empty())
        kessen2::playerConfigure(wide ? aspect : 4.0f / 3.0f, !testRun);

    std::atomic<bool> done{false};
    std::thread watchdog;
    auto stopWatchdog = [&]()
    {
        done.store(true);
        if (watchdog.joinable())
            watchdog.join();
    };

    try
    {
        kessen2::setIdleSkip(opt.idleSkip);
        if (wide)
            kessen2::setAspect(aspect); // before initialize() (window shape) and loadELF (the projection override)
        kessen2::installSpu2(opt.spu2); // before the runtime exists: its IOP emulator looks for the host SPU2 when it starts
        {
            std::string gameCodeError;
            if (!kessen2::loadGameCode(gameCodeError))
                return startFailed(gameCodeError, playerMode, 1);
        }
        PS2Runtime runtime;
        struct JoinOnExit
        {
            std::function<void()> join;
            ~JoinOnExit() { join(); }
        } joinWatchdogFirst{stopWatchdog};
        if (!opt.shotsDir.empty())
        {
            std::filesystem::create_directories(opt.shotsDir);
            kessen2::configureScreenshots(std::filesystem::absolute(opt.shotsDir).generic_string(), opt.shotEvery);
        }
        if (!opt.shotsDir.empty() || kessen2::hasInputScript() || kessen2::playerActive())
        {
            runtime.setDebugUiCallbacks([](PS2Runtime &, void *) { kessen2::playerWindowInit(); },
                                        [](PS2Runtime &rt, void *)
                                        {
                                            // Game time (VBlanks at 59.94 Hz), not wall time.
                                            kessen2::applyInputScript(rt, static_cast<double>(rt.eeScheduler().currentVSyncTick()) / 59.94);
                                            kessen2::screenshotTick();
                                            kessen2::playerFrame(rt);
                                        },
                                        [](PS2Runtime &, void *) {}, nullptr);
        }
        kessen2::prepareVu1(opt.vu1); // before initialize(): the VU1 engine lends its memory to the runtime
        if (!runtime.initialize("Kessen III PC"))
        {
            std::cerr << "[kessen3] runtime initialisation failed\n";
            return 1;
        }
        // The runtime opens the ELF by a narrow name: a folder outside the ANSI code page goes by its 8.3 name.
        std::string elfNarrow = std::filesystem::absolute(opt.elf).string();
#ifdef _WIN32
        {
            const std::wstring wideName = std::filesystem::absolute(opt.elf).wstring();
            bool ascii = true;
            for (wchar_t c : wideName)
                ascii = ascii && c < 128;
            if (!ascii)
            {
                wchar_t sp[MAX_PATH * 4];
                const DWORD n = GetShortPathNameW(wideName.c_str(), sp, static_cast<DWORD>(sizeof(sp) / sizeof(sp[0])));
                if (n > 0 && n < sizeof(sp) / sizeof(sp[0]))
                {
                    std::string s;
                    for (DWORD k = 0; k < n && sp[k] < 128; ++k)
                        s += static_cast<char>(sp[k]);
                    if (s.size() == n)
                        elfNarrow = s;
                }
            }
        }
#endif
        if (!kessen2::markGameRunning(cardFolder(opt.elf)))
            return startFailed("the memory card could not be locked. If a save is being imported, start the game again when that has "
                               "finished; otherwise check that the game's folder can be written to.", playerMode);
        if (!runtime.loadELF(elfNarrow))
        {
            std::cerr << "[kessen3] could not load " << opt.elf.string() << "\n";
            return 1;
        }
        kessen2::widescreenFallback(); // the override installs inside loadELF, and only for the known code
        PS2Runtime::IoPaths paths = PS2Runtime::getIoPaths();
        paths.cdImage = std::filesystem::absolute(opt.iso);
        PS2Runtime::setIoPaths(paths);
        kessen2::installProbes(runtime);
        kessen2::installInputRecorder(runtime);
        if (opt.selfTest)
            return kessen2::runSelfTest(runtime);
        kessen2::installVu1(runtime);
        kessen2::installGs(runtime, opt.gs);
        // Joins the GS thread on every exit path (an exception after a successful install would otherwise leave it joinable).
        struct GsShutdownGuard { ~GsShutdownGuard() { kessen2::shutdownGs(); } } gsShutdownGuard;
        runtime.eeScheduler().setHostTimeCatchUp(opt.hostCatchUp);
        std::cout << "[kessen3] elf=" << u8(paths.elfPath) << " iso=" << u8(paths.cdImage) << std::endl;

        if (opt.seconds > 0)
        {
            watchdog = std::thread([&runtime, &done, s = opt.seconds]()
                                   {
                const auto begin = std::chrono::steady_clock::now();
                const auto until = begin + std::chrono::seconds(s);
                auto nextDump = begin + std::chrono::seconds(10);
                while (!done.load() && std::chrono::steady_clock::now() < until)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    if (!done.load() && std::chrono::steady_clock::now() >= nextDump)
                    {
                        nextDump += std::chrono::seconds(10);
                        dumpThreads(runtime);
                    }
                }
                if (done.load())
                    return;
                dumpThreads(runtime);
                std::cout << "[kessen3] --seconds " << s << " reached, stopping" << std::endl;
                runtime.requestStop();
                for (int i = 0; i < 150 && !done.load(); ++i)   // 15 s grace, then hard exit
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (!done.load())
                {
                    std::cout << "[kessen3] did not stop in time, exiting" << std::endl;
                    std::cout.flush();
                    kessen2::asyncLogFinish(); // _Exit runs no destructors
                    std::_Exit(3);
                } });
        }

        const auto started = std::chrono::steady_clock::now();
        kessen2::startPerfSplit(runtime);
        kessen2::startEeSampler(runtime);
        runtime.run();
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        kessen2::stopEeSampler();
        kessen2::stopPerfSplit();
        stopWatchdog();
        // PS2X_RAM_DUMP=<file>: write the 32 MB of EE RAM at exit (game data: local reading only).
        if (const char *dumpPath = std::getenv("PS2X_RAM_DUMP"); dumpPath && *dumpPath)
        {
            if (const uint8_t *ram = runtime.eeScheduler().rdram())
            {
                constexpr size_t kRamBytes = 32u * 1024u * 1024u;
                std::FILE *f = std::fopen(dumpPath, "wb");
                const bool written = f && std::fwrite(ram, 1, kRamBytes, f) == kRamBytes;
                const bool closed = f && std::fclose(f) == 0;
                std::cout << "[kessen3] RAM dump to " << dumpPath << (written && closed ? " written" : " FAILED") << std::endl;
            }
        }
        kessen2::shutdownVu1();
        kessen2::shutdownGs();
        const uint64_t vsyncs = runtime.eeScheduler().currentVSyncTick();
        const uint64_t eeCycles = runtime.eeScheduler().snapshot().eeCycle;
        std::cout << "[kessen3] stats seconds=" << elapsed << " vsync=" << vsyncs << " (" << vsyncs / elapsed << "/s) ee_cycles=" << eeCycles
                  << std::endl;
        kessen2::printProbeTotals();
        std::cout << kessen2::vu1Stats() << std::endl;
        std::cout << kessen2::gsStats() << std::endl;
        std::cout << kessen2::spu2Stats() << std::endl;
        kessen2::shutdownSpu2();
        kessen2::playerShutdown();
        kessen2::closeInputRecording();
        std::cout << "[kessen3] run ended" << std::endl;
    }
    catch (const std::exception &e)
    {
        stopWatchdog();
        std::cerr << "[kessen3] fatal exception: " << e.what() << std::endl;
        return 1;
    }
    catch (...)
    {
        stopWatchdog();
        std::cerr << "[kessen3] fatal exception: unknown" << std::endl;
        return 1;
    }
    std::cout.flush();
    std::cerr.flush();
    kessen2::asyncLogFinish(); // _Exit runs no destructors
    std::_Exit(0);
}
