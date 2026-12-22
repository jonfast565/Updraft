#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/base/Json.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

// Which files to send back, and pictures of which VMs' screens. The command only names entries of the machine owner's own list (collect.entries), never a path;
// and it carries the public key the files are sealed to, so the server that passes them on cannot read them.
struct UPDRAFT_FLEET_EXPORT Collect {
    static constexpr std::size_t kMaxNames = 16;
    static constexpr std::size_t kKeyBytes = 32;   // X25519
    static constexpr const char *kPictures = "vm-screens";   // the pictures' folder in the archive
    std::vector<std::string> names;
    std::string sealTo;                            // raw bytes; base64 on the wire
    std::vector<std::string> vms = {};             // VMs the agent made; names and vms are 1 to 16 together

    std::string describe() const;                  // "nginx, the screen of lab01"
    static bool validName(std::string_view name);
    static bool read(const base::Json &o, Collect *out, std::string *why);
    static base::Json toJson(const Collect &c);
};

} // namespace updraft::fleet
