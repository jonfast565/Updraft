// +--------------------------------------------------------------------------------------------------+
// | File:        LibvirtXml.h                                                                        |
// | Description: The XML a VM is defined with.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmCreate.h"

#include <string>
#include <vector>

namespace updraft::vm_hosts
{

// The XML a VM is defined with.
class UPDRAFT_VM_HOSTS_EXPORT LibvirtXml
{
public:
    struct Vm
    {
        // absolute paths; bootDisk "" = none
        std::string uuid;
        std::string disk;
        std::string bootDisk;
        bool kvm = true; // false: emulated, for another architecture or a host without KVM
    };

    static std::string domain(const VmCreate& c, const Vm& vm);
    // The template's own description with another name, id, MAC, network and disk. "" and *why for one that cannot be
    // cloned.
    static std::string clone(const std::string& templateXml, const VmCreate& c, const Vm& vm, std::string* why);

    struct Store
    {
        std::string file;
        std::string format;
    }; // a hard disk or the UEFI boot variables

    static std::vector<Store> stores(const std::string& xml);

    struct Variables
    {
        std::string file;
        std::string format;
    }; // what libvirt makes new boot variables from; "" = none

    static Variables variables(const std::string& xml);
    static std::string withVariables(const std::string& xml, const std::string& file); // kept in this qcow2 file
    static std::int64_t memoryBytes(const std::string& xml);                           // 0 = not said
    static std::string mac(const std::string& xml); // the first interface's, lower case; "" when there is none
    static std::vector<std::string> files(const std::string& xml); // of its hard disks, "" for one that is not a file
    static bool isBootDisk(const std::string& file);               // the iPXE boot disk this agent gave a VM
    static std::string withOwnVariables(const std::string& xml,
                                        const std::string& file); // these, not new ones from libvirt's template
    // The one hard disk's file, a boot disk of the agent's aside; "" and *why when there is none, or more than one, or
    // it is not a file.
    static std::string disk(const std::string& xml, std::string* why);
};

} // namespace updraft::vm_hosts
