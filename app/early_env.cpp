// Runs before every other static initializer (init_seg(compiler)): the timing code in the runtime and the IOP
// library reads PS2X_PERF_LOG once, at program load, so the Diagnostics setting in kessen3.ini has to be applied to the
// environment before they start (2026-12-01: applying it in main() came too late and the log had no timing lines).
#pragma init_seg(compiler)

#include <windows.h>
#include <shellapi.h>

#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <string>

namespace
{
    struct EarlyEnv
    {
        EarlyEnv()
        {
            if (std::getenv("PS2X_PERF_LOG"))
                return;
            int argc = 0; // whole arguments only: a path may contain these words
            if (LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc))
            {
                bool test = false;
                for (int a = 1; a < argc; ++a)
                    for (const wchar_t *flag : {L"--seconds", L"--input", L"--replay", L"--selftest"})
                        test |= std::wcscmp(argv[a], flag) == 0;
                LocalFree(argv);
                if (test) // test runs ignore the ini (main.cpp)
                    return;
            }
            wchar_t path[MAX_PATH * 2];
            const DWORD n = GetModuleFileNameW(nullptr, path, DWORD(sizeof(path) / sizeof(path[0])));
            if (n == 0 || n >= sizeof(path) / sizeof(path[0]))
                return;
            std::wstring ini(path, n);
            const size_t slash = ini.find_last_of(L"\\/");
            if (slash == std::wstring::npos)
                return;
            ini.resize(slash + 1);
            ini += L"kessen3.ini";
            std::ifstream in(ini);
            // As loadSettings reads it: the exact key, the last good value wins.
            auto trim = [](const std::string &t)
            {
                const size_t a = t.find_first_not_of(" \t\r");
                return a == std::string::npos ? std::string() : t.substr(a, t.find_last_not_of(" \t\r") - a + 1);
            };
            std::string line;
            bool on = false, first = true;
            while (std::getline(in, line))
            {
                if (first && line.compare(0, 3, "\xEF\xBB\xBF") == 0)
                    line.erase(0, 3);
                first = false;
                const size_t eq = line.find('=');
                if (eq == std::string::npos || trim(line.substr(0, eq)) != "diagnostics")
                    continue;
                std::string v = line.substr(eq + 1);
                for (size_t h = v.find('#'); h != std::string::npos; h = v.find('#', h + 1))
                    if (h > 0 && (v[h - 1] == ' ' || v[h - 1] == '\t'))
                    {
                        v.resize(h);
                        break;
                    }
                v = trim(v);
                if (v == "on" || v == "true" || v == "1" || v == "yes")
                    on = true;
                else if (v == "off" || v == "false" || v == "0" || v == "no")
                    on = false;
            }
            if (on)
                _putenv_s("PS2X_PERF_LOG", "1");
        }
    } g_earlyEnv;
}
