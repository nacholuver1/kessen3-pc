// Non-blocking log output to a disk file: see async_log.cpp.
#pragma once

namespace kessen2
{
    // For stdout/stderr that are disk files: puts a pipe and a bounded memory queue in front of the file. Does
    // nothing for a console, pipe or NUL, or with PS2X_ASYNC_LOG=0. Call once, first in main().
    void asyncLogStart();
    // Waits, for 10 s in all, until the queued output is on disk; if it is not, asks for a note saying so to be
    // written to the log. Needed before std::_Exit (return from main and exit() do it by themselves).
    void asyncLogFinish();
    // Call after pointing stdout/stderr somewhere else (winRedirectLog): they write directly again, and
    // asyncLogFinish no longer flushes them (a flush to a disk file could block past its limit).
    void asyncLogStreamsReopened();
}
