#pragma once
// An iPXE boot disk for a VM: a small FAT image with iPXE's UEFI program and an autoexec.ipxe that takes an address
// from whatever DHCP the network has (the hypervisor's own) and chains to the boot server. It needs no DHCP or TFTP
// of ours, so a user-scope agent can install VMs on a Fusion or UTM network.

#include "updraft/agent/Export.h"
#include "updraft/fleet/Netboot.h"

#include <string>

namespace updraft::agent {

class UPDRAFT_AGENT_EXPORT BootDisk {
public:
    // Retries until the boot server answers; once its script returns, iPXE exits and the firmware boots the next
    // entry (the VM's own disk).
    static std::string script(const std::string &bootUrl);
    static std::string loaderName(fleet::BootProfile::Arch arch);   // EFI/BOOT/BOOTAA64.EFI or BOOTX64.EFI
    // A raw FAT image at `path` (replaced) holding `ipxeEfi` as the removable-media loader and the script; "" or why
    // not. macOS uses hdiutil, Linux mkfs.vfat and mtools; Windows is not supported.
    static std::string write(const std::string &path, fleet::BootProfile::Arch arch, const std::string &ipxeEfi, const std::string &bootUrl);

private:
    static std::string stage(const std::string &dir, fleet::BootProfile::Arch arch, const std::string &ipxeEfi, const std::string &bootUrl);
    static std::string makeImage(const std::string &dir, const std::string &path);
};

} // namespace updraft::agent
