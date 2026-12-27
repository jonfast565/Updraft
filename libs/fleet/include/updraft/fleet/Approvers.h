#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/Trust.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

using updraft::KeyFingerprint;
using updraft::ApproverLabel;

// One account that approved something, and the key it did so with.
struct UPDRAFT_FLEET_EXPORT Approver
{
    std::string account; // its id; "" when the trust file does not know the key
    std::string label;   // as the trust file gives it, "" when it gives none
    std::string fingerprint;
    std::string
        key = {}; // the key itself, 32 raw bytes: what it asked for is sealed to it; "" when the trust file does not know it
    std::string name() const; // the label, the id, or "unknown key 0123456789abcdef"
    static Approver of(const Trust& trust, std::string_view fingerprint);
    friend bool operator==(const Approver&, const Approver&) = default;
};

// Who approved a command, established by the verifier from the signatures and the trust file on this machine: never from anything typed into
// the command or said by the server.
struct UPDRAFT_FLEET_EXPORT ApprovedBy
{
    std::vector<Approver>
        approvers; // in the order of the trust file: the order in the envelope is the relay's to choose
    std::vector<std::string> keys() const; // of all of them
    std::string describe() const;          // for the person at the screen: "Alex from IT and Sam"
};

// The one table of what a command needs: each action, and who may hold its right. An action that is not in it can't be approved by anybody.
class UPDRAFT_FLEET_EXPORT Rights
{
public:
    struct UPDRAFT_FLEET_EXPORT Entry
    {
        CommandAction action;
        bool person, service, automation; // who may hold the right
        bool live;                        // somebody waits at both ends: it can't wait for a second signature
        bool holds(Account::Kind kind) const;
    };

    static const std::vector<Entry>& table();
    static const Entry* find(CommandAction a);
    static std::string of(CommandAction a); // "command:run-script"
    static std::vector<std::string>
    possible(Account::Kind kind); // every right such an account can hold, those of commands last
    static bool may(const Account& account, CommandAction a);  // it holds the right, and is one that may
    static bool may(const Account& account, const Command& c); // and for as long, and in the way, this one asks for
    static bool needsTwo(const Trust& trust, CommandAction a);
    // Why machines with this trust file would refuse `action` approved with that key, alone or (approve as the second) as the first of two; "" = they would
    // not. `longer`: Command::unusuallyLong. A console's own copy may be out of date: this is advice, the agent decides.
    static std::string approvalProblem(const Trust& trust, CommandAction action, std::string_view fingerprint,
                                       bool needsTwo, bool longer = false);
};

} // namespace updraft::fleet
