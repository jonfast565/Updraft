#include "updraft/vm_hosts/VmSnapshotList.h"

#include "MemoryName.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Vms.h"
#include "updraft/vm_hosts/VmSnapshot.h"

#include <algorithm>

namespace updraft::vm_hosts
{

using base::Json;
using Memory = VmSnapshot::Memory;

namespace
{

const MemoryName kMemory[] =
{
    {
        Memory::Unknown,
        ""
    },
    {
        Memory::Without,
        "without"
    },
    {
        Memory::With,
        "with"
    }
};

}

std::string VmSnapshotList::memoryName(Memory memory)
{
    for (const MemoryName& known : kMemory)
    {
        if (known.memory == memory)
        {
            return known.name;
        }
    }

    return {};
}

Memory VmSnapshotList::memoryOf(const std::string& name)
{
    for (const MemoryName& known : kMemory)
    {
        if (name == known.name)
        {
            return known.memory;
        }
    }

    return Memory::Unknown;
}

Json VmSnapshotList::toJson(const VmSnapshotList& list)
{
    Json taken = Json::Array{};

    for (const VmSnapshot& snapshot : list.taken)
    {
        Json json;

        json.set("name", snapshot.name).set("time", snapshot.time);

        if (snapshot.bytes >= 0)
        {
            json.set("bytes", snapshot.bytes);
        }

        if (const std::string memory = memoryName(snapshot.memory); !memory.empty())
        {
            json.set("memory", memory);
        }

        taken.push(std::move(json));
    }

    Json out;

    return out.set("total", list.total).set("taken", std::move(taken));
}

std::optional<VmSnapshotList> VmSnapshotList::fromJson(const Json& json)
{
    const auto total = json["total"].integer();

    if (!json.isObject() || !total || *total < 0 || *total > 10000 || !json["taken"].isArray())
    {
        return std::nullopt;
    }

    VmSnapshotList list;
    list.total = int(*total);

    for (const Json& saved : json["taken"].array())
    {
        VmSnapshot snapshot;
        snapshot.name = saved["name"].asString();

        if (!fleet::Vms::validSnapshotName(snapshot.name))
        {
            return std::nullopt;
        }

        if (const auto iso = base::Time::parseIso(saved["time"].asString()))
        {
            snapshot.time = base::Time::toIso(*iso);
        }

        snapshot.bytes = std::max<std::int64_t>(-1, saved["bytes"].integer().value_or(-1));

        snapshot.memory = memoryOf(saved["memory"].asString());
        list.taken.push_back(std::move(snapshot));
    }

    if (list.taken.size() > std::size_t(list.total))
    {
        return std::nullopt;
    }

    return list;
}

} // namespace updraft::vm_hosts
