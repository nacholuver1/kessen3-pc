// See upscaler.h. The download, unpack and process code is Kessen II PC's app/ai_hud.cpp (GPL-3.0), after Crimson Skies
// PC's src/common/ai_movies.cpp (MIT, same author team).
#include "upscaler.h"
#include "portable_fetch.h"
#include "settings.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <vector>
#include <windows.h>

#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace kessen2
{
    namespace
    {
        // Real-ESRGAN ncnn Vulkan v0.2.5.0 (program MIT; ncnn BSD-3-Clause; models BSD-3-Clause). The hash is our own pin of
        // the release asset (GitHub shows none for it), the same file our other projects pin.
        constexpr const char *kUrl =
            "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip";
        constexpr const char *kSha256 = "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d";

        fs::path toolDir() { return exeDir() / "tools" / "realesrgan"; }

        // Every file a run loads, as it is in that zip: a changed or damaged one is never run, the folder is fetched again.
        constexpr const char *kFiles[][2] = {
            {"realesrgan-ncnn-vulkan.exe", "07e49f7cbb4ede01ae4dd4c399d3a7e5846e3d2085c3128eff881e55cb7b1a0c"},
            {"vcomp140.dll", "8f72ef2e483465444b2059fc6744d6cb22cd8d8a27f6fa56befd2a42dcd0f78b"},
            {"models/realesrgan-x4plus.param", "35330ececcea33b6c397a72548e788d5d53becee4734c50b7fada36e89f10a86"},
            {"models/realesrgan-x4plus.bin", "713ee713b0353afaa27976f0563a64a5043bd70b9bd8936c2e26e25ebcdbcddf"},
            {"models/realesr-animevideov3-x2.param", "b88ff4f00ebf019a7fdac17fdd45a7fd3665d37509efc5baf2e4da2e24420a04"},
            {"models/realesr-animevideov3-x2.bin", "548a36f9c3f4ab8da56cd3b13badf23968bee207b396dad14d04b830e5f2ab2d"},
            {"models/realesr-animevideov3-x4.param", "850a248e7c14c27e5bd8cf7265113a9441036a7db63963bb8aa5169d788a435e"},
            {"models/realesr-animevideov3-x4.bin", "548a36f9c3f4ab8da56cd3b13badf23968bee207b396dad14d04b830e5f2ab2d"},
        };

        bool complete(const fs::path &dir)
        {
            for (const auto &f : kFiles)
                if (fileSha256(dir / f[0]) != f[1]) // empty when it is missing or cannot be read
                    return false;
            return true;
        }
    }

    bool upscalerGet(std::string &why)
    {
        why.clear();
        // Both making steps may run at once and share the folder: one installs, the other waits and then finds it whole.
        // (A step that is stopped while installing leaves the mutex abandoned, which the next wait takes over.)
        struct Lock
        {
            HANDLE h = CreateMutexW(nullptr, FALSE, L"Global\\Kessen3-realesrgan-install");
            bool held = false;
            Lock()
            {
                const DWORD w = h ? WaitForSingleObject(h, INFINITE) : WAIT_FAILED;
                held = w == WAIT_OBJECT_0 || w == WAIT_ABANDONED;
            }
            ~Lock() { if (held) ReleaseMutex(h); if (h) CloseHandle(h); }
        } lock;
        if (!lock.held)
        {
            why = "Could not get ready to install Real-ESRGAN. Close Kessen III and try again.";
            return false;
        }
        if (complete(toolDir()))
            return true;
        // Unpacked beside the real folder and renamed into place whole: a stopped run leaves nothing that looks installed.
        std::error_code ec;
        const std::wstring own = L"realesrgan." + std::to_wstring(GetCurrentProcessId());
        const fs::path tools = toolDir().parent_path(), zip = tools / (own + L".zip"), part = tools / (own + L".part");
        fs::create_directories(tools, ec);
        // What a stopped install left under another process's name; nobody else is installing while we hold the lock.
        std::vector<fs::path> leftovers;
        for (fs::directory_iterator it(tools, ec), end; !ec && it != end; it.increment(ec))
        {
            const std::wstring ext = it->path().extension().wstring();
            // Only our own form, realesrgan.<process id>.zip or .part: whatever else is there is not ours to delete.
            const std::wstring id = it->path().stem().extension().wstring();
            const bool numbered = id.size() > 1 && id.find_first_not_of(L"0123456789", 1) == std::wstring::npos;
            if (it->path().stem().stem() == L"realesrgan" && numbered && (ext == L".zip" || ext == L".part"))
                leftovers.push_back(it->path());
        }
        for (const fs::path &p : leftovers)
            fs::remove_all(p, ec);
        std::string err;
        FetchOptions fo;
        fo.maxBytes = 200ull << 20; // the real file is 45 MB
        if (!httpDownload(kUrl, zip, kSha256, err, fo))
            why = "Could not download Real-ESRGAN: " + err;
        else if (!unzipTo(zip, part, err, 1ull << 30, nullptr, 5 * 60 * 1000) || !complete(part))
            why = "Could not unpack Real-ESRGAN: " + (err.empty() ? std::string("files missing") : err);
        else
        {
            fs::remove_all(toolDir(), ec); // an incomplete one
            fs::rename(part, toolDir(), ec);
            if (!complete(toolDir()))
                why = "Could not put Real-ESRGAN into the tools folder.";
        }
        fs::remove(zip, ec);
        fs::remove_all(part, ec);
        return why.empty();
    }

    bool upscalerRun(const std::wstring &args)
    {
        return toolRun(toolDir() / "realesrgan-ncnn-vulkan.exe", args, toolDir());
    }

    bool toolRun(const fs::path &exe, const std::wstring &args, const fs::path &cwd)
    {
        // Whatever runs in this job ends with this program, however it ends.
        static const HANDLE job = []
        {
            HANDLE j = CreateJobObjectW(nullptr, nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
            li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (j && !SetInformationJobObject(j, JobObjectExtendedLimitInformation, &li, sizeof li))
            {
                CloseHandle(j);
                j = nullptr;
            }
            return j;
        }();
        std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        const HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = nul;
        si.hStdError = nul;
        PROCESS_INFORMATION pi{};
        const bool started = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                                            CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | CREATE_SUSPENDED, nullptr,
                                            cwd.wstring().c_str(), &si, &pi);
        if (nul != INVALID_HANDLE_VALUE)
            CloseHandle(nul);
        if (!started)
            return false;
        DWORD code = 1;
        if (job && AssignProcessToJobObject(job, pi.hProcess) && ResumeThread(pi.hThread) != DWORD(-1))
        {
            WaitForSingleObject(pi.hProcess, INFINITE);
            GetExitCodeProcess(pi.hProcess, &code);
        }
        else
            TerminateProcess(pi.hProcess, 1); // still suspended: it never runs
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return code == 0;
    }
}
