#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/base/Json.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

// Which files to send back. The command only names entries of the machine owner's own list (collect.entries), never a path;
// and it carries the public key the files are sealed to, so the server that passes them on cannot read them.
struct UPDRAFT_FLEET_EXPORT Collect {
    static constexpr std::size_t kMaxNames = 16;
    static constexpr std::size_t kKeyBytes = 32;   // X25519
    std::vector<std::string> names;
    std::string sealTo;                            // raw bytes; base64 on the wire

    static bool validName(std::string_view name);
    static bool read(const base::Json &o, Collect *out, std::string *why);
    static base::Json toJson(const Collect &c);
};

} // namespace updraft::fleet
