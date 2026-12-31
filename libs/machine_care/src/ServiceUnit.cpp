#include "updraft/machine_care/ServiceUnit.h"

#include "updraft/machine_care/ServiceSpec.h"

#include "updraft/base/Plist.h"
#include "updraft/base/Text.h"
#include "updraft/uds/SystemRules.h"

#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::agent
{

using base::Text;

std::string ServiceUnit::launchdLabel(Scope scope)
{
    return scope == Scope::System ? "com.updraft.agent" : "com.updraft.agent.user";
}

std::string ServiceUnit::launchdPlist(const ServiceSpec& s)
{
    using base::Plist;

    Plist::Dict dict
    {
        {
            "Label",
            launchdLabel(s.scope)
        },
        {
            "ProgramArguments",
            Plist::strings({ s.exePath, "--foreground", "--config", s.configPath })
        },
        {
            "RunAtLoad",
            Plist::boolean(true)
        },
        {
            "KeepAlive",
            Plist::boolean(true)
        },
        {
            "AbandonProcessGroup",
            Plist::boolean(true)
        }, // the self-update helper must survive the agent's exit
        {
            "Umask",
            Plist::integer(18)
        }
    }; // 0022: installed software stays readable

    if (!s.logPath.empty())
    {
        dict.emplace_back("StandardOutPath", s.logPath);
        dict.emplace_back("StandardErrorPath", s.logPath);
    }

    return Plist(std::move(dict)).toXml(nullptr);
}

// A path in ExecStart: quoted (with \ and " escaped) only when it has a space, as before.
std::string ServiceUnit::unitArg(const std::string& a)
{
    if (!Text::contains(a, " "))
    {
        return a;
    }

    return '"' + Text::replaceAll(Text::replaceAll(a, "\\", "\\\\"), "\"", "\\\"") + '"';
}

std::string ServiceUnit::systemdUnit(const ServiceSpec& s)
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

std::string ServiceUnit::haikuJob(const ServiceSpec& s)
{
    return uds::SystemRules::haikuJob(kHaikuJob, { s.exePath, "--foreground", "--config", s.configPath }, false,
                                      nullptr);
}

std::string ServiceUnit::windowsServiceCommand(const ServiceSpec& s)
{
    return '"' + s.exePath + "\" --service --config \"" + s.configPath + '"';
}

std::string ServiceUnit::serviceFilePath(Scope scope, const std::string& home)
{
#if defined(__APPLE__)
    return scope == Scope::System ? "/Library/LaunchDaemons/" + launchdLabel(scope) + ".plist"
                                  : home + "/Library/LaunchAgents/" + launchdLabel(scope) + ".plist";
#elif defined(__HAIKU__)
    return (scope == Scope::System ? std::string("/boot/system/settings") : home + "/config/settings") +
           "/launch/updraft";
#else
    return scope == Scope::System ? std::string("/etc/systemd/system/updraftd.service")
                                  : home + "/.config/systemd/user/updraftd.service";
#endif
}

std::vector<std::string> ServiceUnit::stopCommand(Scope scope)
{
#if defined(__APPLE__)
    const std::string domain = scope == Scope::System ? std::string("system") : "gui/" + std::to_string(::getuid());

    return { "/bin/launchctl", "bootout", domain + '/' + launchdLabel(scope) };
#elif defined(__linux__)
    if (scope == Scope::System)
    {
        return { "systemctl", "disable", "--now", "updraftd.service" };
    }

    return { "systemctl", "--user", "disable", "--now", "updraftd.service" };
#else
    (void)scope;
    return {};
#endif
}

std::vector<std::string> ServiceUnit::defaultRestartCommand(Scope scope)
{
#if defined(_WIN32)
    (void)scope;
    return { "sc.exe", "start", "UpdraftAgent" };
#elif defined(__APPLE__)
    const std::string domain = scope == Scope::System ? std::string("system") : "gui/" + std::to_string(::getuid());

    return { "/bin/launchctl", "kickstart", "-k", domain + '/' + launchdLabel(scope) };
#elif defined(__HAIKU__)
    (void)scope;
    return { "/bin/launch_roster", "restart", kHaikuJob };
#else
    if (scope == Scope::System)
    {
        return { "systemctl", "restart", "updraftd.service" };
    }

    return { "systemctl", "--user", "restart", "updraftd.service" };
#endif
}

std::vector<std::string> ServiceUnit::defaultStopCommand(Scope scope)
{
    (void)scope;
#if defined(_WIN32)
    return { "net.exe", "stop", "UpdraftAgent" }; // waits until it has stopped
#else
    return {};
#endif
}

} // namespace updraft::agent
