#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/base/Json.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

// A file the boot server already holds in its downloads folder (brought there by a fetch), named and pinned by hash.
struct UPDRAFT_FLEET_EXPORT FileRef {
    std::string name;     // a bare file name (Fetch::validName)
    std::string sha256;   // lower-case hex
    bool empty() const { return name.empty() && sha256.empty(); }
};

// One machine to install over the network, once: its MAC, what to install and the installer's answer file.
struct UPDRAFT_FLEET_EXPORT BootProfile {
    enum class Kind { Ubuntu, Debian, Rhel };
    std::string mac;        // lower-case aa:bb:cc:dd:ee:ff
    std::string hostname;   // one RFC 1123 label, lower case
    Kind kind = Kind::Debian;
    FileRef kernel, initrd;
    FileRef iso;            // Ubuntu only: the live-server ISO the installer loads
    std::string cmdline;    // extra kernel arguments (Netboot::validCmdline)
    std::string config;     // autoinstall user-data, preseed or kickstart, with {{placeholders}}
};

// The whole set of boot profiles a boot server serves; a newer netboot command replaces it, an empty one clears it.
struct UPDRAFT_FLEET_EXPORT Netboot {
    static constexpr std::size_t kMaxProfiles = 64, kMaxCmdline = 512, kMaxConfigBytes = 32 * 1024;
    std::vector<BootProfile> profiles;

    static std::string kindName(BootProfile::Kind k);
    static std::optional<BootProfile::Kind> kindFromName(std::string_view name);
    static bool validMac(std::string_view mac);
    static bool validHostname(std::string_view name);
    // Printable ASCII and none of " ' ` \ $ ; | & # : the line lands in an iPXE script and a kernel command line.
    static bool validCmdline(std::string_view cmdline);
    static base::Json toJson(const Netboot &n);
    // Everything is checked and the whole set is refused with a reason. `typed` is for a file a person wrote: MACs
    // (also with dashes), host names and hashes are lower-cased first; the wire form is taken only as it is.
    static bool read(const base::Json &profiles, Netboot *out, std::string *why, bool typed = false);
};

// A file of boot profiles a person wrote: {"profiles": [...]} or the bare list. A profile's "config" may be
// "@name" to take the answer file from a file next to it (no folders in the name).
class UPDRAFT_FLEET_EXPORT ProfilesFile {
public:
    static bool read(const std::string &path, Netboot *out, std::string *why);
    static bool parse(std::string_view json, const std::string &folder, Netboot *out, std::string *why);
    // A starter for one installer kind: the profiles file (its config is "@<configName>") and the answer file, which
    // calls {{done_url}} last. Empty for an unknown kind.
    struct Example {
        std::string profiles, configName, config;
    };
    static Example example(std::string_view kind);
};

} // namespace updraft::fleet
