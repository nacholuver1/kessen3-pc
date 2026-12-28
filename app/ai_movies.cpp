// Sharper movies: the making step (see ai_movies.h). Windows only: it runs FFmpeg and Real-ESRGAN as processes.
// From Kessen II PC (GPL-3.0); the movie list is every MPEG program stream on the disc (149, in MOVIE.BIN on layer 1).
#include "ai_movies.h"
#include "settings.h"
#include "upscaler.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <chrono>
#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;

namespace kessen2
{
    namespace
    {
        // Change kRecipe with the model or the encoding: made movies are then made again.
        constexpr const char *kRecipe = "K3-1: realesr-animevideov3 x2, h264_mf 8M";
        constexpr uint32_t kSector = 2048;

        struct Movie
        {
            uint32_t lbn = 0;     // first sector on the disc: what the game's sceCdStStart names
            uint32_t sectors = 0;
        };

        fs::path workDir() { return exeDir() / "movies" / "work"; }
        fs::path ffmpegExe() { return exeDir() / "ffmpeg.exe"; }

        void say(const char *fmt, ...)
        {
            char b[512];
            va_list a;
            va_start(a, fmt);
            std::vsnprintf(b, sizeof b, fmt, a);
            va_end(a);
            std::printf("%s\n", b);
            std::fflush(stdout);
        }

        void progress(double f, const char *fmt, ...)
        {
            char b[400];
            va_list a;
            va_start(a, fmt);
            std::vsnprintf(b, sizeof b, fmt, a);
            va_end(a);
            std::printf("progress %.4f %s\n", std::clamp(f, 0.0, 1.0), b);
            std::fflush(stdout);
        }

        // Every MPEG program stream on the disc: a 2048-byte sector that opens with a pack header followed by a
        // system header starts one; it runs while packs keep coming (the game's are 16 KB apart) and stops at the
        // next start. 85 on the US disc, all in LINKDATA.ANS and LINKDATA.CNS.
        std::vector<Movie> findMovies(const fs::path &iso, std::string &error)
        {
            std::vector<Movie> movies;
            std::ifstream f(iso, std::ios::binary);
            if (!f)
            {
                error = "Could not open the disc image.";
                return movies;
            }
            std::vector<uint32_t> packs, starts;
            std::vector<char> buf(kSector * 512);
            for (uint32_t lba = 0;;)
            {
                f.read(buf.data(), std::streamsize(buf.size()));
                const size_t got = size_t(f.gcount()) / kSector;
                if (!got)
                    break;
                for (size_t i = 0; i < got; ++i)
                {
                    const auto *s = reinterpret_cast<const uint8_t *>(buf.data() + i * kSector);
                    if (s[0] != 0 || s[1] != 0 || s[2] != 1 || s[3] != 0xBA || (s[4] & 0xC0) != 0x40)
                        continue; // MPEG-2 pack headers only
                    packs.push_back(lba + uint32_t(i));
                    const size_t sys = 14 + (s[13] & 7);
                    if (s[sys] == 0 && s[sys + 1] == 0 && s[sys + 2] == 1 && s[sys + 3] == 0xBB)
                        starts.push_back(lba + uint32_t(i));
                }
                lba += uint32_t(got);
                if (got < 512)
                    break;
            }
            if (f.bad() || !f.eof())
            {
                error = "Could not read the whole disc image.";
                return movies;
            }
            size_t p = 0;
            for (size_t i = 0; i < starts.size(); ++i)
            {
                const uint32_t next = i + 1 < starts.size() ? starts[i + 1] : UINT32_MAX;
                while (p < packs.size() && packs[p] < starts[i])
                    ++p;
                uint32_t last = starts[i];
                for (; p + 1 < packs.size() && packs[p + 1] < next && packs[p + 1] - packs[p] <= 64; ++p)
                    last = packs[p + 1];
                const uint32_t end = std::min<uint64_t>(next, uint64_t(last) + 8);
                movies.push_back({starts[i], end - starts[i]});
            }
            if (movies.empty())
                error = "No movies found on the disc image.";
            return movies;
        }

        std::wstring q(const fs::path &p) { return L"\"" + p.wstring() + L"\""; }

        bool copyMovie(const fs::path &iso, const Movie &m, const fs::path &out)
        {
            std::ifstream in(iso, std::ios::binary);
            std::ofstream o(out, std::ios::binary | std::ios::trunc);
            in.seekg(std::streamoff(m.lbn) * kSector);
            if (!in || !o)
                return false;
            std::vector<char> buf(kSector * 512);
            for (uint64_t left = uint64_t(m.sectors) * kSector; left && in;)
            {
                const size_t n = size_t(std::min<uint64_t>(left, buf.size()));
                in.read(buf.data(), std::streamsize(n));
                o.write(buf.data(), in.gcount());
                left -= uint64_t(in.gcount());
                if (size_t(in.gcount()) != n || !o)
                    return false;
            }
            o.close();
            return !o.fail();
        }

        size_t countFiles(const fs::path &dir)
        {
            std::error_code ec;
            size_t n = 0;
            for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
                ++n;
            return ec ? 0 : n;
        }

        // One movie: its stream off the disc, every frame to PNG (the player counts frames, so none may be dropped or
        // repeated), all of them through the upscaler, encoded, and renamed into movies\ai only when whole.
        bool makeMovie(const fs::path &iso, const Movie &m, std::string &why)
        {
            std::error_code ec;
            fs::remove_all(workDir(), ec);
            if (ec)
                return why = "could not empty movies\\work (close anything using it)", false;
            const fs::path in = workDir() / "in", up = workDir() / "up";
            fs::create_directories(in, ec);
            if (!ec)
                fs::create_directories(up, ec);
            if (ec)
                return why = "could not make movies\\work", false;
            const fs::path pss = workDir() / "movie.pss", out = workDir() / "movie.mp4";
            if (!copyMovie(iso, m, pss))
                return why = "could not read it from the disc image", false;
            if (!toolRun(ffmpegExe(), L"-v error -xerror -y -i " + q(pss) + L" -an -fps_mode passthrough " + q(in / "%06d.png"),
                         workDir()))
                return why = "FFmpeg could not read it", false;
            const size_t frames = countFiles(in);
            // Real-ESRGAN's own thread counts leave the graphics card about half idle: 4 readers, 4 on the card,
            // 4 writers. JPEG (the writer uses top quality, no colour subsampling) saves much faster than PNG.
            if (!frames || !upscalerRun(L"-i " + q(in) + L" -o " + q(up) + L" -n realesr-animevideov3 -s 2 -f jpg -j 4:4:4"))
                return why = "Real-ESRGAN failed (it needs a graphics card with Vulkan)", false;
            if (countFiles(up) != frames)
                return why = "Real-ESRGAN did not finish every frame", false;
            if (!toolRun(ffmpegExe(), L"-v error -xerror -y -framerate 30000/1001 -i " + q(up / "%06d.jpg") +
                                          L" -vf scale=out_range=tv -c:v h264_mf -b:v 8M -rate_control quality -quality 80 -pix_fmt nv12 " + q(out),
                         workDir()))
                return why = "FFmpeg could not encode it (Windows' H.264 encoder, Media Foundation, is needed)", false;
            fs::rename(out, aiMoviesDir() / (std::to_string(m.lbn) + ".mp4"), ec);
            if (ec)
                return why = "could not write it into movies\\ai", false;
            fs::remove_all(workDir(), ec);
            return true;
        }

        bool haveMovie(const Movie &m)
        {
            std::error_code ec;
            const fs::path p = aiMoviesDir() / (std::to_string(m.lbn) + ".mp4");
            return fs::is_regular_file(p, ec) && fs::file_size(p, ec) > 0 && !ec;
        }

        std::string readLine(const fs::path &p)
        {
            std::ifstream f(p);
            std::string line;
            std::getline(f, line);
            return line;
        }
    }

    fs::path aiMoviesDir() { return exeDir() / "movies" / "ai"; }

    bool aiMoviesCurrent() { return readLine(aiMoviesDir() / "recipe.txt") == kRecipe; }

    // done.txt: the recipe, then one movie file name per line. The launcher asks every frame, so the answer is kept
    // for a second.
    bool aiMoviesMade(bool fresh)
    {
        static std::chrono::steady_clock::time_point when{};
        static bool made = false;
        const auto now = std::chrono::steady_clock::now();
        if (!fresh && when.time_since_epoch().count() != 0 && now - when < std::chrono::seconds(1))
            return made;
        when = now;
        made = false;
        std::ifstream f(aiMoviesDir() / "done.txt");
        std::string line;
        if (!std::getline(f, line) || line != kRecipe)
            return made;
        size_t listed = 0;
        while (std::getline(f, line))
        {
            std::error_code ec;
            const fs::path p = aiMoviesDir() / line;
            if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) == 0 || ec)
                return made;
            ++listed;
        }
        return made = listed > 0;
    }

    int aiMoviesMake(const fs::path &iso)
    {
        std::error_code ec;
        if (!fs::exists(ffmpegExe(), ec))
        {
            say("ffmpeg.exe is missing next to kessen3.exe: unpack the release again.");
            return 1;
        }
        // This step empties folders under movies\ and tools\: the disc image must not be in either. First, before
        // anything there is opened or removed.
        for (const char *sub : {"movies", "tools"})
        {
            const fs::path rel = fs::weakly_canonical(iso, ec).lexically_relative(fs::weakly_canonical(exeDir() / sub, ec));
            if (!rel.empty() && *rel.begin() != "..")
            {
                say("Move the disc image out of the %s folder first.", sub);
                return 1;
            }
        }
        // One maker at a time per install (the launcher and --make-ai-movies can overlap): both would use movies\work.
        // A file nobody else can open while this process holds it; gone when the process ends.
        fs::create_directories(exeDir() / "movies", ec);
        struct Lock
        {
            HANDLE h;
            ~Lock()
            {
                if (h != INVALID_HANDLE_VALUE)
                    CloseHandle(h);
            }
        } lock{CreateFileW((exeDir() / "movies" / "make.lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                           FILE_FLAG_DELETE_ON_CLOSE, nullptr)};
        if (lock.h == INVALID_HANDLE_VALUE)
        {
            say("The movies are already being made (or the movies folder cannot be written).");
            return 1;
        }
        progress(0.0, "Finding the movies on the disc");
        std::string error;
        const std::vector<Movie> movies = findMovies(iso, error);
        if (movies.empty() || !error.empty())
        {
            say("%s", error.c_str());
            return 1;
        }
        uint64_t disc = 14695981039346656037ull; // FNV-1a of every movie's place and length
        for (const Movie &m : movies)
            disc = ((disc ^ m.lbn) * 1099511628211ull ^ m.sectors) * 1099511628211ull;
        // A different recipe or disc makes them all again; made movies are kept, so a stopped run carries on.
        if (readLine(aiMoviesDir() / "recipe.txt") != kRecipe || readLine(aiMoviesDir() / "disc.txt") != std::to_string(disc))
        {
            // An old movie left behind (open elsewhere) would be skipped below as made: stop instead.
            fs::remove_all(aiMoviesDir(), ec);
            const bool purged = !ec;
            fs::create_directories(aiMoviesDir(), ec);
            if (!purged || !(std::ofstream(aiMoviesDir() / "recipe.txt") << kRecipe << std::endl) ||
                !(std::ofstream(aiMoviesDir() / "disc.txt") << disc << std::endl))
            {
                say("Could not replace the old movies in movies\\ai: close anything using them and try again.");
                return 1;
            }
        }
        std::string why;
        progress(0.0, "Getting Real-ESRGAN");
        if (!upscalerGet(why))
        {
            say("%s", why.c_str());
            return 1;
        }
        // Tests: K3_AI_MOVIES_ONLY="0,1" makes only those entries of the list (and never marks the set done).
        const wchar_t *only = _wgetenv(L"K3_AI_MOVIES_ONLY");
        const std::wstring wanted = only && *only ? L"," + std::wstring(only) + L"," : L"";
        auto isWanted = [&](size_t i) { return wanted.empty() || wanted.find(L"," + std::to_wstring(i) + L",") != std::wstring::npos; };
        // Room for what is still to make: the copies are about 2.5 times their source, and the longest movie's frames
        // take about 12 GB while it is worked on. A stopped run's leftovers go first.
        fs::remove_all(workDir(), ec);
        uint64_t left = 0;
        for (size_t i = 0; i < movies.size(); ++i)
            if (isWanted(i) && !haveMovie(movies[i]))
                left += uint64_t(movies[i].sectors) * kSector;
        const uint64_t need = left ? left * 5 / 2 + (14ull << 30) : 0;
        if (left) // a movie is missing: not all made until this run ends well
            fs::remove(aiMoviesDir() / "done.txt", ec);
        const fs::space_info space = fs::space(exeDir() / "movies", ec);
        if (!ec && space.available < need)
        {
            say("Sharper movies need %llu GB free on this drive (%llu GB free).", (unsigned long long)((need >> 30) + 1),
                (unsigned long long)(space.available >> 30));
            return 1;
        }
        uint64_t total = 0, done = 0;
        for (const Movie &m : movies)
            total += m.sectors;
        int failed = 0, index = 0;
        for (const Movie &m : movies)
        {
            ++index;
            if (!isWanted(size_t(index - 1)))
            {
                done += m.sectors;
                continue;
            }
            if (haveMovie(m))
            {
                done += m.sectors;
                continue;
            }
            progress(double(done) / double(total), "Sharpening movie %d of %zu", index, movies.size());
            if (!makeMovie(iso, m, why))
            {
                say("Movie %d: %s.", index, why.c_str());
                ++failed;
            }
            done += m.sectors;
        }
        fs::remove_all(workDir(), ec);
        if (failed)
        {
            say("%d of %zu movies could not be made; run Make again to retry them.", failed, movies.size());
            return 1;
        }
        if (!wanted.empty())
        {
            say("Made only the movies named in K3_AI_MOVIES_ONLY.");
            return 0;
        }
        // Written beside it and renamed, so a failed or half write never leaves a short list that looks complete.
        const fs::path part = aiMoviesDir() / "done.part";
        std::ofstream mark(part);
        mark << kRecipe << '\n';
        for (const Movie &m : movies)
            mark << m.lbn << ".mp4\n";
        mark.close();
        if (mark)
            fs::rename(part, aiMoviesDir() / "done.txt", ec);
        if (!mark || ec)
        {
            say("Could not write the movies' done mark: run Make again.");
            return 1;
        }
        progress(1.0, "Done: %zu movies", movies.size());
        return 0;
    }
}
