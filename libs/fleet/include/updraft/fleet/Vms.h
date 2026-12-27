#pragma once
// Virtual machines a signed vm command creates, starts, stops, suspends, resumes, deletes, snapshots or takes back to a
// snapshot on an agent that runs a hypervisor (VMware Fusion, UTM, Tart, libvirt, Hyper-V, VirtualBox, Proxmox VE). Everything that reaches a hypervisor's command line is checked here: names, MACs, sizes, the network
// and template names the owner defined (the agent checks those exist).

#include "updraft/fleet/Export.h"
#include "updraft/fleet/FieldProblem.h"
#include "updraft/base/Json.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

struct UPDRAFT_FLEET_EXPORT VmSpec
{
    std::string arch = "arm64";   // arm64 | amd64
    int cpus = 2;                 // 1..16
    int memoryMib = 2048;         // 512..65536
    int diskGib = 20;             // 4..2048
    std::string guest = "debian"; // debian | ubuntu | rhel | other (the hypervisor's guest type)
};

struct UPDRAFT_FLEET_EXPORT VmEntry
{
    enum class Op
    {
        Create,
        Start,
        Stop,
        Suspend,
        Resume,
        Delete,
        Snapshot,
        Revert,
        DeleteSnapshot
    };
    Op op = Op::Create;
    std::string name;     // the VM's label: lower case letters, digits and -, 1..40, starting with a letter
    std::string snapshot; // snapshot, revert and delete-snapshot only: the snapshot's exact name
    // create only
    std::string hypervisor; // one of Vms::hypervisors()
    // Exactly one source: an owner-listed VM to clone, a VM this agent made to copy, or what to make from nothing.
    std::string templateName;
    std::string copyOf;
    std::optional<VmSpec> spec;
    std::string mac;                // lower case; Fusion: 00:50:56:00:00:00-00:50:56:3f:ff:ff, the others: any unicast
    std::string network;            // an owner-named network
    std::string boot = "ipxe-disk"; // ipxe-disk (an iPXE boot disk chaining to this agent's boot server) | disk
    bool start = true;
    std::string image;  // with a spec: its disk starts as this image the owner listed, not empty
    std::string fromVm; // any VM on the host, by the name its hypervisor shows, where the owner allows that
};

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
    // Lower-case letters, digits and -, 1 to 32, starting with a letter: never an option, a path or a second line to a tool.
    static bool
    validOtherName(std::string_view name); // of a VM the agent did not make: any text of one line, up to 200 bytes
    static bool validSnapshotName(std::string_view name);
    static bool usesSnapshot(VmEntry::Op op);      // snapshot, revert, delete-snapshot
    static bool needsConfirmation(VmEntry::Op op); // revert (loses data) and delete-snapshot (loses the way back)
    // What a person must know before signing `e`; "" for an op that needs no confirmation.
    static std::string warning(const VmEntry& e);
    // A sentence for the codes an agent answers a snapshot op or a copy with (a refusal carries only its code); "" for others.
    static std::string snapshotReason(std::string_view code);
    static std::string copyReason(std::string_view code);
    static std::string reason(std::string_view code); // of either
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
};

// A file of virtual machines: {"vms": [...]} or the bare list.
class UPDRAFT_FLEET_EXPORT VmsFile
{
public:
    static constexpr std::size_t kMaxBytes = 1 << 20;
    static bool read(const std::string& path, Vms* out, std::string* why);
    static bool parse(std::string_view json, Vms* out, std::string* why);
    static std::string text(const Vms& v);
};

} // namespace updraft::fleet
