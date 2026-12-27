// +--------------------------------------------------------------------------------------------------+
// | File:        Rights.h                                                                            |
// | Description: The one table of what a command needs: each action, and who may hold its right.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/Export.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Trust.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

using updraft::KeyFingerprint;
using updraft::ApproverLabel;

// The one table of what a command needs: each action, and who may hold its right. An action that is not in it can't be
// approved by anybody.
class UPDRAFT_FLEET_EXPORT Rights
{
public:
    struct UPDRAFT_FLEET_EXPORT Entry
    {
        CommandAction action;
        // who may hold the right
        bool person;
        bool service;
        bool automation;
        bool live; // somebody waits at both ends: it can't wait for a second signature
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
    // Why machines with this trust file would refuse `action` approved with that key, alone or (approve as the second)
    // as the first of two; "" = they would not. `longer`: Command::unusuallyLong. A console's own copy may be out of
    // date: this is advice, the agent decides.
    static std::string approvalProblem(const Trust& trust, CommandAction action, std::string_view fingerprint,
                                       bool needsTwo, bool longer = false);

private:
    static std::vector<std::string> automated(); // what an account of automation can hold
};

} // namespace updraft::fleet
