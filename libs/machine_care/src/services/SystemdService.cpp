#include "SystemdService.h"

#include "updraft/base/Text.h"

#include <string>

namespace updraft::agent
{

std::string SystemdService::definition(const ServiceSpec& s) const
{
    return "[Unit]\nDescription=Updraft update agent\nAfter=network-online.target\nWants=network-online.target\n\n"
           "[Service]\nType=simple\nExecStart=" +
           unitArg(s.exePath) + " --foreground --config " + unitArg(s.configPath) +
           "\nRestart=on-failure\nRestartSec=10\n"
           "# the self-update helper (updraft-swap) is started by the agent and must outlive it\nKillMode=process\n"
           "# installed software must stay readable; the agent's state is private through its 0700 directory\nUMask=0022\n\n"
           "[Install]\nWantedBy=" +
           std::string(s.scope == Scope::System ? "multi-user.target" : "default.target") + "\n";
}

// A path in ExecStart: quoted (with \ and " escaped) only when it has a space, as before.
std::string SystemdService::unitArg(const std::string& a)
{
    if (!base::Text::contains(a, " "))
    {
        return a;
    }

    return '"' + base::Text::replaceAll(base::Text::replaceAll(a, "\\", "\\\\"), "\"", "\\\"") + '"';
}

std::string SystemdService::file(Scope scope) const
{
    return (scope == Scope::System ? std::string("/etc/systemd/system/") : account().home + "/.config/systemd/user/") +
           kUnit;
}

ServiceManager::Command SystemdService::start(Scope scope) const
{
    return systemctl(scope, { "enable", "--now", kUnit });
}

ServiceManager::Command SystemdService::restart(Scope scope) const
{
    return systemctl(scope, { "restart", kUnit });
}

ServiceManager::Command SystemdService::stop(Scope scope) const
{
    return systemctl(scope, { "disable", "--now", kUnit });
}

std::string SystemdService::howToStart(Scope scope) const
{
    return std::string("enable with: systemctl ") + (scope == Scope::User ? "--user " : "") + "enable --now " + kUnit;
}

ServiceManager::Command SystemdService::systemctl(Scope scope, Command words)
{
    if (scope == Scope::User)
    {
        words.insert(words.begin(), "--user");
    }

    words.insert(words.begin(), "systemctl");
    return words;
}

} // namespace updraft::agent
