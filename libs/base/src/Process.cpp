#include "updraft/base/Process.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>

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
#elif defined(__HAIKU__)
#include <FindDirectory.h>
#include <image.h>
#endif
extern char** environ;
#endif

namespace updraft::base
{

namespace
{

using Clock = std::chrono::steady_clock;

int msLeft(Clock::time_point deadline)
{
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
    return left <= 0 ? 0 : int(std::min<long long>(left, 1000));
}

// The block a child gets: POSIX "NAME=value" pointers ending in null; Windows one UTF-16 string of them, double-null ended.
class EnvBlock
{
public:
    explicit EnvBlock(const Environment* env)
    {
        if (!env)
        {
            return;
        }

        m_entries = env->entries();

        for (std::string& e : m_entries)
        {
            m_ptrs.push_back(e.data());
        }

        m_ptrs.push_back(nullptr);
    }
#ifdef _WIN32
    void* windows()
    {
        if (m_ptrs.empty())
        {
            return nullptr;
        }

        for (const std::string& e : m_entries)
        {
            m_wide += Fs::path(e).wstring();
            m_wide.push_back(L'\0');
        }

        m_wide.push_back(L'\0');

        if (m_entries.empty())
        {
            m_wide.push_back(L'\0');
        }

        return m_wide.data();
    }
#else
    char** posix() { return m_ptrs.empty() ? environ : m_ptrs.data(); }
#endif
private:
    std::vector<std::string> m_entries;
    std::vector<char*> m_ptrs;
#ifdef _WIN32
    std::wstring m_wide;
#endif
};

#ifdef _WIN32
// The program to start, as Windows' own form of path (Fs::utf8 gives forward slashes, which CreateProcess does not take
// for the program it runs). A bare name is looked up here, not by CreateProcess: that one looks beside this program and in
// the current folder first, and for a setup in Downloads anybody may have put an sc.exe there.
class WinProgram
{
public:
    static std::string native(const std::string& program)
    {
        std::string found = program.find_first_of("/\\:") == std::string::npos
                                ? Process::windowsProgram(program, systemFolder(), variable(L"PATH"), &isFile)
                                : program;
        std::replace(found.begin(), found.end(), '/', '\\');
        return found;
    }

private:
    static std::string systemFolder()
    {
        wchar_t dir[MAX_PATH];
        const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
        return n > 0 && n < MAX_PATH ? Fs::utf8(std::filesystem::path(std::wstring(dir, n))) : std::string();
    }

    static std::string variable(const wchar_t* name)
    {
        std::wstring v(32768, L'\0');
        v.resize(GetEnvironmentVariableW(name, v.data(), DWORD(v.size())));
        return Fs::utf8(std::filesystem::path(v));
    }

    static bool isFile(const std::string& path)
    {
        const DWORD a = GetFileAttributesW(Fs::path(path).c_str());
        return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
    }
};
#endif

// The time limit of a child that may be paused: time spent stopped moves the deadline on, so only running time counts.
class PauseClock
{
public:
    explicit PauseClock(int timeoutMs)
        : m_deadline(Clock::now() + std::chrono::milliseconds(timeoutMs))
    {}

    bool expired() const { return !m_stopped && Clock::now() >= m_deadline; }

    int waitMs() const { return m_stopped ? 1000 : msLeft(m_deadline); }

    bool stopped() const { return m_stopped; }

    void stop()
    {
        m_stopped = true;
        m_since = Clock::now();
    }

    void go()
    {
        m_deadline += Clock::now() - m_since;
        m_stopped = false;
    }

private:
    Clock::time_point m_deadline, m_since;
    bool m_stopped = false;
};

#ifndef _WIN32

// The child's working folder: the standard call where the SDK has it, the older _np one elsewhere (glibc, macOS < 26).
int addChdir(posix_spawn_file_actions_t* fa, const std::string& dir)
{
#if defined(__APPLE__) && defined(__MAC_OS_X_VERSION_MIN_REQUIRED) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000
    return posix_spawn_file_actions_addchdir(fa, dir.c_str());
#else
    return posix_spawn_file_actions_addchdir_np(fa, dir.c_str());
#endif
}

// One child process: spawned with its output on a pipe, drained while it runs, reaped on every path.
class PosixChild
{
public:
    explicit PosixChild(const Process::Options& o)
        : m_options(o)
    {}

    ~PosixChild()
    {
        if (m_readFd >= 0)
        {
            ::close(m_readFd);
        }

        if (m_errFd >= 0)
        {
            ::close(m_errFd);
        }
    }

    Process::Outcome run(const std::string& program, const std::vector<std::string>& args)
    {
        if (!spawn(program, args))
        {
            return std::move(m_out);
        }

        m_out.started = true;
        m_clock = PauseClock(m_options.timeoutMs);
        drain();
        reap();
        return std::move(m_out);
    }

private:
    bool spawn(const std::string& program, const std::vector<std::string>& args)
    {
        int fds[2] = { -1, -1 }, errFds[2] = { -1, -1 };
        const bool capturing = !m_options.discardOutput && !m_options.forwardOutput;

        if (capturing && !PosixChild::openPipe(fds, &m_out.error))
        {
            return false;
        }

        if (capturing && separateStderr() && !PosixChild::openPipe(errFds, &m_out.error))
        {
            ::close(fds[0]);
            ::close(fds[1]);
            return false;
        }

        m_readFd = fds[0];
        m_errFd = errFds[0];
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);

        if (m_options.forwardOutput)
        {
            // stdout and stderr stay the parent's
        }
        else if (m_options.discardOutput)
        {
            posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
            posix_spawn_file_actions_adddup2(&fa, 1, 2);
        }
        else
        {
            posix_spawn_file_actions_adddup2(&fa, fds[1], 1);

            if (m_options.mergeStderr)
            {
                posix_spawn_file_actions_adddup2(&fa, fds[1], 2);
            }
            else if (errFds[1] >= 0)
            {
                posix_spawn_file_actions_adddup2(&fa, errFds[1], 2);
            }
            else if (m_options.discardStderr)
            {
                posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
            }
        }

        if (!m_options.workingDir.empty())
        {
            addChdir(&fa, m_options.workingDir);
        }

        std::vector<char*> argv = PosixChild::argv(program, args);
        EnvBlock env(m_options.environment ? &*m_options.environment : nullptr);
        posix_spawnattr_t attr;
        posix_spawnattr_init(&attr);

        if (m_options.processGroup)
        { // a group of its own, led by the child: cancel and pause reach what it starts
            posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
            posix_spawnattr_setpgroup(&attr, 0);
        }

        const int rc = ::posix_spawnp(&m_pid, program.c_str(), &fa, &attr, argv.data(), env.posix());
        posix_spawnattr_destroy(&attr);
        posix_spawn_file_actions_destroy(&fa);

        if (fds[1] >= 0)
        {
            ::close(fds[1]);
        }

        if (errFds[1] >= 0)
        {
            ::close(errFds[1]);
        }

        if (rc != 0)
        {
            m_out.error = "cannot start " + program + ": " + std::strerror(rc);
            return false;
        }

        if (m_options.onStarted)
        {
            m_options.onStarted(std::int64_t(m_pid));
        }

        return true;
    }

    bool separateStderr() const { return !m_options.mergeStderr && m_options.captureStderr; }

    static bool openPipe(int fds[2], std::string* err)
    {
        if (::pipe(fds) != 0)
        {
            *err = std::string("pipe: ") + std::strerror(errno);
            return false;
        }

        ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
        ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
        return true;
    }

public:
    static std::vector<char*> argv(const std::string& program, const std::vector<std::string>& args)
    {
        std::vector<char*> v;
        v.push_back(const_cast<char*>(program.c_str()));

        for (const std::string& a : args)
        {
            v.push_back(const_cast<char*>(a.c_str()));
        }

        v.push_back(nullptr);
        return v;
    }

private:
    // Reads until the child closes its ends (or the time is up): waiting first would block once a pipe fills.
    void drain()
    {
        bool exited = false;
        while ((m_readFd >= 0 || m_errFd >= 0) && !m_clock.expired() && !cancelledNow() && !leftNow() &&
               !m_out.outputTooLarge)
        {
            applyPause();

            pollfd p[2] =
            {
                {
                    m_readFd,
                    POLLIN,
                    0
                },
                {
                    m_errFd,
                    POLLIN,
                    0
                }
            }; // a negative fd is skipped

            // with a cancel or pause check or stopAtExit, wake up often enough to see it even when the child prints nothing
            const bool often = m_options.cancelled || m_options.paused || m_options.leave || m_options.stopAtExit;
            const int wait = exited ? 0 : often ? std::min(100, m_clock.waitMs()) : m_clock.waitMs();
            const int r = ::poll(p, 2, std::max(exited ? 0 : 1, wait));

            if (r <= 0 && exited)
            {
                return; // what the program printed before it exited has been read
            }

            if (r <= 0)
            {
                exited = m_options.stopAtExit && childExited();
                continue;
            }

            if (p[0].revents)
            {
                readFrom(&m_readFd, m_options.onOutput, &m_out.output);
            }

            if (p[1].revents)
            {
                readFrom(&m_errFd, m_options.onErrorOutput, &m_out.errorOutput);
            }
        }
    }

    // One read from a pipe that poll says is ready; the end of the pipe closes it.
    void readFrom(int* fd, const std::function<void(std::string_view)>& sink, std::string* into)
    {
        char buf[65536];
        const ssize_t n = ::read(*fd, buf, sizeof buf);

        if (n < 0 && errno == EINTR)
        {
            return;
        }

        if (n <= 0)
        {
            ::close(*fd);
            *fd = -1;
            return;
        }

        if (sink)
        {
            sink(std::string_view(buf, std::size_t(n)));
            return;
        }

        into->append(buf, std::size_t(n));

        if (m_options.maxOutput && m_out.output.size() + m_out.errorOutput.size() > m_options.maxOutput)
        {
            kill(SIGKILL);
            m_out.outputTooLarge = true;
            m_out.error = "printed more than " + std::to_string(m_options.maxOutput) + " bytes";
        }
    }

    void reap()
    {
        int status = 0;

        for (;;)
        {
            const pid_t r = ::waitpid(m_pid, &status, WNOHANG);

            if (r == m_pid)
            {
                break;
            }

            if (r < 0 && errno != EINTR)
            {
                m_out.error = std::string("waitpid: ") + std::strerror(errno);
                return;
            }

            if (leftNow())
            {
                return leaveRunning();
            }

            if (cancelledNow())
            {
                return end(&status, &m_out.cancelled, "cancelled");
            }

            if (m_clock.expired())
            {
                return end(&status, &m_out.timedOut, "did not finish in time");
            }

            applyPause();
            ::usleep(10000);
        }

        if (WIFEXITED(status))
        {
            m_out.exitCode = WEXITSTATUS(status);
        }
        else if (!m_out.outputTooLarge)
        {
            m_out.crashed = true;
        }
    }

    // Killed (a stopped group too: SIGKILL needs no SIGCONT) and reaped, with the reason.
    void end(int* status, bool* flag, const char* why)
    {
        kill(SIGKILL);

        while (::waitpid(m_pid, status, 0) < 0 && errno == EINTR)
        {
        }

        *flag = true;
        m_out.error = why;
    }

    // The pipes stay open, so what the child still prints cannot end it (SIGPIPE).
    void leaveRunning()
    {
        m_readFd = m_errFd = -1;
        m_out.error = "left running";
    }

    // The child, or its whole group. Called only by this thread, and only before the child is reaped.
    void kill(int sig) const { ::kill(m_options.processGroup ? -m_pid : m_pid, sig); }

    // Stops or continues the child when Options::paused changes; the clock stands still while it is stopped.
    void applyPause()
    {
        const bool want = m_options.paused && m_options.paused();

        if (want == m_clock.stopped())
        {
            return;
        }

        kill(want ? SIGSTOP : SIGCONT);
        want ? m_clock.stop() : m_clock.go();

        if (m_options.onPauseChanged)
        {
            m_options.onPauseChanged(want);
        }
    }

    bool cancelledNow() const { return m_options.cancelled && m_options.cancelled(); }

    bool leftNow() const { return m_options.leave && m_options.leave(); }

    // Whether the child has exited, leaving it to reap() to collect.
    bool childExited() const
    {
        siginfo_t info{};
        return ::waitid(P_PID, id_t(m_pid), &info, WEXITED | WNOHANG | WNOWAIT) == 0 && info.si_pid == m_pid;
    }

    Process::Options m_options;
    Process::Outcome m_out;
    PauseClock m_clock{ m_options.timeoutMs };
    pid_t m_pid = -1;
    int m_readFd = -1;
    int m_errFd = -1;
};

#else

// Suspends whole processes with ntdll's NtSuspendProcess (what Process Explorer's Suspend uses; the documented
// alternative, SuspendThread on every thread, races with threads being created) and resumes exactly the ones it suspended.
class WinSuspender
{
public:
    using NtCall = LONG(NTAPI*)(HANDLE);

    static NtCall call(const char* name)
    {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        return ntdll ? reinterpret_cast<NtCall>(GetProcAddress(ntdll, name)) : nullptr;
    }

    static bool available() { return call("NtSuspendProcess") && call("NtResumeProcess"); }

    bool suspendAll(const std::vector<DWORD>& pids)
    {
        const NtCall suspend = call("NtSuspendProcess");

        if (!suspend || !call("NtResumeProcess"))
        {
            return false;
        }

        for (const DWORD pid : pids)
        {
            HANDLE h = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);

            if (!h)
            {
                continue; // it has just exited
            }

            if (suspend(h) >= 0)
            {
                m_held.push_back(h);
            }
            else
            {
                CloseHandle(h);
            }
        }

        return true;
    }

    void resumeAll()
    {
        const NtCall resume = call("NtResumeProcess");
        for (HANDLE h : m_held)
        {
            if (resume)
            {
                resume(h);
            }

            CloseHandle(h);
        }

        m_held.clear();
    }

private:
    std::vector<HANDLE> m_held;
};

// Windows: CreateProcessW with a pipe for the output (written, not yet verified on Windows).
class WinChild
{
public:
    explicit WinChild(const Process::Options& o)
        : m_options(o)
    {}

    ~WinChild()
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

    Process::Outcome run(const std::string& program, const std::vector<std::string>& args)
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

private:
    bool spawn(const std::string& program, const std::vector<std::string>& args)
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

        HANDLE nul =
            CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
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
        const DWORD flags =
            CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | (m_options.processGroup ? CREATE_SUSPENDED : 0);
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

    // A job of its own, so TerminateJobObject ends what the child started; without one (a job that does not allow nesting)
    // only the child itself is stopped. Then the child's first thread runs.
    void joinJob()
    {
        m_job = CreateJobObjectW(nullptr, nullptr);

        if (m_job && !AssignProcessToJobObject(m_job, m_pi.hProcess))
        {
            CloseHandle(m_job);
            m_job = nullptr;
        }

        ResumeThread(m_pi.hThread);
    }

    void kill()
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

    // The processes in the child's job (or the child alone), as their ids.
    std::vector<DWORD> members() const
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

    void applyPause()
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

    bool leftNow() const { return m_options.leave && m_options.leave(); }

    void drain()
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

    // Whatever a pipe holds now (false: nothing); a pipe whose writer is gone is closed.
    bool readFrom(HANDLE* pipe, const std::function<void(std::string_view)>& sink, std::string* into)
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

    void finish()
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

    Process::Options m_options;
    Process::Outcome m_out;
    PauseClock m_clock{ m_options.timeoutMs };
    WinSuspender m_suspended;
    HANDLE m_read = nullptr;
    HANDLE m_readErr = nullptr;
    HANDLE m_job = nullptr;
    PROCESS_INFORMATION m_pi{};
};

#endif

bool isExecutableFile(const std::filesystem::path& p)
{
    std::error_code ec;

    if (!std::filesystem::is_regular_file(p, ec))
    {
        return false;
    }

#ifdef _WIN32
    return Fs::ownerCanExecute(p, std::filesystem::status(p, ec));
#else
    return ::access(p.c_str(), X_OK) == 0;
#endif
}

// The names a program may be found under: on Windows a bare "cmd" is cmd.exe (or .com, .bat, .cmd), as CreateProcess
// and the shell find it.
std::vector<std::filesystem::path> candidates(const std::filesystem::path& p)
{
#ifdef _WIN32
    if (p.has_extension())
    {
        return { p };
    }

    std::vector<std::filesystem::path> out;

    for (const char* ext : { ".exe", ".com", ".bat", ".cmd" })
    {
        out.push_back(std::filesystem::path(p).concat(ext));
    }

    return out;
#else
    return { p };
#endif
}

class Detached
{
public:
    static bool start(const std::string& program, const std::vector<std::string>& args, const std::string& workingDir,
                      const Environment* env, const std::string& logFile, std::string* err);
};

} // namespace

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, std::string* err)
{
    return Detached::start(program, args, workingDir, nullptr, {}, err);
}

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, const Environment& env, std::string* err)
{
    return Detached::start(program, args, workingDir, &env, {}, err);
}

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, const Environment& env, const std::string& logFile,
                            std::string* err)
{
    return Detached::start(program, args, workingDir, &env, logFile, err);
}

bool Detached::start(const std::string& program, const std::vector<std::string>& args, const std::string& workingDir,
                     const Environment* envVars, const std::string& logFile, std::string* err)
{
    EnvBlock env(envVars);
#ifdef _WIN32
    (void)logFile;
    std::vector<std::string> argv{ WinProgram::native(program) };
    argv.insert(argv.end(), args.begin(), args.end());
    const std::string line = Process::windowsCommandLine(argv);
    std::wstring wline = Fs::path(line).wstring();
    const std::wstring wdir = Fs::path(workingDir).wstring();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};

    if (argv.front().empty() ||
        !CreateProcessW(nullptr, wline.data(), nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT, env.windows(),
                        wdir.empty() ? nullptr : wdir.c_str(), &si, &pi))
    {
        if (err)
        {
            *err = "cannot start " + program + " (error " + std::to_string(GetLastError()) + ")";
        }

        return false;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);

    if (!logFile.empty())
    {
        posix_spawn_file_actions_addopen(&fa, 1, logFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        posix_spawn_file_actions_adddup2(&fa, 1, 2);
    }

    if (!workingDir.empty())
    {
        addChdir(&fa, workingDir);
    }

    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    short flags = POSIX_SPAWN_SETSID;

#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
    if (!logFile.empty())
    {
        flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
    }
#endif
#ifndef POSIX_SPAWN_SETSID
#error "a detached child must lead its own session (POSIX_SPAWN_SETSID: glibc 2.26, macOS 10.15)"
#endif

    posix_spawnattr_setflags(&attr, flags);
    std::vector<char*> argv = PosixChild::argv(program, args);
    pid_t pid = -1;
    const int rc = ::posix_spawnp(&pid, program.c_str(), &fa, &attr, argv.data(), env.posix());
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);

    if (rc != 0)
    {
        if (err)
        {
            *err = "cannot start " + program + ": " + std::strerror(rc);
        }

        return false;
    }

    // reaped by a thread of its own, so it never lingers as a zombie of this process
    std::thread(
        [pid]
        {
            int status = 0;
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR)
            {
            }
        })
        .detach();
    return true;
#endif
}

Process::Outcome Process::run(const std::string& program, const std::vector<std::string>& args, const Options& options)
{
#ifdef _WIN32
    return WinChild(options).run(program, args);
#else
    return PosixChild(options).run(program, args);
#endif
}

std::vector<std::string> Process::splitCommand(std::string_view command)
{
    return Text::splitCommand(command);
}

std::string Process::windowsProgram(const std::string& name, const std::string& systemFolder, const std::string& path,
                                    const std::function<bool(const std::string&)>& isFile)
{
    if (name.empty() || systemFolder.empty())
    {
        return {};
    }

    const std::string windows = Text::replaceAll(systemFolder, "\\", "/");
    const std::string root = windows.substr(0, windows.rfind('/'));
    std::vector<std::string> folders{ windows, root, windows + "/Wbem", windows + "/WindowsPowerShell/v1.0" };

    for (const std::string& dir : Text::split(Text::replaceAll(path, "\\", "/"), ';'))
    {
        if (dir.size() > 2 && ((dir[1] == ':' && dir[2] == '/') || dir.starts_with("//")))
        {
            folders.push_back(dir); // "." and "bin" would be the current folder's
        }
    }

    const bool complete = name.rfind('.') != std::string::npos;
    std::vector<std::string> endings{ ".exe", ".com", ".bat", ".cmd" };

    if (complete)
    {
        endings.insert(endings.begin(), "");
    }

    for (const std::string& dir : folders)
    {
        for (const std::string& ending : endings)
        {
            if (const std::string file = dir + (dir.ends_with('/') ? "" : "/") + name + ending; isFile(file))
            {
                return file;
            }
        }
    }

    return {};
}

std::string Process::findExecutable(const std::string& name)
{
    if (name.empty())
    {
        return {};
    }

    const std::filesystem::path given = Fs::path(name);

    if (given.has_parent_path())
    {
        for (const auto& c : candidates(given))
        {
            if (isExecutableFile(c))
            {
                return Fs::utf8(c);
            }
        }

        return {};
    }

    const char* path = std::getenv("PATH");
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif

    for (const std::string& dir : Text::split(path ? path : "", sep))
    {
        if (!Fs::path(dir).is_absolute())
        {
            continue; // "" and "." would be the current folder, where anybody may have put it
        }

        for (const auto& p : candidates(Fs::path(dir) / given))
        {
            if (isExecutableFile(p))
            {
                return Fs::utf8(p);
            }
        }
    }

    return {};
}

std::string Process::executableDir()
{
    const std::string exe = executablePath();
    return exe.empty() ? std::string() : Fs::utf8(Fs::path(exe).parent_path());
}

// The quoting CommandLineToArgvW undoes.
std::string Process::windowsCommandLine(const std::vector<std::string>& args)
{
    std::string line;

    for (std::size_t i = 0; i < args.size(); ++i)
    {
        const std::string& a = args[i];

        if (i > 0)
        {
            line += ' ';
        }

        if (!a.empty() && a.find_first_of(" \t\n\v\"") == std::string::npos)
        {
            line += a;
            continue;
        }

        std::string q = "\"";
        std::size_t slashes = 0;

        for (const char ch : a)
        {
            if (ch == '\\')
            {
                ++slashes;
                continue;
            }

            q.append(ch == '"' ? slashes * 2 + 1 : slashes, '\\');
            slashes = 0;
            q += ch;
        }

        q.append(slashes * 2, '\\'); // before the closing quote, backslashes must be doubled
        line += q + "\"";
    }

    return line;
}

std::vector<std::string> Process::arguments(int argc, char** argv)
{
#if defined(_WIN32)
    (void)argc;
    (void)argv;
    int n = 0;
    LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
    std::vector<std::string> out;

    for (int i = 1; w && i < n; ++i)
    {
        out.push_back(Text::fromWide(w[i]));
    }

    if (w)
    {
        LocalFree(w);
    }

    return out;
#else
    return std::vector<std::string>(argv + std::min(argc, 1), argv + argc);
#endif
}

std::int64_t Process::currentPid()
{
#ifdef _WIN32
    return std::int64_t(GetCurrentProcessId());
#else
    return std::int64_t(::getpid());
#endif
}

bool Process::canPause()
{
#ifdef _WIN32
    return WinSuspender::available();
#else
    return true;
#endif
}

bool Process::isAlive(std::int64_t pid)
{
    if (pid <= 0)
    {
        return false;
    }

#ifdef _WIN32
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));

    if (!h)
    {
        return false;
    }

    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
#else
    return ::kill(pid_t(pid), 0) == 0 || errno == EPERM;
#endif
}

std::string Process::executablePath()
{
    std::error_code ec;
#if defined(_WIN32)
    wchar_t buf[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(std::size(buf)));

    if (n == 0 || n >= std::size(buf))
    {
        return {};
    }

    const std::filesystem::path exe(std::wstring(buf, n));
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buf(size, '\0');

    if (_NSGetExecutablePath(buf.data(), &size) != 0)
    {
        return {};
    }

    const std::filesystem::path exe(buf.c_str());
#elif defined(__HAIKU__)
    char buf[B_PATH_NAME_LENGTH];

    if (find_path(B_APP_IMAGE_SYMBOL, B_FIND_PATH_IMAGE_PATH, nullptr, buf, sizeof buf) != B_OK)
    {
        return {};
    }

    const std::filesystem::path exe(buf);
#else
    const std::filesystem::path exe("/proc/self/exe");
#endif
    const std::filesystem::path real = std::filesystem::canonical(exe, ec);

    if (ec)
    {
        return {};
    }

    return Fs::utf8(real);
}

bool Environment::Less::operator()(const std::string& a, const std::string& b) const
{
#ifdef _WIN32
    return Text::lower(a) < Text::lower(b);
#else
    return a < b;
#endif
}

Environment Environment::scrubbed(const std::string& os)
{
    // Windows: the machine's own folders and facts. Known folders are stored as "%SystemDrive%\\...", so an installer
    // without SystemDrive cannot find ProgramData.
    static const std::vector<std::string> windowsKeep =
    {
        "SystemRoot", "windir", "SystemDrive", "ProgramData", "ALLUSERSPROFILE", "PUBLIC", "ProgramFiles",
        "ProgramFiles(x86)", "ProgramW6432", "CommonProgramFiles", "CommonProgramFiles(x86)", "CommonProgramW6432",
        "TEMP", "TMP", "ComSpec", "PATHEXT", "OS", "PROCESSOR_ARCHITECTURE", "NUMBER_OF_PROCESSORS", "COMPUTERNAME",
        "USERPROFILE", "APPDATA", "LOCALAPPDATA"
    };

    static const std::vector<std::string> posixKeep = { "HOME", "LANG", "LC_ALL", "TMPDIR", "USER", "LOGNAME" };
    const Environment sys = system();
    Environment env;

    for (const std::string& k : os == "windows" ? windowsKeep : posixKeep)
    {
        if (sys.contains(k))
        {
            env.insert(k, sys.value(k));
        }
    }

    if (os == "windows")
    {
        const std::string root = sys.value("SystemRoot");
        env.insert("PATH", root + "\\System32;" + root + ";" + root + "\\System32\\Wbem;" + root +
                               "\\System32\\WindowsPowerShell\\v1.0");
    }
    else
    {
        env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
    }

    return env;
}

Environment Environment::system()
{
    Environment env;
#ifdef _WIN32
    wchar_t* block = GetEnvironmentStringsW();

    for (const wchar_t* p = block; p && *p; p += std::wcslen(p) + 1)
    {
        const std::string e = Text::fromWide(p);
        const std::size_t eq = e.find('=', 1); // "=C:=C:\dir" entries start with '='
        if (eq != std::string::npos)
        {
            env.insert(e.substr(0, eq), e.substr(eq + 1));
        }
    }

    if (block)
    {
        FreeEnvironmentStringsW(block);
    }
#else
    for (char** p = environ; p && *p; ++p)
    {
        const std::string e(*p);
        const std::size_t eq = e.find('=');
        if (eq != std::string::npos && eq > 0)
        {
            env.insert(e.substr(0, eq), e.substr(eq + 1));
        }
    }
#endif

    return env;
}

bool Environment::contains(const std::string& name) const
{
    return m_vars.count(name) != 0;
}

std::string Environment::value(const std::string& name) const
{
    const auto it = m_vars.find(name);
    return it == m_vars.end() ? std::string() : it->second;
}

void Environment::insert(const std::string& name, const std::string& value)
{
    m_vars[name] = value;
}

void Environment::remove(const std::string& name)
{
    m_vars.erase(name);
}

std::vector<std::string> Environment::entries() const
{
    std::vector<std::string> out;

    for (const auto& [k, v] : m_vars)
    {
        out.push_back(k + "=" + v);
    }

    return out;
}

} // namespace updraft::base
