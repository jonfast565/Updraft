#pragma once
// Virtual machines a signed vm command creates, starts, stops, suspends, resumes, deletes, snapshots or takes back to a
// snapshot on an agent that runs a hypervisor (VMware Fusion, UTM, Tart, libvirt, Hyper-V, VirtualBox, Proxmox VE). Everything that reaches a hypervisor's command line is checked here: names, MACs, sizes, the network
// and template names the owner defined (the agent checks those exist).

#include "updraft/fleet/Export.h"
#include "updraft/base/Json.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

struct UPDRAFT_FLEET_EXPORT VmSpec {
    std::string arch = "arm64";     // arm64 | amd64
    int cpus = 2;                   // 1..16
    int memoryMib = 2048;           // 512..65536
    int diskGib = 20;               // 4..2048
    std::string guest = "debian";   // debian | ubuntu | rhel | other (the hypervisor's guest type)
};

struct UPDRAFT_FLEET_EXPORT VmEntry {
    enum class Op { Create, Start, Stop, Suspend, Resume, Delete, Snapshot, Revert, DeleteSnapshot };
    Op op = Op::Create;
    std::string name;               // the VM's label: lower case letters, digits and -, 1..40, starting with a letter
    std::string snapshot;           // snapshot, revert and delete-snapshot only: the snapshot's exact name
    // create only
    std::string hypervisor;         // one of Vms::hypervisors()
    std::string templateName;       // an owner-listed VM to clone, or "" with spec
    std::optional<VmSpec> spec;
    std::string mac;                // lower case; Fusion: 00:50:56:00:00:00-00:50:56:3f:ff:ff, the others: any unicast
    std::string network;            // an owner-named network
    std::string boot = "ipxe-disk"; // ipxe-disk (an iPXE boot disk chaining to this agent's boot server) | disk
    bool start = true;
};

struct UPDRAFT_FLEET_EXPORT Vms {
    static constexpr std::size_t kMaxVms = 32;
    std::vector<VmEntry> vms;

    static const std::vector<std::string> &hypervisors();   // fusion, utm, libvirt, hyperv, tart, virtualbox, proxmox
    static bool knownHypervisor(std::string_view name);
    static std::string hypervisorList();                    // "fusion, utm, ... or virtualbox", for a message
    static bool hostArchOnly(std::string_view hypervisor);  // runs VMs of its machine's own architecture only
    static bool overNetwork(std::string_view hypervisor);   // reached with a token of its own, not as the user who runs it
    static bool validName(std::string_view name);
    // Lower-case letters, digits and -, 1 to 32, starting with a letter: never an option, a path or a second line to a tool.
    static bool validSnapshotName(std::string_view name);
    static bool usesSnapshot(VmEntry::Op op);      // snapshot, revert, delete-snapshot
    static bool needsConfirmation(VmEntry::Op op); // revert (loses data) and delete-snapshot (loses the way back)
    // What a person must know before signing `e`; "" for an op that needs no confirmation.
    static std::string warning(const VmEntry &e);
    // A sentence for the codes an agent answers a snapshot op with (a refusal carries only its code); "" for others.
    static std::string snapshotReason(std::string_view code);
    static bool validMac(std::string_view hypervisor, std::string_view mac);
    static std::string opName(VmEntry::Op op);
    static std::optional<VmEntry::Op> opFromName(std::string_view name);
    static std::string describe(const VmEntry &e); // "stop lab01", "revert lab01 to before-2-1-0"
    static base::Json toJson(const Vms &v);
    static bool read(const base::Json &list, Vms *out, std::string *why);
};

} // namespace updraft::fleet
