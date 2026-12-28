#include "updater.h"
#include "portable_fetch.h"

#include "settings.h"
#include "version.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace kessen2
{
    namespace
    {
        const char *kDefaultApi = "https://api.github.com/repos/nacholuver1/kessen3-pc/releases/latest";
        const char *kAssetSuffix = "-Windows-x64.zip";

        // The value of the first  "key":"..."  at or after `from` (no escapes needed for what we read).
        std::string jsonString(const std::string &t, const std::string &key, size_t from, size_t *at = nullptr)
        {
            const std::string pat = "\"" + key + "\"";
            size_t p = t.find(pat, from);
            if (p == std::string::npos)
                return {};
            p = t.find('"', t.find(':', p + pat.size()) + 1);
            if (p == std::string::npos)
                return {};
            const size_t e = t.find('"', p + 1);
            if (e == std::string::npos)
                return {};
            if (at)
                *at = p;
            return t.substr(p + 1, e - p - 1);
        }

        // Stable releases only: "v1.2.3" or "1.2.3"; "1.0.1-rc.1" and anything else is ignored.
        bool stableTag(const std::string &t)
        {
            size_t i = (!t.empty() && (t[0] == 'v' || t[0] == 'V')) ? 1 : 0;
            int numbers = 0, digits = 0;
            for (; i <= t.size(); ++i)
            {
                if (i == t.size() || t[i] == '.')
                {
                    if (digits == 0 || digits > 6)
                        return false;
                    ++numbers;
                    digits = 0;
                }
                else if (t[i] >= '0' && t[i] <= '9')
                    ++digits;
                else
                    return false;
            }
            return numbers == 3;
        }

        std::vector<int> parseVersion(std::string v)
        {
            if (!v.empty() && (v[0] == 'v' || v[0] == 'V'))
                v.erase(0, 1);
            std::vector<int> out;
            std::stringstream ss(v);
            std::string part;
            while (std::getline(ss, part, '.'))
                out.push_back(std::atoi(part.c_str()));
            return out;
        }

        bool newer(const std::string &remote, const std::string &local)
        {
            return parseVersion(remote) > parseVersion(local); // lexicographic on ints; shorter prefix is older
        }

        struct Release
        {
            std::string tag, url, sha256;
        };

        // The innermost {...} around position `at` (braces inside strings do not count); empty when unbalanced.
        std::string objectAround(const std::string &t, size_t at)
        {
            std::vector<size_t> open;
            bool inString = false;
            size_t start = std::string::npos, depth = 0;
            for (size_t i = 0; i < t.size(); ++i)
            {
                const char c = t[i];
                if (inString)
                {
                    if (c == '\\')
                        ++i;
                    else if (c == '"')
                        inString = false;
                }
                else if (c == '"')
                    inString = true;
                else if (c == '{')
                    open.push_back(i);
                else if (c == '}' && !open.empty())
                {
                    if (start != std::string::npos && open.size() == depth)
                        return t.substr(start, i - start + 1);
                    open.pop_back();
                }
                if (i == at && !open.empty())
                    start = open.back(), depth = open.size();
            }
            return {};
        }

        bool fetchLatest(Release &r)
        {
            const char *override_ = std::getenv("K3_UPDATE_URL");
            const std::string api = override_ && *override_ ? override_ : kDefaultApi;
            // Our own WinHTTP client (portable_fetch): Wine and Proton ship no curl.exe. https only (also after redirects),
            // the certificate check on; the K3_UPDATE_URL test override may use http:// and file://.
            FetchOptions fo;
            fo.accept = "application/vnd.github+json";
            fo.totalTimeoutMs = 10000; // curl had 6 s overall; slow handheld Wi-Fi needs more
            fo.allowTestUrls = override_ && *override_;
            std::string t, err;
            if (!httpGet(api, t, err, fo))
            {
                std::cout << "[kessen3] update: check failed: " << err << std::endl;
                return false;
            }
            r.tag = jsonString(t, "tag_name", 0);
            if (r.tag.empty() || !stableTag(r.tag))
                return false;
            size_t pos = 0;
            while (true)
            {
                size_t at = 0;
                const std::string u = jsonString(t, "browser_download_url", pos, &at);
                if (u.empty())
                    return false;
                pos = at + u.size();
                if (u.size() <= std::strlen(kAssetSuffix) ||
                    u.compare(u.size() - std::strlen(kAssetSuffix), std::string::npos, kAssetSuffix) != 0)
                    continue;
                const std::string asset = objectAround(t, at);
                const std::string dg = jsonString(asset, "digest", 0);
                if (dg.rfind("sha256:", 0) != 0 || dg.size() != 7 + 64)
                    return false; // no digest: refuse
                r.url = u;
                r.sha256 = dg.substr(7);
                return true;
            }
        }

        bool skipped(const fs::path &rel)
        {
            auto lower = [](std::string t) {
                for (char &c : t)
                    c = char(std::tolower(static_cast<unsigned char>(c)));
                return t;
            };
            const std::string first = lower(rel.begin()->string());
            const std::string name = lower(rel.filename().string());
            return name == "kessen3.ini" || first == "logs" || first == "mc0" || first == "mc1" || first == "backups" ||
                   first == "game" || first == "update" || first == "movies" || first == "textures" || first == "maps" || first == "tools" || first == "bugcaptures" || first == "screenshots";
        }

        void say(const char *m) { std::cout << "[kessen3] update: " << m << std::endl; }

        // Held by whoever installs or cleans up.
        struct Lock
        {
            HANDLE h;
            bool first;
            Lock() : h(CreateMutexW(nullptr, TRUE, L"Local\\KessenIIIUpdater")),
                     first(h && GetLastError() != ERROR_ALREADY_EXISTS) {}
            ~Lock() { if (h) CloseHandle(h); }
            Lock(const Lock &) = delete;
        };

        // What one install replaced, so that it can be put back.
        struct Swapped
        {
            fs::path dst, old; // old is empty when the file is new
            bool foreign = false; // something else wrote dst: neither file is touched
        };

        // Puts every replaced file back. False when one could not be restored (its .old copy is then left in place).
        bool rollBack(const std::vector<Swapped> &done)
        {
            bool all = true;
            std::error_code ec;
            for (size_t i = done.size(); i-- > 0;)
            {
                if (done[i].foreign)
                {
                    all = false;
                    continue;
                }
                if (!done[i].old.empty())
                {
                    const bool kept = fs::exists(done[i].old, ec);
                    if (ec)
                    {
                        all = false; // unknown: leave both files alone
                        continue;
                    }
                    if (!kept)
                        continue; // never renamed: the original is still in place
                }
                fs::remove(done[i].dst, ec);
                if (ec)
                    all = false;
                if (!done[i].old.empty())
                {
                    fs::rename(done[i].old, done[i].dst, ec);
                    if (ec)
                        all = false;
                }
            }
            return all;
        }

        // A junction or symbolic link anywhere from below `root` down to `p`: writing through it could land anywhere.
        bool throughLink(const fs::path &root, const fs::path &rel)
        {
            fs::path p = root;
            for (const auto &part : rel)
            {
                p /= part;
                const DWORD a = GetFileAttributesW(p.c_str());
                if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT))
                    return true;
            }
            return false;
        }

        bool installRelease(const Release &r, std::vector<Swapped> &done, bool &broken)
        {
            const fs::path root = exeDir(), work = root / "update";
            const std::string tag = std::to_string(GetTickCount64());
            const fs::path zip = work / ("release-" + tag + ".zip"), stage = work / ("stage-" + tag);
            std::error_code ec;
            if (throughLink(root, fs::path("update") / "old-files.txt"))
            {
                say("the update folder is a link: not installing");
                return false;
            }
            fs::remove_all(stage, ec);
            fs::create_directories(stage, ec);
            const auto bail = [&](const char *why) {
                fs::remove(zip, ec);
                fs::remove_all(stage, ec);
                say(why);
                MessageBoxW(nullptr, L"The update could not be installed. The game was not changed.", L"Kessen III PC",
                            MB_OK | MB_ICONWARNING);
                return false;
            };
            if (!fs::is_directory(stage, ec) || !fs::is_empty(stage, ec))
                return bail("cannot make a fresh folder for the update");
            FetchOptions fo;
            fo.totalTimeoutMs = 20 * 60 * 1000;
            const char *testUrl = std::getenv("K3_UPDATE_URL");
            fo.allowTestUrls = testUrl && *testUrl; // the same rule as the metadata request
            fo.maxBytes = 1ull << 30;
            if (r.sha256.size() != 64) // fetchLatest only sets 64-character digests; refuse anything else outright
                return bail("the release has no usable SHA-256: not installed");
            std::string err;
            if (!httpDownload(r.url, zip, r.sha256, err, fo)) // the pin is GitHub's SHA-256 of the asset
            {
                std::cout << "[kessen3] update: " << err << std::endl;
                return bail(err.find("checksum") != std::string::npos ? "the download did not match GitHub's SHA-256: not installed"
                                                                      : "download failed");
            }
            if (!unzipTo(zip, stage, err, 2ull << 30, nullptr, 5 * 60 * 1000))
            {
                std::cout << "[kessen3] update: " << err << std::endl;
                return bail("could not unpack the download");
            }
            // A release may keep the files in one top folder.
            fs::path src = stage;
            if (!fs::exists(stage / "kessen3.exe"))
                for (const auto &e : fs::directory_iterator(stage, ec))
                    if (e.is_directory() && fs::exists(e.path() / "kessen3.exe"))
                        src = e.path();
            if (!fs::is_regular_file(src / "kessen3.exe", ec) || fs::file_size(src / "kessen3.exe", ec) < 100000 || ec)
                return bail("the download has no usable kessen3.exe");

            // Everything is checked before the first file is touched.
            std::vector<fs::path> files; // relative to src
            for (fs::recursive_directory_iterator it(src, ec), end; !ec && it != end; it.increment(ec))
            {
                const bool link = it->is_symlink(ec);
                if (ec)
                    break;
                const bool regular = !link && it->is_regular_file(ec);
                if (ec)
                    break;
                if (!regular)
                    continue; // links in an archive are never followed
                const fs::path rel = it->path().lexically_relative(src);
                bool bad = rel.empty() || rel.is_absolute() || rel.has_root_name() || rel.extension() == ".old";
                for (const auto &part : rel)
                    if (part == ".." || part == ".")
                        bad = true;
                if (bad)
                    return bail("the download holds a file name that is not allowed");
                if (skipped(rel))
                    continue;
                const DWORD a = GetFileAttributesW((root / rel).c_str());
                if (throughLink(root, rel) || (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)))
                    return bail("a link or a folder is in the way of a new file");
                files.push_back(rel);
            }
            if (ec)
                return bail("could not read the unpacked download");

            bool ok = true;
            try
            {
                for (const fs::path &rel : files)
                {
                    const fs::path dst = root / rel;
                    fs::path old; // named after this install: it can overwrite nobody's file
                    fs::create_directories(dst.parent_path(), ec);
                    if (ec) { ok = false; break; }
                    const bool existed = fs::exists(dst, ec);
                    if (ec) { ok = false; break; }
                    if (existed)
                    {
                        for (int n = 0; n < 1000; ++n) // a name nothing has yet
                        {
                            const fs::path name = dst.wstring() + L"." + std::to_wstring(GetTickCount64()) + L"-" +
                                                  std::to_wstring(n) + L".old";
                            if (!fs::exists(name, ec) && !ec)
                            {
                                old = name;
                                break;
                            }
                        }
                        if (old.empty()) { ok = false; break; }
                    }
                    done.push_back({dst, old}); // before anything changes: the roll back then knows of it
                    if (existed)
                    {
                        fs::rename(dst, old, ec);
                        if (ec) { ok = false; break; }
                    }
                    fs::copy_file(src / rel, dst, fs::copy_options::none, ec);
                    if (ec)
                    {
                        if (!existed && ec == std::errc::file_exists)
                            done.pop_back(); // another program's file: not ours to remove
                        else if (ec == std::errc::file_exists)
                            done.back().foreign = true;
                        ok = false;
                        break;
                    }
                }
            }
            catch (const std::exception &e)
            {
                std::cout << "[kessen3] update: " << e.what() << std::endl;
                ok = false;
            }
            if (!ok)
            {
                if (rollBack(done))
                    return bail("could not replace the files; rolled back");
                say("could not replace the files, and not all could be put back");
                broken = true; // a half-updated folder is not started
                MessageBoxW(nullptr, L"The update failed and some files could not be put back. Unzip the newest release over "
                                     L"this folder. Your settings, saves and game files are not touched.",
                            L"Kessen III PC", MB_OK | MB_ICONERROR);
                return false;
            }
            fs::remove(zip, ec);
            fs::remove_all(stage, ec);
            return true;
        }
    }

    void updaterCleanup()
    {
        const Lock lock;
        if (!lock.first)
            return; // another copy is installing: its .old files are its way back
        std::error_code ec;
        if (throughLink(exeDir(), fs::path("update") / "old-files.txt"))
            return;
        const fs::path list = exeDir() / "update" / "old-files.txt";
        std::ifstream f(list);
        if (!f)
            return;
        std::string line;
        bool all = true;
        const fs::path root = fs::weakly_canonical(exeDir(), ec);
        while (std::getline(f, line))
        {
            // Only "<program folder>\...\*.old" files are ours to delete; any other line is ignored.
            const fs::path p = fs::weakly_canonical(fs::path(line), ec);
            if (ec)
            {
                all = false; // unknown: keep the list for a later start
                continue;
            }
            const auto rel = p.lexically_relative(root);
            const bool inside = !rel.empty() && *rel.begin() != ".." && !rel.is_absolute() && p.extension() == ".old" &&
                                !skipped(rel);
            if (inside && !fs::remove(p, ec) && fs::exists(p))
                all = false;
        }
        if (f.bad())
            all = false;
        f.close();
        if (all)
            fs::remove(list, ec);
    }

    bool updaterCheckAndApply(bool enabled)
    {
        const char *managed = std::getenv("RECOMPLAUNCHER");
        if (!enabled || (managed && *managed && std::string(managed) != "0"))
            return false;
        const Lock lock;
        if (!lock.first)
            return false; // another copy is already checking or installing
        Release r;
        if (!fetchLatest(r))
        {
            say("no release information (offline, or the newest release has no checked download)");
            return false;
        }
        if (!newer(r.tag, versionString()))
        {
            say("up to date");
            return false;
        }
        const std::wstring msg = L"Kessen III PC " + std::wstring(r.tag.begin(), r.tag.end()) +
                                 L" is available (you have " + std::wstring(versionString(), versionString() + std::strlen(versionString())) +
                                 L").\n\nUpdate now? Your settings, saves and game files are not changed. The next start builds the game code again, which takes several minutes.";
        if (MessageBoxW(nullptr, msg.c_str(), L"Kessen III PC update", MB_YESNO | MB_DEFBUTTON2 | MB_ICONINFORMATION) != IDYES)
            return false;
        std::vector<Swapped> done;
        bool broken = false;
        if (!installRelease(r, done, broken))
            return broken;
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        std::wstring cmd = GetCommandLineW();
        if (!CreateProcessW((exeDir() / "kessen3.exe").c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                            nullptr, &si, &pi))
        {
            // The new program does not start: put the old one back and carry on with it.
            const bool back = rollBack(done);
            MessageBoxW(nullptr, back ? L"The new version did not start, so the old one was put back."
                                      : L"The new version did not start. Unzip the newest release over this folder.",
                        L"Kessen III PC", MB_OK | MB_ICONWARNING);
            return !back;
        }
        // It runs: its backups can go at a later start.
        std::ofstream list(exeDir() / "update" / "old-files.txt", std::ios::app); // earlier leftovers stay listed
        for (const auto &f : done)
            if (!f.old.empty())
                list << f.old.string() << "\n";
        list.close();
        if (!list)
            say("could not note the old files; the .old copies stay in the folder");
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return true;
    }
}
