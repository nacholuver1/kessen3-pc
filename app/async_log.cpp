// Non-blocking log output (2026-12-22: the game thread stalled for seconds writing its log to a busy disk).
//
// A stdout/stderr that is a disk file becomes the write end of a pipe, so std::cout/cerr, printf, fprintf and direct
// WriteFile calls on the standard handles are all covered. Per stream, a reader thread only moves bytes from the pipe
// into a memory ring and a writer thread writes the ring to the file, so a slow disk fills the ring and never stops
// the caller. A full ring drops bytes and leaves a note at that place. Two handles to one file share one pipe.
// Installed once, never removed. The ring is single producer, single consumer and uses no locks, so that waiting for
// it (at exit or in a crash) cannot deadlock.
//
// Not covered: consoles and pipes (left as they were), files opened by path, and output still queued when the process
// is killed (TerminateProcess, Task Manager, fail-fast such as heap corruption or /GS failures).
#include "async_log.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <thread>

#ifndef K3_ASYNC_LOG_RING
#define K3_ASYNC_LOG_RING (16u << 20) // bytes per stream; committed by Windows only as used
#endif

namespace kessen2
{
    namespace
    {
        struct Stream
        {
            HANDLE pipe = nullptr; // read end
            HANDLE out = nullptr;  // the file
            char *ring = nullptr;
            std::atomic<uint64_t> head{0}, tail{0}; // bytes queued (reader) / written (writer) since the start
            std::atomic<bool> reading{false};       // the reader holds bytes not yet counted in head
            std::atomic<bool> dropping{false};      // bytes were dropped and the note is not queued yet
            std::atomic<bool> noted{false};         // the writer has written the "not written" note
            std::atomic<bool> quit{false};          // setup failed: the writer ends
        };

        // All plain or constant-initialised: usable at any time during exit.
        Stream *g_stream[2] = {}; // leaked on purpose: the threads run until the process ends
        DWORD g_thread[4] = {};
        std::atomic<bool> g_on{false};
        bool g_queued[2] = {}; // stdout, stderr go through a queue
        std::atomic<bool> g_expired{false};

        constexpr DWORD kChunk = 1u << 16; // most the reader takes from the pipe at once
        constexpr DWORD kNote = 128;

        void readerLoop(Stream *s)
        {
            char scratch[4096];
            uint64_t lostBytes = 0, lostLines = 0;
            for (;;)
            {
                const uint64_t head = s->head;
                const size_t free = K3_ASYNC_LOG_RING - static_cast<size_t>(head - s->tail);
                if (lostBytes && free >= kNote) // the note goes where the gap is, before anything newer
                {
                    char note[128];
                    const int n = std::snprintf(note, sizeof(note), "\r\n[asynclog] queue full: dropped %llu lines (%llu bytes)\r\n",
                                                static_cast<unsigned long long>(lostLines), static_cast<unsigned long long>(lostBytes));
                    for (int i = 0; i < n; ++i)
                        s->ring[(head + i) % K3_ASYNC_LOG_RING] = note[i];
                    s->head = head + n;
                    s->dropping = false;
                    lostBytes = lostLines = 0;
                    continue;
                }
                DWORD avail = 0, moved = 0;
                if (PeekNamedPipe(s->pipe, nullptr, 0, nullptr, &avail, nullptr) && avail)
                {
                    s->reading = true;
                    const size_t at = static_cast<size_t>(head % K3_ASYNC_LOG_RING);
                    const size_t space = lostBytes ? 0 : std::min<size_t>(free, K3_ASYNC_LOG_RING - at);
                    char *to = space ? s->ring + at : scratch;
                    const DWORD room = DWORD(std::min<size_t>(space ? space : sizeof(scratch), kChunk));
                    if (ReadFile(s->pipe, to, std::min(avail, room), &moved, nullptr))
                    {
                        if (space)
                            s->head = head + moved;
                        else
                        {
                            lostBytes += moved;
                            lostLines += std::count(scratch, scratch + moved, '\n');
                            s->dropping = true;
                        }
                    }
                    s->reading = false;
                }
                if (!moved)
                    Sleep(5);
            }
        }

        void writeAll(HANDLE out, const char *data, DWORD size)
        {
            while (size)
            {
                DWORD n = 0;
                // Offset all ones = atomic append: an appending redirection (>>) keeps its lines, and two separately
                // opened handles on one file cannot write over each other.
                OVERLAPPED end{};
                end.Offset = end.OffsetHigh = 0xFFFFFFFF;
                if (!WriteFile(out, data, size, &n, &end) || !n)
                    return; // full or vanished disk: discard rather than spin
                data += n;
                size -= n;
            }
        }

        void writerLoop(Stream *s)
        {
            for (;;)
            {
                const uint64_t tail = s->tail;
                uint64_t queued = s->head - tail;
                if (g_expired && !s->noted)
                {
                    queued = s->head - tail; // again: the value above may be from before the deadline
                    if (queued)
                    {
                        char note[128];
                        const int n = std::snprintf(note, sizeof(note), "\r\n[asynclog] exit deadline: %llu bytes not yet written\r\n",
                                                    static_cast<unsigned long long>(queued));
                        writeAll(s->out, note, DWORD(n));
                    }
                    s->noted = true;
                }
                if (!queued)
                {
                    if (s->quit)
                        return;
                    Sleep(5);
                    continue;
                }
                const size_t at = static_cast<size_t>(tail % K3_ASYNC_LOG_RING);
                const size_t size = std::min<size_t>({static_cast<size_t>(queued), K3_ASYNC_LOG_RING - at, 1u << 16});
                writeAll(s->out, s->ring + at, DWORD(size)); // the reader never touches queued bytes
                s->tail = tail + size;
            }
        }

        // No locks, no allocation, no CRT streams: also runs in the crash handlers.
        void waitForDisk(DWORD limitMs)
        {
            if (!g_on)
                return;
            const DWORD self = GetCurrentThreadId();
            for (DWORD id : g_thread)
                if (id == self)
                    return; // a log thread itself failed: nothing would drain
            uint64_t target[2] = {}; // what was queued or in the pipe on entry: a thread still logging cannot hold us
            for (int i = 0; i < 2; ++i)
                if (Stream *s = g_stream[i])
                {
                    DWORD avail = 0;
                    PeekNamedPipe(s->pipe, nullptr, 0, nullptr, &avail, nullptr);
                    // Pipe first, then head. Added: one chunk the reader may hold, not yet in head, and one drop note.
                    target[i] = s->head + avail + kChunk + kNote;
                }
            const ULONGLONG start = GetTickCount64();
            for (;;)
            {
                bool done = true;
                for (int i = 0; i < 2; ++i)
                    if (Stream *s = g_stream[i])
                    {
                        DWORD avail = 0; // order matters: pipe, then reading, then the counters
                        PeekNamedPipe(s->pipe, nullptr, 0, nullptr, &avail, nullptr);
                        const bool idle = !avail && !s->reading && !s->dropping && s->head == s->tail;
                        done = done && (idle || s->tail >= target[i]);
                    }
                if (done)
                    return;
                if (GetTickCount64() - start >= limitMs - 1000) // the last second is for the note
                    break;
                Sleep(2);
            }
            g_expired = true; // the writers add the note after the write they are in
            while (GetTickCount64() - start < limitMs)
            {
                bool noted = true;
                for (Stream *s : g_stream)
                    noted = noted && (!s || s->noted);
                if (noted)
                    return;
                Sleep(2);
            }
        }

        LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;

        LONG WINAPI crashFilter(EXCEPTION_POINTERS *info)
        {
            waitForDisk(5000);
            return g_previousFilter ? g_previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
        }

        void onAbort(int) // abort(), and so std::terminate; returning lets abort finish
        {
            waitForDisk(5000);
        }

        bool sameFile(HANDLE a, HANDLE b)
        {
            using Compare = BOOL(WINAPI *)(HANDLE, HANDLE);
            const auto compare = reinterpret_cast<Compare>(
                reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "CompareObjectHandles")));
            return a == b || (compare && compare(a, b));
        }

        // Points the given fds at a new pipe that ends up in `out`.
        void makeStream(int slot, HANDLE out, int fdA, int fdB)
        {
            HANDLE read = nullptr, write = nullptr;
            if (!CreatePipe(&read, &write, nullptr, 1u << 20))
                return;
            char *ring = static_cast<char *>(std::malloc(K3_ASYNC_LOG_RING));
            const int fd = ring ? _open_osfhandle(reinterpret_cast<intptr_t>(write), _O_TEXT) : -1;
            if (fd < 0)
            {
                std::free(ring);
                CloseHandle(read);
                CloseHandle(write);
                return;
            }
            Stream *s = nullptr;
            std::thread writer, reader;
            try // no memory or no more threads: this stream stays as it was
            {
                s = new Stream;
                s->pipe = read;
                s->out = out;
                s->ring = ring;
                writer = std::thread(writerLoop, s);
                reader = std::thread(readerLoop, s);
            }
            catch (...)
            {
                if (writer.joinable())
                {
                    s->quit = true;
                    writer.join();
                }
                delete s;
                std::free(ring);
                CloseHandle(read);
                _close(fd); // and with it the write end
                return;
            }
            g_thread[slot * 2] = GetThreadId(reader.native_handle());
            g_thread[slot * 2 + 1] = GetThreadId(writer.native_handle());
            reader.detach();
            writer.detach();
            g_stream[slot] = s;
            for (int target : {fdA, fdB})
            {
                if (target < 0)
                    continue;
                const int mode = _setmode(target, _O_BINARY); // text or binary stays as the stream had it
                if (_dup2(fd, target) == 0)
                {
                    if (mode != -1)
                        _setmode(target, mode);
                    const bool isOut = target == _fileno(stdout);
                    g_queued[isOut ? 0 : 1] = true;
                    SetStdHandle(isOut ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(target)));
                }
                else if (mode != -1)
                    _setmode(target, mode);
            }
            _close(fd);
        }

// Destroyed after every other static object of the program, so their last lines are written too.
#pragma warning(push)
#pragma warning(disable : 4073) // initialisers put in library initialisation area: on purpose
#pragma init_seg(lib)
#pragma warning(pop)
        struct FinishAtExit
        {
            ~FinishAtExit() { asyncLogFinish(); }
        } g_finishAtExit;
    }

    void asyncLogStart()
    {
        const char *env = std::getenv("PS2X_ASYNC_LOG");
        if (g_on || (env && std::strcmp(env, "0") == 0))
            return;
        std::fflush(stdout);
        std::fflush(stderr);
        const int fd[2] = {_fileno(stdout), _fileno(stderr)};
        HANDLE out[2] = {};
        for (int i = 0; i < 2; ++i)
        {
            // The duplicate keeps the file open once fd 1/2 point at the pipe.
            const int saved = fd[i] >= 0 ? _dup(fd[i]) : -1;
            const HANDLE h = saved >= 0 ? reinterpret_cast<HANDLE>(_get_osfhandle(saved)) : nullptr;
            if (h && GetFileType(h) == FILE_TYPE_DISK)
                out[i] = h;
            else if (saved >= 0)
                _close(saved);
        }
        if (!out[0] && !out[1])
            return;
        // stdio's buffering is left as it was: stdout and stderr interleave as they did on the file itself. Text still
        // in stdout's stdio buffer (not yet flushed) is lost in a crash, as before.
        if (out[0] && out[1] && sameFile(out[0], out[1]))
            makeStream(0, out[0], fd[0], fd[1]);
        else
            for (int i = 0; i < 2; ++i)
                if (out[i])
                    makeStream(i, out[i], fd[i], -1);
        g_on = g_stream[0] || g_stream[1];
        if (g_on)
        {
            std::signal(SIGABRT, onAbort);
            g_previousFilter = SetUnhandledExceptionFilter(crashFilter);
        }
    }

    void asyncLogStreamsReopened()
    {
        g_queued[0] = g_queued[1] = false;
    }

    void asyncLogFinish()
    {
        // Only the queued streams: these are memory writes (the reader keeps the pipe empty). An untouched console
        // or pipe could block here.
        if (g_queued[0])
            std::fflush(stdout);
        if (g_queued[1])
            std::fflush(stderr);
        waitForDisk(10000);
    }
}
