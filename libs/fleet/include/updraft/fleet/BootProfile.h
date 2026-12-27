// +--------------------------------------------------------------------------------------------------+
// | File:        BootProfile.h                                                                       |
// | Description: One machine to install over the network, once: its MAC, what to install and the     |
// |              installer's answer file.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/FileRef.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

// One machine to install over the network, once: its MAC, what to install and the installer's answer file. Linux kinds
// boot a kernel and initrd; windows boots WinPE through wimboot and runs Setup from the owner's share.
struct UPDRAFT_FLEET_EXPORT BootProfile
{
    enum class Kind
    {
        Ubuntu,
        Debian,
        Rhel,
        Windows,
        Proxmox
    };
    enum class Arch
    {
        Amd64,
        Arm64
    };
    enum class Hypervisor
    {
        None,
        Vmware,
        Qemu
    }; // the VM the machine runs in, for its guest tools
    std::string mac;      // lower-case aa:bb:cc:dd:ee:ff
    std::string hostname; // one RFC 1123 label, lower case
    Kind kind = Kind::Debian;
    FileRef kernel;
    FileRef initrd;
    FileRef
        iso; // Ubuntu: the live-server ISO the installer loads; Proxmox: the ISO prepared for PXE, loaded into memory
    std::string cmdline; // extra kernel arguments (Netboot::validCmdline)
    std::string
        config; // autoinstall user-data, preseed, kickstart, autounattend.xml or answer.toml, with {{placeholders}}
    Arch arch = Arch::Amd64;
    Hypervisor hypervisor = Hypervisor::None;
    bool guestTools = false; // {{guest_tools}} names the hypervisor's guest tools; on by default with a hypervisor
    FileRef agent; // the Updraft agent's .deb or .rpm (.zip for windows) in the downloads folder, for {{agent_install}}
    // windows only: WinPE's files from the install ISO, the drivers WinPE and Setup need (a network driver at least),
    // and a .zip of guest tools that {{guest_tools}} installs after Setup
    FileRef bcd;
    FileRef bootSdi;
    FileRef bootWim;
    std::vector<FileRef> drivers;
    FileRef tools;

    bool windows() const { return kind == Kind::Windows; }

    bool proxmox() const { return kind == Kind::Proxmox; }

    bool needsIso() const { return kind == Kind::Ubuntu || kind == Kind::Proxmox; }
};

} // namespace updraft::fleet
