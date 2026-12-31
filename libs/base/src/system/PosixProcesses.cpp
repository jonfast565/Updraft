#include "PosixProcesses.h"
#include "../EnvBlock.h"
#include "../PosixChild.h"
#include "updraft/base/Environment.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace updraft::base
{

Process::Outcome PosixProcesses::run(const std::string& program, const std::vector<std::string>& args,
                                     const Process::Options& options) const
{
    return PosixChild(options).run(program, args);
}

bool PosixProcesses::startDetached(const std::string& program, const std::vector<std::string>& args,
                                   const std::string& workingDir, const Environment* envVars,
                                   const std::string& logFile, std::string* err) const
{
    EnvBlock env(envVars);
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

void PosixProcesses::addActions(posix_spawn_file_actions_t* fa, const std::string& workingDir,
                                const std::string& logFile)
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

short PosixProcesses::spawnFlags([[maybe_unused]] const std::string& logFile)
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
void PosixProcesses::reapLater(pid_t pid)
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

std::int64_t PosixProcesses::ownPid() const
{
    return std::int64_t(::getpid());
}

bool PosixProcesses::isAlive(std::int64_t pid) const
{
    return ::kill(pid_t(pid), 0) == 0 || errno == EPERM;
}

std::vector<std::string> PosixProcesses::arguments(int argc, char** argv) const
{
    return std::vector<std::string>(argv + std::min(argc, 1), argv + argc);
}

bool PosixProcesses::isExecutable(const std::filesystem::path& file) const
{
    return ::access(file.c_str(), X_OK) == 0;
}

} // namespace updraft::base
