#pragma once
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

// A file the boot server already holds in its downloads folder (brought there by a fetch), named and pinned by hash.
struct UPDRAFT_FLEET_EXPORT FileRef
{
    std::string name;   // a bare file name (Fetch::validName)
    std::string sha256; // lower-case hex

    bool empty() const { return name.empty() && sha256.empty(); }
};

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
    FileRef kernel, initrd;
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
    FileRef bcd, bootSdi, bootWim;
    std::vector<FileRef> drivers;
    FileRef tools;

    bool windows() const { return kind == Kind::Windows; }

    bool proxmox() const { return kind == Kind::Proxmox; }

    bool needsIso() const { return kind == Kind::Ubuntu || kind == Kind::Proxmox; }
};

// The guest tools a Linux guest needs in each hypervisor: package names, the same in Debian and Fedora families.
class UPDRAFT_FLEET_EXPORT GuestTools
{
public:
    static std::vector<std::string> packages(BootProfile::Hypervisor h);
    static std::vector<BootProfile::Hypervisor> hypervisors();
    static std::string hypervisorName(BootProfile::Hypervisor h);
    static std::optional<BootProfile::Hypervisor> hypervisorFromName(std::string_view name);
};

// The {{words}} of an answer file that the boot server fills in for each machine. BootFiles has the value of each.
class UPDRAFT_FLEET_EXPORT BootPlaceholders
{
public:
    struct Placeholder
    {
        std::string name, about;
    }; // the name without its braces

    static std::vector<Placeholder> of(BootProfile::Kind kind);
    static std::vector<std::string> unknown(BootProfile::Kind kind,
                                            std::string_view config);       // those nothing fills in, each once
    static bool callsBack(BootProfile::Kind kind, std::string_view config); // the installer can say that it is done
};

// The whole set of boot profiles a boot server serves; a newer netboot command replaces it, an empty one clears it.
struct UPDRAFT_FLEET_EXPORT Netboot
{
    static constexpr std::size_t kMaxProfiles = 64;
    static constexpr std::size_t kMaxCmdline = 512;
    static constexpr std::size_t kMaxConfigBytes = 32 * 1024;
    static constexpr std::size_t kMaxDrivers = 64;
    std::vector<BootProfile> profiles;

    // A file a kind of installer takes, by its key in the profile. Drivers are a list of their own (windows only).
    struct FileSlot
    {
        const char* key;
        FileRef BootProfile::* file;
        bool needed;
    };

    static std::vector<FileSlot> files(BootProfile::Kind k);
    static std::vector<BootProfile::Kind> kinds();
    static std::vector<BootProfile::Arch> archs();
    static std::string kindName(BootProfile::Kind k);
    static std::optional<BootProfile::Kind> kindFromName(std::string_view name);
    static std::string archName(BootProfile::Arch a);
    static std::optional<BootProfile::Arch> archFromName(std::string_view name);
    static bool agentPackage(
        std::string_view name,
        BootProfile::Kind kind = BootProfile::Kind::Debian); // .deb or .rpm; .deb for proxmox; .zip for windows
    static bool driverFile(std::string_view name); // .inf, .sys, .cat, .dll or .exe: what a driver's .inf names
    static bool validMac(std::string_view mac);
    static bool validHostname(std::string_view name);
    // Printable ASCII and none of " ' ` \ $ ; | & # : the line lands in an iPXE script and a kernel command line.
    static bool validCmdline(std::string_view cmdline);
    static void tidy(BootProfile* p);                  // as a person types it: dashes in the MAC, upper case
    static BootProfile onlyUsed(const BootProfile& p); // without what its kind of installer does not take
    // What is wrong with one profile by itself, and beside the others (a MAC or a name given twice, answer files too
    // large together). A file's fields are "<key>.name" and "<key>.sha256", a driver's "drivers.<n>.name".
    static FieldProblems check(const BootProfile& p);
    static FieldProblems check(const Netboot& n, std::size_t index);
    static base::Json toJson(const Netboot& n);
    // Everything is checked and the whole set is refused with a reason. `typed` is for a file a person wrote: MACs
    // (also with dashes), host names and hashes are lower-cased first; the wire form is taken only as it is.
    static bool read(const base::Json& profiles, Netboot* out, std::string* why, bool typed = false);
};

// A file of boot profiles a person wrote: {"profiles": [...]} or the bare list. A profile's "config" may be
// "@name" to take the answer file from a file next to it (no folders in the name).
class UPDRAFT_FLEET_EXPORT ProfilesFile
{
public:
    static bool read(const std::string& path, Netboot* out, std::string* why);
    static bool parse(std::string_view json, const std::string& folder, Netboot* out, std::string* why);
    static std::string text(const Netboot& n); // the file, its answer files written into it

    // A starter for one installer kind: the profiles file (its config is "@<configName>") and the answer file, which
    // calls {{done_url}} last. Empty for an unknown kind.
    struct Example
    {
        std::string profiles, configName, config;
    };

    static Example example(std::string_view kind, std::string_view arch = "amd64",
                           std::string_view hypervisor = "none");

private:
    static Example windowsExample(std::string_view arch, std::string_view hypervisor);
};

} // namespace updraft::fleet
