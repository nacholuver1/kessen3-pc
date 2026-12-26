// See hd_textures.h. Windows only: it maps the disc image and runs the upscaler as a process. The picture code (padding,
// colour level, detail-loss check, matching to the original) is Kessen II PC's app/hd_textures.cpp (GPL-3.0).
#include "hd_textures.h"
#include "boot_elf.h"
#include "hd_textures_disc.h"
#include "settings.h"
#include "upscaler.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOGDI  // raylib's Rectangle
#define NOUSER // raylib's CloseWindow, ShowCursor, LoadImage
#include <windows.h>

#include "raylib.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace kessen2
{
    namespace
    {
        // Change with anything that changes the pictures: they are then all made again.
        constexpr const char *kRecipe = "K3-3: realesrgan-x4plus x4, pad 8 (wrapped where it repeats, else mirrored), colour level of the original, "
                                        "originals where grain is lost, blended back where a part lost it; characters matched to the original, faces realesr-animevideov3";
        constexpr int kPad = 8, kScale = 4;
        constexpr size_t kBatch = 48;
        constexpr int kBlur = 8; // radius, in pack pixels, of what counts as "colour level"; finer detail stays the upscaler's

        fs::path packDir() { return exeDir() / "textures" / "SCUS-97402"; }
        fs::path replacementsDir() { return packDir() / "replacements"; }
        fs::path workDir() { return packDir() / "make-hd-textures-work"; } // emptied and removed by the maker
        fs::path originalsList() { return packDir() / "originals.txt"; } // names whose original stays: looked at, no copy made
        fs::path madeFile(const std::string &name) { return replacementsDir() / (name + ".png"); }
        fs::path madeListFile() { return packDir() / "made.txt"; } // "<name> <fingerprint>" of every picture this step wrote
        std::wstring q(const fs::path &p) { return L"\"" + p.wstring() + L"\""; }

        void progress(double f, const std::string &text)
        {
            std::printf("progress %.4f %s\n", std::clamp(f, 0.0, 1.0), text.c_str());
            std::fflush(stdout);
        }

        int fail(const std::string &why)
        {
            std::printf("%s\n", why.c_str());
            std::fflush(stdout);
            return 1;
        }

        std::string readLine(const fs::path &p)
        {
            std::ifstream f(p);
            std::string line;
            std::getline(f, line);
            return line;
        }

        struct Picture // one texture's picture as the disc has it
        {
            int w = 0, h = 0;
            std::vector<uint8_t> rgba;
        };

        struct Archive // a file on the disc
        {
            const uint8_t *data = nullptr;
            size_t size = 0;
        };

        struct Item // a wanted texture; its picture is read again when its turn comes
        {
            DiscTexture t;
            Archive from;
            bool character = false, face = false;
        };

        // ---- what is wanted ----

        // K3RES.BIN by what lies where (US disc; every texture looked at on contact sheets, 2026-12-25).
        bool sceneryAt(size_t offset)
        {
            // battle maps (flat pictures) | battlefields | light effects | event stages and castles | map pieces, labels, menus
            return (offset >= 0x5000000 && offset < 0x1a9d0000) || (offset >= 0x1ec00000 && offset < 0x39499000);
        }

        // Smoke, sparks, flashes: colourless and light, their shape is in the transparency.
        bool lightEffect(const Picture &p)
        {
            size_t seen = 0, plain = 0;
            double light = 0.0;
            bool clear = false;
            for (size_t i = 0; i < p.rgba.size(); i += 4)
            {
                const uint8_t *c = &p.rgba[i];
                clear |= c[3] < 0x20;
                if (c[3] == 0)
                    continue;
                ++seen;
                plain += std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}) <= 8;
                light += c[1];
            }
            return clear && (seen == 0 || (plain * 100 >= seen * 98 && light / double(seen) > 150.0));
        }

        bool oneColour(const Picture &p)
        {
            for (size_t i = 4; i < p.rgba.size(); i += 4)
                if (std::memcmp(&p.rgba[i], &p.rgba[0], 4) != 0)
                    return false;
            return true;
        }

        // The officers' heads: 128x128 with at least a seventh of skin. (A leather helmet taken for one only gets the gentler model.)
        bool faceSheet(const Picture &p)
        {
            if (p.w != 128 || p.h != 128)
                return false;
            size_t skin = 0;
            for (size_t i = 0; i < p.rgba.size(); i += 4)
            {
                const int r = p.rgba[i], g = p.rgba[i + 1], b = p.rgba[i + 2];
                skin += r > 110 && r > g + 15 && g > b && g * 100 > r * 55 && b * 100 > r * 28 && r - b < 130;
            }
            return skin * 7 >= p.rgba.size() / 4;
        }

        Picture pictureOf(const Item &i)
        {
            Picture p;
            p.w = i.t.width;
            p.h = i.t.rows;
            decodeDiscTexture(i.from.data, i.t, p.rgba);
            return p;
        }

        uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }

        // A file in the root folder of the disc image (ISO 9660; checkUsDisc has already read the same folder).
        Archive discFile(const uint8_t *disc, size_t size, const char *name)
        {
            constexpr size_t kSector = 2048;
            const uint8_t *root = disc + 16 * kSector + 156;
            const size_t at = size_t(le32(root + 2)) * kSector, bytes = le32(root + 10), wanted = std::strlen(name);
            if (at > size || bytes > size - at)
                return {};
            for (size_t o = 0; o + 34 <= bytes;)
            {
                const uint8_t *e = disc + at + o;
                if (e[0] == 0)
                {
                    o = (o / kSector + 1) * kSector;
                    continue;
                }
                if (e[0] >= 34 && o + e[0] <= bytes && 33u + e[32] <= e[0] && e[32] >= wanted && std::memcmp(e + 33, name, wanted) == 0 &&
                    (e[32] == wanted || e[33 + wanted] == ';'))
                {
                    const size_t start = size_t(le32(e + 2)) * kSector, length = le32(e + 10);
                    if (start > size || length > size - start)
                        return {};
                    return {disc + start, length};
                }
                o += e[0];
            }
            return {};
        }

        std::vector<Item> findTextures(const Archive &scenery, const Archive &models)
        {
            std::vector<Item> out;
            std::set<std::string> seen;
            for (const Archive &a : {scenery, models})
                scanDiscTextures(a.data, a.size, [&](const DiscTexture &t)
                                 {
                    Item i{t, a, a.data == models.data};
                    // 16 colours among the models: the far soldiers' sheets, sprites a few texels high packed edge to edge.
                    if (t.width < 16 || t.height < 16 || (i.character ? t.colours == 16 : !sceneryAt(t.pixels)) || !seen.insert(t.name).second)
                        return;
                    const Picture p = pictureOf(i);
                    if (oneColour(p) || (!i.character && lightEffect(p)))
                        return;
                    i.face = i.character && faceSheet(p);
                    out.push_back(std::move(i)); });
            return out;
        }

        // ---- the pictures ----

        // Whole or not at all: written beside the file, then renamed over it.
        bool writePng(const fs::path &out, std::vector<uint8_t> &pixels, int w, int h, int format,
                      const std::function<bool(const uint8_t *, size_t)> &before = {}) // the file's bytes, before it gets its name
        {
            const Image picture{pixels.data(), w, h, 1, format};
            int bytes = 0;
            unsigned char *png = ExportImageToMemory(picture, ".png", &bytes);
            if (!png)
                return false;
            fs::path tmp = out;
            tmp += L".tmp";
            std::error_code ec;
            bool ok = false;
            {
                std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
                f.write(reinterpret_cast<const char *>(png), bytes);
                f.flush();
                ok = bool(f);
            }
            ok = ok && (!before || before(png, size_t(bytes)));
            MemFree(png);
            // A picture put there during the run (the player's own) is not written over: nothing was there when the
            // work list was made, or this step would not be writing it.
            if (ok && before)
            {
                const fs::file_type there = fs::status(out, ec).type();
                if (there == fs::file_type::regular)
                {
                    fs::remove(tmp, ec);
                    return true;
                }
                ok = there == fs::file_type::not_found; // cannot tell: the texture counts as failed
                ec.clear();
            }
            if (ok)
                fs::rename(tmp, out, ec);
            const bool kept = ok && !ec;
            if (!kept)
                fs::remove(tmp, ec);
            return kept;
        }

        std::vector<uint8_t> readFile(const fs::path &p)
        {
            std::ifstream f(p, std::ios::binary);
            return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
        }

        // Every chunk there with the right checksum, up to the end mark. (stb_image does not look at the checksums.)
        bool wholePng(std::vector<uint8_t> &f)
        {
            static constexpr uint8_t kStart[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
            const auto be32 = [&](size_t at) { return (uint32_t(f[at]) << 24) | (f[at + 1] << 16) | (f[at + 2] << 8) | f[at + 3]; };
            if (f.size() < 8 || std::memcmp(f.data(), kStart, 8) != 0)
                return false;
            for (size_t at = 8; f.size() - at >= 12;)
            {
                const size_t bytes = be32(at);
                if (bytes > f.size() - at - 12 || ComputeCRC32(&f[at + 4], int(bytes + 4)) != be32(at + 8 + bytes))
                    return false;
                if (std::memcmp(&f[at + 4], "IEND", 4) == 0)
                    return true;
                at += bytes + 12;
            }
            return false;
        }

        // What this step has written. A player's own textures lie in the same folder: only files on this list, unchanged
        // since, are ever deleted.
        class MadeList
        {
        public:
            MadeList()
            {
                std::error_code ec;
                if (fs::status(madeListFile(), ec).type() == fs::file_type::not_found)
                    return;
                std::ifstream in(madeListFile(), std::ios::binary);
                const std::string all{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
                const uintmax_t size = fs::file_size(madeListFile(), ec);
                complete_ = !ec && all.size() == size; // every byte, or nothing is concluded from it
                std::istringstream f(all);
                for (std::string line; std::getline(f, line);) // a line cut short matches no file
                {
                    if (!line.empty() && line.back() == '\r')
                        line.pop_back();
                    lines_.insert(line);
                }
            }
            bool complete() const { return complete_; } // false: the list is there but could not be read through
            // Written down before the file gets its name: a stop in between leaves a line without a file, never the reverse.
            bool add(const std::string &name, const std::string &print)
            {
                const std::lock_guard<std::mutex> lock(m_);
                if (!out_.is_open())
                {
                    out_.open(madeListFile(), std::ios::app);
                    out_ << "\n"; // ends a line cut short
                }
                lines_.insert(name + " " + print);
                out_ << name << " " << print << "\n" << std::flush;
                return bool(out_);
            }
            bool has(const std::string &name, const std::string &print) const { return lines_.count(name + " " + print) != 0; }
            std::set<std::string> names() const
            {
                std::set<std::string> n;
                for (const std::string &line : lines_)
                    if (const size_t space = line.find(' '); space != std::string::npos && space && line.find_first_of("/\\:") == std::string::npos)
                        n.insert(line.substr(0, space));
                return n;
            }

        private:
            bool complete_ = true;
            std::set<std::string> lines_;
            std::ofstream out_;
            std::mutex m_;
        };

        enum class There
        {
            Nothing,
            Ours,   // as this step wrote it
            Theirs, // a whole picture, but not this step's: the player's own, left alone
            Broken,
            Unreadable // could not be read through: nothing is judged or moved
        };

        There whatIsThere(const std::string &name, const MadeList &made)
        {
            std::error_code ec;
            const fs::file_status status = fs::status(madeFile(name), ec);
            if (status.type() == fs::file_type::not_found)
                return There::Nothing;
            if (ec || status.type() != fs::file_type::regular)
                return There::Unreadable;
            std::vector<uint8_t> f = readFile(madeFile(name));
            if (const uintmax_t size = fs::file_size(madeFile(name), ec); ec || f.size() != size)
                return There::Unreadable;
            return made.has(name, fingerprint(f.data(), f.size())) ? There::Ours : wholePng(f) ? There::Theirs : There::Broken;
        }

        // A damaged file is moved out of the way, not deleted: it may have been the player's.
        bool setAside(const fs::path &file)
        {
            std::error_code ec;
            fs::path to = file;
            to += L".broken";
            for (int n = 2; fs::status(to, ec).type() != fs::file_type::not_found; ++n)
            {
                if (ec) // cannot tell whether a kept file has this name: move nothing
                    return false;
                (to = file) += L".broken" + std::to_wstring(n);
            }
            fs::rename(file, to, ec);
            return !ec;
        }

        // Whether a texture repeats across one axis: its two opposite edges differ no more than neighbouring lines
        // inside it do. Atlases and the pieces of a large picture do not.
        bool repeats(const Picture &t, bool across)
        {
            const int lines = across ? t.w : t.h, length = across ? t.h : t.w;
            const auto diff = [&](int a, int b)
            {
                double sum = 0.0;
                for (int i = 0; i < length; ++i)
                {
                    const uint8_t *p = &t.rgba[(across ? size_t(i) * t.w + a : size_t(a) * t.w + i) * 4];
                    const uint8_t *q = &t.rgba[(across ? size_t(i) * t.w + b : size_t(b) * t.w + i) * 4];
                    for (int c = 0; c < 3; ++c)
                        sum += std::abs(int(p[c]) - int(q[c]));
                }
                return sum / length;
            };
            double inside = 0.0;
            for (int i = 0; i + 1 < lines; ++i)
                inside += diff(i, i + 1);
            return diff(0, lines - 1) <= 1.5 * inside / (lines - 1);
        }

        int edge(int i, int n, bool wrap) { return wrap ? ((i % n) + n) % n : std::clamp(i, 0, n - 1); }

        // As edge(), but where the picture does not repeat it is mirrored: a drawn-out edge row comes back as streaks.
        int border(int i, int n, bool wrap)
        {
            return wrap ? edge(i, n, true) : i < 0 ? std::min(-1 - i, n - 1) : i >= n ? std::max(2 * n - 1 - i, 0) : i;
        }

        // What the upscaler gets: every texel's colours, the "transparent" ones too (the game draws many of them as part of the
        // picture), with a border that carries on the way the texture is used.
        bool writeInput(const Picture &t, const fs::path &out)
        {
            const bool wrapX = repeats(t, true), wrapY = repeats(t, false);
            const int pw = t.w + 2 * kPad, ph = t.h + 2 * kPad;
            std::vector<uint8_t> padded(size_t(pw) * ph * 3);
            for (int y = 0; y < ph; ++y)
                for (int x = 0; x < pw; ++x)
                    std::memcpy(&padded[(size_t(y) * pw + x) * 3],
                                &t.rgba[(size_t(border(y - kPad, t.h, wrapY)) * t.w + border(x - kPad, t.w, wrapX)) * 4], 3);
            return writePng(out, padded, pw, ph, PIXELFORMAT_UNCOMPRESSED_R8G8B8);
        }

        // Fine grain (grass, earth, sand) looks like noise to the upscaler, which wipes it flat. Compared: how far the
        // texels stand out from their 3x3 neighbourhood, in the original and in the 4x picture shrunk back.
        struct Grain
        {
            std::vector<float> before, after; // per texel
        };

        Grain grainOf(const Picture &t, const std::vector<uint8_t> &big)
        {
            const int w = t.w, h = t.h;
            std::vector<float> before(size_t(w) * h), after(size_t(w) * h);
            const auto luma = [](const uint8_t *c) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; };
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const size_t i = size_t(y) * w + x;
                    before[i] = luma(&t.rgba[i * 4]);
                    float sum = 0.0f;
                    for (int dy = 0; dy < kScale; ++dy)
                        for (int dx = 0; dx < kScale; ++dx)
                            sum += luma(&big[((size_t(y) * kScale + dy) * w * kScale + size_t(x) * kScale + dx) * 4]);
                    after[i] = sum / (kScale * kScale);
                }
            const bool wrapX = repeats(t, true), wrapY = repeats(t, false);
            const auto grain = [&](const std::vector<float> &v, int x, int y)
            {
                float sum = 0.0f;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        sum += v[size_t(edge(y + dy, h, wrapY)) * w + edge(x + dx, w, wrapX)];
                return v[size_t(y) * w + x] - sum / 9.0f;
            };
            Grain out{std::vector<float>(before.size()), std::vector<float>(after.size())};
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    out.before[size_t(y) * w + x] = grain(before, x, y);
                    out.after[size_t(y) * w + x] = grain(after, x, y);
                }
            return out;
        }

        // Under half left (the battlefield grass keeps about a fifth, stone and cloth most of it): grain lost.
        bool grainLost(const Grain &g)
        {
            double a = 0.0, b = 0.0;
            for (size_t i = 0; i < g.before.size(); ++i)
            {
                a += double(g.before[i]) * g.before[i];
                b += double(g.after[i]) * g.after[i];
            }
            return b < 0.25 * a; // squares: under half the grain
        }

        // The same loss in one part of a texture (fog, or a woven pattern in place of earth): there the original, enlarged
        // smoothly (plain), is blended back in. Judged every 8 texels over 24x24, by the share of the original's own grain
        // still there, so invented detail does not count. The picture is not touched where nothing was lost.
        bool restoreGrain(const Picture &t, const Grain &g, const std::vector<uint8_t> &plain, std::vector<uint8_t> &big)
        {
            constexpr int kCell = 8;
            constexpr double kAllLost = 0.35, kKept = 0.65, kVisible = 1.5; // shares kept; grain (RMS, of 255) worth keeping
            const int w = t.w, h = t.h, cw = (w + kCell - 1) / kCell, ch = (h + kCell - 1) / kCell;
            const bool wrapX = repeats(t, true), wrapY = repeats(t, false);
            std::vector<double> own(size_t(cw) * ch), shared(own.size()), texels(own.size());
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const size_t i = size_t(y) * w + x, c = size_t(y / kCell) * cw + x / kCell;
                    own[c] += double(g.before[i]) * g.before[i];
                    shared[c] += double(g.before[i]) * g.after[i];
                    texels[c] += 1.0;
                }
            std::vector<float> weight(own.size()); // of the original
            bool any = false;
            for (int cy = 0; cy < ch; ++cy)
                for (int cx = 0; cx < cw; ++cx)
                {
                    double a = 0.0, b = 0.0, n = 0.0;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                        {
                            const size_t c = size_t(edge(cy + dy, ch, wrapY)) * cw + edge(cx + dx, cw, wrapX);
                            a += own[c];
                            b += shared[c];
                            n += texels[c];
                        }
                    if (a < kVisible * kVisible * n)
                        continue;
                    const double lost = std::clamp((kKept - b / a) / (kKept - kAllLost), 0.0, 1.0);
                    weight[size_t(cy) * cw + cx] = float(lost * lost * (3.0 - 2.0 * lost));
                    any |= lost > 0.0;
                }
            if (!any)
                return false;
            constexpr float kStep = float(kCell * kScale);
            for (int y = 0; y < h * kScale; ++y)
                for (int x = 0; x < w * kScale; ++x)
                {
                    const float u = (x + 0.5f) / kStep - 0.5f, v = (y + 0.5f) / kStep - 0.5f;
                    const int x0 = int(u + 1.0f) - 1, y0 = int(v + 1.0f) - 1; // floor: u, v are above -1
                    const float fx = u - x0, fy = v - y0;
                    const auto at = [&](int cx, int cy) { return weight[size_t(edge(cy, ch, wrapY)) * cw + edge(cx, cw, wrapX)]; };
                    const float k = (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) +
                                    (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
                    if (k <= 0.0f)
                        continue;
                    const size_t i = size_t(y) * w * kScale + x;
                    for (int c = 0; c < 3; ++c)
                        big[i * 4 + c] = uint8_t(big[i * 4 + c] * (1 - k) + plain[i * 3 + c] * k + 0.5f);
                }
            return true;
        }

        // The upscaler redraws what is only a few texels across, and a face comes out as another face (eyes moved). The
        // 4x picture is therefore made to give the original again when shrunk back: what it differs by is enlarged
        // smoothly and added, a few times over. The upscaler's sharp edges stay.
        void matchOriginal(const Picture &t, std::vector<uint8_t> &big)
        {
            constexpr int kRounds = 8;
            const int w = t.w, h = t.h, bw = w * kScale, bh = h * kScale;
            // The four neighbours a 4x pixel lies between, and their weights (Catmull-Rom), per position in a texel.
            int first[kScale];
            float weight[kScale][4];
            for (int p = 0; p < kScale; ++p)
            {
                const float u = (p + 0.5f) / kScale - 0.5f, f = u < 0 ? u + 1 : u;
                first[p] = u < 0 ? -2 : -1;
                weight[p][0] = ((-0.5f * f + 1.0f) * f - 0.5f) * f;
                weight[p][1] = (1.5f * f - 2.5f) * f * f + 1.0f;
                weight[p][2] = ((-1.5f * f + 2.0f) * f + 0.5f) * f;
                weight[p][3] = (0.5f * f - 0.5f) * f * f;
            }
            std::vector<float> x(size_t(bw) * bh), error(size_t(w) * h), wide(size_t(bw) * h);
            for (int c = 0; c < 3; ++c)
            {
                for (size_t i = 0; i < x.size(); ++i)
                    x[i] = big[i * 4 + c];
                for (int round = 0; round < kRounds; ++round)
                {
                    for (int y = 0; y < h; ++y)
                        for (int tx = 0; tx < w; ++tx)
                        {
                            float sum = 0.0f;
                            for (int dy = 0; dy < kScale; ++dy)
                                for (int dx = 0; dx < kScale; ++dx)
                                    sum += std::clamp(x[size_t(y * kScale + dy) * bw + tx * kScale + dx], 0.0f, 255.0f);
                            error[size_t(y) * w + tx] = float(t.rgba[(size_t(y) * w + tx) * 4 + c]) - sum / (kScale * kScale);
                        }
                    for (int y = 0; y < h; ++y)
                        for (int bx = 0; bx < bw; ++bx)
                        {
                            const int p = bx % kScale, from = bx / kScale + first[p];
                            float v = 0.0f;
                            for (int k = 0; k < 4; ++k)
                                v += weight[p][k] * error[size_t(y) * w + std::clamp(from + k, 0, w - 1)];
                            wide[size_t(y) * bw + bx] = v;
                        }
                    for (int by = 0; by < bh; ++by)
                    {
                        const int p = by % kScale, from = by / kScale + first[p];
                        for (int k = 0; k < 4; ++k)
                        {
                            const float *row = &wide[size_t(std::clamp(from + k, 0, h - 1)) * bw];
                            for (int bx = 0; bx < bw; ++bx)
                                x[size_t(by) * bw + bx] += weight[p][k] * row[bx];
                        }
                    }
                }
                for (size_t i = 0; i < x.size(); ++i)
                    big[i * 4 + c] = uint8_t(std::clamp(x[i] + 0.5f, 0.0f, 255.0f));
            }
        }

        enum class Made
        {
            Failed,
            Copy,    // a sharper copy is in the pack
            Original // the upscaler lost its grain: the game's own picture stays
        };

        // The upscaled colours with the border cut off, with the original's colour level and transparency.
        Made writeResult(const Item &item, const fs::path &upscaled, MadeList &made)
        {
            const Picture t = pictureOf(item);
            std::vector<uint8_t> file = readFile(upscaled);
            Image up{};
            if (wholePng(file))
            {
                // raylib builds stb_image without thread-local state (its failure reason is one global): one at a time.
                static std::mutex decoding;
                const std::lock_guard<std::mutex> lock(decoding);
                up = LoadImageFromMemory(".png", file.data(), int(file.size()));
            }
            const int w = t.w * kScale, h = t.h * kScale;
            if (!up.data || up.width != w + 2 * kPad * kScale || up.height != h + 2 * kPad * kScale)
            {
                UnloadImage(up);
                return Made::Failed;
            }
            ImageFormat(&up, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            const uint8_t *src = static_cast<const uint8_t *>(up.data);
            std::vector<uint8_t> px(size_t(w) * h * 4);
            const bool wrapX = repeats(t, true), wrapY = repeats(t, false);
            const auto aiAt = [&](int x, int y)
            { return src + (size_t(y + kPad * kScale) * up.width + x + kPad * kScale) * 4; };
            // gap: how far the upscaled colours are from the original enlarged smoothly (as the console draws it).
            std::vector<float> gap(size_t(w) * h * 3);
            std::vector<uint8_t> plain(gap.size()); // that enlarged original
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const size_t i = size_t(y) * w + x;
                    const float u = (x + 0.5f) / kScale - 0.5f, v = (y + 0.5f) / kScale - 0.5f;
                    const int x0 = int(u + 1.0f) - 1, y0 = int(v + 1.0f) - 1; // floor: u, v are above -1
                    const float fx = u - x0, fy = v - y0;
                    const auto smooth = [&](int c)
                    {
                        // Alpha never wraps: one cut-out edge would bleed into the opposite one.
                        const bool wx = wrapX && c < 3, wy = wrapY && c < 3;
                        const auto at = [&](int tx, int ty)
                        { return float(t.rgba[(size_t(edge(ty, t.h, wy)) * t.w + edge(tx, t.w, wx)) * 4 + c]); };
                        return (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) +
                               (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
                    };
                    for (int c = 0; c < 3; ++c)
                    {
                        const float original = smooth(c);
                        plain[i * 3 + c] = uint8_t(original + 0.5f);
                        gap[i * 3 + c] = original - float(aiAt(x, y)[c]);
                    }
                    px[i * 4 + 3] = uint8_t(smooth(3) + 0.5f); // the transparency is the original's
                }
            // The upscaler shifts colours a little, and not alike on two pieces of one picture. Its colour level
            // (the gap blurred, along the rows and then down the columns) is put back to the original's, so
            // neighbouring pieces and mirrored halves still meet; its fine detail stays.
            std::vector<float> level(gap.size());
            const auto blur = [](const float *in, float *out, int n, size_t step, bool wrap)
            {
                float sum = 0.0f;
                for (int d = -kBlur; d <= kBlur; ++d)
                    sum += in[size_t(edge(d, n, wrap)) * step];
                for (int i = 0; i < n; ++i)
                {
                    out[size_t(i) * step] = sum / (2 * kBlur + 1);
                    sum += in[size_t(edge(i + kBlur + 1, n, wrap)) * step] - in[size_t(edge(i - kBlur, n, wrap)) * step];
                }
            };
            for (int y = 0; y < h; ++y)
                for (int c = 0; c < 3; ++c)
                    blur(&gap[size_t(y) * w * 3 + c], &level[size_t(y) * w * 3 + c], w, 3, wrapX);
            for (int x = 0; x < w; ++x)
                for (int c = 0; c < 3; ++c)
                    blur(&level[size_t(x) * 3 + c], &gap[size_t(x) * 3 + c], h, size_t(w) * 3, wrapY);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const size_t i = size_t(y) * w + x;
                    for (int c = 0; c < 3; ++c)
                        px[i * 4 + c] = uint8_t(std::clamp(float(aiAt(x, y)[c]) + gap[i * 3 + c] + 0.5f, 0.0f, 255.0f));
                }
            UnloadImage(up);
            if (item.character) // faces are on the heads and on every body sheet
                matchOriginal(t, px);
            else
            {
                const Grain grain = grainOf(t, px);
                if (grainLost(grain))
                    return Made::Original;
                restoreGrain(t, grain, plain, px);
            }
            // A body's picture is shorter than its texture: the rows the game never shows repeat the last one.
            const size_t row = size_t(w) * 4;
            px.resize(row * size_t(item.t.height) * kScale);
            for (size_t y = size_t(h); y < size_t(item.t.height) * kScale; ++y)
                std::memcpy(&px[y * row], &px[size_t(h - 1) * row], row);
            return writePng(madeFile(item.t.name), px, w, item.t.height * kScale, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
                            [&](const uint8_t *png, size_t bytes) { return made.add(item.t.name, fingerprint(png, bytes)); })
                       ? Made::Copy
                       : Made::Failed;
        }

        // job(0..count-1) on a few threads; the pack is made while the PC may be in use.
        template <typename Job>
        void inParallel(size_t count, const Job &job)
        {
            std::atomic<size_t> next{0};
            const auto work = [&]
            {
                for (size_t i; (i = next++) < count;)
                    job(i);
            };
            std::vector<std::thread> threads;
            for (unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u); n > 1; --n)
                threads.emplace_back(work);
            work();
            for (std::thread &t : threads)
                t.join();
        }

        // The disc image in memory for as long as the step runs (Windows reads what is touched).
        struct Disc
        {
            HANDLE file = INVALID_HANDLE_VALUE, map = nullptr;
            const uint8_t *data = nullptr;
            size_t size = 0;
            explicit Disc(const fs::path &iso)
            {
                file = CreateFileW(iso.wstring().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
                LARGE_INTEGER s{};
                if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &s))
                    return;
                map = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
                data = map ? static_cast<const uint8_t *>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0)) : nullptr;
                size = size_t(s.QuadPart);
            }
            ~Disc()
            {
                if (data)
                    UnmapViewOfFile(data);
                if (map)
                    CloseHandle(map);
                if (file != INVALID_HANDLE_VALUE)
                    CloseHandle(file);
            }
            Disc(const Disc &) = delete;
            Disc &operator=(const Disc &) = delete;
        };
    }

    bool hdTexturesMade() { return readLine(packDir() / "done.txt") == kRecipe; }

    int hdTexturesMake(const fs::path &iso)
    {
        std::error_code ec;
        SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
        SetTraceLogLevel(LOG_WARNING); // raylib narrates every picture otherwise
        if (std::string why; !checkUsDisc(iso, why))
            return fail("This disc image cannot be used: " + why + ".");
        fs::create_directories(packDir(), ec);
        // One maker at a time per install.
        if (CreateFileW((packDir() / "make.lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr) ==
            INVALID_HANDLE_VALUE)
            return fail("The sharper textures are already being made (or the textures folder cannot be written).");
        progress(0.0, "Finding the textures on the disc");
        const Disc disc(iso);
        const Archive scenery = disc.data ? discFile(disc.data, disc.size, "K3RES.BIN") : Archive{};
        const Archive models = disc.data ? discFile(disc.data, disc.size, "MODELS.BIN") : Archive{};
        if (!scenery.data || !models.data || scenery.size != 1135472640u)
            return fail("Could not read the textures from the disc image.");
        const std::vector<Item> items = findTextures(scenery, models);
        if (items.empty())
            return fail("No textures found on the disc image.");

        // A different recipe makes them all again; made ones are kept, so a stopped run carries on. Only this step's own
        // files go: the folder can hold the player's too.
        const std::string recipe = readLine(packDir() / "recipe.txt");
        // A recipe that is there but cannot be read says nothing about the pack: it must not be taken for another one.
        if (recipe.empty() && fs::file_size(packDir() / "recipe.txt", ec) != 0 && fs::status(packDir() / "recipe.txt", ec).type() != fs::file_type::not_found)
            return fail("Could not read the textures folder: close the game and try again.");
        if (recipe != kRecipe)
        {
            fs::remove(packDir() / "done.txt", ec);
            const MadeList old;
            if (!old.complete())
                return fail("Could not read the textures folder: close the game and try again.");
            for (const std::string &name : old.names())
            {
                if (ec) // never delete textures the done mark still vouches for
                    break;
                const There found = whatIsThere(name, old);
                if (found == There::Unreadable) // keep the list: it still says which pictures are this step's
                    return fail("Could not read a texture already in the textures folder: close the game and try again.");
                if (found == There::Ours)
                    fs::remove(madeFile(name), ec);
            }
            if (!ec)
                fs::remove(madeListFile(), ec);
            if (!ec)
                fs::remove(originalsList(), ec);
            if (ec)
                return fail("Could not replace the old sharper textures: close the game and try again.");
        }
        fs::create_directories(replacementsDir(), ec);
        if (recipe != kRecipe && !(std::ofstream(packDir() / "recipe.txt") << kRecipe << std::endl))
            return fail("Could not write into the textures folder.");

        std::set<std::string> originals;
        {
            std::ifstream f(originalsList());
            for (std::string line; std::getline(f, line);) // a line cut short matches no name: that texture is looked at again
                originals.insert(line);
        }
        MadeList made;
        if (!made.complete())
            return fail("Could not read the textures folder: close the game and try again.");
        std::vector<There> there(items.size());
        inParallel(items.size(), [&](size_t n) { there[n] = whatIsThere(items[n].t.name, made); });
        std::vector<const Item *> todo;
        size_t theirs = 0;
        // Anything to move or remake: not complete from here on, whatever stops the run.
        for (const There t : there)
            if (t == There::Broken || t == There::Unreadable)
            {
                fs::remove(packDir() / "done.txt", ec);
                if (ec)
                    return fail("Could not write into the textures folder: close the game and try again.");
                break;
            }
        for (size_t n = 0; n < items.size(); ++n)
        {
            const std::string &name = items[n].t.name;
            if (there[n] == There::Unreadable)
                return fail("Could not read a texture already in the textures folder: close the game and try again.");
            if (there[n] == There::Broken)
            {
                std::printf("Damaged, set aside: %s.png\n", name.c_str());
                if (!setAside(madeFile(name)))
                    return fail("Could not move a damaged texture away: close the game and try again.");
            }
            theirs += there[n] == There::Theirs && !originals.count(name);
            if ((there[n] == There::Nothing || there[n] == There::Broken) && !originals.count(name))
                todo.push_back(&items[n]);
        }
        size_t failed = 0;
        if (!todo.empty())
        {
            fs::remove(packDir() / "done.txt", ec); // not complete: the game leaves the pack alone meanwhile
            if (ec)
                return fail("Could not write into the textures folder: close the game and try again.");
            progress(0.0, "Getting the AI upscaler (45 MB, once)");
            if (std::string why; !upscalerGet(why))
                return fail(why);
            // A leading line end: a list cut off in the middle of a name must not swallow the next one.
            std::ofstream kept(originalsList(), std::ios::app);
            kept << "\n";

            // The bar goes by picture size, which is what takes the time.
            const auto texels = [](const Item &i) { return double(i.t.width) * i.t.rows; };
            double all = 0.0, done = 0.0;
            for (const Item *i : todo)
                all += texels(*i);
            const fs::path in = workDir() / "in", out = workDir() / "out";
            // Faces take the light model, which keeps them as they are; the rest the detailed one. One run holds one kind.
            std::stable_partition(todo.begin(), todo.end(), [](const Item *i) { return i->face; });
            for (size_t first = 0, end = 0; first < todo.size(); first = end)
            {
                for (end = first + 1; end < todo.size() && end < first + kBatch && todo[end]->face == todo[first]->face; ++end)
                {
                }
                progress(done / all, "Sharpening textures: " + std::to_string(first) + " of " + std::to_string(todo.size()));
                fs::remove_all(workDir(), ec);
                if (ec) // an old picture left in it could pass for this run's
                    return fail("Could not clear the textures work folder: close anything using it and try again.");
                fs::create_directories(in, ec);
                fs::create_directories(out, ec);
                std::atomic<bool> written{true};
                inParallel(end - first, [&](size_t n)
                           {
                    const Item &i = *todo[first + n];
                    if (!writeInput(pictureOf(i), in / (i.t.name + ".png")))
                        written = false; });
                if (!written)
                    return fail("Could not write into the textures folder (is the disk full?).");
                const wchar_t *const model = todo[first]->face ? L"realesr-animevideov3" : L"realesrgan-x4plus";
                if (!upscalerRun(L"-i " + q(in) + L" -o " + q(out) + L" -n " + model + L" -s 4 -f png") && fs::is_empty(out, ec))
                    return fail("Real-ESRGAN failed (it needs a Vulkan graphics driver).");
                std::vector<Made> results(end - first, Made::Failed);
                inParallel(end - first, [&](size_t n)
                           {
                    const std::string &name = todo[first + n]->t.name;
                    results[n] = writeResult(*todo[first + n], out / (name + ".png"), made); });
                for (size_t n = 0; n < results.size(); ++n)
                {
                    failed += results[n] == Made::Failed;
                    if (results[n] == Made::Original)
                    {
                        kept << todo[first + n]->t.name << "\n";
                        originals.insert(todo[first + n]->t.name);
                    }
                    done += texels(*todo[first + n]);
                }
                kept.flush();
                if (!kept)
                    return fail("Could not write into the textures folder (is the disk full?).");
            }
            fs::remove_all(workDir(), ec);
        }
        if (failed)
            return fail(std::to_string(failed) + " of " + std::to_string(items.size()) + " textures could not be made; run this step again to retry them.");
        std::ofstream marker(packDir() / "done.txt");
        marker << kRecipe << "\n";
        marker.close();
        if (!marker)
            return fail("Could not write the textures' done mark: run this step again.");
        size_t stay = 0;
        for (const Item &i : items)
            stay += originals.count(i.t.name);
        progress(1.0, "Done: " + std::to_string(items.size() - stay - theirs) + " textures sharpened, " + std::to_string(stay) + " left as they are" +
                          (theirs ? ", " + std::to_string(theirs) + " of your own kept" : ""));
        return 0;
    }
}
