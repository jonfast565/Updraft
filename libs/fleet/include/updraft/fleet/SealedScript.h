#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <cstddef>
#include <string>
#include <vector>

namespace updraft::fleet {

// A script only the machines it is for, and whoever signed it, can read. The text is encrypted once with a one-time key, and
// that key is sealed to each machine and to the signer. This is only the shape of it; sealed_script::ScriptSealer makes and opens it.
struct UPDRAFT_FLEET_EXPORT SealedScript {
    static constexpr std::size_t kMaxMachines = 256;
    static constexpr std::size_t kMaxData = 100 * 1024;   // encrypted
    static constexpr std::size_t kKeyBytes = 32;          // X25519
    static constexpr std::size_t kSlotBytes = 80;         // a 32-byte key in a sealed box
    std::string data;                  // raw bytes, base64 on the wire, as are the others
    std::vector<std::string> keys;     // one for each of the command's machines, in the same order
    std::string own;                   // the signer's
    std::string sealTo;                // the signer's public key: the output comes back sealed to it

    bool empty() const { return data.empty(); }
    static bool read(const base::Json &o, SealedScript *out, std::string *why);
    static base::Json toJson(const SealedScript &s);
};

} // namespace updraft::fleet
