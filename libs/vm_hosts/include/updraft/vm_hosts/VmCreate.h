// +--------------------------------------------------------------------------------------------------+
// | File:        VmCreate.h                                                                          |
// | Description: What a host needs to make a new virtual machine: template or copy source, disks and |
// |              network.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet/Vms.h"
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmSettings.h"

#include <string>

namespace updraft::vm_hosts
{

struct UPDRAFT_VM_HOSTS_EXPORT VmCreate
{
    fleet::VmEntry entry;
    std::string dir;         // the owner's folder for new VMs
    std::string templateRef; // the owner's template (.vmx path or UTM VM name), when entry has one
    std::string bootDisk;    // a raw FAT image (BootDisk) to attach as a second disk; "" = none
    VmSettings::Network network;
    std::string sourceId = {};      // the id of the agent's own VM to copy, when entry has one
    bool sourceHasBootDisk = false; // it was made with an iPXE boot disk, which the copy must not have
    std::string
        disk = {}; // a ready disk in the host's diskFormat(), for the host to take as the VM's own; "" = an empty one
    std::string image = {}; // or the image itself, for a host that turns it into a disk by its own means
    // A copy that shares the template's disk and keeps only what differs: for a VM that is soon gone. Proxmox only.
    bool linked = false;
    int cpus = 0; // of a linked copy, and its memory; 0 = the template's
    int memoryMib = 0;
};

} // namespace updraft::vm_hosts
