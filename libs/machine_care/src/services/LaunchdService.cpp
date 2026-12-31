#include "LaunchdService.h"

#include "updraft/base/Plist.h"

#include <utility>

namespace updraft::agent
{

std::string LaunchdService::label(Scope scope)
{
    return scope == Scope::System ? "com.updraft.agent" : "com.updraft.agent.user";
}

std::string LaunchdService::definition(const ServiceSpec& s) const
{
    using base::Plist;

    Plist::Dict dict
    {
        {
            "Label",
            label(s.scope)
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

std::string LaunchdService::file(Scope scope) const
{
    return (scope == Scope::System ? std::string("/Library/LaunchDaemons/")
                                   : account().home + "/Library/LaunchAgents/") +
           label(scope) + ".plist";
}

std::string LaunchdService::log(Scope scope) const
{
    return scope == Scope::System ? "/var/log/updraftd.log" : account().home + "/Library/Logs/updraftd.log";
}

ServiceManager::Command LaunchdService::start(Scope scope) const
{
    return { "/bin/launchctl", "bootstrap", domain(scope), file(scope) };
}

ServiceManager::Command LaunchdService::restart(Scope scope) const
{
    return { "/bin/launchctl", "kickstart", "-k", domain(scope) + '/' + label(scope) };
}

ServiceManager::Command LaunchdService::stop(Scope scope) const
{
    return { "/bin/launchctl", "bootout", domain(scope) + '/' + label(scope) };
}

std::string LaunchdService::howToStart(Scope scope) const
{
    return std::string("enable with: launchctl bootstrap ") + (scope == Scope::System ? "system" : "gui/$(id -u)") +
           " " + file(scope);
}

std::string LaunchdService::domain(Scope scope) const
{
    return scope == Scope::System ? "system" : "gui/" + std::to_string(account().user);
}

} // namespace updraft::agent
