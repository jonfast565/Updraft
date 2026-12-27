#include "WinChild.h"

#include "EnvBlock.h"
#include "PauseClock.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "WinProgram.h"

#include <algorithm>
#include <cstdlib>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
#include <FindDirectory.h>
#include <image.h>
#endif
#endif

namespace updraft::base
{

#ifdef _WIN32
WinChild::~WinChild()
{
    if (m_clock.stopped())
    {
        m_suspended.resumeAll(); // never leaves a process suspended behind
    }

    if (m_read)
    {
        CloseHandle(m_read);
    }

    if (m_readErr)
    {
        CloseHandle(m_readErr);
    }

    if (m_pi.hProcess)
    {
        CloseHandle(m_pi.hProcess);
    }

    if (m_pi.hThread)
    {
        CloseHandle(m_pi.hThread);
    }

    if (m_job)
    {
        CloseHandle(m_job);
    }
}

Process::Outcome WinChild::run(const std::string& program, const std::vector<std::string>& args)
{
    if (!spawn(program, args))
    {
        return std::move(m_out);
    }

    m_out.started = true;
    m_clock = PauseClock(m_options.timeoutMs);
    drain();
    finish();
    return std::move(m_out);
}

bool WinChild::spawn(const std::string& program, const std::vector<std::string>& args)
{
    SECURITY_ATTRIBUTES sa{ sizeof sa, nullptr, TRUE };
    HANDLE write = nullptr;

    if (!CreatePipe(&m_read, &write, &sa, 0))
    {
        m_out.error = "CreatePipe failed";
        return false;
    }

    SetHandleInformation(m_read, HANDLE_FLAG_INHERIT, 0);
    HANDLE writeErr = nullptr;

    const bool separate =
        !m_options.mergeStderr && m_options.captureStderr && !m_options.discardOutput && !m_options.forwardOutput;
    if (separate && !CreatePipe(&m_readErr, &writeErr, &sa, 0))
    {
        CloseHandle(write);
        m_out.error = "CreatePipe failed";
        return false;
    }

    if (m_readErr)
    {
        SetHandleInformation(m_readErr, HANDLE_FLAG_INHERIT, 0);
    }

    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    HANDLE nulOut = m_options.discardOutput ? CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                                          &sa, OPEN_EXISTING, 0, nullptr)
                                            : nullptr;
    si.hStdOutput = m_options.forwardOutput ? GetStdHandle(STD_OUTPUT_HANDLE) : nulOut ? nulOut : write;
    HANDLE nulErr =
        !nulOut && !m_options.mergeStderr && m_options.discardStderr
            ? CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr)
            : nullptr;
    si.hStdError = m_options.forwardOutput ? GetStdHandle(STD_ERROR_HANDLE)
                   : nulOut                ? nulOut
                   : m_options.mergeStderr ? write
                   : writeErr              ? writeErr
                   : nulErr                ? nulErr
                                           : GetStdHandle(STD_ERROR_HANDLE);
    std::vector<std::string> argv{ WinProgram::native(program) };

    if (argv.front().empty())
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
    }

    argv.insert(argv.end(), args.begin(), args.end());
    const std::string line = Process::windowsCommandLine(argv);
    std::wstring wline = Fs::path(line).wstring();
    const std::wstring wdir = Fs::path(m_options.workingDir).wstring();
    EnvBlock env(m_options.environment ? &*m_options.environment : nullptr);
    // in a job object, the child starts suspended so nothing it starts can run before it is in the job
    const DWORD flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | (m_options.processGroup ? CREATE_SUSPENDED : 0);
    const BOOL ok =
        !argv.front().empty() && CreateProcessW(nullptr, wline.data(), nullptr, nullptr, TRUE, flags, env.windows(),
                                                wdir.empty() ? nullptr : wdir.c_str(), &si, &m_pi);

    if (ok && m_options.processGroup)
    {
        joinJob();
    }

    if (nulErr && nulErr != INVALID_HANDLE_VALUE)
    {
        CloseHandle(nulErr);
    }

    CloseHandle(write);

    if (writeErr)
    {
        CloseHandle(writeErr);
    }

    if (nul != INVALID_HANDLE_VALUE)
    {
        CloseHandle(nul);
    }

    if (nulOut && nulOut != INVALID_HANDLE_VALUE)
    {
        CloseHandle(nulOut);
    }

    if (!ok)
    {
        m_out.error = "cannot start " + program + " (error " + std::to_string(GetLastError()) + ")";
        return false;
    }

    if (m_options.onStarted)
    {
        m_options.onStarted(std::int64_t(m_pi.dwProcessId));
    }

    return true;
}

void WinChild::joinJob()
{
    m_job = CreateJobObjectW(nullptr, nullptr);

    if (m_job && !AssignProcessToJobObject(m_job, m_pi.hProcess))
    {
        CloseHandle(m_job);
        m_job = nullptr;
    }

    ResumeThread(m_pi.hThread);
}

void WinChild::kill()
{
    if (m_job)
    {
        TerminateJobObject(m_job, 1);
    }
    else
    {
        TerminateProcess(m_pi.hProcess, 1);
    }
}

std::vector<DWORD> WinChild::members() const
{
    if (!m_job)
    {
        return { m_pi.dwProcessId };
    }

    struct List
    {
        JOBOBJECT_BASIC_PROCESS_ID_LIST head;
        ULONG_PTR more[1023];
    } list{};

    list.head.NumberOfAssignedProcesses = 1024;

    if (!QueryInformationJobObject(m_job, JobObjectBasicProcessIdList, &list, sizeof list, nullptr))
    {
        return { m_pi.dwProcessId };
    }

    std::vector<DWORD> out;

    for (DWORD i = 0; i < list.head.NumberOfProcessIdsInList; ++i)
    {
        out.push_back(DWORD(list.head.ProcessIdList[i]));
    }

    return out;
}

void WinChild::applyPause()
{
    const bool want = m_options.paused && m_options.paused();

    if (want == m_clock.stopped())
    {
        return;
    }

    if (want && !m_suspended.suspendAll(members()))
    {
        return; // ntdll without NtSuspendProcess: it keeps running
    }

    if (!want)
    {
        m_suspended.resumeAll();
    }

    want ? m_clock.stop() : m_clock.go();

    if (m_options.onPauseChanged)
    {
        m_options.onPauseChanged(want);
    }
}

void WinChild::drain()
{
    if (m_options.discardOutput || m_options.forwardOutput)
    {
        return;
    }

    while ((m_read || m_readErr) && !m_clock.expired() && !(m_options.cancelled && m_options.cancelled()) &&
           !leftNow() && !m_out.outputTooLarge)
    {
        applyPause();

        const bool got = readFrom(&m_read, m_options.onOutput, &m_out.output);
        const bool gotErr = readFrom(&m_readErr, m_options.onErrorOutput, &m_out.errorOutput);
        if (!got && !gotErr)
        {
            Sleep(10);
        }
    }
}

bool WinChild::readFrom(HANDLE* pipe, const std::function<void(std::string_view)>& sink, std::string* into)
{
    char buf[65536];
    DWORD avail = 0;

    if (!*pipe)
    {
        return false;
    }

    if (!PeekNamedPipe(*pipe, nullptr, 0, nullptr, &avail, nullptr))
    {
        CloseHandle(*pipe);
        *pipe = nullptr;
        return false;
    }

    DWORD n = 0;

    if (avail == 0)
    {
        return false;
    }

    if (!ReadFile(*pipe, buf, std::min<DWORD>(avail, sizeof buf), &n, nullptr) || n == 0)
    {
        CloseHandle(*pipe);
        *pipe = nullptr;
        return false;
    }

    if (sink)
    {
        sink(std::string_view(buf, n));
        return true;
    }

    into->append(buf, n);

    if (m_options.maxOutput && m_out.output.size() + m_out.errorOutput.size() > m_options.maxOutput)
    {
        kill();
        m_out.outputTooLarge = true;
        m_out.error = "printed more than " + std::to_string(m_options.maxOutput) + " bytes";
    }

    return true;
}

void WinChild::finish()
{
    DWORD w = WAIT_TIMEOUT;

    while ((w = WaitForSingleObject(m_pi.hProcess, 100)) == WAIT_TIMEOUT && !m_clock.expired())
    {
        applyPause();

        if (leftNow())
        {
            m_out.error = "left running";
            return;
        }

        if (!m_options.cancelled || !m_options.cancelled())
        {
            continue;
        }

        kill();
        WaitForSingleObject(m_pi.hProcess, 5000);
        m_out.cancelled = true;
        m_out.error = "cancelled";
        return;
    }

    if (w != WAIT_OBJECT_0)
    {
        kill();
        WaitForSingleObject(m_pi.hProcess, 5000);
        m_out.timedOut = true;
        m_out.error = "did not finish in time";
        return;
    }

    DWORD code = 0;
    GetExitCodeProcess(m_pi.hProcess, &code);

    if (m_out.outputTooLarge)
    {
        return;
    }

    m_out.crashed = code >= 0xC0000000u;
    m_out.exitCode = int(code);
}

#endif

} // namespace updraft::base
