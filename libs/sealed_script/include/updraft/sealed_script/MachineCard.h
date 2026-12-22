#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/sealed_script/Export.h"

#include <optional>
#include <string>

namespace updraft::sealed_script {

// The public keys of one machine: its lasting identity (fleet::MachineKey, the one screen sharing and terminals use) and the
// key scripts are sealed to, signed by that identity. The fleet server passes it on; whether the identity is the machine's
// is for KnownMachines to say.
struct UPDRAFT_SEALED_SCRIPT_EXPORT MachineCard {
    std::string identity, box, signature;   // raw bytes: Ed25519, X25519, Ed25519 signature

    static MachineCard of(const fleet::MachineKey &key, const std::string &machine);
    // nullopt unless every part is there and the identity signed this key for this machine.
    static std::optional<MachineCard> read(const base::Json &o, const std::string &machine);
    base::Json toJson() const;

private:
    static std::string statement(const std::string &machine, const std::string &box);
};

} // namespace updraft::sealed_script
