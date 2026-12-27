// The player-side game-code build. One process, no Python: it does what the developer tools do, in the same order and
// with the same flags, so the player's DLL equals the developer's:
//   ps2_analyzer, then tools/py/make_recomp_config.py   -> the recompiler config
//   ps2_recomp                                          -> the game's code as C++
//   tools/build_game_clang.py --mode dll                -> unity batches, clang, lld-link, the PE check
// Keep each part in step with its tool. Inputs come from compiler\ next to the exe (tools/package-release.py
// assembles it): the recompiler, analyzer, clang, lld-link, clang's resource headers, the runtime include tree, the
// guest sources, the committed function rows, jump tables and overrides. Output: game\code\k3_game.dll and built.txt
// (written last). Adapted from Kessen II PC's app/first_start_build.cpp.
#include "first_start_build.h"

#include "boot_elf.h"
#include "game_code.h"
#include "settings.h"
#include "version.h"
#include "ps2_guest_context.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace kessen2
{
    namespace
    {
        constexpr int kBuiltFormat = 1;
        constexpr int kGuestAbi = 2; // PS2_GUEST_ABI_VERSION of the guest headers in compiler\include
        static_assert(kGuestAbi == PS2_GUEST_ABI_VERSION, "the player build's ABI line must follow the guest header");
        constexpr uint64_t kSector = 2048;
        constexpr size_t kBatch = 64;

        // ---------------------------------------------------------------- small helpers
        struct Fail
        {
            int code;
            std::string message;
        };

        uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
        uint16_t le16(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
        void put32(std::vector<uint8_t> &d, size_t at, uint32_t v)
        {
            d[at] = uint8_t(v);
            d[at + 1] = uint8_t(v >> 8);
            d[at + 2] = uint8_t(v >> 16);
            d[at + 3] = uint8_t(v >> 24);
        }

        std::string hex(const uint8_t *d, size_t n)
        {
            static const char *h = "0123456789abcdef";
            std::string s;
            for (size_t i = 0; i < n; ++i)
            {
                s += h[d[i] >> 4];
                s += h[d[i] & 15];
            }
            return s;
        }

        struct Sha256
        {
            BCRYPT_ALG_HANDLE alg = nullptr;
            BCRYPT_HASH_HANDLE h = nullptr;
            bool bad = false;
            Sha256()
            {
                if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0)
                    BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0);
            }
            ~Sha256()
            {
                if (h)
                    BCryptDestroyHash(h);
                if (alg)
                    BCryptCloseAlgorithmProvider(alg, 0);
            }
            void add(const void *p, size_t n)
            {
                if (h && n && BCryptHashData(h, PUCHAR(p), ULONG(n), 0) != 0)
                    bad = true;
            }
            std::string done()
            {
                UCHAR d[32];
                if (!h || bad || BCryptFinishHash(h, d, sizeof d, 0) != 0)
                    return {};
                return hex(d, 32);
            }
        };

        std::string sha256(const std::vector<uint8_t> &d)
        {
            Sha256 s;
            s.add(d.data(), d.size());
            return s.done();
        }

        std::string sha256File(const fs::path &p)
        {
            // stdio, not a stream: MSVC's streams report a read error as end of file, so a short read would hash part
            // of the file.
            FILE *f = nullptr;
            if (_wfopen_s(&f, p.c_str(), L"rb") != 0 || !f)
                return {};
            Sha256 s;
            std::vector<char> buf(1 << 20);
            size_t n;
            while ((n = std::fread(buf.data(), 1, buf.size(), f)) > 0)
                s.add(buf.data(), n);
            const bool bad = std::ferror(f) != 0;
            std::fclose(f);
            if (bad)
                return {};
            return s.done();
        }

        bool readAll(const fs::path &p, std::string &out)
        {
            std::ifstream f(p, std::ios::binary);
            if (!f)
                return false;
            out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
            return true;
        }

        bool readBytes(const fs::path &p, std::vector<uint8_t> &out)
        {
            std::ifstream f(p, std::ios::binary);
            if (!f)
                return false;
            out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
            return true;
        }

        bool writeAll(const fs::path &p, const void *data, size_t n)
        {
            std::ofstream o(p, std::ios::binary | std::ios::trunc);
            o.write(static_cast<const char *>(data), std::streamsize(n));
            o.close();
            return bool(o);
        }
        bool writeAll(const fs::path &p, const std::string &s) { return writeAll(p, s.data(), s.size()); }

        // Paths as UTF-8 (never the ANSI code page: an install folder may have any name).
        std::string u8(const fs::path &p)
        {
            const std::u8string s = p.u8string();
            return std::string(s.begin(), s.end());
        }

        // Forward slashes, UTF-8, as the Python tools write paths into #include lines.
        std::string fwd(const fs::path &p)
        {
            const std::u8string s = p.generic_u8string();
            return std::string(s.begin(), s.end());
        }

        std::wstring wide(const std::string &utf8)
        {
            if (utf8.empty())
                return {};
            const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
            std::wstring w(size_t(std::max(n, 0)), L'\0');
            if (n > 0)
                MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), w.data(), n);
            return w;
        }

        std::string hex8(uint32_t v, bool upper)
        {
            char b[16];
            std::snprintf(b, sizeof b, upper ? "%08X" : "%08x", v);
            return b;
        }

        // ---------------------------------------------------------------- minimal JSON (our own two files)
        struct Json
        {
            enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
            bool b = false;
            double n = 0;
            std::string s;
            std::vector<Json> a;
            std::vector<std::pair<std::string, Json>> o;
            const Json *get(const std::string &k) const
            {
                for (auto &p : o)
                    if (p.first == k)
                        return &p.second;
                return nullptr;
            }
        };

        struct JsonParser
        {
            const std::string &t;
            size_t i = 0;
            bool ok = true;
            void ws()
            {
                while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i])))
                    ++i;
            }
            bool str(std::string &out)
            {
                if (i >= t.size() || t[i] != '"')
                    return false;
                ++i;
                while (i < t.size() && t[i] != '"')
                {
                    char c = t[i++];
                    if (c == '\\')
                    {
                        if (i >= t.size())
                            return false;
                        char e = t[i++];
                        switch (e)
                        {
                        case 'n': out += '\n'; break;
                        case 't': out += '\t'; break;
                        case 'r': out += '\r'; break;
                        case 'b': out += '\b'; break;
                        case 'f': out += '\f'; break;
                        case 'u':
                        {
                            if (i + 4 > t.size())
                                return false;
                            const unsigned v = std::stoul(t.substr(i, 4), nullptr, 16);
                            i += 4;
                            if (v < 0x80)
                                out += char(v);
                            else if (v < 0x800)
                            {
                                out += char(0xC0 | (v >> 6));
                                out += char(0x80 | (v & 0x3F));
                            }
                            else
                            {
                                out += char(0xE0 | (v >> 12));
                                out += char(0x80 | ((v >> 6) & 0x3F));
                                out += char(0x80 | (v & 0x3F));
                            }
                            break;
                        }
                        default: out += e;
                        }
                    }
                    else
                        out += c;
                }
                if (i >= t.size())
                    return false;
                ++i;
                return true;
            }
            Json value()
            {
                Json v;
                ws();
                if (i >= t.size())
                {
                    ok = false;
                    return v;
                }
                const char c = t[i];
                if (c == '{')
                {
                    v.kind = Json::Obj;
                    ++i;
                    ws();
                    if (i < t.size() && t[i] == '}')
                    {
                        ++i;
                        return v;
                    }
                    while (ok)
                    {
                        ws();
                        std::string k;
                        if (!str(k))
                        {
                            ok = false;
                            break;
                        }
                        ws();
                        if (i >= t.size() || t[i] != ':')
                        {
                            ok = false;
                            break;
                        }
                        ++i;
                        v.o.emplace_back(k, value());
                        ws();
                        if (i < t.size() && t[i] == ',')
                        {
                            ++i;
                            continue;
                        }
                        if (i < t.size() && t[i] == '}')
                        {
                            ++i;
                            break;
                        }
                        ok = false;
                    }
                }
                else if (c == '[')
                {
                    v.kind = Json::Arr;
                    ++i;
                    ws();
                    if (i < t.size() && t[i] == ']')
                    {
                        ++i;
                        return v;
                    }
                    while (ok)
                    {
                        v.a.push_back(value());
                        ws();
                        if (i < t.size() && t[i] == ',')
                        {
                            ++i;
                            continue;
                        }
                        if (i < t.size() && t[i] == ']')
                        {
                            ++i;
                            break;
                        }
                        ok = false;
                    }
                }
                else if (c == '"')
                {
                    v.kind = Json::Str;
                    ok = ok && str(v.s);
                }
                else if (t.compare(i, 4, "true") == 0)
                {
                    v.kind = Json::Bool;
                    v.b = true;
                    i += 4;
                }
                else if (t.compare(i, 5, "false") == 0)
                {
                    v.kind = Json::Bool;
                    i += 5;
                }
                else if (t.compare(i, 4, "null") == 0)
                    i += 4;
                else
                {
                    v.kind = Json::Num;
                    size_t used = 0;
                    try
                    {
                        v.n = std::stod(t.substr(i, 32), &used);
                    }
                    catch (...)
                    {
                        ok = false;
                    }
                    i += used;
                    if (!used)
                        ok = false;
                }
                return v;
            }
        };

        bool parseJson(const fs::path &p, Json &out)
        {
            std::string t;
            if (!readAll(p, t))
                return false;
            JsonParser jp{t};
            out = jp.value();
            jp.ws();
            return jp.ok && jp.i == t.size() && out.kind == Json::Obj;
        }

        // ---------------------------------------------------------------- the build's log and progress
        struct Reporter
        {
            std::function<void(double, const std::string &)> progress;
            std::ofstream log;
            std::mutex mu;
            void line(const std::string &s)
            {
                std::lock_guard<std::mutex> lock(mu);
                if (log)
                    log << s << '\n' << std::flush;
            }
            void step(double f, const std::string &text)
            {
                line("[progress " + std::to_string(f) + "] " + text);
                if (progress)
                    progress(std::clamp(f, 0.0, 1.0), text);
            }
        };

        // ---------------------------------------------------------------- child processes
        // Every child runs in one job object: Cancel, a failure or the end of this process ends them all.
        struct Job
        {
            HANDLE h = nullptr;
            bool ok = false; // a job that kills its processes when this one ends; no build without it
            Job()
            {
                h = CreateJobObjectW(nullptr, nullptr);
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
                li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                ok = h && SetInformationJobObject(h, JobObjectExtendedLimitInformation, &li, sizeof li);
            }
            ~Job()
            {
                if (h)
                    CloseHandle(h);
            }
        };

        std::wstring quoteArg(const std::wstring &a)
        {
            if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos)
                return a;
            std::wstring q = L"\"";
            size_t slashes = 0;
            for (wchar_t c : a)
            {
                if (c == L'\\')
                {
                    ++slashes;
                    continue;
                }
                if (c == L'"')
                    q.append(slashes * 2 + 1, L'\\');
                else
                    q.append(slashes, L'\\');
                slashes = 0;
                q += c;
            }
            q.append(slashes * 2, L'\\');
            q += L'"';
            return q;
        }

        // The environment for clang: without the variables that add include folders behind the flags' back
        // (build_game_clang.py CLANG_ENV).
        std::wstring clangEnvironment()
        {
            static const wchar_t *drop[] = {L"CPATH", L"C_INCLUDE_PATH", L"CPLUS_INCLUDE_PATH", L"OBJC_INCLUDE_PATH",
                                            L"INCLUDE", L"EXTERNAL_INCLUDE", L"CCC_OVERRIDE_OPTIONS", L"LINK", L"_LINK_"};
            std::wstring env;
            wchar_t *block = GetEnvironmentStringsW();
            for (const wchar_t *p = block; p && *p; p += wcslen(p) + 1)
            {
                std::wstring kv = p, key = kv.substr(0, kv.find(L'=', 1));
                for (wchar_t &c : key)
                    c = wchar_t(towupper(c));
                bool skip = false;
                for (const wchar_t *d : drop)
                    skip = skip || key == d;
                if (!skip)
                {
                    env += kv;
                    env += L'\0';
                }
            }
            if (block)
                FreeEnvironmentStringsW(block);
            env += L'\0';
            return env;
        }

        // Runs one program, its output into `log`, at below-normal priority, without a window. Returns its exit code,
        // or -1 when it could not start or was stopped.
        int run(Job &job, const std::vector<std::wstring> &args, const fs::path &cwd, const fs::path &log,
                const std::wstring *env, const std::atomic<bool> &stop)
        {
            std::wstring cmd;
            for (const auto &a : args)
                cmd += (cmd.empty() ? L"" : L" ") + quoteArg(a);
            SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
            HANDLE out = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS,
                                     FILE_ATTRIBUTE_NORMAL, nullptr);
            if (out == INVALID_HANDLE_VALUE)
                return -1;
            HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0,
                                     nullptr);
            // Only these two handles go to the child (several threads start children at once).
            HANDLE inherit[2] = {out, nul};
            // The child is in the job from its creation (Windows 10+), so it can never outlive this process.
            SIZE_T size = 0;
            InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
            std::vector<uint8_t> attrBuf(size);
            auto attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());
            HANDLE jobs[1] = {job.h};
            if (!InitializeProcThreadAttributeList(attrs, 2, 0, &size) ||
                !UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit,
                                           nul != INVALID_HANDLE_VALUE ? sizeof inherit : sizeof(HANDLE), nullptr,
                                           nullptr) ||
                !UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, jobs, sizeof jobs, nullptr, nullptr))
            {
                CloseHandle(out);
                if (nul != INVALID_HANDLE_VALUE)
                    CloseHandle(nul);
                return -1;
            }
            STARTUPINFOEXW si{};
            si.StartupInfo.cb = sizeof si;
            si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            si.StartupInfo.hStdInput = nul != INVALID_HANDLE_VALUE ? nul : nullptr;
            si.StartupInfo.hStdOutput = out;
            si.StartupInfo.hStdError = out;
            si.lpAttributeList = attrs;
            PROCESS_INFORMATION pi{};
            std::vector<wchar_t> line(cmd.begin(), cmd.end());
            line.push_back(0);
            const DWORD flags = CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT |
                                CREATE_UNICODE_ENVIRONMENT;
            const BOOL started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, flags,
                                                env ? const_cast<wchar_t *>(env->c_str()) : nullptr,
                                                cwd.empty() ? nullptr : cwd.c_str(), &si.StartupInfo, &pi);
            DeleteProcThreadAttributeList(attrs);
            CloseHandle(out);
            if (nul != INVALID_HANDLE_VALUE)
                CloseHandle(nul);
            if (!started)
                return -1;
            CloseHandle(pi.hThread);
            DWORD code = DWORD(-1);
            for (;;)
            {
                if (WaitForSingleObject(pi.hProcess, 200) == WAIT_OBJECT_0)
                {
                    GetExitCodeProcess(pi.hProcess, &code);
                    break;
                }
                if (stop)
                {
                    TerminateProcess(pi.hProcess, 1);
                    WaitForSingleObject(pi.hProcess, 5000);
                    code = DWORD(-1);
                    break;
                }
            }
            CloseHandle(pi.hProcess);
            return int(code);
        }

        // Runs `count` tasks on `jobs` threads; stops handing out work once `stop` is set. An exception in a task
        // stops the rest and is thrown again here, after every thread has been joined.
        void parallel(size_t count, unsigned jobs, std::atomic<bool> &stop, const std::function<void(size_t)> &task)
        {
            std::atomic<size_t> next{0};
            std::mutex mu;
            std::exception_ptr first;
            auto worker = [&]() {
                try
                {
                    for (size_t i; !stop && (i = next++) < count;)
                        task(i);
                }
                catch (...)
                {
                    std::lock_guard<std::mutex> lock(mu);
                    if (!first)
                        first = std::current_exception();
                    stop = true;
                }
            };
            std::vector<std::jthread> pool;
            try
            {
                for (unsigned t = 0; t < std::max(1u, jobs); ++t)
                    pool.emplace_back(worker);
            }
            catch (...)
            {
                stop = true; // the threads already started finish their task and are joined below
                pool.clear();
                throw;
            }
            pool.clear(); // joins
            if (first)
                std::rethrow_exception(first);
        }

        // ---------------------------------------------------------------- the disc
        struct IsoEntry
        {
            std::string name;
            bool dir = false;
            uint32_t lba = 0, size = 0, flags = 0;
        };

        bool isoRoot(std::ifstream &f, uint64_t &imageSize, std::vector<IsoEntry> &out)
        {
            uint8_t pvd[kSector];
            f.seekg(16 * kSector);
            if (!f.read(reinterpret_cast<char *>(pvd), sizeof pvd) || std::memcmp(pvd + 1, "CD001", 5) != 0)
                return false;
            f.seekg(0, std::ios::end);
            imageSize = uint64_t(f.tellg());
            const uint32_t lba = le32(pvd + 158), size = le32(pvd + 166);
            if (!lba || !size || size > (1u << 20) || uint64_t(lba) * kSector + size > imageSize)
                return false;
            std::vector<uint8_t> d(size);
            f.clear();
            f.seekg(uint64_t(lba) * kSector);
            if (!f.read(reinterpret_cast<char *>(d.data()), std::streamsize(size)))
                return false;
            for (size_t pos = 0; pos + 34 <= d.size();)
            {
                const uint8_t len = d[pos];
                if (!len)
                {
                    pos = (pos / kSector + 1) * kSector;
                    continue;
                }
                const uint8_t nameLen = d[pos + 32];
                if (len < 34 || pos + len > d.size() || 33u + nameLen > len)
                    return false;
                IsoEntry e;
                e.name.assign(reinterpret_cast<const char *>(&d[pos + 33]), nameLen);
                if (const size_t semi = e.name.find(';'); semi != std::string::npos)
                    e.name.erase(semi);
                e.lba = le32(&d[pos + 2]);
                e.size = le32(&d[pos + 10]);
                e.flags = d[pos + 25];
                e.dir = (e.flags & 2) != 0;
                if (uint64_t(e.lba) * kSector + e.size <= imageSize)
                    out.push_back(e);
                pos += len;
            }
            return true;
        }

        bool elfWord(const std::vector<uint8_t> &d, uint32_t address, uint32_t &word)
        {
            const uint32_t phoff = le32(&d[0x1C]);
            const uint16_t phentsize = le16(&d[0x2A]), phnum = le16(&d[0x2C]);
            for (uint32_t i = 0; i < phnum; ++i)
            {
                const size_t b = phoff + size_t(i) * phentsize;
                if (b + 20 > d.size())
                    return false;
                const uint32_t type = le32(&d[b]), off = le32(&d[b + 4]), vaddr = le32(&d[b + 8]),
                               filesz = le32(&d[b + 16]);
                if (type == 1 && vaddr <= address && address < vaddr + filesz)
                {
                    if (size_t(off) + (address - vaddr) + 4 > d.size())
                        return false;
                    word = le32(&d[off + address - vaddr]);
                    return true;
                }
            }
            return false;
        }

        // ---------------------------------------------------------------- the resident config
        // tools/py/make_recomp_config.py, step by step on lines (the analyzer writes one entry per line).
        struct Overrides
        {
            std::vector<std::pair<std::string, std::string>> skip, extraStubs, unbind;
            struct Patch
            {
                uint32_t address, original, value;
                std::string why;
            };
            std::vector<Patch> patches;
        };

        bool loadOverrides(const fs::path &p, Overrides &ov, std::string &err)
        {
            Json j;
            if (!parseJson(p, j))
                return err = "unreadable " + u8(p.filename()), false;
            const Json *fmt = j.get("format");
            if (!fmt || fmt->kind != Json::Num || fmt->n != 1)
                return err = "unknown overrides format", false;
            auto pairs = [&](const char *key, std::vector<std::pair<std::string, std::string>> &out) {
                const Json *a = j.get(key);
                if (!a || a->kind != Json::Arr)
                    return false;
                for (const Json &e : a->a)
                {
                    const Json *en = e.get("entry"), *why = e.get("why");
                    if (!en || !why || en->kind != Json::Str || why->kind != Json::Str)
                        return false;
                    out.emplace_back(en->s, why->s);
                }
                return true;
            };
            if (!pairs("skip", ov.skip) || !pairs("extra_stubs", ov.extraStubs) || !pairs("unbind", ov.unbind))
                return err = "overrides: bad list", false;
            const Json *pa = j.get("patches");
            if (!pa || pa->kind != Json::Arr)
                return err = "overrides: no patches", false;
            for (const Json &e : pa->a)
            {
                const Json *a = e.get("address"), *o = e.get("original"), *v = e.get("value"), *w = e.get("why");
                if (!a || !o || !v || !w || a->kind != Json::Str || o->kind != Json::Str || v->kind != Json::Str ||
                    w->kind != Json::Str)
                    return err = "overrides: bad patch", false;
                ov.patches.push_back({uint32_t(std::stoul(a->s, nullptr, 16)), uint32_t(std::stoul(o->s, nullptr, 16)),
                                      uint32_t(std::stoul(v->s, nullptr, 16)), w->s});
            }
            return true;
        }

        std::vector<std::string> splitLines(const std::string &t)
        {
            std::vector<std::string> v;
            std::string cur;
            for (size_t i = 0; i < t.size(); ++i)
            {
                if (t[i] == '\r')
                {
                    if (i + 1 < t.size() && t[i + 1] == '\n')
                        ++i;
                    v.push_back(cur);
                    cur.clear();
                }
                else if (t[i] == '\n')
                {
                    v.push_back(cur);
                    cur.clear();
                }
                else
                    cur += t[i];
            }
            if (!cur.empty())
                v.push_back(cur);
            return v;
        }

        bool startsWith(const std::string &s, const char *p) { return s.rfind(p, 0) == 0; }

        // The quoted entries of a top-level array ("name = [" ... "]"), one per line.
        std::vector<std::string> arrayEntries(const std::vector<std::string> &lines, const std::string &name, bool &found)
        {
            std::vector<std::string> out;
            found = false;
            for (size_t i = 0; i < lines.size(); ++i)
            {
                if (lines[i] != name + " = [")
                    continue;
                found = true;
                for (size_t k = i + 1; k < lines.size() && lines[k] != "]"; ++k)
                {
                    const std::string &l = lines[k];
                    const size_t q = l.find('"'), e = q == std::string::npos ? q : l.find('"', q + 1);
                    if (q != std::string::npos && e != std::string::npos && l.find_first_not_of(' ') == q)
                        out.push_back(l.substr(q + 1, e - q - 1));
                }
                break;
            }
            return out;
        }

        int64_t addrOf(const std::string &entry)
        {
            const size_t at = entry.rfind('@');
            if (at == std::string::npos)
                return -1;
            return int64_t(std::stoull(entry.substr(at + 1), nullptr, 16));
        }

        bool residentConfig(const std::string &analyzer, const fs::path &elf, const fs::path &csv, const fs::path &out,
                            const std::string &tables, const std::vector<uint8_t> &elfBytes, const Overrides &ov, const std::set<uint32_t> &starts,
                            std::string &config, std::string &err)
        {
            std::vector<std::string> L = splitLines(analyzer);
            auto quoteOk = [](const std::string &s) { return s.find('"') == std::string::npos; };
            const std::string elfS = fwd(elf), csvS = fwd(csv), outS = fwd(out) + "/";
            if (!quoteOk(elfS) || !quoteOk(csvS) || !quoteOk(outS))
                return err = "a folder name contains a double quote", false;
            auto replaceOnce = [&](const char *prefix, const std::string &with, const char *what) {
                for (auto &l : L)
                    if (startsWith(l, prefix) && l.size() > strlen(prefix) && l.back() == '"')
                    {
                        l = with;
                        return true;
                    }
                err = std::string("override \"") + what + "\" did not apply";
                return false;
            };
            if (!replaceOnce("input = \"", "input = \"" + elfS + "\"", "input") ||
                !replaceOnce("ghidra_output = \"", "ghidra_output = \"" + csvS + "\"", "ghidra_output") ||
                !replaceOnce("output = \"", "output = \"" + outS + "\"", "output"))
                return false;
            // [general]: guest ABI lines right after the header.
            {
                auto it = std::find(L.begin(), L.end(), "[general]");
                if (it == L.end())
                    return err = "override \"guest_abi\" did not apply", false;
                L.insert(it + 1, {"guest_abi = true", "guest_set_id = \"resident\"",
                                  "table_register_function = \"k3RegisterResident\""});
            }
            // The analyzer finds only a handful of the game's switches: its [jump_tables] is replaced by ours
            // (jumptables.txt, rendered by the packager from analysis/k3_jumptables.toml).
            {
                auto a = std::find(L.begin(), L.end(), "[jump_tables]");
                auto b = std::find(a, L.end(), "[patches]");
                if (a == L.end() || b == L.end())
                    return err = "override \"jump tables\" did not apply", false;
                std::vector<std::string> mine = splitLines(tables);
                if (mine.empty() || mine[0] != "[jump_tables]")
                    return err = "jumptables.txt is damaged", false;
                mine.push_back("");
                const size_t ai = size_t(a - L.begin()), bi = size_t(b - L.begin());
                L.erase(L.begin() + ai, L.begin() + bi);
                L.insert(L.begin() + ai, mine.begin(), mine.end());
            }
            for (const auto &p : ov.patches)
            {
                uint32_t w = 0;
                if (!elfWord(elfBytes, p.address, w))
                    return err = "patch address 0x" + hex8(p.address, false) + " is not in the ELF", false;
                if (w != p.original)
                    return err = "patch site 0x" + hex8(p.address, false) + " holds " + hex8(w, true) + ", not " +
                                 hex8(p.original, true), false;
            }
            {
                auto a = std::find(L.begin(), L.end(), "[patches]");
                auto b = std::find(a, L.end(), "[performance]");
                if (a == L.end() || b == L.end())
                    return err = "override \"drop analyzer patches\" did not apply", false;
                std::vector<std::string> mine = {"[patches]",
                                                 "# analyzer NOP patches removed: false positives (stores to data, not code)",
                                                 "# ours: tools/py/make_recomp_config.py PATCHES", "instructions = ["};
                for (const auto &p : ov.patches)
                    mine.push_back("  { address = \"0x" + hex8(p.address, true) + "\", value = \"0x" + hex8(p.value, true) +
                                   "\" },  # " + p.why);
                mine.push_back("]");
                mine.push_back("");
                const size_t ai = size_t(a - L.begin()), bi = size_t(b - L.begin());
                L.erase(L.begin() + ai, L.begin() + bi);
                L.insert(L.begin() + ai, mine.begin(), mine.end());
            }
            for (const auto &s : ov.skip)
                if (!startsWith(s.first, "@0x") || !starts.count(uint32_t(addrOf(s.first))))
                    return err = "skip entry " + s.first + " is not a function start", false;
            for (const auto &s : ov.extraStubs)
                if (addrOf(s.first) < 0 || !starts.count(uint32_t(addrOf(s.first))))
                    return err = "hand binding " + s.first + " is not a function start", false;
            if (!ov.skip.empty())
            {
                auto it = std::find(L.begin(), L.end(), "skip = []");
                if (it == L.end())
                    return err = "override \"skip list\" did not apply", false;
                std::vector<std::string> sk = {"skip = ["};
                for (const auto &s : ov.skip)
                    sk.push_back("  \"" + s.first + "\",  # " + s.second);
                sk.push_back("]");
                const size_t at = size_t(it - L.begin());
                L.erase(L.begin() + at);
                L.insert(L.begin() + at, sk.begin(), sk.end());
            }
            for (const auto &s : ov.unbind)
            {
                if (addrOf(s.first) < 0 || !starts.count(uint32_t(addrOf(s.first))))
                    return err = "unbind entry " + s.first + " is not a function start", false;
                auto it = std::find(L.begin(), L.end(), "  \"" + s.first + "\",");
                if (it == L.end())
                    return err = "override \"unbind " + s.first + "\" did not apply", false;
                L.erase(it);
            }
            {
                auto it = std::find(L.begin(), L.end(), "stubs = [");
                if (it == L.end())
                    return err = "override \"extra stubs\" did not apply", false;
                std::vector<std::string> ex;
                for (const auto &s : ov.extraStubs)
                    ex.push_back("  \"" + s.first + "\",  # hand binding: " + s.second);
                L.insert(it + 1, ex.begin(), ex.end());
            }
            // End-state checks (the Python script checks the parsed TOML; here: the lines the recompiler reads).
            auto count = [&](const std::string &l) { return std::count(L.begin(), L.end(), l); };
            if (count("input = \"" + elfS + "\"") != 1 || count("ghidra_output = \"" + csvS + "\"") != 1 ||
                count("output = \"" + outS + "\"") != 1 || count("guest_abi = true") != 1 ||
                count("guest_set_id = \"resident\"") != 1 || count("table_register_function = \"k3RegisterResident\"") != 1)
                return err = "resident config end-state check failed (paths or guest ABI)", false;
            bool f1 = false, f2 = false, f3 = false;
            const auto stubs = arrayEntries(L, "stubs", f1), untracked = arrayEntries(L, "untracked_stubs", f2),
                       entries = arrayEntries(L, "entry_points", f3);
            if (!f1)
                return err = "resident config has no stubs list", false;
            for (const auto &s : ov.extraStubs)
            {
                if (std::count(stubs.begin(), stubs.end(), s.first) != 1)
                    return err = "hand binding " + s.first + " missing or duplicated", false;
                for (const auto *list : {&stubs, &untracked, &entries})
                    for (const auto &x : *list)
                        if (x != s.first && addrOf(x) == addrOf(s.first))
                            return err = "hand binding " + s.first + " is already named by the analyzer", false;
            }
            for (const auto &s : ov.unbind)
                for (const auto *list : {&stubs, &untracked})
                    for (const auto &x : *list)
                        if (addrOf(x) == addrOf(s.first))
                            return err = s.first + " is still bound to a runtime handler", false;
            if (stubs.size() + untracked.size() < 200)
                return err = "too few stub names: the analyzer's symbol database did not load", false;
            config.clear();
            for (const auto &l : L)
                config += l + "\r\n"; // Python's text-mode write on Windows
            return true;
        }

        bool recompOk(const fs::path &log, const fs::path &out, std::string &why)
        {
            std::string l;
            readAll(log, l);
            if (l.find("Unhandled instructions: 0") == std::string::npos ||
                l.find("skipped: 0, decode failures: 0") == std::string::npos)
                return why = "the recompiler reported unhandled instructions or skipped functions", false;
            if (!fs::exists(out / "register_functions.cpp"))
                return why = "no register_functions.cpp", false;
            std::error_code ec;
            for (const auto &e : fs::directory_iterator(out, ec))
                if (e.path().extension() == ".cpp")
                {
                    std::string c;
                    readAll(e.path(), c);
                    if (c.find("// ERROR") != std::string::npos)
                        return why = "// ERROR in " + u8(e.path().filename()), false;
                }
            return true;
        }

        std::vector<fs::path> sortedCpp(const fs::path &dir)
        {
            std::vector<fs::path> v;
            std::error_code ec;
            for (const auto &e : fs::directory_iterator(dir, ec))
                if (e.is_regular_file() && e.path().extension() == ".cpp")
                    v.push_back(e.path());
            // Python's sorted(glob(...)): by file name, code point order (ASCII names).
            std::sort(v.begin(), v.end(), [](const fs::path &a, const fs::path &b) {
                return a.filename().wstring() < b.filename().wstring();
            });
            return v;
        }

        // ---------------------------------------------------------------- the PE check (build_game_clang.py check_dll)
        std::string checkDll(const fs::path &path, const std::map<std::string, bool> &exports)
        {
            std::vector<uint8_t> d;
            if (!readBytes(path, d) || d.size() < 0x40)
                return "unreadable";
            struct Sec
            {
                uint32_t va, vsize, rawsize, rawptr, chars;
            };
            std::vector<Sec> secs;
            uint32_t entry = 0, exportRva = 0, exportSize = 0;
            uint32_t dirs[16][2] = {};
            try
            {
                const uint32_t pe = le32(&d[0x3C]);
                if (d[0] != 'M' || d[1] != 'Z' || size_t(pe) + 24 > d.size() || std::memcmp(&d[pe], "PE\0\0", 4) != 0)
                    return "not a PE file";
                const uint16_t machine = le16(&d[pe + 4]), nsec = le16(&d[pe + 6]), optsize = le16(&d[pe + 20]);
                const size_t opt = pe + 24;
                if (opt + 112 + 128 > d.size() || machine != 0x8664 || le16(&d[opt]) != 0x20B)
                    return "not x64 PE32+";
                entry = le32(&d[opt + 16]);
                const uint32_t ndirs = std::min<uint32_t>(le32(&d[opt + 108]), 16);
                for (uint32_t i = 0; i < ndirs; ++i)
                {
                    dirs[i][0] = le32(&d[opt + 112 + 8 * i]);
                    dirs[i][1] = le32(&d[opt + 116 + 8 * i]);
                }
                for (uint32_t i = 0; i < nsec; ++i)
                {
                    const size_t o = opt + optsize + 40 * size_t(i);
                    if (o + 40 > d.size())
                        return "truncated PE headers";
                    secs.push_back({le32(&d[o + 12]), le32(&d[o + 8]), le32(&d[o + 16]), le32(&d[o + 20]), le32(&d[o + 36])});
                }
            }
            catch (...)
            {
                return "truncated PE headers";
            }
            auto section = [&](uint32_t rva) -> const Sec * {
                for (const Sec &s : secs)
                    if (s.va <= rva && rva < s.va + std::max(s.vsize, s.rawsize))
                        return &s;
                return nullptr;
            };
            auto off = [&](uint32_t rva, uint32_t size, size_t &out) {
                const Sec *s = section(rva);
                if (!s || uint64_t(rva) + size > uint64_t(s->va) + std::min(s->vsize, s->rawsize) ||
                    uint64_t(s->rawptr) + (rva - s->va) + size > d.size())
                    return false;
                out = s->rawptr + (rva - s->va);
                return true;
            };
            if (entry)
                return "has an entry point (DllMain)";
            const std::pair<int, const char *> banned[] = {
                {1, "imports"}, {13, "delay imports"}, {9, "TLS (callbacks run at load)"}, {12, "an import table"}};
            for (const auto &b : banned)
                if (dirs[b.first][0] || dirs[b.first][1])
                    return std::string("has ") + b.second;
            exportRva = dirs[0][0];
            exportSize = dirs[0][1];
            if (!exportRva || !exportSize)
                return "exports nothing";
            if (!dirs[3][0] || !dirs[3][1])
                return "has no exception directory (.pdata)";
            std::map<std::string, uint32_t> have;
            size_t e = 0;
            if (!off(exportRva, 40, e))
                return "bad export directory";
            const uint32_t nfuncs = le32(&d[e + 20]), nnames = le32(&d[e + 24]), funcs = le32(&d[e + 28]),
                           names = le32(&d[e + 32]), ords = le32(&d[e + 36]);
            for (uint32_t i = 0; i < nnames; ++i)
            {
                size_t a = 0, n = 0, oo = 0, fo = 0;
                if (!off(names + 4 * i, 4, a) || !off(le32(&d[a]), 1, n) || !off(ords + 2 * i, 2, oo))
                    return "bad export directory";
                const uint16_t ordinal = le16(&d[oo]);
                if (ordinal >= nfuncs || !off(funcs + 4 * ordinal, 4, fo))
                    return "export ordinal out of range";
                const char *nm = reinterpret_cast<const char *>(&d[n]);
                have[std::string(nm, strnlen(nm, d.size() - n))] = le32(&d[fo]);
            }
            if (nfuncs != exports.size() || have.size() != exports.size())
                return "unexpected exports";
            for (const auto &x : exports)
            {
                auto it = have.find(x.first);
                if (it == have.end())
                    return "does not export " + x.first;
                const uint32_t rva = it->second;
                if (exportRva <= rva && rva < exportRva + exportSize)
                    return x.first + " is a forwarder";
                size_t o = 0;
                if (!off(rva, 1, o))
                    return x.first + " points outside the file";
                if (bool(section(rva)->chars & 0x20000000) != x.second)
                    return x.first + " does not point at " + (x.second ? "code" : "data");
            }
            return {};
        }

        // ---------------------------------------------------------------- inputs
        struct Paths
        {
            fs::path compiler, code, tmp;
            fs::path recomp() const { return compiler / "ps2_recomp.exe"; }
            fs::path analyzer() const { return compiler / "ps2_analyzer.exe"; }
            fs::path clang() const { return compiler / "clang.exe"; }
            fs::path lld() const { return compiler / "lld-link.exe"; }
            fs::path resource() const { return compiler / "lib" / "clang" / "23"; }
            fs::path include() const { return compiler / "include"; }
            fs::path guest() const { return compiler / "guest"; }
            fs::path rows() const { return compiler / "rows"; }
        };

        Paths paths()
        {
            Paths p;
            p.compiler = exeDir() / "compiler";
            p.code = gameCodeDir();
            p.tmp = p.code / "build.tmp";
            return p;
        }

        // compiler\manifest.txt: "<sha256> <relative path>" per shipped file (the packager writes it).
        bool checkCompiler(const Paths &p, std::string &why, bool full)
        {
            std::string m;
            if (!readAll(p.compiler / "manifest.txt", m))
                return why = "compiler\\manifest.txt is missing", false;
            if (!full)
                return true;
            std::set<std::string> listed;
            for (const std::string &l : splitLines(m))
            {
                if (l.empty() || l[0] == '#')
                    continue;
                const std::string rel = l.size() > 65 ? l.substr(65) : std::string();
                // A plain relative path, each file once.
                if (l.size() < 66 || l[64] != ' ' || rel.find("..") != std::string::npos ||
                    rel.find('\\') != std::string::npos || rel[0] == '/' || rel.find(':') != std::string::npos ||
                    !listed.insert(rel).second)
                    return why = "compiler\\manifest.txt is damaged", false;
                if (sha256File(p.compiler / fs::path(wide(rel))) != l.substr(0, 64))
                    return why = "compiler\\" + rel + " is missing or changed", false;
            }
            // Everything the build runs or reads by name must be listed (and so checked).
            for (const char *need : {"ps2_recomp.exe", "ps2_analyzer.exe", "clang.exe", "lld-link.exe",
                                     "recomp_overrides.json", "rows/manifest.json", "rows/resident.csv",
                                     "jumptables.txt", "guest/ps2_guest_dll_support.cpp",
                                     "guest/ps2_guest_probe.cpp", "include/ps2_guest_abi.h",
                                     "include/ps2_guest_context.h"})
                if (!listed.count(need))
                    return why = std::string("compiler\\manifest.txt does not list ") + need, false;
            return true;
        }

        std::vector<std::string> compileFlags(const Paths &p)
        {
            return {"--no-default-config", "--target=x86_64-pc-windows-msvc", "-resource-dir", u8(p.resource()),
                    "-ffreestanding", "-nostdlibinc", "-fno-math-errno", "-fexceptions", "-fcxx-exceptions",
                    "-std=c++20", "-O2", "-march=x86-64-v2", "-ffp-contract=off", "-fno-strict-aliasing", "-w",
                    "-DNDEBUG", "-DWIN32", "-D_WINDOWS", "-DPS2_RUNTIME_LOGS=1", "-DPS2X_ENABLE_IOP_RPC_TRACE=1",
                    "-DPLATFORM_DESKTOP", "-DGRAPHICS_API_OPENGL_33", "-DPS2_GUEST_DLL"};
        }

        // The identity of a build, as built.txt records it (the DLL line is added after linking).
        std::string identity(const Paths &p, const std::string &bootSha)
        {
            std::string flags;
            for (const auto &f : compileFlags(p))
                if (f != u8(p.resource())) // the folder moves with the install
                    flags += (flags.empty() ? "" : " ") + f;
            return "format=" + std::to_string(kBuiltFormat) + "\nabi=" + std::to_string(kGuestAbi) +
                   "\nboot_elf=" + bootSha + "\ncompiler=" + sha256File(p.compiler / "manifest.txt") +
                   "\nflags=" + flags + "\n";
        }

        std::string bootShaWanted(const Paths &p)
        {
            Json m;
            if (!parseJson(p.rows() / "manifest.json", m))
                return {};
            const Json *b = m.get("boot_elf_sha256");
            return b && b->kind == Json::Str ? b->s : std::string();
        }

        const char *kDllName = "k3_game.dll";

        // ---------------------------------------------------------------- the build
        struct Builder
        {
            Paths p;
            Reporter &rep;
            std::atomic<bool> &stop;
            Job job;
            bool tmpMine = false;

            [[noreturn]] void fail(int code, const std::string &msg) { throw Fail{code, msg}; }

            void checkStop()
            {
                if (stop)
                    fail(kBuildCancelled, "Stopped.");
            }

            void build(const fs::path &iso)
            {
                std::error_code ec;
                const auto t0 = GetTickCount64();
                rep.step(0.0, "Checking the build tools");
                if (!job.ok)
                    fail(kBuildFailed, "Could not set up the build's process group (Windows job object)");
                // Every tool runs without the variables that add include folders or linker options behind the flags'
                // back (clang's CPATH & co., lld-link's LINK and _LINK_).
                const std::wstring env = clangEnvironment();
                std::string why;
                if (!checkCompiler(p, why, true))
                    fail(kBuildMissingTools, why);
                Overrides ov;
                if (!loadOverrides(p.compiler / "recomp_overrides.json", ov, why))
                    fail(kBuildMissingTools, "compiler\\" + why);
                Json manifest;
                if (!parseJson(p.rows() / "manifest.json", manifest))
                    fail(kBuildMissingTools, "compiler\\rows\\manifest.json is unreadable");
                const Json *bootWant = manifest.get("boot_elf_sha256");
                if (!bootWant || bootWant->kind != Json::Str)
                    fail(kBuildMissingTools, "compiler\\rows\\manifest.json is incomplete");

                // (1) the disc
                rep.step(0.01, "Reading the disc image");
                if (!checkUsDisc(iso, why))
                    fail(kBuildWrongDisc, "This disc image cannot be used: " + why + ".");
                std::ifstream f(iso, std::ios::binary);
                uint64_t imageSize = 0;
                std::vector<IsoEntry> root;
                if (!f || !isoRoot(f, imageSize, root))
                    fail(kBuildWrongDisc, "The disc image could not be read: " + u8(iso));
                const IsoEntry *elfE = nullptr;
                for (const auto &e : root)
                    if (!e.dir && _stricmp(e.name.c_str(), "SLUS_211.19") == 0)
                        elfE = &e;
                const std::string wrongDisc = "This is not the US Kessen III disc (SLUS-21119).";
                if (!elfE || elfE->size > (64u << 20))
                    fail(kBuildWrongDisc, wrongDisc);
                std::vector<uint8_t> boot(elfE->size);
                f.clear();
                f.seekg(uint64_t(elfE->lba) * kSector);
                if (!f.read(reinterpret_cast<char *>(boot.data()), std::streamsize(boot.size())))
                    fail(kBuildWrongDisc, "The disc image could not be read (SLUS_211.19).");
                const std::string bootSha = sha256(boot);
                if (bootSha != bootWant->s)
                    fail(kBuildWrongDisc, wrongDisc + " (its boot program differs from the US release's)");
                checkStop();

                // A tree left by a killed build must not count against the free space (the lock is ours here).
                fs::remove_all(p.tmp, ec);
                // Disk space: the sources (~0.5 GB), objects and the DLL; ask for 2 GB.
                ULARGE_INTEGER freeBytes{};
                if (GetDiskFreeSpaceExW(exeDir().c_str(), &freeBytes, nullptr, nullptr) &&
                    freeBytes.QuadPart < (2ull << 30))
                    fail(kBuildNoSpace, "Not enough disk space: building the game code needs about 2 GB free in " +
                                            u8(exeDir()) + ".");

                // From here on the old code is replaced: no built.txt while the folder is half built.
                fs::create_directories(p.code, ec);
                fs::remove(p.code / "built.txt", ec);
                if (fs::exists(p.code / "built.txt"))
                    fail(kBuildFailed, "Could not replace " + u8(p.code / "built.txt") + " (is the game still running?)");
                rep.step(0.02, "Preparing the game's code");
                tmpMine = true; // from here on the temporary folder is this build's (cleaned up on failure)
                if (fs::exists(p.tmp))
                    fail(kBuildFailed, "Could not clear " + u8(p.tmp) + " (is another program using it?)");
                const fs::path gen = p.tmp / "gen", ana = p.tmp / "ana", logs = p.tmp / "logs", obj = p.tmp / "obj";
                for (const fs::path &d : {gen, ana, logs, obj})
                    fs::create_directories(d, ec);
                if (!fs::is_directory(logs))
                    fail(kBuildFailed, "Could not write to " + u8(p.tmp));
                if (!writeAll(ana / "SLUS_211.19.elf", boot.data(), boot.size()))
                    fail(kBuildFailed, "Could not write the boot program into " + u8(ana));

                // (2) analyzer, config
                rep.step(0.03, "Analysing the game's code");
                if (run(job, {p.analyzer().wstring(), L"SLUS_211.19.elf", L"k3_analyzer.toml"}, ana,
                        logs / "analyzer.log", &env, stop) != 0)
                {
                    checkStop();
                    fail(kBuildFailed, "The analyzer failed: see logs\\build-game-code.log");
                }
                std::string analyzerToml, config, rowsText, tables;
                if (!readAll(ana / "k3_analyzer.toml", analyzerToml))
                    fail(kBuildFailed, "The analyzer wrote no config");
                if (!readAll(p.rows() / "resident.csv", rowsText))
                    fail(kBuildMissingTools, "compiler\\rows\\resident.csv is missing");
                if (!readAll(p.compiler / "jumptables.txt", tables))
                    fail(kBuildMissingTools, "compiler\\jumptables.txt is missing");
                std::set<uint32_t> starts;
                {
                    const auto lines = splitLines(rowsText);
                    if (lines.empty() || lines[0] != "Name,Start,End,Size")
                        fail(kBuildMissingTools, "compiler\\rows\\resident.csv: unexpected header");
                    for (size_t i = 1; i < lines.size(); ++i)
                    {
                        const size_t c1 = lines[i].find(','), c2 = c1 == std::string::npos ? c1 : lines[i].find(',', c1 + 1);
                        if (c2 != std::string::npos)
                            starts.insert(uint32_t(std::stoul(lines[i].substr(c1 + 1, c2 - c1 - 1), nullptr, 16)));
                    }
                }
                // The recompiler reads paths through the ANSI code page: give it only relative ASCII paths (from its
                // working folder, gen), with the rows copied next to the ELF. The paths do not reach the generated code.
                fs::copy_file(p.rows() / "resident.csv", ana / "resident.csv", fs::copy_options::overwrite_existing, ec);
                if (ec)
                    fail(kBuildFailed, "Could not copy the function rows");
                if (!residentConfig(analyzerToml, "../ana/SLUS_211.19.elf", "../ana/resident.csv", ".", tables, boot, ov,
                                    starts, config, why))
                    fail(kBuildFailed, "The recompiler config could not be made: " + why);
                if (!writeAll(ana / "k3.toml", config))
                    fail(kBuildFailed, "Could not write the recompiler config");
                checkStop();

                // (3) recompile
                rep.step(0.05, "Translating the game's code");
                {
                    const int rc = run(job, {p.recomp().wstring(), L"../ana/k3.toml"}, gen, logs / "recomp.log", &env, stop);
                    checkStop();
                    if (rc != 0 || !recompOk(logs / "recomp.log", gen, why))
                    {
                        if (rc != 0)
                            why = "exit code " + std::to_string(rc);
                        rep.line("[build] recompiler: " + why);
                        fail(kBuildFailed, "The game code could not be built (" + why + "): see logs\\build-game-code.log");
                    }
                }

                // (4) unity batches and clang (build_game_clang.py sets() and build(), dll mode)
                const unsigned cores = std::max(2u, std::thread::hardware_concurrency());
                MEMORYSTATUSEX mem{sizeof mem};
                GlobalMemoryStatusEx(&mem);
                // clang -O2 peaks near 400 MB on the largest batches: one job per 600 MB available, cores - 1 at most.
                const unsigned jobs = std::max(1u, std::min(cores - 1, unsigned(mem.ullAvailPhys / (600ull << 20))));
                rep.line("[build] cores " + std::to_string(cores) + ", available memory " +
                         std::to_string(mem.ullAvailPhys >> 20) + " MB, jobs " + std::to_string(jobs));
                std::vector<fs::path> files = sortedCpp(gen);
                files.push_back(p.guest() / "ps2_guest_probe.cpp");
                const std::vector<std::string> flags = compileFlags(p);
                struct CJob
                {
                    std::vector<std::wstring> cmd;
                    fs::path obj;
                };
                std::vector<CJob> cjobs;
                for (size_t b = 0; b < files.size(); b += kBatch)
                {
                    char nm[32];
                    std::snprintf(nm, sizeof nm, "batch%04zu", b / kBatch);
                    const fs::path src = obj / (std::string(nm) + ".cpp"), o = obj / (std::string(nm) + ".obj");
                    std::string text;
                    for (size_t k = b; k < std::min(files.size(), b + kBatch); ++k)
                        text += "#include \"" + fwd(files[k]) + "\"\n";
                    if (!writeAll(src, text))
                        fail(kBuildFailed, "Could not write " + u8(src));
                    CJob j;
                    j.cmd.push_back(p.clang().wstring());
                    for (const auto &fl : flags)
                        j.cmd.push_back(wide(fl));
                    j.cmd.insert(j.cmd.end(), {L"-c", src.wstring(), L"-o", o.wstring()});
                    j.cmd.push_back(L"-I" + gen.wstring());
                    j.cmd.push_back(L"-I" + p.include().wstring());
                    j.obj = o;
                    cjobs.push_back(std::move(j));
                }
                std::atomic<size_t> cdone{0};
                std::mutex failMu;
                std::string firstFail;
                rep.line("[build] " + std::to_string(cjobs.size()) + " batches");
                parallel(cjobs.size(), jobs, stop, [&](size_t i) {
                    fs::path log = cjobs[i].obj;
                    log += ".log";
                    const int rc = run(job, cjobs[i].cmd, p.tmp, log, &env, stop);
                    if (rc != 0 && !stop)
                    {
                        std::string text;
                        readAll(log, text);
                        std::lock_guard<std::mutex> lock(failMu);
                        if (firstFail.empty())
                        {
                            firstFail = "compiling " + u8(cjobs[i].obj.filename()) + " failed (exit " +
                                        std::to_string(rc) + ")";
                            rep.line(text.substr(0, 4000));
                        }
                        stop = true;
                    }
                    const size_t d = ++cdone;
                    rep.step(0.12 + 0.83 * double(d) / double(cjobs.size()),
                             "Compiling the game's code (" + std::to_string(d) + " of " + std::to_string(cjobs.size()) +
                                 ")");
                });
                if (!firstFail.empty())
                {
                    rep.line("[build] " + firstFail);
                    fail(kBuildFailed, "The game code could not be built (" + firstFail + "): see logs\\build-game-code.log");
                }
                checkStop();

                // (5) support object and the link
                rep.step(0.95, "Linking the game's code");
                const fs::path support = obj / "ps2_guest_dll_support.obj";
                {
                    std::vector<std::wstring> cmd = {p.clang().wstring()};
                    for (const auto &fl : flags)
                        cmd.push_back(wide(fl));
                    cmd.insert(cmd.end(), {L"-funwind-tables", L"-fasynchronous-unwind-tables", L"-c",
                                           (p.guest() / "ps2_guest_dll_support.cpp").wstring(), L"-o", support.wstring()});
                    if (run(job, cmd, p.tmp, logs / "support.log", &env, stop) != 0)
                    {
                        checkStop();
                        fail(kBuildFailed, "The game code could not be built (support object): see logs\\build-game-code.log");
                    }
                }
                const fs::path linked = obj / kDllName, rsp = obj / "k3_game.rsp";
                {
                    std::string r;
                    for (size_t k = 0; k < cjobs.size(); ++k)
                    {
                        std::string text;
                        readAll(cjobs[k].obj, text);
                        if (text.find(".CRT$XC") != std::string::npos)
                            fail(kBuildFailed, u8(cjobs[k].obj.filename()) + " has a static initialiser");
                        r += (k ? "\n" : "") + std::string("\"") + u8(cjobs[k].obj) + "\"";
                    }
                    if (!writeAll(rsp, r))
                        fail(kBuildFailed, "Could not write " + u8(rsp));
                }
                const int rc = run(job,
                                   {p.lld().wstring(), L"-dll", L"-noentry", L"-nodefaultlib", L"-machine:x64",
                                    L"-Brepro", L"-out:" + linked.wstring(), L"-implib:" + (obj / "k3_game.lib").wstring(),
                                    support.wstring(), L"@" + rsp.wstring()},
                                   p.tmp, logs / "link.log", &env, stop);
                checkStop();
                if (rc != 0)
                    fail(kBuildFailed, "The game code could not be linked: see logs\\build-game-code.log");
                const std::string problem =
                    checkDll(linked, {{"k3RegisterResident", true}, {"k2_guest_probe", true}});
                if (!problem.empty())
                    fail(kBuildFailed, std::string(kDllName) + ": " + problem);

                // (6) into place, built.txt last
                std::string built = identity(p, bootSha);
                const fs::path to = p.code / kDllName;
                fs::remove(to, ec);
                fs::rename(linked, to, ec);
                if (ec)
                    fail(kBuildFailed, "Could not place " + std::string(kDllName) + " in " + u8(p.code) +
                                           " (is the game still running?)");
                const std::string h = sha256File(to);
                if (h.size() != 64)
                    fail(kBuildFailed, "Could not read back " + std::string(kDllName) + " in " + u8(p.code));
                built += std::string("dll=") + kDllName + " " + h + "\n";
                // The developer build's DLL hash (compiler\expected_dlls.txt): the same bytes prove this PC built
                // exactly the tested code. A difference is reported, not refused (the code came from the same checked
                // inputs; only the bytes are untested).
                {
                    std::string expected;
                    if (readAll(p.compiler / "expected_dlls.txt", expected))
                        rep.line(expected.find(h + " " + kDllName) != std::string::npos
                                     ? "[build] k3_game.dll is byte-identical to the developer build (tested code)"
                                     : "[build] WARNING: k3_game.dll differs from the developer build: please include "
                                       "this log in a bug report");
                }
                char secs[64];
                std::snprintf(secs, sizeof secs, "%.0f", double(GetTickCount64() - t0) / 1000.0);
                rep.line(std::string("[build] built in ") + secs + " s with " + std::to_string(jobs) + " jobs");
                if (!writeAll(p.code / "built.txt.tmp", built))
                    fail(kBuildFailed, "Could not write built.txt");
                fs::rename(p.code / "built.txt.tmp", p.code / "built.txt", ec);
                if (ec)
                    fail(kBuildFailed, "Could not write built.txt");
                // (7) the temporary folder (K3_BUILD_KEEP=1 keeps it: the equivalence check compares its sources)
                if (!GetEnvironmentVariableW(L"K3_BUILD_KEEP", nullptr, 0))
                    fs::remove_all(p.tmp, ec);
                rep.step(1.0, std::string("Built in ") + secs + " s");
            }
        };

        // One build per install: a lock file nobody else can open while this process holds it.
        struct Lock
        {
            HANDLE h = INVALID_HANDLE_VALUE;
            explicit Lock(const fs::path &p)
            {
                h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
            }
            ~Lock()
            {
                if (h != INVALID_HANDLE_VALUE)
                    CloseHandle(h);
            }
            bool held() const { return h != INVALID_HANDLE_VALUE; }
        };

        int buildGameCode(const fs::path &iso, const std::function<void(double, const std::string &)> &progress,
                          std::atomic<bool> &stop, std::string &message)
        {
            Paths p = paths();
            std::error_code ec;
            // The lock sits beside game\code, so a refused disc leaves game\code as it was.
            fs::create_directories(p.code.parent_path(), ec);
            fs::create_directories(exeDir() / "logs", ec);
            Lock lock(p.code.parent_path() / "build-game-code.lock");
            if (!lock.held())
            {
                message = "The game code is already being built (or " + u8(p.code.parent_path()) + " cannot be written).";
                return kBuildBusy;
            }
            {
                // Another start may have finished a build while this one waited for the lock: check again under it.
                std::string why;
                if (gameCodeCurrent(why))
                {
                    if (progress)
                        progress(1.0, "Already built");
                    message = "Already built";
                    return kBuildOk;
                }
            }
            Reporter rep;
            rep.progress = progress;
            rep.log.open(exeDir() / "logs" / "build-game-code.log", std::ios::trunc);
            rep.line(std::string("[build] Kessen III PC ") + versionString() + ": building the game code from " + u8(iso));
            Builder b{p, rep, stop};
            int code = kBuildOk;
            try
            {
                b.build(iso);
            }
            catch (const Fail &f)
            {
                code = f.code;
                message = f.message;
            }
            catch (const std::exception &e)
            {
                code = kBuildFailed;
                message = std::string("The game code could not be built (") + e.what() + "): see logs\\build-game-code.log";
            }
            catch (...)
            {
                code = kBuildFailed;
                message = "The game code could not be built: see logs\\build-game-code.log";
            }
            if (code != kBuildOk)
            {
                stop = true;
                rep.line("[build] FAILED (" + std::to_string(code) + "): " + message);
                // Keep the folder's logs in the log file, then remove the half-built tree (unless kept). Only a tree
                // this attempt made: a refused disc never touches what an earlier build left.
                if (b.tmpMine && fs::is_directory(p.tmp / "logs"))
                    for (const auto &e : fs::directory_iterator(p.tmp / "logs", ec))
                    {
                        std::string t;
                        if (readAll(e.path(), t) && !t.empty())
                            rep.line("---- " + u8(e.path().filename()) + " (last 3000 bytes)\n" +
                                     t.substr(t.size() > 3000 ? t.size() - 3000 : 0));
                    }
                if (b.tmpMine && !GetEnvironmentVariableW(L"K3_BUILD_KEEP", nullptr, 0))
                    fs::remove_all(p.tmp, ec);
            }
            return code;
        }
    }

    bool playerInstall()
    {
        std::error_code ec;
        return fs::is_directory(exeDir() / "compiler", ec);
    }

    bool gameCodeCurrent(std::string &why)
    {
        const Paths p = paths();
        std::string built;
        if (!readAll(p.code / "built.txt", built))
            return why = "the game code has not been built yet", false;
        if (!checkCompiler(p, why, false))
            return false;
        const std::string want = identity(p, bootShaWanted(p));
        if (built.compare(0, want.size(), want) != 0)
            return why = "the game code was built by another version", false;
        // Exactly one line: the game DLL with the SHA-256 of the file as it is now.
        const std::vector<std::string> rest = splitLines(built.substr(want.size()));
        const std::string head = std::string("dll=") + kDllName + " ";
        if (rest.size() != 1 || rest[0].size() != head.size() + 64 || rest[0].compare(0, head.size(), head) != 0)
            return why = "built.txt is incomplete", false;
        const std::string have = sha256File(p.code / kDllName);
        if (have.size() != 64 || have != rest[0].substr(head.size()))
            return why = "the game code file is missing or changed", false;
        return true;
    }

    std::string buildGameCodeMessage(int code)
    {
        switch (code)
        {
        case kBuildOk: return {};
        case kBuildWrongDisc: return "This is not the US Kessen III disc (SLUS-21119).";
        case kBuildNoSpace: return "Not enough disk space to build the game code (about 2 GB needed).";
        case kBuildCancelled: return "Building the game code was stopped. It starts again the next time you play.";
        case kBuildBusy: return "The game code is already being built.";
        case kBuildMissingTools: return "The compiler folder is missing or damaged: unpack the release again.";
        default: return "The game code could not be built: see logs\\build-game-code.log.";
        }
    }

    int buildGameCodeConsole(const fs::path &iso)
    {
        std::string why;
        if (gameCodeCurrent(why))
        {
            std::printf("progress 1 Already built\n");
            std::fflush(stdout);
            return kBuildOk;
        }
        std::atomic<bool> stop{false};
        std::string message;
        std::mutex mu;
        double last = -1;
        const int rc = buildGameCode(iso,
                                     [&](double f, const std::string &t) {
                                         std::lock_guard<std::mutex> lock(mu);
                                         // Step texts with counts change often: print at most every 0.2%.
                                         if (f - last < 0.002 && f < 1.0)
                                             return;
                                         last = f;
                                         std::printf("progress %.4f %s\n", f, t.c_str());
                                         std::fflush(stdout);
                                     },
                                     stop, message);
        if (rc != kBuildOk)
            std::printf("%s\n", message.c_str());
        std::fflush(stdout);
        return rc;
    }

    // ---------------------------------------------------------------- the window
    namespace
    {
        struct WinState
        {
            std::atomic<double> progress{0};
            std::mutex mu;
            std::string text = "Starting";
            std::atomic<bool> stop{false}, finished{false};
            HWND wnd = nullptr, button = nullptr;
        };
        WinState *g_win = nullptr;

        LRESULT CALLBACK buildWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
        {
            WinState *s = g_win;
            switch (msg)
            {
            case WM_COMMAND:
                if (LOWORD(wp) == 1 && s)
                {
                    s->stop = true;
                    EnableWindow(s->button, FALSE);
                    std::lock_guard<std::mutex> lock(s->mu);
                    s->text = "Stopping...";
                }
                return 0;
            case WM_CLOSE:
                if (s && !s->finished)
                {
                    SendMessageW(h, WM_COMMAND, 1, 0);
                    return 0;
                }
                DestroyWindow(h);
                return 0;
            case WM_APP:
                DestroyWindow(h);
                return 0;
            case WM_TIMER:
                InvalidateRect(h, nullptr, FALSE);
                if (s && s->finished)
                    DestroyWindow(h);
                return 0;
            case WM_PAINT:
            {
                PAINTSTRUCT ps;
                HDC dc = BeginPaint(h, &ps);
                RECT rc;
                GetClientRect(h, &rc);
                HBRUSH bg = CreateSolidBrush(RGB(32, 28, 24));
                FillRect(dc, &rc, bg);
                DeleteObject(bg);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(236, 224, 196));
                HFONT font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                                         L"Segoe UI");
                HGDIOBJ old = SelectObject(dc, font);
                RECT t1{16, 12, rc.right - 16, 34};
                DrawTextW(dc, L"Building the game code from your disc (first start only)", -1, &t1, DT_LEFT | DT_SINGLELINE);
                std::string text;
                if (s)
                {
                    std::lock_guard<std::mutex> lock(s->mu);
                    text = s->text;
                }
                const std::wstring wt = wide(text);
                RECT t2{16, 72, rc.right - 16, 94};
                DrawTextW(dc, wt.c_str(), -1, &t2, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
                SelectObject(dc, old);
                DeleteObject(font);
                RECT bar{16, 42, rc.right - 16, 62};
                HBRUSH frame = CreateSolidBrush(RGB(90, 78, 60)), fill = CreateSolidBrush(RGB(190, 150, 70));
                FrameRect(dc, &bar, frame);
                RECT in = bar;
                InflateRect(&in, -2, -2);
                in.right = in.left + LONG(double(in.right - in.left) * (s ? s->progress.load() : 0.0));
                FillRect(dc, &in, fill);
                DeleteObject(frame);
                DeleteObject(fill);
                EndPaint(h, &ps);
                return 0;
            }
            case WM_DESTROY:
                PostQuitMessage(0);
                return 0;
            }
            return DefWindowProcW(h, msg, wp, lp);
        }
    }

    int buildGameCodeWindow(const fs::path &iso)
    {
        std::string why;
        if (gameCodeCurrent(why))
            return kBuildOk;
        WinState state;
        g_win = &state;
        HINSTANCE inst = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = buildWndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)) /* IDC_ARROW */;
        wc.lpszClassName = L"K3BuildGameCode";
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
        RegisterClassW(&wc);
        const int w = 520, h = 170;
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        state.wnd = CreateWindowExW(0, wc.lpszClassName, L"Kessen III PC", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                                    (work.left + work.right - w) / 2, (work.top + work.bottom - h) / 2, w, h, nullptr,
                                    nullptr, inst, nullptr);
        if (!state.wnd)
        {
            g_win = nullptr;
            return buildGameCodeConsole(iso); // no window: build anyway
        }
        RECT rc;
        GetClientRect(state.wnd, &rc);
        state.button = CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, rc.right - 106,
                                     rc.bottom - 38, 90, 28, state.wnd, HMENU(1), inst, nullptr);
        ShowWindow(state.wnd, SW_SHOW);
        SetTimer(state.wnd, 1, 100, nullptr);
        int rc2 = kBuildFailed;
        std::string message;
        std::thread worker([&]() {
            rc2 = buildGameCode(iso,
                                [&](double f, const std::string &t) {
                                    state.progress = f;
                                    std::lock_guard<std::mutex> lock(state.mu);
                                    state.text = t;
                                },
                                state.stop, message);
            state.finished = true;
            PostMessageW(state.wnd, WM_APP, 0, 0); // closes the window (the timer only repaints)
        });
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0)
        {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        worker.join();
        g_win = nullptr;
        if (rc2 != kBuildOk && rc2 != kBuildCancelled)
        {
            const std::string text = message.empty() ? buildGameCodeMessage(rc2) : message;
            MessageBoxW(nullptr, wide(text).c_str(), L"Kessen III PC", MB_OK | MB_ICONERROR);
        }
        std::cout << "[kessen3] game code build: " << (rc2 == kBuildOk ? "done" : message) << std::endl;
        return rc2;
    }
}
