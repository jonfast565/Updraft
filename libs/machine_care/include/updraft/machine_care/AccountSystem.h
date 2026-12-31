// +--------------------------------------------------------------------------------------------------+
// | File:        AccountSystem.h                                                                     |
// | Description: Reads this computer's accounts and changes them as a command says, never touching a |
// |              password.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/SudoRules.h"
#include "updraft/machine_facts/PostureCollector.h"
#include "updraft/model/AccountReport.h"

#include <memory>
#include <string>

// The accounts of this computer: read for report.accounts, and changed by a signed command where accounts.enabled is
// on. No password is ever read, set or asked for. Everything blocks: call it off the event loop.

namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT AccountSystem
{
public:
    using Cancelled = PostureCollector::Cancelled;
    using Exec = PostureCollector::Exec;
    using Change = fleet::AccountChange;
    using Is = AccountReport::Is;

    struct Outcome
    {
        std::string outcome;
        std::string code;
    }; // applied (unchanged), refused or failed

    virtual ~AccountSystem() = default;
    virtual AccountReport read() = 0;
    virtual std::string
    apply(const Change& c) = 0; // "" or why it did not work: permission, no-tool, failed, sudo-rules, no-admin-group

    // Takes rights back that were given for a time to an account that had none before, whatever its owner did with them
    // meanwhile.
    virtual std::string takeBack(const std::string& name) { return apply({ Change::Op::NoAdmin, name, {} }); }

    static std::unique_ptr<AccountSystem> host(const Cancelled& cancelled);

    static AccountReport collect(const Cancelled& cancelled) { return host(cancelled)->read(); }

    // Looks, refuses or does it, and looks again: what a tool says it did is not enough.
    static Outcome carryOut(AccountSystem& system, const Change& c);

    // The end of a time as administrator. `alone`: nobody administered this computer before, so nobody may do so
    // afterwards.
    static Outcome endTerm(AccountSystem& system, const std::string& name, bool alone);

    static std::string toolProblem(const base::Process::Outcome& o); // "" when it worked
};

} // namespace updraft::agent
