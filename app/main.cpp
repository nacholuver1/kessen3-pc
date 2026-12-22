// Kessen III PC: entry point, stage 1 (first boot). Test-run path only: the disc image and the boot ELF are given
// on the command line, the game code is game\code\k3_game.dll (built by tools/build_game_clang.py). No launcher,
// updater, first-start build, HD packs or AI features yet (docs/port-stage1.md lists what was left out).
// Adapted from Kessen I's and Kessen II's main.cpp.
//
//   kessen3 --iso <disc.iso> [--elf <SLUS_211.19>] [--seconds N] [--no-idle-skip] [--no-host-catchup]
//           [--probe LIST] [--vu1 microvu|pcsx2interp|interp] [--gs pcsx2|cpu (default pcsx2)] [--spu2 toolkit|pcsx2]
//           [--input SCRIPT] [--record FILE] [--replay FILE] [--shots-dir DIR [--shot-every N]] [--selftest]
//
// --selftest calls recompiled game library functions on the host and compares bound handlers with the game's own
// copies (app/selftest.cpp, app/hle_audit.cpp); it exits before the game starts.
#include "game_code.h"
#include "ps2_runtime.h"

#include "ee_sampler.h"
#include "gs_pcsx2.h"
#include "input_record.h"
#include "input_script.h"
#include "kessen2_overrides.h"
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
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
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
        std::filesystem::path elf = "game/disc/SLUS_211.19";
        int seconds = 0;
        bool idleSkip = true;
        bool hostCatchUp = true;
        bool selfTest = false;
        kessen2::Vu1Engine vu1 = kessen2::Vu1Engine::MicroVU;
        kessen2::GsRenderer gs = kessen2::GsRenderer::Pcsx2;
        kessen2::Spu2Engine spu2 = kessen2::Spu2Engine::Toolkit;
        std::string shotsDir;
        int shotEvery = 10;
        bool replay = false;
    };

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
            if (a == "--no-idle-skip")
                opt.idleSkip = false;
            else if (a == "--no-host-catchup")
                opt.hostCatchUp = false;
            else if (a == "--selftest")
                opt.selfTest = true;
            else if (a == "--iso" || a == "--elf" || a == "--seconds" || a == "--shots-dir" || a == "--shot-every" || a == "--probe" ||
                     a == "--input" || a == "--record" || a == "--replay" || a == "--vu1" || a == "--gs" || a == "--spu2")
            {
                const char *v = next();
                if (!v)
                {
                    std::cerr << "[kessen3] missing value for " << a << "\n";
                    return false;
                }
                if (a == "--iso")
                    opt.iso = wide.path(i, v);
                else if (a == "--elf")
                    opt.elf = wide.path(i, v);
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
                          << "\nusage: kessen3 --iso <disc.iso> [--elf <SLUS_211.19>] [--seconds N] [--no-idle-skip] [--no-host-catchup] [--probe LIST] "
                             "[--vu1 microvu|pcsx2interp|interp] [--gs pcsx2|cpu] [--spu2 toolkit|pcsx2] [--input SCRIPT] [--record FILE] [--replay FILE] "
                             "[--shots-dir <folder> [--shot-every N]] [--selftest]\n";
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

int main(int argc, char *argv[])
{
    Options opt;
    if (!parseArgs(argc, argv, opt))
        return 2;
    const auto u8 = [](const std::filesystem::path &p)
    {
        const auto t = p.u8string();
        return std::string(t.begin(), t.end());
    };
    std::error_code ec;
    kessen2::wide2d::setEnabled(false); // 2D narrowing is not part of stage 1

    if (opt.iso.empty() || !std::filesystem::is_regular_file(opt.iso, ec) || !std::filesystem::is_regular_file(opt.elf, ec))
    {
        std::cerr << "[kessen3] need the disc image (" << u8(opt.iso) << ") and the boot ELF (" << u8(opt.elf) << ")\n";
        return 2;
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
    _putenv_s("K2_GS_HD_TEXTURES", "0");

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
        kessen2::installSpu2(opt.spu2); // before the runtime exists: its IOP emulator looks for the host SPU2 when it starts
        {
            std::string gameCodeError;
            if (!kessen2::loadGameCode(gameCodeError))
            {
                std::cerr << "[kessen3] " << gameCodeError << std::endl;
                return 1;
            }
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
        if (!runtime.loadELF(elfNarrow))
        {
            std::cerr << "[kessen3] could not load " << opt.elf.string() << "\n";
            return 1;
        }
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
    std::_Exit(0);
}
