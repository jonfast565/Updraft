// +--------------------------------------------------------------------------------------------------+
// | File:        AccountEvent.h                                                                      |
// | Description: Something worth keeping about accounts: a sign-in, a failure, a change.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"

#include <functional>
#include <string>

namespace updraft::accounts
{

// Something worth keeping about accounts: a sign-in, a failure, a change. It never holds a password, a code, a token or
// what someone typed as a user name that does not exist (people type passwords there).
struct AccountEvent
{
    base::TimePoint when;
    std::string
        // "sign-in", "sign-in-failed", "sign-out", "session-ended", "session-renewed", "account-created",
        // "account-changed", ...
        kind;
    std::string actor;   // who did it: a user name, "shared admin token", "local command", "" when nobody was signed in
    std::string subject; // the account it is about, "" when unknown
    std::string address; // where from, "" for the local command
    std::string detail;  // a short fixed phrase, e.g. "wrong password", "role operator"
};

using AccountEventSink = std::function<void(const AccountEvent&)>;

} // namespace updraft::accounts
