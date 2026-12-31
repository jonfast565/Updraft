// +--------------------------------------------------------------------------------------------------+
// | File:        SnapshotHost.h                                                                      |
// | Description: A host with snapshots, as a small model: what it lists, whether the VM runs, its    |
// |              files, and what goes wrong.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeHost.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSource.h"
#include "updraft/vm_hosts/VmSpace.h"

#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::vm_hosts;

// A host with snapshots, as a small model: what it lists, whether the VM runs, its files, and what goes wrong.
class SnapshotHost : public FakeHost
{
public:
    std::vector<std::string> names;
    int stopLag = 0; // how often it is still listed as running after a stop
    bool listReadable = true;
    bool stopWorks = true;
    bool takeListsNothing = false;
    VmPower state = VmPower::Running;
    VmPower afterRevert = VmPower::Suspended;
    std::optional<VmSpace> files = VmSpace
    {
        {
            { "a.vmdk", kGib }
        },
        0,
        0,
        2 * kGib,
        100 * kGib
    };
    std::string takeError;
    std::string revertError;
    std::string dropError;
    std::int64_t disk = -1;

    VmSource source(const std::string& id) override
    {
        VmSource vmSource = VmHost::source(id);
        vmSource.diskBytes = disk;

        return vmSource;
    }

    static constexpr std::int64_t kGib = std::int64_t(1) << 30;

    std::string snapshotsUnsupported() const override { return {}; }

    VmPower power(const std::string&) override
    {
        return state == VmPower::Stopped && stopLag > 0 && stopLag-- ? VmPower::Running : state;
    }

    std::optional<VmSpace> space(const std::string&) override { return files; }

    std::optional<std::vector<std::string>> snapshots(const std::string&, std::string* why) override;

    std::string stop(const std::string& id) override;

    std::string takeSnapshot(const std::string& id, const std::string& name) override;

    std::string revertTo(const std::string& id, const std::string& name) override;

    std::string deleteSnapshot(const std::string& id, const std::string& name) override;
};
