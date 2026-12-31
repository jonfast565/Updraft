// +--------------------------------------------------------------------------------------------------+
// | File:        AccountKeeper.h                                                                     |
// | Description: Changes local accounts one at a time on a thread of its own, so two changes can't   |
// |              remove every admin.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Changes local accounts, one after another on a thread of its own: the tools take a moment, and two changes at once
// could each believe that the other leaves an administrator. Signed changes and what AdminTerms does for its times go
// through the same queue.

#include "updraft/io/Scheduler.h"
#include "updraft/machine_care/AccountSystem.h"
#include "updraft/machine_care/Export.h"

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT AccountKeeper
{
public:
    static constexpr std::size_t kMostWaiting = 20; // signed changes
    using Make = std::function<std::unique_ptr<AccountSystem>(const AccountSystem::Cancelled&)>;
    using Outcome = AccountSystem::Outcome;

    struct Host
    {
        std::function<void(const std::string& id, const Outcome&)> result; // on the scheduler's thread
        std::function<void(const std::string& ids)> save;                  // those not finished, for the next start
    };

    // Work with more to it than one change. Its functions run on the scheduler's thread, except `work`.
    struct Job
    {
        std::string id; // of a signed command, or ""
        std::function<std::optional<Outcome>(const AccountReport& now)>
            before; // looks first: an outcome ends it here, nothing done
        std::function<Outcome(AccountSystem&)> work;
        std::function<void(const Outcome&, const AccountReport& after)> done;
    };

    AccountKeeper(io::Scheduler& scheduler, Host host, Make make);
    ~AccountKeeper();
    AccountKeeper(const AccountKeeper&) = delete;
    AccountKeeper& operator=(const AccountKeeper&) = delete;

    std::string add(const std::string& id, const fleet::AccountChange& c); // "" or too-many
    std::string add(Job job);                                              // never too many when it has no id
    // What the last run left: whether it was done is not known, so nothing is repeated.
    static void abandon(const std::string& saved, const std::function<void(const std::string& id)>& interrupted);

private:
    using Then = std::function<void()>;
    void next();
    void work();
    void finish(const Outcome& o, const AccountReport& after);
    void run(std::function<Then()> onThread); // what it returns runs on the scheduler's thread
    void remember() const;
    io::Scheduler& m_scheduler;
    Host m_host;
    Make m_make;
    std::deque<Job> m_waiting; // the first is being done
    bool m_running = false;
    std::atomic<bool> m_cancel{ false };
    std::thread m_worker;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::agent
