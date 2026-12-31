// +--------------------------------------------------------------------------------------------------+
// | File:        VmSnapshots.h                                                                       |
// | Description: Takes, reverts and deletes one VM's snapshots, checking everything first and        |
// |              reporting what the hypervisor then says is there.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet/Vms.h"
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSettings.h"
#include "updraft/vm_hosts/VmSnapshot.h"
#include "updraft/vm_hosts/VmSnapshotList.h"
#include "updraft/vm_hosts/VmSpace.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Snapshots of one VM this agent made: every check before anything is changed, the owner's limits, and afterwards what
// the hypervisor says is there. A failure half way always names the state the VM was left in. No snapshot is ever
// deleted to make room for another.

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT VmSnapshots
{
public:
    struct Step
    {
        // code "" = done (or nothing wrong)
        std::string code;
        std::string detail = {};
        std::string said = {}; // the output line of a finished op
        bool stopped = false;  // a revert powered the VM off (also when the revert then failed)
        std::optional<VmSnapshotList> list = std::nullopt; // afterwards; nullopt = not known
    };

    using Clock = base::TimePoint (*)();

    VmSnapshots(VmHost& host, const VmSettings& config, std::string id, std::optional<VmSnapshotList> known,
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
    const VmSettings& m_config;
    std::string m_id;
    std::optional<VmSnapshotList> m_known;
    Clock m_clock;
    // from the last check
    std::vector<std::string> m_names;
    VmSpace m_space;
    VmPower m_power = VmPower::Unknown;
};

} // namespace updraft::vm_hosts
