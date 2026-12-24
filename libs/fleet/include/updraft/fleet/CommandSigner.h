#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/CommandKeys.h"

namespace updraft::fleet {

// The operator's side: signs the exact payload bytes. Everything returns empty on a bad key.
class UPDRAFT_FLEET_EXPORT CommandSigner {
public:
    // A command one key signs: {"payload","signature"} (CommandEnvelope). Refuses a command that needs two (c.cosign).
    static std::string sign(const Command &c, std::string_view secretKey);
    // The first signature of a command that needs two; the envelope is not complete until another key signs the same bytes.
    static std::string signFirst(Command c, std::string_view secretKey);
    static std::optional<CommandSignature> signPayload(std::string_view payload, std::string_view secretKey);
    static std::string publicKeyOf(std::string_view secretKey);   // 32 raw bytes
};

// What an agent knows about itself when a command arrives.
struct UPDRAFT_FLEET_EXPORT CommandContext {
    std::string machineId;
    std::vector<std::string> hostGroups;
    base::TimePoint now{};
    std::int64_t lastSerial = 0;          // highest serial this agent has already accepted
    std::int64_t lastCosignedSerial = 0;  // the same among commands two people signed, which are counted apart
};

struct UPDRAFT_FLEET_EXPORT VerifiedCommand {
    std::optional<Command> command;
    SignedBy signedBy;                // who signed it: the keys that verified and may sign this action
    std::string error;                // set when command is empty
    bool notForThisMachine = false;   // valid and signed, but someone else's: ignore quietly, do not advance lastSerial
    // A refusal the operators should hear about, only with a key list: unknown-key, bad-signature, key-not-allowed,
    // cosign-missing, serial-ahead. "" for the ones that are only logged (expired, already seen, malformed...).
    std::string code;
    std::string refusedId;            // the command's id, when at least one listed key vouches for the payload
    std::vector<Signer> refusedKeys;  // the keys a refused envelope names or was signed by; not proof that they signed
};

class UPDRAFT_FLEET_EXPORT CommandVerifier {
public:
    // A serial further ahead of the clock than this is refused when there is a key list: one operator's key could
    // otherwise use up all the serials and lock everyone else out.
    static constexpr std::chrono::hours kMaxSerialLead{24};
    static std::int64_t highestAllowedSerial(base::TimePoint now);

    // The single publisher key. Order matters: size, signature over the raw bytes, then parse, then expiry, replay and
    // target checks. A command that needs two signatures is always refused.
    static VerifiedCommand verify(std::string_view envelope, std::string_view publicKeyBase64, const CommandContext &ctx);
    // The operators' keys, in the same order; then what each key may sign and whether two are needed. The publisher key
    // counts only if it is in the list. An empty list accepts nothing.
    static VerifiedCommand verify(std::string_view envelope, const CommandKeys &keys, const CommandContext &ctx);
};

// A command sent earlier, as the server gives it back. It is read only when a key somebody here vouches for signed those very
// bytes and it is the one asked for; whether it has expired does not matter.
class UPDRAFT_FLEET_EXPORT SentCommand {
public:
    // `keys`: raw public keys. nullopt (and *why) otherwise.
    static std::optional<Command> read(std::string_view envelope, std::string_view id, const std::vector<std::string> &keys, std::string *why);
};

} // namespace updraft::fleet
