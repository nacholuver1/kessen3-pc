// A step the launcher runs as a child process of this exe (--make-hd-textures, --make-ai-movies), with its progress.
// Apart from launcher.cpp because windows.h and raylib.h clash.
#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace kessen2
{
    class LauncherStep
    {
    public:
        LauncherStep(const wchar_t *flag, const char *name) : flag_(flag), name_(name) {}
        ~LauncherStep() { stop(); } // the reader uses this object: it ends first

        void setIso(const std::filesystem::path &iso) { iso_ = iso; }
        void start();
        void stop(); // ends the step and its helpers and waits; what it has made stays
        bool running() const { return running_; }
        bool failed() const { return failed_; } // not after stop()
        double progress() const { return progress_; }
        bool takeFinished() { return finished_.exchange(false); } // true once per run that has ended
        std::string message() const;

    private:
        void setMessage(const std::string &m);
        void fail();

        const wchar_t *flag_;
        const char *name_;
        std::filesystem::path iso_;
        mutable std::mutex mu_;
        std::string message_;
        void *job_ = nullptr; // the running step and everything it starts
        std::atomic<bool> running_{false}, failed_{false}, stopped_{false}, finished_{false};
        std::thread reader_;
        std::atomic<double> progress_{0.0};
    };
}
