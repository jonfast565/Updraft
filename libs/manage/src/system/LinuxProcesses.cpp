#include "LinuxProcesses.h"
#include "../Proc.h"
#include "updraft/manage/ProcessTable.h"

#include <cerrno>
#include <csignal>
#include <sys/syscall.h>
#include <unistd.h>

namespace updraft::manage
{

std::vector<Process> LinuxProcesses::list() const
{
    return ProcessTable::fromProc("", std::uint64_t(sysconf(_SC_CLK_TCK)), std::uint64_t(sysconf(_SC_PAGESIZE)),
                                  std::uint64_t(getpid()));
}

std::optional<Process> LinuxProcesses::one(std::uint64_t pid) const
{
    auto stat = ProcessTable::fromStat(Proc::read("/proc/" + std::to_string(pid) + "/stat"),
                                       std::uint64_t(sysconf(_SC_CLK_TCK)), std::uint64_t(sysconf(_SC_PAGESIZE)));

    if (stat && (pid == 2 || stat->parent == 2))
    {
        stat->fixed = "system-process";
    }

    if (stat)
    {
        ProcessTable::protect(&*stat, std::uint64_t(getpid()));
    }

    return stat;
}

// Through a handle where the kernel has them (5.3): it stands for the process it was opened for, whatever the number is
// used for later.
std::string LinuxProcesses::tell(const Process& p, bool force) const
{
    const int signal = force ? SIGKILL : SIGTERM;

    const auto said = [](long r)
    {
        return r == 0 ? "" : errno == ESRCH ? "gone" : errno == EPERM ? "permission" : "failed";
    };

#ifdef SYS_pidfd_open
    if (const long fd = syscall(SYS_pidfd_open, pid_t(p.pid), 0); fd >= 0)
    {
        const auto now = one(p.pid);
        const std::string why = now && now->started == p.started
                                    ? said(syscall(SYS_pidfd_send_signal, int(fd), signal, nullptr, 0))
                                    : "gone";

        close(int(fd));
        return why;
    }
#endif

    return said(kill(pid_t(p.pid), signal));
}

} // namespace updraft::manage
