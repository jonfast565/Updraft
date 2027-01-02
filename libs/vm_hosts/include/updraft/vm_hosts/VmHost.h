// +--------------------------------------------------------------------------------------------------+
// | File:        VmHost.h                                                                            |
// | Description: The one interface to the hypervisors that virtual machine commands drive.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmOther.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSettings.h"
#include "updraft/vm_hosts/VmSource.h"
#include "updraft/vm_hosts/VmSpace.h"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The hypervisors a vm command drives, behind one interface: VMware Fusion (vmcli and vmrun) and UTM (AppleScript run
// by osascript; utmctl cannot set a MAC); the others have files of their own. Every value reaches them as a separate
// argument: never through a shell, and for UTM never inside the script text (the scripts are fixed and read their
// values from `on run argv`).

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT VmHost
{
public:
    using Exec =
        std::function<base::Process::Outcome(const std::string& program, const std::vector<std::string>& args)>;
    virtual ~VmHost() = default;
    virtual VmCreated create(const VmCreate& c) = 0;

    virtual std::string diskFormat() const
    {
        return {};
    } // of VmCreate::disk, in qemu-img's word; "" = it takes VmCreate::image

    // "" or why one of the owner's images can't start a VM here: image | image-seed.
    virtual std::string imageRefusal(const VmSettings::Image& image) const { return image.file.empty() ? "image" : ""; }

    // What VmCreate::image names, for a host that reads images itself (diskFormat() is empty).
    virtual std::string imageOf(const VmSettings::Image& image) const { return image.file; }

    // Whether power() says "stopped" of a VM whose state was saved: then only the agent's own notes tell the two apart.
    virtual bool savedLooksStopped() const { return false; }

    // "" or why not, for a VM this agent created
    virtual std::string start(const std::string& id) = 0;
    virtual std::string stop(const std::string& id) = 0;

    // Asks the system in the VM to shut down, and returns without waiting for it. A hypervisor that can't says why.
    virtual std::string shutdownUnsupported() const { return "this hypervisor can't ask a VM to shut down here"; }

    virtual std::string shutDown(const std::string&) { return shutdownUnsupported(); }

    // As the reset button of a computer, for a system that hangs.
    virtual std::string resetUnsupported() const { return "this hypervisor can't reset a VM here"; }

    virtual std::string reset(const std::string&) { return resetUnsupported(); }

    // Its state saved and the VM no longer running; resume runs it on from there (both hypervisors' "start" does that).
    virtual std::string suspend(const std::string& id) = 0;
    virtual std::string resume(const std::string& id) = 0;
    virtual std::string remove(const std::string& id) = 0;

    // Snapshots. A hypervisor without a safe way to do them says why, and nothing below is called.
    virtual std::string snapshotsUnsupported() const { return "this hypervisor has no snapshots here"; }

    virtual VmPower power(const std::string&) { return VmPower::Unknown; }

    virtual std::optional<VmSpace> space(const std::string&) { return std::nullopt; }

    // Every VM of this hypervisor that the agent may see; nullopt and *why when it does not say. Nothing is started for
    // it.
    virtual std::optional<std::vector<VmOther>> others(std::string* why)
    {
        *why = "this hypervisor does not list its VMs";

        return std::nullopt;
    }

    // The id by which the agent knows a VM it did not make, from then on as its own; "" and *why when it can't be known
    // for certain again.
    virtual std::string adoptUnsupported() const { return "only VMs on Proxmox VE can be taken over"; }

    virtual std::string adopt(const VmOther&, std::string* why)
    {
        *why = adoptUnsupported();

        return {};
    }

    virtual VmSource source(const std::string& id); // for a VM of this agent that is off

    // Every snapshot's name as the hypervisor lists them (someone may have made some by hand, with any name); nullopt
    // and *why when the list cannot be read whole.
    virtual std::optional<std::vector<std::string>> snapshots(const std::string&, std::string*) { return std::nullopt; }

    virtual std::string takeSnapshot(const std::string&, const std::string&) { return snapshotsUnsupported(); }

    virtual std::string revertTo(const std::string&, const std::string&) { return snapshotsUnsupported(); }

    // That one snapshot: the ones taken after it stay.
    virtual std::string deleteSnapshot(const std::string&, const std::string&) { return snapshotsUnsupported(); }

    // What the running VM's screen shows, written to `file` as PNG or PPM.
    virtual std::string picturesUnsupported() const { return "this hypervisor gives no pictures here"; }

    virtual std::string picture(const std::string&, const std::string&) { return picturesUnsupported(); }

    // `leave`: once true, a tool still running is left to finish by itself (the agent is quitting).
    // `plainWords`: the tool speaks English whatever the user's language (LC_ALL=C), for one whose words are read.
    // `variables` are added to the agent's own environment for the tool.
    using Variables = std::vector<std::pair<std::string, std::string>>;
    static Exec processExec(int timeoutMs = 5 * 60 * 1000, std::function<bool()> leave = {}, bool plainWords = false,
                            Variables variables = {});
    // For a host that asks its tool again until something is so; tests put in one that does not wait.
    using Pause = std::function<void(int milliseconds)>;
    static void sleep(int milliseconds);
    // For snapshot work, which copies memory and merges disks: a tool cut off half way is what must not happen.
    static constexpr int kSnapshotTimeoutMs = 2 * 60 * 60 * 1000;
    static std::string takeDisk(const std::string& from, const std::string& to); // moves a new VM's disk to its place
    static std::string failure(const std::string& what, const base::Process::Outcome& o); // the tool's own words

private:
    static std::string lastLine(const std::string& text);
};

} // namespace updraft::vm_hosts
