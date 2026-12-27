// +--------------------------------------------------------------------------------------------------+
// | File:        FusionHost.h                                                                        |
// | Description: Creates and runs virtual machines in VMware Fusion with vmcli and vmrun.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/VmCreate.h"
#include "updraft/agent/VmCreated.h"
#include "updraft/agent/VmHost.h"
#include "updraft/agent/VmOther.h"
#include "updraft/agent/VmPower.h"
#include "updraft/agent/VmSource.h"
#include "updraft/agent/VmSpace.h"
#include "updraft/fleet/VmSpec.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT FusionHost : public VmHost
{
public:
    // `slow` runs what may take long (snapshots), `copy` what copies whole disks; empty = `exec`.
    FusionHost(std::string vmcli, std::string vmrun, Exec exec, Exec slow = {}, Exec copy = {}, std::string home = {})
        : m_home(std::move(home)),
          m_vmcli(std::move(vmcli)),
          m_vmrun(std::move(vmrun)),
          m_exec(std::move(exec)),
          m_slow(slow ? std::move(slow) : m_exec),
          m_copy(copy ? std::move(copy) : m_exec)
    {}

    VmCreated create(const VmCreate& c) override;

    std::string diskFormat() const override { return "vmdk"; }

    std::string start(const std::string& vmx) override;
    std::string stop(const std::string& vmx) override;
    std::string suspend(const std::string& vmx) override;
    std::string resume(const std::string& vmx) override;
    std::string remove(const std::string& vmx) override;

    std::string snapshotsUnsupported() const override { return {}; }

    VmPower power(const std::string& vmx) override;
    std::optional<VmSpace> space(const std::string& vmx) override;
    VmSource source(const std::string& vmx) override;
    std::optional<std::vector<VmOther>> others(std::string* why) override;
    std::optional<std::vector<std::string>> snapshots(const std::string& vmx, std::string* why) override;
    std::string takeSnapshot(const std::string& vmx, const std::string& name) override;
    std::string revertTo(const std::string& vmx, const std::string& name) override;
    std::string deleteSnapshot(const std::string& vmx, const std::string& name) override;

    std::string picturesUnsupported() const override { return {}; }

    std::string picture(const std::string& vmx, const std::string& file) override;

    // "<header>: N" and then exactly N lines, as vmrun's list and listSnapshots print; nullopt for anything else (cut
    // off, a name with a line break in it, other text).
    static std::optional<std::vector<std::string>> countedLines(const std::string& output, std::string_view header);
    // A file Fusion made for a snapshot of the VM `stem` ("lab01-000001.vmdk", "lab01-Snapshot1.vmem"), by its name.
    static bool isSnapshotFile(const std::string& stem, const std::string& file);
    static std::string vmxValue(const std::string& vmxText, std::string_view key); // "" when absent
    static std::string guestType(const fleet::VmSpec& s);                          // arm-debian12-64, ubuntu-64, ...
    static std::string vmxPath(const std::string& dir, const std::string& name);   // <dir>/<name>.vmwarevm/<name>.vmx
    // The .vmx entries a new VM gets (the disk and boot disk only for a spec), in order.
    static std::vector<std::pair<std::string, std::string>> entries(const VmCreate& c, bool fromSpec);
    // A VMware descriptor that makes a raw image an attachable disk (monolithicFlat).
    static std::string flatDescriptor(const std::string& imageFile, std::int64_t bytes);
    static std::string macFrom(const std::string& vmxText);
    // The size a VMware disk says it has, from the start of its file (a descriptor by itself or inside the disk); -1 =
    // it does not say.
    static std::int64_t capacityFrom(const std::string& start);

private:
    std::string set(const std::string& vmx, const std::string& key, const std::string& value);
    VmCreated cloned(const VmCreate& c, const std::string& vmx);
    VmCreated madeNew(const VmCreate& wanted, const std::string& vmx, const std::string& bundle); // no code = done
    static std::set<std::string> vmxFilesIn(const std::filesystem::path& bundle);
    std::string detachBootDisk(const std::string& vmx);
    std::string oneCard(const std::string& vmx);
    std::string attachBootDisk(const std::string& vmx, const std::string& image);
    std::string snapshotVerb(const std::string& verb, const std::string& vmx, const std::string& name);
    static std::string withoutPaths(std::string said, const std::string& vmx);
    std::string m_home; // "" = the user's
    std::string m_vmcli;
    std::string m_vmrun;
    Exec m_exec;
    Exec m_slow;
    Exec m_copy;
};

} // namespace updraft::agent
