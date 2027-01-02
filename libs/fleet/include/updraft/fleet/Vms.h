// +--------------------------------------------------------------------------------------------------+
// | File:        Vms.h                                                                               |
// | Description: The virtual machine part of a command, with the checks on everything that reaches a |
// |              hypervisor.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/FieldProblem.h"
#include "updraft/fleet/FieldRange.h"
#include "updraft/fleet/VmEntry.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Virtual machines a signed vm command creates, starts, stops, suspends, resumes, deletes, snapshots or takes back to a
// snapshot on an agent that runs a hypervisor (VMware Fusion, UTM, Tart, libvirt, Hyper-V, VirtualBox, Proxmox VE).
// Everything that reaches a hypervisor's command line is checked here: names, MACs, sizes, the network and template
// names the owner defined (the agent checks those exist).

namespace updraft::fleet
{

struct UPDRAFT_FLEET_EXPORT Vms
{
    static constexpr std::size_t kMaxVms = 32;
    static constexpr FieldRange kCpus
    {
        1,
        16
    };
    static constexpr FieldRange kMemoryMib
    {
        512,
        65536
    };
    static constexpr FieldRange kDiskGib
    {
        4,
        2048
    };
    std::vector<VmEntry> vms;

    static const std::vector<VmEntry::Op>& ops(); // every operation, in the order a person is offered them
    static const std::vector<std::string>& archs();
    static const std::vector<std::string>& guests();
    static const std::vector<std::string>&
    hypervisors(); // fusion, utm, libvirt, hyperv, tart, virtualbox, proxmox, qemu
    static bool knownHypervisor(std::string_view name);
    static std::string hypervisorList();                   // "fusion, utm, ... or virtualbox", for a message
    static bool hostArchOnly(std::string_view hypervisor); // runs VMs of its machine's own architecture only
    static bool
    overNetwork(std::string_view hypervisor); // reached with a token of its own, not as the user who runs it
    static bool installsEmpty(
        std::string_view hypervisor); // an empty VM can install itself there; without it, only a template will do
    static std::vector<std::string> bootsFor(std::string_view hypervisor,
                                             bool fromTemplate); // the values `boot` may have, the usual one first
    static FieldRange memoryFor(std::string_view guest);         // MiB; Windows needs more than the others
    static FieldRange diskFor(std::string_view guest);           // GiB
    static bool validName(std::string_view name);
    // Lower-case letters, digits and -, 1 to 32, starting with a letter: never an option, a path or a second line to a
    // tool.
    static bool
    validOtherName(std::string_view name); // of a VM the agent did not make: any text of one line, up to 200 bytes
    static bool validSnapshotName(std::string_view name);
    static bool usesSnapshot(VmEntry::Op op);       // snapshot, revert, delete-snapshot
    static bool isForPool(VmEntry::Op op);          // pause-pool, resume-pool: `name` is a build pool's
    static bool isBuildName(std::string_view name); // kept for VMs of a build pool
    static bool needsConfirmation(VmEntry::Op op);  // revert (loses data) and delete-snapshot (loses the way back)
    // What a person must know before signing `e`; "" for an op that needs no confirmation.
    static std::string warning(const VmEntry& e);
    // A sentence for the codes an agent answers a snapshot op or a copy with (a refusal carries only its code); "" for
    // others.
    static std::string snapshotReason(std::string_view code);
    static std::string copyReason(std::string_view code);
    static std::string keepReason(std::string_view code);  // of adopt, keep, release and what they forbid
    static std::string powerReason(std::string_view code); // of shutdown and reset
    static std::string reason(std::string_view code);      // of any of them
    // Copies of the VM `original` that the agent made, each with a MAC of its own that the hypervisor takes.
    static Vms copies(const std::string& original, const std::string& hypervisor, const std::vector<std::string>& names,
                      const std::string& network, bool start);
    static std::string newMac(std::string_view hypervisor);
    static bool validMac(std::string_view hypervisor, std::string_view mac);
    static std::string opName(VmEntry::Op op);
    static std::optional<VmEntry::Op> opFromName(std::string_view name);
    static std::string describe(const VmEntry& e); // "stop lab01", "revert lab01 to before-2-1-0"
    static base::Json toJson(const Vms& v);
    // What is wrong with one entry by itself, and beside the others (a name or a MAC given twice). Empty: it is valid.
    static FieldProblems check(const VmEntry& e);
    static FieldProblems check(const Vms& v, std::size_t index);
    static bool read(const base::Json& list, Vms* out, std::string* why);

    static bool hex(char c);
    static int hexValue(char c);

private:
    static void setNew(const VmEntry& e, base::Json* json); // what only `create` has
};

} // namespace updraft::fleet
