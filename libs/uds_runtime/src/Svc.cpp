#include "Svc.h"

#include "SystemCommand.h"
#include "updraft/uds/OpApi.h"

#include <algorithm>
#include <cmath>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace updraft::uds
{

Svc::Paths Svc::paths(const OpEnv& env, const std::string& name, bool user)
{
    Paths paths;
    paths.scope = user ? "user" : "system";

    if (env.os == "linux")
    {
        paths.file = user ? env.sys.home + "/.config/systemd/user/" + name + ".service"
                          : env.sys.sysRoot + "/etc/systemd/system/" + name + ".service";
    }
    else if (env.os == "macos")
    {
        paths.file = user ? env.sys.home + "/Library/LaunchAgents/" + name + ".plist"
                          : env.sys.sysRoot + "/Library/LaunchDaemons/" + name + ".plist";
    }
    else if (env.os == "haiku")
    {
        paths.file =
            (user ? env.sys.home + "/config/settings" : env.sys.sysRoot + "/boot/system/settings") + "/launch/" + name;
    }

    return paths;
}

bool Svc::validName(const std::string& n)
{
    const auto alnum = [](char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    };

    if (n.empty() || n.size() > 128 || !alnum(n[0]))
    {
        return false;
    }

    const auto matches = [&](char c)
    {
        return alnum(c) || c == '.' || c == '_' || c == '@' || c == '-';
    };

    return std::all_of(n.begin(), n.end(), matches);
}

OpOutcome Svc::runNative(OpEnv& env, const std::string& op, const std::string& name, const Commands& cmds,
                         const Commands& undoCmds, bool reversible)
{
    if (cmds.empty())
    {
        return {};
    }

    if (!env.record(op, { name }, undoCmds.empty() ? Undo::List{} : Undo::List{ SystemCommand::undo(undoCmds) },
                    !reversible))
    {
        return env.abortOutcome();
    }

    for (const SystemRules::Command& c : cmds)
    {
        std::string err;
        if (!SystemCommand::run(c.front(), { c.begin() + 1, c.end() }, &err))
        {
            return OpOutcome::fail(err);
        }
    }

    env.done();
    return {};
}

OpOutcome Svc::removeFile(OpEnv& env, const std::string& op, const std::string& path)
{
    OpOutcome crash;
    std::string err;
    if (!removePathJournaled(env, op, path, &err, &crash))
    {
        return crash.crash ? crash : OpOutcome::fail(err);
    }

    return {};
}

} // namespace updraft::uds
