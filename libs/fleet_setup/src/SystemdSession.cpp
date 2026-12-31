#include "SystemdSession.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet_setup/ServerUnit.h"

#include <utility>

namespace updraft::fleet_setup
{

std::string SystemdSession::file() const
{
    return home() + "/.config/systemd/user/" + ServerUnit::kSystemd;
}

std::string SystemdSession::unit(const Spec& s) const
{
    return ServerUnit::systemd(s);
}

std::string SystemdSession::missing() const
{
    return systemctl({ "show-environment" }).empty() ? std::string()
                                                     : "This needs systemd, which doesn't run here for your account.";
}

std::string SystemdSession::begin()
{
    const std::string why = systemctl({ "daemon-reload" });

    return why.empty() ? systemctl({ "enable", "--now", ServerUnit::kSystemd }) : why;
}

std::string SystemdSession::again()
{
    const std::string why = systemctl({ "daemon-reload" });

    return why.empty() ? systemctl({ "restart", ServerUnit::kSystemd }) : why;
}

void SystemdSession::stop()
{
    systemctl({ "disable", "--now", ServerUnit::kSystemd });
    base::Fs::remove(file());
    systemctl({ "daemon-reload" });
}

std::string SystemdSession::systemctl(std::vector<std::string> args)
{
    args.insert(args.begin(), "--user");
    return run("systemctl", args);
}

} // namespace updraft::fleet_setup
