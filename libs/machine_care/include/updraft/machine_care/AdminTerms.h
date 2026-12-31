// +--------------------------------------------------------------------------------------------------+
// | File:        AdminTerms.h                                                                        |
// | Description: Gives an account administrator rights for a time and takes them back, even after a  |
// |              restart.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Administrator for a time: gives an account of this computer the rights, writes down first that they have to come
// back, and takes them back. Whether they come back depends on no setting: what was given ends, also after the agent
// was stopped, the machine started again, the clock was changed or the switch that allowed it was turned off.

#include "updraft/base/Time.h"
#include "updraft/io/Timer.h"
#include "updraft/machine_care/AccountKeeper.h"
#include "updraft/machine_care/Export.h"
#include "updraft/machine_facts/BootMark.h"
#include "updraft/model/AdminTerm.h"

#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT AdminTerms
{
public:
    using Outcome = AccountSystem::Outcome;
    using Done = std::function<void(const Outcome&)>;

    struct Host
    {
        std::function<base::TimePoint()> now;
        std::function<BootMark()> boot; // its uptime counts as well as the clock
        std::function<AccountKeeper&()> accounts;
        std::function<void(const std::string& state)> save; // "" = nothing to remember. Kept when it returns
        std::function<void()> changed;                      // what a window or the fleet sees
        std::function<void(const std::string& level, const std::string& text)> record;
    };

    static constexpr std::chrono::seconds kLook{ 15 };
    static constexpr std::chrono::minutes kAgain{ 1 };
    static constexpr std::chrono::minutes kLater
    {
        10
    }; // taking back that did not work: the first ten times, and from then on
    static constexpr std::size_t kRemembered = 10; // that have ended

    AdminTerms(io::Scheduler& scheduler, Host host, const std::string& saved);
    AdminTerms(const AdminTerms&) = delete;
    AdminTerms& operator=(const AdminTerms&) = delete;

    struct Wanted
    {
        std::string account;
        int minutes = 0;
        std::string how;
        std::string by;
        std::string why;
    };

    // Refused for an account that is an administrator, or of which that is not known. One that has a time already gets
    // the new end.
    std::string give(const Wanted& w, const std::string& command = {}, Done done = {}); // "" or too-many
    bool endNow(const std::string& account); // at the computer; false: there is none
    // A signed change that ends a time or makes it for good, through the queue like any other. Everything else goes to
    // AccountKeeper::add.
    std::string change(const std::string& command, const fleet::AccountChange& change);

    bool any() const;                                      // running or not taken back
    const AdminTerm* of(const std::string& account) const; // running or not taken back
    std::vector<AdminTerm> all() const;                    // those that ended lately, too
    std::chrono::seconds left(const AdminTerm& t) const;
    void tick();

private:
    enum class Phase
    {
        Giving,
        Given,
        Over
    };

    struct Term
    {
        AdminTerm shown;
        Phase phase = Phase::Giving;
        std::int64_t usedMs = 0;         // of its time, by the machine's own running
        std::vector<std::string> before; // who administered then
        bool alone = false;              // nobody who could sign in
        std::string end;                 // why it has to end, "" = not yet
        int tries = 0;
        bool working = false;
        base::TimePoint again{};
        std::int64_t againUp = 0;
    };

    static std::vector<std::string> administrators(const AccountReport& r);
    static bool has(const std::vector<std::string>& all, const std::string& one);
    static base::Json namesOf(const std::vector<std::string>& all);

    Term* open(const std::string& account);
    Term* byId(const std::string& id);
    std::optional<Outcome> begin(const Wanted& wanted, const std::string& id, const AccountReport& now);
    // What is answered without giving anything; empty: a time begins, or the running one gets a new end.
    static std::optional<Outcome> answeredAtOnce(const Term* running, const std::string& account,
                                                 const AccountReport& now);
    static AdminTerm shownOf(const Wanted& wanted, const std::string& id, base::TimePoint since);
    void beginNew(Term term, const AccountReport& now);
    void changed(const fleet::AccountChange& change);
    void keepAdministrator(const std::string& name);
    void noteAdded(Term& term, const AccountReport& after);
    void given(const std::string& id, const Outcome& o);
    void takeBack(Term& t);
    void takenBack(const std::string& id, const Outcome& outcome, const AccountReport& after);
    void close(Term& t, const std::string& end);
    void count(); // the time that has gone by
    void read(const std::string& saved);
    void keep();
    std::string sentence(const Term& t) const;

    Host m_host;
    std::vector<Term> m_terms; // the oldest first
    BootMark m_mark;           // when time was last counted
    base::TimePoint m_kept{};
    io::Timer m_timer;
};

} // namespace updraft::agent
