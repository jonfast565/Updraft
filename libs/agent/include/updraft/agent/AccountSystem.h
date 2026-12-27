#pragma once
// The accounts of this computer: read for report.accounts, and changed by a signed command where accounts.enabled is on. No password is
// ever read, set or asked for. Everything blocks: call it off the event loop.

#include "updraft/agent/Export.h"
#include "updraft/agent/PostureCollector.h"
#include "updraft/agent/SudoRules.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/model/AccountReport.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT AccountSystem
{
public:
    using Cancelled = PostureCollector::Cancelled;
    using Exec = PostureCollector::Exec;
    using Change = fleet::AccountChange;
    using Is = AccountReport::Is;

    struct Outcome
    {
        std::string outcome, code;
    }; // applied (unchanged), refused or failed

    virtual ~AccountSystem() = default;
    virtual AccountReport read() = 0;
    virtual std::string
    apply(const Change& c) = 0; // "" or why it did not work: permission, no-tool, failed, sudo-rules, no-admin-group

    // Takes rights back that were given for a time to an account that had none before, whatever its owner did with them meanwhile.
    virtual std::string takeBack(const std::string& name) { return apply({ Change::Op::NoAdmin, name, {} }); }

    static std::unique_ptr<AccountSystem> host(const Cancelled& cancelled);

    static AccountReport collect(const Cancelled& cancelled) { return host(cancelled)->read(); }

    // Looks, refuses or does it, and looks again: what a tool says it did is not enough.
    static Outcome carryOut(AccountSystem& system, const Change& c);

    // The end of a time as administrator. `alone`: nobody administered this computer before, so nobody may do so afterwards.
    static Outcome endTerm(AccountSystem& system, const std::string& name, bool alone);

    static std::string toolProblem(const base::Process::Outcome& o); // "" when it worked
};

// Linux by its files, "" or a fake tree, and by the usual tools.
class UPDRAFT_AGENT_EXPORT LinuxAccounts : public AccountSystem
{
public:
    LinuxAccounts(std::string root, Exec exec, unsigned ownUid, base::TimePoint now = base::Time::now())
        : m_root(std::move(root)),
          m_exec(std::move(exec)),
          m_own(ownUid),
          m_now(now)
    {}

    AccountReport read() override;
    std::string apply(const Change& c) override;
    std::string takeBack(const std::string& name) override;

private:
    struct User
    {
        std::string name, password, home, shell;
        unsigned uid = 0, gid = 0;
    };

    struct Group
    {
        std::string name;
        unsigned gid = 0;
        std::vector<std::string> members;
    };

    std::vector<User> users() const;
    std::vector<Group> groupsOf(const User& u) const; // those it is in
    std::vector<Group> groups() const;
    Is enabled(const User& u) const;
    Is admin(const User& u, const SudoRules& rules) const;
    std::string last(unsigned uid) const;
    std::string makeAdmin(const std::string& name) const;
    std::string takeAdmin(const std::string& name) const;
    std::string run(const std::string& tool, const std::vector<std::string>& args) const;
    std::string m_root;
    Exec m_exec;
    unsigned m_own;
    base::TimePoint m_now;
};

class UPDRAFT_AGENT_EXPORT MacAccounts : public AccountSystem
{
public:
    using Last = std::function<std::string(const std::string& name)>; // as AccountReport::Account::last

    MacAccounts(Exec exec, Last last, unsigned ownUid)
        : m_exec(std::move(exec)),
          m_last(std::move(last)),
          m_own(ownUid)
    {}

    AccountReport read() override;
    std::string apply(const Change& c) override;
    static Is enabledFrom(std::string_view pwpolicy);   // pwpolicy -u NAME authentication-allowed
    static Is adminFrom(std::string_view dsmemberutil); // dsmemberutil checkmembership -U NAME -G admin

private:
    Exec m_exec;
    Last m_last;
    unsigned m_own;
};

} // namespace updraft::agent
