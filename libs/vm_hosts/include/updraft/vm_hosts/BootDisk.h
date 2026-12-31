// +--------------------------------------------------------------------------------------------------+
// | File:        BootDisk.h                                                                          |
// | Description: Writes the small disks a new VM gets: an iPXE boot disk, or a cloud-init seed disk. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The small disks a new VM gets beside its own. An iPXE boot disk: a small FAT image with iPXE's UEFI program and an
// autoexec.ipxe that takes an address from whatever DHCP the network has (the hypervisor's own) and chains to the boot
// server. It needs no DHCP or TFTP of ours, so a user-scope agent can install VMs on a Fusion or UTM network.

#include "updraft/fleet/BootProfile.h"
#include "updraft/vm_hosts/Export.h"

#include <cstddef>
#include <string>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT BootDisk
{
public:
    // Retries until the boot server answers; once its script returns, iPXE exits and the firmware boots the next
    // entry (the VM's own disk).
    static std::string script(const std::string& bootUrl);
    static std::string loaderName(fleet::BootProfile::Arch arch); // EFI/BOOT/BOOTAA64.EFI or BOOTX64.EFI
    // A raw FAT image at `path` (replaced) holding `ipxeEfi` as the removable-media loader and the script; "" or why
    // not. macOS uses hdiutil, Linux mkfs.vfat and mtools; Windows is not supported.
    static std::string write(const std::string& path, fleet::BootProfile::Arch arch, const std::string& ipxeEfi,
                             const std::string& bootUrl);

    // A disk by the name CIDATA with the owner's cloud-init file, which the system in a cloud image looks for when it
    // starts for the first time. Without a file it says only the name: enough for cloud-init to take a copied VM for a
    // new one.
    static std::string writeSeed(const std::string& path, const std::string& vmName, const std::string& userDataFile);
    static constexpr std::size_t kMaxSeed = 1 << 20;

private:
    static std::string stage(const std::string& dir, fleet::BootProfile::Arch arch, const std::string& ipxeEfi,
                             const std::string& bootUrl);
    static std::string makeImage(const std::string& dir, const std::string& path, const std::string& label);
};

} // namespace updraft::vm_hosts
