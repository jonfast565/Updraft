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
        Json o;
        o.set("name", s.name).set("time", s.time);

        if (s.bytes >= 0)
        {
            o.set("bytes", s.bytes);
        }

        for (const MemoryName& m : kMemory)
        {
            if (m.memory == s.memory && *m.name)
            {
                o.set("memory", m.name);
            }
        }

        taken.push(std::move(o));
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

    VmSnapshotList l;
    l.total = int(*total);

    for (const Json& e : o["taken"].array())
    {
        VmSnapshot s;
        s.name = e["name"].asString();

        if (!fleet::Vms::validSnapshotName(s.name))
        {
            return std::nullopt;
        }

        if (const auto t = base::Time::parseIso(e["time"].asString()))
        {
            s.time = base::Time::toIso(*t);
        }

        s.bytes = std::max<std::int64_t>(-1, e["bytes"].integer().value_or(-1));

        for (const MemoryName& m : kMemory)
        {
            if (e["memory"].asString() == m.name)
            {
                s.memory = m.memory;
            }
        }

        l.taken.push_back(std::move(s));
    }

    if (l.taken.size() > std::size_t(l.total))
    {
        return std::nullopt;
    }

    return l;
}

} // namespace updraft::agent
