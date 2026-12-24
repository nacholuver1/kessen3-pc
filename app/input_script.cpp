// Scripted controller input for unattended runs: --input "8:cross 10:start 12.5:cross*3 30:lup/2 ...".
// Each step is <seconds>:<input>[+<input>...][/<hold seconds>][*<repeat every second N times>],
// times in seconds of game time (VBlank count / 59.94). A step holds its inputs for 0.25 s unless
// /<hold> says otherwise. Inputs are pad buttons (cross, start, up, ...) and full stick
// deflections: lup, ldown, lleft, lright (left stick) and rup, rdown, rleft, rright (right stick).
// PS2X_INPUT_LIVE=<file>: while a scripted run goes on, lines appended to that file are read and run as more script,
// their times counted from the moment the line is read ("0:cross 1.5:lup/2"), so a test can react to what is on
// screen. Only whole lines (ending in a newline) are taken; lines already there when the run starts are not.
// Diagnostics only.
#include "input_script.h"

#include "ps2_runtime.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

namespace
{
    struct Step
    {
        double at = 0.0;
        double hold = 0.25;
        uint16_t mask = 0;
        uint32_t sticks = PSPadBackend::kSticksCentred; // lx | ly << 8 | rx << 16 | ry << 24
    };
    std::vector<Step> g_steps;

    uint16_t buttonMask(const std::string &name)
    {
        static const struct { const char *name; uint16_t mask; } kButtons[] = {
            {"select", 0x0001}, {"l3", 0x0002}, {"r3", 0x0004}, {"start", 0x0008},
            {"up", 0x0010}, {"right", 0x0020}, {"down", 0x0040}, {"left", 0x0080},
            {"l2", 0x0100}, {"r2", 0x0200}, {"l1", 0x0400}, {"r1", 0x0800},
            {"triangle", 0x1000}, {"circle", 0x2000}, {"cross", 0x4000}, {"square", 0x8000}};
        for (const auto &b : kButtons)
        {
            if (name == b.name)
                return b.mask;
        }
        return 0;
    }

    // A stick name sets one axis byte: returns false if the name is not a stick.
    bool applyStick(const std::string &name, uint32_t &sticks)
    {
        static const struct { const char *name; int axis; uint8_t value; } kSticks[] = {
            {"lleft", 0, 0x00}, {"lright", 0, 0xFF}, {"lup", 1, 0x00}, {"ldown", 1, 0xFF},
            {"rleft", 2, 0x00}, {"rright", 2, 0xFF}, {"rup", 3, 0x00}, {"rdown", 3, 0xFF}};
        for (const auto &s : kSticks)
        {
            if (name == s.name)
            {
                sticks = (sticks & ~(0xFFu << (8 * s.axis))) | (uint32_t(s.value) << (8 * s.axis));
                return true;
            }
        }
        return false;
    }
}

namespace kessen2
{
    static bool parseSteps(const std::string &script);

    bool parseInputScript(const std::string &script)
    {
        const size_t before = g_steps.size();
        const bool ok = script.find('\0') == std::string::npos && parseSteps(script) && g_steps.size() > before;
        if (!ok)
            g_steps.resize(before); // all of a script or none of it
        return ok;
    }

    static bool parseSteps(const std::string &script)
    {
        std::istringstream in(script);
        std::string token;
        while (in >> token)
        {
            const size_t colon = token.find(':');
            if (colon == std::string::npos)
                return false;
            char *end = nullptr;
            const double at = std::strtod(token.c_str(), &end);
            if (colon == 0 || end != token.c_str() + colon || !std::isfinite(at) || at < 0.0)
                return false;
            std::string rest = token.substr(colon + 1);
            int repeat = 1;
            const size_t star = rest.find('*');
            if (star != std::string::npos)
            {
                const long n = std::strtol(rest.c_str() + star + 1, &end, 10);
                if (*end != '\0' || n < 1 || n > 1000)
                    return false;
                repeat = static_cast<int>(n);
                rest = rest.substr(0, star);
                if (rest.empty())
                    return false;
            }
            double hold = 0.25;
            const size_t slash = rest.find('/');
            if (slash != std::string::npos)
            {
                hold = std::strtod(rest.c_str() + slash + 1, &end);
                if (end == rest.c_str() + slash + 1 || *end != '\0' || !(hold > 0.0 && hold <= 600.0))
                    return false;
                rest = rest.substr(0, slash);
            }
            Step step;
            step.at = at;
            step.hold = hold;
            size_t pos = 0;
            while (pos <= rest.size())
            {
                const size_t plus = rest.find('+', pos);
                std::string name = rest.substr(pos, plus == std::string::npos ? std::string::npos : plus - pos);
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (!applyStick(name, step.sticks))
                {
                    const uint16_t m = buttonMask(name);
                    if (m == 0)
                        return false;
                    step.mask |= m;
                }
                if (plus == std::string::npos)
                    break;
                pos = plus + 1;
            }
            for (int i = 0; i < repeat; ++i)
            {
                Step s = step;
                s.at = at + i;
                g_steps.push_back(s);
            }
        }
        return !g_steps.empty();
    }

    bool hasInputScript()
    {
        return !g_steps.empty();
    }

    // Appends the file's new whole lines to the script, timed from `now`.
    static void readLiveInput(double now)
    {
        static const char *path = std::getenv("PS2X_INPUT_LIVE");
        if (!path || !*path)
            return;
        static double next = 0.0;
        if (now < next)
            return;
        next = now + 0.25;
        // What the file holds at the first look is left over from an earlier run: skip it.
        static std::streamoff done = -1;
        static bool midLine = false; // the leftover ends inside a line: drop the rest of that line too
        std::ifstream f(path, std::ios::binary);
        if (done < 0)
        {
            if (!f || !f.seekg(0, std::ios::end))
                return; // not readable yet (make the file before the run): look again
            done = static_cast<std::streamoff>(f.tellg());
            char last = '\n';
            if (done > 0 && f.seekg(done - 1))
                f.get(last);
            midLine = last != '\n';
            return;
        }
        if (!f || !f.seekg(0, std::ios::end))
            return;
        const std::streamoff size = f.tellg();
        if (size < 0)
            return; // size unknown: try again later
        if (size < done)
        {
            done = 0; // the file was replaced by a shorter one
            midLine = false;
        }
        if (!f.seekg(done))
            return;
        std::string line;
        while (std::getline(f, line) && !f.eof()) // eof here = the line has no newline yet
        {
            done += static_cast<std::streamoff>(line.size()) + 1;
            if (midLine)
            {
                midLine = false;
                continue;
            }
            if (line.find_first_not_of(" \t\r") == std::string::npos)
                continue;
            const size_t before = g_steps.size();
            const bool ok = parseInputScript(line);
            for (size_t i = before; i < g_steps.size(); ++i)
                g_steps[i].at += now;
            std::cout << "[kessen3] live input t=" << now << (ok ? " took: " : " REJECTED: ") << line << std::endl;
        }
    }

    // Called from the per-frame callback with the seconds since the run started.
    void applyInputScript(PS2Runtime &runtime, double seconds)
    {
        readLiveInput(seconds);
        uint16_t mask = 0;
        uint32_t sticks = PSPadBackend::kSticksCentred;
        for (const Step &s : g_steps)
        {
            if (seconds >= s.at && seconds < s.at + s.hold)
            {
                mask |= s.mask;
                for (int axis = 0; axis < 4; ++axis)
                {
                    const uint32_t v = (s.sticks >> (8 * axis)) & 0xFFu;
                    if (v != 0x80u)
                        sticks = (sticks & ~(0xFFu << (8 * axis))) | (v << (8 * axis));
                }
            }
        }
        static uint16_t lastMask = 0;
        static uint32_t lastSticks = PSPadBackend::kSticksCentred;
        if (mask != lastMask || sticks != lastSticks)
        {
            if (mask != 0 || sticks != PSPadBackend::kSticksCentred)
                std::cout << "[kessen3] input t=" << seconds << " buttons=0x" << std::hex << mask
                          << " sticks=0x" << sticks << std::dec << std::endl;
            lastMask = mask;
            lastSticks = sticks;
            runtime.padBackend().setScriptedButtons(mask);
            runtime.padBackend().setScriptedSticks(sticks);
        }
    }
}
