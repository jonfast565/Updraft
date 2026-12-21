#pragma once
// Virtual machines a signed vm command creates, starts, stops or deletes on an agent that runs a hypervisor (VMware
// Fusion, UTM). Everything that reaches a hypervisor's command line is checked here: names, MACs, sizes, the network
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
    enum class Op { Create, Start, Stop, Delete };
    Op op = Op::Create;
    std::string name;               // the VM's label: lower case letters, digits and -, 1..40, starting with a letter
    // create only
    std::string hypervisor;         // fusion | utm
    std::string templateName;       // an owner-listed VM to clone, or "" with spec
    std::optional<VmSpec> spec;
    std::string mac;                // lower case; Fusion: 00:50:56:00:00:00-00:50:56:3f:ff:ff, UTM: any unicast
    std::string network;            // an owner-named network
    std::string boot = "ipxe-disk"; // ipxe-disk (an iPXE boot disk chaining to this agent's boot server) | disk
    bool start = true;
};

struct UPDRAFT_FLEET_EXPORT Vms {
    static constexpr std::size_t kMaxVms = 32;
    std::vector<VmEntry> vms;

    static bool validName(std::string_view name);
    static bool validMac(std::string_view hypervisor, std::string_view mac);
    static std::string opName(VmEntry::Op op);
    static base::Json toJson(const Vms &v);
    static bool read(const base::Json &list, Vms *out, std::string *why);
};

} // namespace updraft::fleet
