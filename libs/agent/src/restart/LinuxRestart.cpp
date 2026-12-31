#include "LinuxRestart.h"

#include "updraft/base/Fs.h"

namespace updraft::agent
{

std::vector<std::string> LinuxRestart::command() const
{
    const bool hasSystemd = base::Fs::existsAny("/run/systemd/system");
    for (const char* program : { "/usr/bin/systemctl", "/bin/systemctl" })
    {
        if (hasSystemd && base::Fs::existsAny(program))
        {
            return { program, "reboot" };
        }
    }

    for (const char* program : { "/usr/sbin/shutdown", "/sbin/shutdown" })
    {
        if (base::Fs::existsAny(program))
        {
            return { program, "-r", "now" };
        }
    }

    return {};
}

// Debian, Ubuntu and what comes from them.
bool LinuxRestart::wanted() const
{
    return base::Fs::existsAny("/run/reboot-required");
}

} // namespace updraft::agent
