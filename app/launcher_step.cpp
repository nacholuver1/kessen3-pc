// From Kessen II PC's launcher job (GPL-3.0, app/hd_textures.cpp there), made one class for both steps.
#include "launcher_step.h"
#include "win_platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#include <exception>
#include <thread>

namespace kessen2
{
    void LauncherStep::setMessage(const std::string &m)
    {
        std::lock_guard<std::mutex> lock(mu_);
        message_ = m;
    }

    std::string LauncherStep::message() const
    {
        std::lock_guard<std::mutex> lock(mu_);
        return message_;
    }

    void LauncherStep::fail()
    {
        failed_ = true;
        setMessage(std::string("Could not start making the ") + name_ + ".");
    }

    void LauncherStep::start()
    {
        if (running_)
            return;
        if (reader_.joinable()) // the last run's, already at its end
            reader_.join();
        finished_ = false;
        const std::filesystem::path self = winExePath();
        std::wstring cmd = L"\"" + self.wstring() + L"\" " + flag_ + L" --iso \"" + iso_.wstring() + L"\"";
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        HANDLE read = nullptr, write = nullptr;
        if (!CreatePipe(&read, &write, &sa, 0))
            return fail();
        SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = write;
        si.hStdError = write;
        PROCESS_INFORMATION pi{};
        bool ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                                 self.parent_path().wstring().c_str(), &si, &pi);
        CloseHandle(write);
        // In a job before it runs: whatever it starts is in the job from birth, so Stop cannot miss a helper.
        HANDLE job = ok ? CreateJobObjectW(nullptr, nullptr) : nullptr;
        if (ok)
        {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
            li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            ok = job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li) &&
                 AssignProcessToJobObject(job, pi.hProcess);
            ok = ok && ResumeThread(pi.hThread) != DWORD(-1);
            if (!ok)
            {
                TerminateProcess(pi.hProcess, 1); // still suspended: it never ran
                CloseHandle(pi.hProcess);
            }
            CloseHandle(pi.hThread);
        }
        if (!ok)
        {
            if (job)
                CloseHandle(job);
            CloseHandle(read);
            return fail();
        }
        {
            std::lock_guard<std::mutex> lock(mu_);
            job_ = job;
        }
        progress_ = 0.0;
        failed_ = false;
        stopped_ = false;
        running_ = true;
        setMessage("Starting");
        try
        {
        reader_ = std::thread([this, read, proc = pi.hProcess]
                    {
            // The child's lines: "progress <f> <text>" moves the bar; other lines that are not log lines are shown.
            std::string pending;
            char buf[512];
            DWORD n = 0;
            while (ReadFile(read, buf, sizeof buf, &n, nullptr) && n)
            {
                pending.append(buf, n);
                for (size_t nl; (nl = pending.find('\n')) != std::string::npos;)
                {
                    std::string line = pending.substr(0, nl);
                    pending.erase(0, nl + 1);
                    if (!line.empty() && line.back() == '\r')
                        line.pop_back();
                    double f = 0.0;
                    int used = 0;
                    if (std::sscanf(line.c_str(), "progress %lf %n", &f, &used) == 1 && used > 0)
                    {
                        progress_ = f;
                        setMessage(line.substr(size_t(used)));
                    }
                    else if (!line.empty() && line[0] != '[' && line.rfind("INFO", 0) != 0)
                        setMessage(line);
                }
            }
            CloseHandle(read);
            // It may close the pipe before it ends: wait in steps, so that a Stop that could not end it is noticed.
            for (int late = 0; WaitForSingleObject(proc, 200) == WAIT_TIMEOUT && late < 25; late += stopped_ ? 1 : 0)
            {
            }
            DWORD code = 1;
            GetExitCodeProcess(proc, &code);
            {
                std::lock_guard<std::mutex> lock(mu_);
                CloseHandle(proc);
                if (job_)
                    CloseHandle(job_);
                job_ = nullptr;
            }
            failed_ = code != 0 && !stopped_;
            finished_ = !stopped_ || code == 0; // a Stop that came after it had ended well changes nothing
            running_ = false; });
        }
        catch (const std::exception &) // no thread to watch it: end the step and say so
        {
            {
                std::lock_guard<std::mutex> lock(mu_);
                CloseHandle(job_); // kill-on-close: the step goes with it
                job_ = nullptr;
            }
            CloseHandle(read);
            CloseHandle(pi.hProcess);
            running_ = false;
            fail();
        }
    }

    void LauncherStep::stop()
    {
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (job_)
            {
                stopped_ = true;
                if (!TerminateJobObject(job_, 1)) // the step and its helpers
                {
                    CloseHandle(job_); // kill-on-close
                    job_ = nullptr;
                }
            }
        }
        // The reader ends once the processes have closed the pipe. Not for ever: after 10 s its read is cancelled, so
        // that it has ended before the game starts or this object goes.
        for (int i = 0; running_; ++i)
        {
            if (i >= 1000 && reader_.joinable())
                CancelSynchronousIo(reinterpret_cast<HANDLE>(reader_.native_handle()));
            Sleep(10);
        }
        if (reader_.joinable())
            reader_.join();
    }
}
