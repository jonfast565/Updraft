#pragma once
#include "updraft/fleet/Command.h"

namespace updraft::fleet {

// Wire form: {"payload":"<base64 of the exact signed bytes>","signature":"<base64 Ed25519>"}. The payload travels as
// base64 so the signed bytes are never re-serialized (same rule as manifest.json / channels.json).
class UPDRAFT_FLEET_EXPORT CommandSigner {
public:
    // Publisher side. Empty on a bad key.
    static std::string sign(const Command &c, std::string_view secretKey);
};

// What an agent knows about itself when a command arrives.
struct UPDRAFT_FLEET_EXPORT CommandContext {
    std::string machineId;
    std::vector<std::string> hostGroups;
    base::TimePoint now{};
    std::int64_t lastSerial = 0;   // highest serial this agent has already accepted
};

struct UPDRAFT_FLEET_EXPORT VerifiedCommand {
    std::optional<Command> command;
    std::string error;                // set when command is empty
    bool notForThisMachine = false;   // valid and signed, but someone else's: ignore quietly, do not advance lastSerial
};

class UPDRAFT_FLEET_EXPORT CommandVerifier {
public:
    // Order matters: size, signature over the raw bytes, then parse, then expiry, replay and target checks.
    static VerifiedCommand verify(std::string_view envelope, std::string_view publicKeyBase64, const CommandContext &ctx);
};

} // namespace updraft::fleet
