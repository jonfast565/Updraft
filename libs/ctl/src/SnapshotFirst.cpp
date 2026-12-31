#include "SnapshotFirst.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Text.h"

#include <cstdio>
#include <cstdlib>

std::optional<SnapshotFirst> SnapshotFirst::from(const updraft::base::CommandLine& p,
                                                 updraft::fleet::CommandAction action)
{
    using A = updraft::fleet::CommandAction;

    const auto machines = p.values("machine");
    SnapshotFirst first
    {
        p.value("snapshot-first"),
        p.isSet("vm-host")     ? p.value("vm-host")
        : machines.size() == 1 ? machines[0]
                               : std::string(),
        p.values("snapshot-vm")
    };

    if (action == A::CheckNow || action == A::Pause || action == A::Resume || action == A::Job)
    {
        return no("--snapshot-first goes with a push that changes something");
    }

    if (first.name.empty() || first.vms.empty())
    {
        return no("a snapshot first needs --snapshot-first NAME and --snapshot-vm VM (repeatable)");
    }

    if (first.host.empty())
    {
        return no("name the machine that runs the VM: --vm-host ID (or push to exactly one --machine, the VM's host)");
    }

    return first;
}

std::string SnapshotFirst::revertCommand(const updraft::base::CommandLine& p) const
{
    std::string text = "updraftctl fleet push --server " + updraft::base::Text::shellQuote(p.value("server")) +
                       (p.isSet("key") ? " --key " + updraft::base::Text::shellQuote(p.value("key")) : std::string()) +
                       " --machine " + updraft::base::Text::shellQuote(host) + " --action vm --op revert";

    for (const std::string& v : vms)
    {
        text += " --vm " + v;
    }

    return text + " --snapshot " + name;
}
