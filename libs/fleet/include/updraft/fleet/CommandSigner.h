#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/Approvers.h"

#include <map>

namespace updraft::fleet
{

// The operator's side: signs the exact payload bytes. Everything returns empty on a bad key. The command names the account whose key it is.
class UPDRAFT_FLEET_EXPORT CommandSigner
{
public:
    // A command one account signs. Refuses one that needs two (c.needsTwo).
    static std::string sign(const Command& c, std::string_view secretKey);
    // The first signature of a command that needs two; the envelope is not complete until another account signs the same bytes.
    static std::string approveFirst(Command c, std::string_view secretKey);
    static std::optional<Signature> signPayload(std::string_view payload, std::string_view secretKey);
    static std::string publicKeyOf(std::string_view secretKey); // 32 raw bytes

private:
    static std::string envelope(const Command& c, std::string_view secretKey);
};

// The highest serial used, for each account by its id.
using Serials = std::map<std::string, std::int64_t>;

// How a machine keeps them, and tells them to its server: {"alex": 1767225600}
class UPDRAFT_FLEET_EXPORT SerialsJson
{
public:
    static base::Json of(const Serials& serials);
    static std::optional<Serials> read(const base::Json& o); // nullopt: damaged, so nothing may be let in
};

// What an agent knows about itself when a command arrives.
struct UPDRAFT_FLEET_EXPORT CommandContext
{
    std::string machineId;
    std::vector<std::string> hostGroups;
    base::TimePoint now{};
    Serials serials, serialsOfTwo; // already accepted here; commands two people signed are counted apart
    bool automation = false;       // automation.enabled: its owner takes commands that automation signed
};

struct UPDRAFT_FLEET_EXPORT VerifiedCommand
{
    std::optional<Command> command;
    std::optional<Command> spent;   // refused for good although it was signed well: its serial counts as used
    ApprovedBy approvedBy;          // the accounts that signed and may sign this action
    std::string error;              // set when command is empty
    bool notForThisMachine = false; // valid and signed, but someone else's: ignore quietly, do not record its serial
    // A refusal the operators should hear about: unknown-key, bad-signature, certificate-ended, clock-wrong, no-trust-file, not-allowed,
    // cosign-missing, serial-ahead, automation-off. "" for the ones that are only logged (expired, already seen, malformed...).
    std::string code;
    std::string refusedId;             // the command's id, when at least one account vouches for the payload
    std::vector<Approver> refusedKeys; // the keys a refused envelope names; not proof that they signed
    // What the machine reports about a refusal; null for one that is only logged.
    base::Json refusal(const std::string& machine, std::string_view envelope) const;
};

class UPDRAFT_FLEET_EXPORT CommandVerifier
{
public:
    // A serial further ahead of the clock than this is refused: an account could otherwise use up all its serials for good.
    static constexpr std::chrono::hours kMaxSerialLead{ 24 };
    static std::int64_t highestAllowedSerial(base::TimePoint now);

    // Order matters: size, signatures over the raw bytes, then parse, then expiry, replay and target, then what each account may sign and
    // whether two are needed.
    static VerifiedCommand verify(std::string_view envelope, const Trust& trust, const CommandContext& ctx);
};

// A command sent earlier, as the server gives it back. It is read only when an account in the trust file signed those very bytes and it is
// the one asked for; whether it has expired does not matter.
class UPDRAFT_FLEET_EXPORT SentCommand
{
public:
    static std::optional<Command> read(std::string_view envelope, std::string_view id, const Trust& trust,
                                       base::TimePoint now, std::string* why);
    // What was signed under this id, for whoever has to know what may be believed of its output. Only the signature says so, never the server. It
    // counts as of the day it was made, so also after that certificate has ended; not when the account or the certificate is gone from the trust file.
    enum class Kind
    {
        Unknown,         // nothing shows it; also what a key of the server signed, a script of automation aside
        Script,          // a person's: only the machine's own signature makes its output true
        AutomaticScript, // automation signed it and nobody else: the fleet server has that key and can open what it wrote
        Other,           // of a person, and no script: its output is clear text
    };
    static Kind kind(std::string_view envelope, std::string_view id, const Trust& trust);

private:
    static std::optional<Command> approvedCommand(const Account& a, const CommandEnvelope& e, const Signature& s,
                                                  const Trust& trust);
};

} // namespace updraft::fleet
