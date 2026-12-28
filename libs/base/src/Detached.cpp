#include "Detached.h"

#include "EnvBlock.h"
#include "PosixChild.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "WinProgram.h"

#include <cstdlib>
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
#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
#include <FindDirectory.h>
#include <image.h>
#endif
#endif

namespace updraft::base
{

bool Detached::start(const std::string& program, const std::vector<std::string>& args, const std::string& workingDir,
                     const Environment* envVars, const std::string& logFile, std::string* err)
{
    EnvBlock env(envVars);

#ifdef _WIN32
    (void)logFile;
    return startWindows(program, args, workingDir, env, err);
#else
    return startPosix(program, args, workingDir, env, logFile, err);
#endif
}

#ifdef _WIN32
bool Detached::startWindows(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, EnvBlock& env, std::string* err)
{
    std::vector<std::string> argv{ WinProgram::native(program) };

    argv.insert(argv.end(), args.begin(), args.end());

    const std::string line = Process::windowsCommandLine(argv);
    std::wstring wideLine = Fs::path(line).wstring();
    const std::wstring wideDir = Fs::path(workingDir).wstring();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};

    if (argv.front().empty() ||
        !CreateProcessW(nullptr, wideLine.data(), nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT, env.windows(),
                        wideDir.empty() ? nullptr : wideDir.c_str(), &si, &pi))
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
}
#else
bool Detached::startPosix(const std::string& program, const std::vector<std::string>& args,
                          const std::string& workingDir, EnvBlock& env, const std::string& logFile, std::string* err)
{
    posix_spawn_file_actions_t fa;

    posix_spawn_file_actions_init(&fa);
    addActions(&fa, workingDir, logFile);

    posix_spawnattr_t attr;

    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, spawnFlags(logFile));

    std::vector<char*> argv = PosixChild::argv(program, args);
    pid_t pid = -1;
    const int rc = ::posix_spawnp(&pid, program.c_str(), &fa, &attr, argv.data(), env.posix());

    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);

    if (rc == 0)
    {
        reapLater(pid);
        return true;
    }

    if (err)
    {
        *err = "cannot start " + program + ": " + std::strerror(rc);
    }

    return false;
}

void Detached::addActions(posix_spawn_file_actions_t* fa, const std::string& workingDir, const std::string& logFile)
{
    posix_spawn_file_actions_addopen(fa, 0, "/dev/null", O_RDONLY, 0);

    if (!logFile.empty())
    {
        posix_spawn_file_actions_addopen(fa, 1, logFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        posix_spawn_file_actions_adddup2(fa, 1, 2);
    }

    if (!workingDir.empty())
    {
        PosixChild::addChdir(fa, workingDir);
    }
}

short Detached::spawnFlags([[maybe_unused]] const std::string& logFile)
{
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

    return flags;
}

// reaped by a thread of its own, so it never lingers as a zombie of this process
void Detached::reapLater(pid_t pid)
{
    auto work = [pid]
    {
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR)
        {
        }
    };

    std::thread(std::move(work)).detach();
}
#endif

} // namespace updraft::base
