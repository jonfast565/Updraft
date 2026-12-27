#include "updraft/agent/VmSnapshots.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace updraft::agent
{

using base::Json;
using base::Text;
using Op = fleet::VmEntry::Op;
using Memory = VmSnapshot::Memory;

namespace
{

constexpr std::int64_t kGib = std::int64_t(1) << 30;

struct MemoryName
{
    Memory memory;
    const char* name;
};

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

} // namespace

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

std::string VmSnapshots::powerText(VmPower p)
{
    static const char* const text[] = { "in a state that is not known", "stopped", "suspended", "running" };
    return text[int(p)];
}

VmSnapshots::Step VmSnapshots::check(const fleet::VmEntry& e)
{
    std::string why;
    const auto names = m_host.snapshots(m_id, &why);

    if (!names)
    {
        return { "vm-state", "cannot read its snapshots (" + why + "); nothing was changed" };
    }

    m_names = *names;
    m_power = m_host.power(m_id);

    if (m_power == VmPower::Unknown)
    {
        return { "vm-state", "cannot tell whether it is running; nothing was changed" };
    }

    const auto space = m_host.space(m_id);

    if (!space || space->freeBytes < 0)
    {
        return { "vm-state", "cannot measure its files and the free disk space; nothing was changed" };
    }

    m_space = *space;
    const auto same = std::count(m_names.begin(), m_names.end(), e.snapshot);

    if (e.op == Op::Snapshot)
    {
        return same ? Step{ "snapshot-exists", "it already has a snapshot " + e.snapshot }
                    : checkSnapshot(m_space, m_power, m_names.size());
    }

    if (same == 0)
    {
        return { "no-snapshot", "it has no snapshot " + e.snapshot + "; nothing was changed" };
    }

    if (same > 1)
    {
        return
        {
            "snapshot-ambiguous",
            "it has " + std::to_string(same) + " snapshots called " + e.snapshot + "; nothing was changed"
        };
    }

    if (e.op == Op::Revert)
    {
        return checkRevert(e, m_space);
    }

    if (m_power == VmPower::Running)
    {
        return { "vm-running", "stop or suspend it before deleting a snapshot; nothing was changed" };
    }

    if (m_space.freeBytes < m_space.largestDelta)
    {
        return
        {
            "disk-space", "deleting a snapshot merges its disk and may need " +
                              Text::bytesIec(double(m_space.largestDelta)) + ", with " +
                              Text::bytesIec(double(m_space.freeBytes)) + " free; nothing was changed"
        };
    }

    return {};
}

// A guest that is not powered off may have its whole memory saved with the snapshot.
VmSnapshots::Step VmSnapshots::checkSnapshot(const VmSpace& space, VmPower power, std::size_t count) const
{
    if (count >= std::size_t(m_config.maxSnapshots))
    {
        return
        {
            "snapshot-limit", "it has " + std::to_string(count) + " snapshot(s) and the owner allows " +
                                  std::to_string(m_config.maxSnapshots) + "; delete one first"
        };
    }

    const std::int64_t memory =
        space.memoryBytes > 0 ? space.memoryBytes : std::int64_t(m_config.maxMemoryMib) * 1024 * 1024;
    const std::int64_t need = power == VmPower::Stopped ? 0 : memory;

    if (space.snapshotBytes + need > m_config.maxSnapshotGib * kGib)
    {
        return
        {
            "snapshot-limit", "its snapshots take " + Text::bytesIec(double(space.snapshotBytes)) +
                                  ", this one may add " + Text::bytesIec(double(need)) +
                                  ", and the owner allows " + std::to_string(m_config.maxSnapshotGib) +
                                  " GiB; delete one first"
        };
    }

    if (space.total() + need > m_config.maxDiskGib * kGib)
    {
        return
        {
            "snapshot-limit", "with this snapshot its files may take " +
                                  Text::bytesIec(double(space.total() + need)) + ", and the owner allows a VM " +
                                  std::to_string(m_config.maxDiskGib) + " GiB"
        };
    }

    if (space.freeBytes < need + kReserveBytes)
    {
        return
        {
            "disk-space", "it needs " + Text::bytesIec(double(need + kReserveBytes)) + " free and there is " +
                              Text::bytesIec(double(space.freeBytes)) + "; no snapshot was taken"
        };
    }

    return {};
}

VmSnapshots::Step VmSnapshots::checkRevert(const fleet::VmEntry& e, const VmSpace& space) const
{
    Memory memory = Memory::Unknown;

    for (const VmSnapshot& s : m_known ? m_known->taken : std::vector<VmSnapshot>{})
    {
        if (s.name == e.snapshot)
        {
            memory = s.memory;
        }
    }

    const std::int64_t need = kReserveBytes + (memory == Memory::Without ? 0 : space.memoryBytes);

    if (space.freeBytes >= need)
    {
        return {};
    }

    return
    {
        "disk-space", "going back needs " + Text::bytesIec(double(need)) + " free and there is " +
                          Text::bytesIec(double(space.freeBytes)) + "; nothing was changed"
    };
}

VmSnapshots::Step VmSnapshots::run(const fleet::VmEntry& e)
{
    if (Step s = check(e); !s.code.empty())
    {
        return s;
    }

    Step s = e.op == Op::Snapshot ? take(e, VmSpace(m_space), m_power)
             : e.op == Op::Revert ? revert(e, m_power)
                                  : drop(e, m_names.size());

    if (!s.list)
    {
        s.list = listed();
    }

    return s;
}

// The list now, with what is known of each snapshot this agent took. One made by hand counts, and is never named.
std::optional<VmSnapshotList> VmSnapshots::listed() const
{
    const auto names = m_host.snapshots(m_id, nullptr);

    if (!names)
    {
        return std::nullopt;
    }

    VmSnapshotList l;
    l.total = int(names->size());

    for (const VmSnapshot& s : m_known ? m_known->taken : std::vector<VmSnapshot>{})
    {
        if (std::count(names->begin(), names->end(), s.name) == 1)
        {
            l.taken.push_back(s);
        }
    }

    return l;
}

// After a failure: what the VM is doing now, and whether the snapshot is there.
std::string VmSnapshots::leftBehind(const std::string& name)
{
    const auto names = m_host.snapshots(m_id, nullptr);
    const std::string there = !names ? "whether the snapshot is there is not known"
                              : std::count(names->begin(), names->end(), name) ? "the snapshot " + name + " is listed"
                                                                               : "no snapshot " + name + " is listed";
    return "; the VM is now " + powerText(m_host.power(m_id)) + ", and " + there;
}

// The new files say how big it is and whether the guest's memory went with it (a .vmem of its own). A VM that was
// powered off has none to save; anything else without that file stays "not known".
VmSnapshot VmSnapshots::added(const std::string& name, const VmSpace& before, const std::optional<VmSpace>& after,
                              VmPower power)
{
    VmSnapshot s;
    s.name = name;

    if (power == VmPower::Stopped)
    {
        s.memory = Memory::Without;
    }

    if (!after)
    {
        return s;
    }

    if (after->states)
    { // it is inside the disks, which grew by it
        const auto state = after->states->find(name);
        if (state != after->states->end())
        {
            s.memory = state->second > 0 ? Memory::With : Memory::Without;
        }

        s.bytes = std::max<std::int64_t>(0, after->total() - before.total());
        return s;
    }

    s.bytes = 0;

    for (const auto& [file, bytes] : after->files)
    {
        if (before.files.contains(file))
        {
            continue;
        }

        s.bytes += bytes;

        if (file.ends_with(".vmem") && Text::contains(file, "-Snapshot") && bytes > 0)
        {
            s.memory = Memory::With;
        }
    }

    return s;
}

VmSnapshots::Step VmSnapshots::take(const fleet::VmEntry& e, const VmSpace& before, VmPower power)
{
    if (const std::string why = m_host.takeSnapshot(m_id, e.snapshot); !why.empty())
    {
        return
        {
            "tool", why + leftBehind(e.snapshot) + (Text::contains(why, "timed out") ? ", perhaps not whole" : "")
        };
    }

    const auto names = m_host.snapshots(m_id, nullptr);
    if (!names || std::count(names->begin(), names->end(), e.snapshot) != 1)
    {
        return
        {
            "tool", "the hypervisor reported success but does not list it; do not rely on it" + leftBehind(e.snapshot)
        };
    }

    VmSnapshot s = added(e.snapshot, before, m_host.space(m_id), power);
    s.time = base::Time::toIso(m_clock());

    if (!m_known)
    {
        m_known.emplace();
    }

    std::erase_if(m_known->taken,
                  [&](const VmSnapshot& k)
                  {
                      return k.name == s.name;
                  }); // one deleted by hand since
    m_known->taken.push_back(s);

    const std::string memory = s.memory == Memory::With      ? "with its memory"
                               : s.memory == Memory::Without ? "disk only, the VM was off"
                                                             : "whether its memory is in it is not known";
    return
    {
        {},
        {},
        "snapshot " + s.name + " taken (" + memory + (s.bytes < 0 ? "" : ", " + Text::bytesIec(double(s.bytes))) +
            "); the VM is " + powerText(m_host.power(m_id))
    };
}

// After a stop that worked: the hypervisor's list may take a moment to follow.
VmPower VmSnapshots::settled()
{
    VmPower p = m_host.power(m_id);

    for (int i = 0; i < 20 && p == VmPower::Running; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        p = m_host.power(m_id);
    }

    return p;
}

// A running VM is powered off first; what it held goes with the revert anyway. Every check was done before that.
VmSnapshots::Step VmSnapshots::revert(const fleet::VmEntry& e, VmPower power)
{
    const bool stop = power == VmPower::Running;

    if (stop)
    {
        const std::string why = m_host.stop(m_id);
        const VmPower now = why.empty() ? settled() : m_host.power(m_id);
        if (now != VmPower::Stopped)
        {
            return
            {
                "tool", "it could not be powered off" + (why.empty() ? std::string() : " (" + why + ")") +
                            ", so it was not reverted; the VM is now " + powerText(now)
            };
        }
    }

    const std::string first = stop ? "it was powered off first, " : "";
    if (const std::string why = m_host.revertTo(m_id, e.snapshot); !why.empty())
    {
        return
        {
            "tool",
            first + "then the revert failed: " + why + leftBehind(e.snapshot) +
                "; its disk may or may not have gone back, so check it before use",
            {},
            stop
        };
    }

    return
    {
        {},
        {},
        "reverted to " + e.snapshot + (stop ? " (powered off first)" : "") +
            ": everything since is gone; the VM is " + powerText(m_host.power(m_id)),
        stop
    };
}

VmSnapshots::Step VmSnapshots::drop(const fleet::VmEntry& e, std::size_t before)
{
    if (const std::string why = m_host.deleteSnapshot(m_id, e.snapshot); !why.empty())
    {
        return { "tool", why + leftBehind(e.snapshot) };
    }

    const auto names = m_host.snapshots(m_id, nullptr);

    if (!names || std::count(names->begin(), names->end(), e.snapshot))
    {
        return { "tool", "the hypervisor reported success, but it can't be confirmed" + leftBehind(e.snapshot) };
    }

    const std::string others = names->size() + 1 == before ? std::to_string(names->size()) + " other(s) kept"
                                                           : std::to_string(before) + " snapshots before, " +
                                                                 std::to_string(names->size()) + " now";
    return
    {
        {},
        {},
        "snapshot " + e.snapshot + " deleted, " + others + "; the VM is " + powerText(m_host.power(m_id))
    };
}

} // namespace updraft::agent
