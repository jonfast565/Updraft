#include "PosixProcesses.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <pwd.h>
#include <thread>
#include <unistd.h>

namespace updraft::manage
{

std::string PosixProcesses::userName(std::uint32_t uid) const
{
    char room[4096];
    passwd entry{};
    passwd* found = nullptr;

    return getpwuid_r(uid, &entry, room, sizeof room, &found) == 0 && found ? found->pw_name : std::to_string(uid);
}

bool PosixProcesses::forPerson() const
{
    return getuid() != 0 && geteuid() == getuid();
}

// SIGTERM is the way to ask, and this sends it.
std::string PosixProcesses::end(std::uint64_t pid, std::uint64_t started, bool force) const
{
    const auto is = [&]
    {
        const auto currentOne = one(pid);

        return currentOne && currentOne->started == started ? currentOne : std::nullopt;
    };

    const auto p = is();

    if (!p)
    {
        return "gone";
    }

    if (!p->fixed.empty())
    {
        return p->fixed;
    }

    if (const std::string why = tell(*p, force); !why.empty())
    {
        return why;
    }

    for (int i = 0; i < 30; ++i)
    {
        if (!is())
        {
            return {};
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    return "busy";
}

std::string PosixProcesses::tell(const Process& p, bool force) const
{
    if (kill(pid_t(p.pid), force ? SIGKILL : SIGTERM) == 0)
    {
        return {};
    }

    return errno == ESRCH ? "gone" : errno == EPERM ? "permission" : "failed";
}

} // namespace updraft::manage
