#include "PosixProcessHost.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace updraft;

void PosixProcessHost::prepare()
{
    // Explicit, whoever started us: installed software must be readable by its users (scripts create directories with
    // the process umask), while the agent's own state is protected by its 0700 state directory, not by the umask.
    umask(022);
    std::signal(SIGPIPE, SIG_IGN); // a closed peer is an error return, never the end of the agent
}

// SIGINT / SIGTERM end the loop: the handler only writes a byte (async-signal-safe), the loop reads it.
void PosixProcessHost::watch(io::EventLoop& loop)
{
    if (s_sigPipe[0] < 0 && ::pipe(s_sigPipe) != 0)
    {
        return;
    }

    for (int fd : s_sigPipe)
    {
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }

    const auto callback = [&loop](int)
    {
        loop.stop();
    };

    loop.watch(s_sigPipe[0], io::Reactor::Read, callback);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
}

bool PosixProcessHost::leaveTerminal(const std::string& pidfile)
{
    if (fork() > 0)
    {
        _exit(0);
    }

    if (setsid() < 0)
    {
        return false;
    }

    if (fork() > 0)
    {
        _exit(0);
    }

    umask(022); // see prepare

    if (chdir("/") != 0)
    {
        return false;
    }

    // stdio to /dev/null: the daemon logs to the state database
    (void)!freopen("/dev/null", "r", stdin);
    (void)!freopen("/dev/null", "w", stdout);
    (void)!freopen("/dev/null", "w", stderr);

    if (!pidfile.empty())
    {
        base::Fs::writeFileAtomic(pidfile, std::to_string(base::Process::currentPid()) + "\n",
                                  base::Fs::Access::KeepOrShared);
    }

    return true;
}
