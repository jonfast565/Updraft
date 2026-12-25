#pragma once
// Carries out signed changes of local accounts, one after another on a thread of its own: the tools take a moment, and two changes at once
// could each believe that the other leaves an administrator.

#include "updraft/agent/AccountSystem.h"
#include "updraft/io/Scheduler.h"

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace updraft::agent {

class UPDRAFT_AGENT_EXPORT AccountKeeper {
public:
    static constexpr std::size_t kMostWaiting = 20;
    using Make = std::function<std::unique_ptr<AccountSystem>(const AccountSystem::Cancelled &)>;
    struct Host {
        std::function<void(const std::string &id, const AccountSystem::Outcome &)> result;   // on the scheduler's thread
        std::function<void(const std::string &ids)> save;    // those not finished, for the next start
    };
    AccountKeeper(io::Scheduler &scheduler, Host host, Make make);
    ~AccountKeeper();
    AccountKeeper(const AccountKeeper &) = delete;
    AccountKeeper &operator=(const AccountKeeper &) = delete;

    std::string add(const std::string &id, const fleet::AccountChange &c);   // "" or too-many
    // What the last run left: whether it was done is not known, so nothing is repeated.
    static void abandon(const std::string &saved, const std::function<void(const std::string &id)> &interrupted);

private:
    struct Waiting { std::string id; fleet::AccountChange change; };
    void next();
    void remember() const;
    io::Scheduler &m_scheduler;
    Host m_host;
    Make m_make;
    std::deque<Waiting> m_waiting;                            // the first is being done
    bool m_running = false;
    std::atomic<bool> m_cancel{false};
    std::thread m_worker;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::agent
