#include "SnapshotHost.h"

#include "updraft/vm_hosts/VmPower.h"

#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::vm_hosts;

std::optional<std::vector<std::string>> SnapshotHost::snapshots(const std::string&, std::string* why)
{
    if (listReadable)
    {
        return names;
    }

    if (why)
    {
        *why = "cut off";
    }

    return std::nullopt;
}

std::string SnapshotHost::stop(const std::string& id)
{
    calls.push_back("stop " + id);

    if (stopWorks)
    {
        state = VmPower::Stopped;
    }

    return stopWorks ? std::string() : std::string("exit 255");
}

std::string SnapshotHost::takeSnapshot(const std::string& id, const std::string& name)
{
    calls.push_back("snapshot " + id + " " + name);

    if (!takeError.empty())
    {
        return takeError;
    }

    if (takeListsNothing)
    {
        return {};
    }

    names.push_back(name);

    const std::string text = std::to_string(names.size());

    files->files["a-00000" + text + ".vmdk"] = 1 << 20;

    if (state != VmPower::Stopped)
    {
        files->files["a-Snapshot" + text + ".vmem"] = 2 * kGib;
    }

    return {};
}

std::string SnapshotHost::revertTo(const std::string& id, const std::string& name)
{
    calls.push_back("revert " + id + " " + name);

    if (revertError.empty())
    {
        state = afterRevert;
    }

    return revertError;
}

std::string SnapshotHost::deleteSnapshot(const std::string& id, const std::string& name)
{
    calls.push_back("drop " + id + " " + name);

    if (dropError.empty())
    {
        std::erase(names, name);
    }

    return dropError;
}
