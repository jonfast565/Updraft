// +--------------------------------------------------------------------------------------------------+
// | File:        Netboot.h                                                                           |
// | Description: The whole set of boot profiles a boot server serves; a newer netboot command        |
// |              replaces it, an empty one clears it.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/FieldProblem.h"
#include "updraft/fleet/FileRef.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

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

    static base::Json fileJson(const FileRef& f);
    static void windowsJson(const BootProfile& p, base::Json* o);
};

} // namespace updraft::fleet
