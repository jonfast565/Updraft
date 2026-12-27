#include "updraft/agent/VmSnapshotList.h"

#include "MemoryName.h"
#include "updraft/agent/VmSnapshot.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Vms.h"

#include <algorithm>

namespace updraft::agent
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

Json VmSnapshotList::toJson(const VmSnapshotList& l)
{
    Json taken = Json::Array{};

    for (const VmSnapshot& s : l.taken)
    {
        Json json;
        json.set("name", s.name).set("time", s.time);

        if (s.bytes >= 0)
        {
            json.set("bytes", s.bytes);
        }

        for (const MemoryName& m : kMemory)
        {
            if (m.memory == s.memory && *m.name)
            {
                json.set("memory", m.name);
            }
        }

        taken.push(std::move(json));
    }

    Json out;
    return out.set("total", l.total).set("taken", std::move(taken));
}

std::optional<VmSnapshotList> VmSnapshotList::fromJson(const Json& o)
{
    const auto total = o["total"].integer();

    if (!o.isObject() || !total || *total < 0 || *total > 10000 || !o["taken"].isArray())
    {
        return std::nullopt;
    }

    VmSnapshotList list;
    list.total = int(*total);

    for (const Json& e : o["taken"].array())
    {
        VmSnapshot snapshot;
        snapshot.name = e["name"].asString();

        if (!fleet::Vms::validSnapshotName(snapshot.name))
        {
            return std::nullopt;
        }

        if (const auto iso = base::Time::parseIso(e["time"].asString()))
        {
            snapshot.time = base::Time::toIso(*iso);
        }

        snapshot.bytes = std::max<std::int64_t>(-1, e["bytes"].integer().value_or(-1));

        for (const MemoryName& m : kMemory)
        {
            if (e["memory"].asString() == m.name)
            {
                snapshot.memory = m.memory;
            }
        }

        list.taken.push_back(std::move(snapshot));
    }

    if (list.taken.size() > std::size_t(list.total))
    {
        return std::nullopt;
    }

    return list;
}

} // namespace updraft::agent
