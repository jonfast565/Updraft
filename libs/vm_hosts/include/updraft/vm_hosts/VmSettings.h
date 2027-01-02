// +--------------------------------------------------------------------------------------------------+
// | File:        VmSettings.h                                                                        |
// | Description: What the owner of a machine lets signed commands do with virtual machines, and      |
// |              where its hypervisors are.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::vm_hosts
{

// What the owner of a machine lets signed commands do with virtual machines, and where its hypervisors are. Nothing in
// a command can change it.
struct UPDRAFT_VM_HOSTS_EXPORT VmSettings
{
    bool enabled = false;
    std::vector<std::string> hypervisors; // of fleet::Vms::hypervisors()
    std::string dir;                      // absolute; "" = <state_dir>/vms
    std::map<std::string, std::string>
        // name -> what to clone: a Fusion .vmx path, a UTM, Tart, libvirt or VirtualBox VM name, a Hyper-V .vhdx
        // path, a Proxmox VM number, the folder of a QEMU VM the agent made
        templates;

    // a disk image to start new VMs from
    struct Image
    {
        // absolute path; of DiskImage::knownFormat
        std::string file;
        std::string format;
        std::string seed;    // a cloud-init file for the new VM's first start; "" = none
        std::string proxmox; // the image as a volume of the Proxmox server, <storage>:import/<file>
    };

    std::map<std::string, Image> images; // owner names

    // Where a network of the owner's is on each hypervisor, in that one's own words (its VmHostKind says which).
    struct UPDRAFT_VM_HOSTS_EXPORT Network
    {
        std::map<std::string, std::string> places;                  // hypervisor -> place
        const std::string& on(const std::string& hypervisor) const; // "" = this network is not there
    };

    std::map<std::string, Network> networks; // owner names
    int maxVms = 8;
    int maxMemoryMib = 8192;
    int maxDiskGib = 128;
    int maxCpus = 8;
    // Snapshots of one VM: how many (0 = none may be taken, gone back to or deleted), and the space they may take.
    // A VM's whole folder, snapshots included, must also stay within maxDiskGib when one is taken.
    int maxSnapshots = 3;
    int maxSnapshotGib = 32;
    // Signed vm commands may copy any VM the agent can see, with all the data in it, and start the copy. The
    // original is only read.
    bool copyAny = false;
    bool manageOthers = false; // approved commands may take over VMs the agent did not make
    bool pictures = false;     // signed collect commands may ask what a VM's screen shows
    std::string vmcli = "/Applications/VMware Fusion.app/Contents/Library/vmcli";
    std::string vmrun = "/Applications/VMware Fusion.app/Contents/Public/vmrun";
    // qemuImg: "" = DiskImage::defaultTool()
    std::string virsh = "/usr/bin/virsh";
    std::string qemuImg;
    std::string powershell; // "" = Windows' own
    std::string tart = "/opt/homebrew/bin/tart";
    std::string qemu;       // the folder of the qemu-system programs; "" = QemuHost::defaultFolder()
    std::string vboxmanage; // "" = where VirtualBox's installer puts it

    // The Proxmox VE server the agent may use, another machine or not.
    struct Proxmox
    {
        std::string url; // https://<host>:8006
        std::string node;
        std::string storage;
        std::string pool;   // new VMs go in here, so the token needs rights on nothing else; "" = none
        std::string caFile; // PEM: trust these certificates instead of the system's ("" = the system's)
        std::string token;  // user@realm!name=secret; a secret, never logged
        std::string page;   // its pages as a browser reaches them, told to the fleet; "" = told to nobody
    } proxmox;
};

} // namespace updraft::vm_hosts
