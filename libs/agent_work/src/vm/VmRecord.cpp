#include "VmRecord.h"

#include "updraft/agent_work/VmRunner.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Vms.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;

std::vector<OwnedVm> VmRecord::fromJson(const std::string& json)
{
    std::vector<OwnedVm> out;
    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isArray())
    {
        return out;
    }

    for (const Json& e : parsed->array())
    {
        OwnedVm v
        {
            e["name"].asString(), e["hypervisor"].asString(), e["id"].asString(), e["last"].asString(),
            vm_hosts::VmSnapshotList::fromJson(e["snapshots"]), e["boot_disk"].asBool(false), e["seeded"].asBool(false),
            e["permanent"].asBool(false), e["adopted"].asBool(false)
        };

        v.permanent |= v.adopted;

        if (!VmRunner::knownLastOp(v.lastOp))
        {
            v.lastOp.clear();
        }

        if (fleet::Vms::validName(v.name) && fleet::Vms::knownHypervisor(v.hypervisor) && !v.id.empty())
        {
            out.push_back(std::move(v));
        }
    }

    return out;
}

std::string VmRecord::toJson(const std::vector<OwnedVm>& owned)
{
    Json list = Json::Array{};

    for (const OwnedVm& v : owned)
    {
        Json json;

        json.set("name", v.name).set("hypervisor", v.hypervisor).set("id", v.id);

        if (!v.lastOp.empty())
        {
            json.set("last", v.lastOp);
        }

        if (v.bootDisk)
        {
            json.set("boot_disk", true);
        }

        if (v.seeded)
        {
            json.set("seeded", true);
        }

        if (v.permanent)
        {
            json.set("permanent", true);
        }

        if (v.adopted)
        {
            json.set("adopted", true);
        }

        if (v.snapshots)
        {
            json.set("snapshots", vm_hosts::VmSnapshotList::toJson(*v.snapshots));
        }

        list.push(std::move(json));
    }

    return list.dump();
}

const OwnedVm* VmRecord::find(const std::vector<OwnedVm>& owned, const std::string& name)
{
    const auto it = std::ranges::find(owned, name, &OwnedVm::name);

    return it == owned.end() ? nullptr : &*it;
}

void VmRecord::put(std::vector<OwnedVm>* owned, const OwnedVm& vm, bool add)
{
    const auto hasName = [&](const OwnedVm& v)
    {
        return v.name == vm.name;
    };

    std::erase_if(*owned, hasName);

    if (add)
    {
        owned->push_back(vm);
    }
}

} // namespace updraft::agent
