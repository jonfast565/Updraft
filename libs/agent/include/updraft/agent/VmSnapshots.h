#pragma once
// Snapshots of one VM this agent made: every check before anything is changed, the owner's limits, and afterwards what
// the hypervisor says is there. A failure half way always names the state the VM was left in. No snapshot is ever
// deleted to make room for another.

#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/VmHost.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Vms.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

struct UPDRAFT_AGENT_EXPORT VmSnapshot
{
    enum class Memory
    {
        Unknown,
        Without,
        With
    };
    std::string name;
    std::string time;                // when this agent took it, ISO 8601 UTC
    std::int64_t bytes = -1;         // what it added to the VM's files when taken, -1 = not known; its disk grows later
    Memory memory = Memory::Unknown; // whether the running guest's memory is in it
};

// The snapshots of a VM as the hypervisor listed them after the agent's last look.
struct UPDRAFT_AGENT_EXPORT VmSnapshotList
{
    int total = 0;                 // all of them, also those someone made by hand
    std::vector<VmSnapshot> taken; // the ones this agent took, oldest first
    static base::Json toJson(const VmSnapshotList& l);
    static std::optional<VmSnapshotList> fromJson(const base::Json& o); // nullopt = not known
};

class UPDRAFT_AGENT_EXPORT VmSnapshots
{
public:
    struct Step
    {
        std::string code, detail = {}; // code "" = done (or nothing wrong)
        std::string said = {};         // the output line of a finished op
        bool stopped = false;          // a revert powered the VM off (also when the revert then failed)
        std::optional<VmSnapshotList> list = std::nullopt; // afterwards; nullopt = not known
    };

    using Clock = base::TimePoint (*)();

    VmSnapshots(VmHost& host, const AgentConfig::Vms& config, std::string id, std::optional<VmSnapshotList> known,
                Clock clock = &base::Time::now)
        : m_host(host),
          m_config(config),
          m_id(std::move(id)),
          m_known(std::move(known)),
          m_clock(clock)
    {}

    // What is wrong with doing `e` now; looks only, changes nothing.
    Step check(const fleet::VmEntry& e);
    // Checks again, then does it.
    Step run(const fleet::VmEntry& e);
    static std::string powerText(VmPower p); // "running", "stopped", "suspended", "in a state that is not known"
    static constexpr std::int64_t kReserveBytes = std::int64_t(1) << 30; // stays free on the volume

private:
    Step checkSnapshot(const VmSpace& space, VmPower power, std::size_t count) const;
    Step checkRevert(const fleet::VmEntry& e, const VmSpace& space) const;
    Step take(const fleet::VmEntry& e, const VmSpace& before, VmPower power);
    Step revert(const fleet::VmEntry& e, VmPower power);
    Step drop(const fleet::VmEntry& e, std::size_t before);
    VmPower settled();
    std::optional<VmSnapshotList> listed() const;
    std::string leftBehind(const std::string& name);
    static VmSnapshot added(const std::string& name, const VmSpace& before, const std::optional<VmSpace>& after,
                            VmPower power);

    VmHost& m_host;
    const AgentConfig::Vms& m_config;
    std::string m_id;
    std::optional<VmSnapshotList> m_known;
    Clock m_clock;
    // from the last check
    std::vector<std::string> m_names;
    VmSpace m_space;
    VmPower m_power = VmPower::Unknown;
};

} // namespace updraft::agent
