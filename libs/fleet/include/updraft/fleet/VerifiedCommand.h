// +--------------------------------------------------------------------------------------------------+
// | File:        VerifiedCommand.h                                                                   |
// | Description: The outcome of checking a received command: the command and who approved it, or why |
// |              it was refused.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"

namespace updraft::fleet
{

struct UPDRAFT_FLEET_EXPORT VerifiedCommand
{
    std::optional<Command> command;
    std::optional<Command> spent;   // refused for good although it was signed well: its serial counts as used
    ApprovedBy approvedBy;          // the accounts that signed and may sign this action
    std::string error;              // set when command is empty
    bool notForThisMachine = false; // valid and signed, but someone else's: ignore quietly, do not record its serial
    // A refusal the operators should hear about: unknown-key, bad-signature, certificate-ended, clock-wrong,
    // no-trust-file, not-allowed, cosign-missing, serial-ahead, automation-off. "" for the ones that are only logged
    // (expired, already seen, malformed...).
    std::string code;
    std::string refusedId;             // the command's id, when at least one account vouches for the payload
    std::vector<Approver> refusedKeys; // the keys a refused envelope names; not proof that they signed
    // What the machine reports about a refusal; null for one that is only logged.
    base::Json refusal(const std::string& machine, std::string_view envelope) const;
};

} // namespace updraft::fleet
