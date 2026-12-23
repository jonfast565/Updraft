#pragma once
// The hypervisors a vm command drives, behind one interface: VMware Fusion (vmcli and vmrun) and UTM (AppleScript run
// by osascript; utmctl cannot set a MAC); the others have files of their own. Every value reaches them as a separate argument: never through a shell, and
// for UTM never inside the script text (the scripts are fixed and read their values from `on run argv`).

#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/base/Process.h"
#include "updraft/fleet/Vms.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::agent {

struct UPDRAFT_AGENT_EXPORT VmCreate {
    fleet::VmEntry entry;
    std::string dir;                        // the owner's folder for new VMs
    std::string templateRef;                // the owner's template (.vmx path or UTM VM name), when entry has one
    std::string bootDisk;                   // a raw FAT image (BootDisk) to attach as a second disk; "" = none
    AgentConfig::Vms::Network network;
};

struct UPDRAFT_AGENT_EXPORT VmCreated {
    std::string id;      // what the agent keeps to find it again: the .vmx path, or UTM's VM id
    std::string mac;     // as the hypervisor reports it after creating
    std::string code;    // "" | tool | automation | exists
    std::string error;
};

// What a VM is doing now, as its hypervisor says. Unknown is an answer too: nothing that could lose data is done on it.
enum class VmPower { Unknown, Stopped, Suspended, Running };

// The space a VM's own files take, by name so what a snapshot added can be told. nullopt from the host = cannot tell.
struct UPDRAFT_AGENT_EXPORT VmSpace {
    std::map<std::string, std::int64_t> files;   // every file of the VM -> bytes
    std::int64_t snapshotBytes = 0;              // those the hypervisor keeps for snapshots (deltas, saved states)
    std::int64_t largestDelta = 0;               // the biggest snapshot disk: merging one may need as much again
    std::int64_t memoryBytes = 0;                // the guest's memory, 0 = not known
    std::int64_t freeBytes = -1;                 // on the volume that holds them, -1 = not known
    // For a host that keeps snapshots inside the disks: each one's saved memory, 0 = none was saved.
    std::optional<std::map<std::string, std::int64_t>> states = std::nullopt;
    std::int64_t total() const;
};

class UPDRAFT_AGENT_EXPORT VmHost {
public:
    using Exec = std::function<base::Process::Outcome(const std::string &program, const std::vector<std::string> &args)>;
    virtual ~VmHost() = default;
    virtual VmCreated create(const VmCreate &c) = 0;
    // "" or why not, for a VM this agent created
    virtual std::string start(const std::string &id) = 0;
    virtual std::string stop(const std::string &id) = 0;
    // Its state saved and the VM no longer running; resume runs it on from there (both hypervisors' "start" does that).
    virtual std::string suspend(const std::string &id) = 0;
    virtual std::string resume(const std::string &id) = 0;
    virtual std::string remove(const std::string &id) = 0;
    // Snapshots. A hypervisor without a safe way to do them says why, and nothing below is called.
    virtual std::string snapshotsUnsupported() const { return "this hypervisor has no snapshots here"; }
    virtual VmPower power(const std::string &) { return VmPower::Unknown; }
    virtual std::optional<VmSpace> space(const std::string &) { return std::nullopt; }
    // Every snapshot's name as the hypervisor lists them (someone may have made some by hand, with any name); nullopt
    // and *why when the list cannot be read whole.
    virtual std::optional<std::vector<std::string>> snapshots(const std::string &, std::string *) { return std::nullopt; }
    virtual std::string takeSnapshot(const std::string &, const std::string &) { return snapshotsUnsupported(); }
    virtual std::string revertTo(const std::string &, const std::string &) { return snapshotsUnsupported(); }
    // That one snapshot: the ones taken after it stay.
    virtual std::string deleteSnapshot(const std::string &, const std::string &) { return snapshotsUnsupported(); }
    // What the running VM's screen shows, written to `file` as PNG or PPM.
    virtual std::string picturesUnsupported() const { return "this hypervisor gives no pictures here"; }
    virtual std::string picture(const std::string &, const std::string &) { return picturesUnsupported(); }
    // `leave`: once true, a tool still running is left to finish by itself (the agent is quitting).
    // `plainWords`: the tool speaks English whatever the user's language (LC_ALL=C), for one whose words are read.
    // `variables` are added to the agent's own environment for the tool.
    using Variables = std::vector<std::pair<std::string, std::string>>;
    static Exec processExec(int timeoutMs = 5 * 60 * 1000, std::function<bool()> leave = {}, bool plainWords = false, Variables variables = {});
    // For a host that asks its tool again until something is so; tests put in one that does not wait.
    using Pause = std::function<void(int milliseconds)>;
    static void sleep(int milliseconds);
    // For snapshot work, which copies memory and merges disks: a tool cut off half way is what must not happen.
    static constexpr int kSnapshotTimeoutMs = 2 * 60 * 60 * 1000;
    static std::string failure(const std::string &what, const base::Process::Outcome &o);   // the tool's own words
};

class UPDRAFT_AGENT_EXPORT FusionHost : public VmHost {
public:
    // `slow` runs what may take long (snapshots); empty = `exec`.
    FusionHost(std::string vmcli, std::string vmrun, Exec exec, Exec slow = {})
        : m_vmcli(std::move(vmcli)), m_vmrun(std::move(vmrun)), m_exec(std::move(exec)), m_slow(slow ? std::move(slow) : m_exec) {}
    VmCreated create(const VmCreate &c) override;
    std::string start(const std::string &vmx) override;
    std::string stop(const std::string &vmx) override;
    std::string suspend(const std::string &vmx) override;
    std::string resume(const std::string &vmx) override;
    std::string remove(const std::string &vmx) override;
    std::string snapshotsUnsupported() const override { return {}; }
    VmPower power(const std::string &vmx) override;
    std::optional<VmSpace> space(const std::string &vmx) override;
    std::optional<std::vector<std::string>> snapshots(const std::string &vmx, std::string *why) override;
    std::string takeSnapshot(const std::string &vmx, const std::string &name) override;
    std::string revertTo(const std::string &vmx, const std::string &name) override;
    std::string deleteSnapshot(const std::string &vmx, const std::string &name) override;
    std::string picturesUnsupported() const override { return {}; }
    std::string picture(const std::string &vmx, const std::string &file) override;

    // "<header>: N" and then exactly N lines, as vmrun's list and listSnapshots print; nullopt for anything else (cut
    // off, a name with a line break in it, other text).
    static std::optional<std::vector<std::string>> countedLines(const std::string &output, std::string_view header);
    // A file Fusion made for a snapshot of the VM `stem` ("lab01-000001.vmdk", "lab01-Snapshot1.vmem"), by its name.
    static bool isSnapshotFile(const std::string &stem, const std::string &file);
    static std::string vmxValue(const std::string &vmxText, std::string_view key);   // "" when absent
    static std::string guestType(const fleet::VmSpec &s);               // arm-debian12-64, ubuntu-64, ...
    static std::string vmxPath(const std::string &dir, const std::string &name);   // <dir>/<name>.vmwarevm/<name>.vmx
    // The .vmx entries a new VM gets (the disk and boot disk only for a spec), in order.
    static std::vector<std::pair<std::string, std::string>> entries(const VmCreate &c, bool fromSpec);
    // A VMware descriptor that makes a raw image an attachable disk (monolithicFlat).
    static std::string flatDescriptor(const std::string &imageFile, std::int64_t bytes);
    static std::string macFrom(const std::string &vmxText);

private:
    std::string set(const std::string &vmx, const std::string &key, const std::string &value);
    std::string attachBootDisk(const std::string &vmx, const std::string &image);
    std::string snapshotVerb(const std::string &verb, const std::string &vmx, const std::string &name);
    static std::string withoutPaths(std::string said, const std::string &vmx);
    std::string m_vmcli, m_vmrun;
    Exec m_exec, m_slow;
};

class UPDRAFT_AGENT_EXPORT UtmHost : public VmHost {
public:
    explicit UtmHost(Exec exec, std::string osascript = "/usr/bin/osascript") : m_exec(std::move(exec)), m_osascript(std::move(osascript)) {}
    VmCreated create(const VmCreate &c) override;
    std::string start(const std::string &id) override;
    std::string stop(const std::string &id) override;
    std::string suspend(const std::string &id) override;
    std::string resume(const std::string &id) override;
    std::string remove(const std::string &id) override;
    std::string snapshotsUnsupported() const override;

    static const char *const kCreate;
    static const char *const kClone;
    static const char *const kStart;
    static const char *const kStop;
    static const char *const kSuspend;
    static const char *const kDelete;
    // osascript's arguments: -e <line> for each line of a fixed script, then the values.
    static std::vector<std::string> scriptArgs(const char *script, const std::vector<std::string> &values);
    static std::vector<std::string> createValues(const VmCreate &c);
    static std::pair<std::string, std::string> networkValues(const AgentConfig::Vms::Network &n);   // mode, bridge interface

private:
    VmCreated created(const base::Process::Outcome &o, const std::string &what) const;
    std::string simple(const char *script, const std::string &id, const std::string &what);
    Exec m_exec;
    std::string m_osascript;
};

} // namespace updraft::agent
