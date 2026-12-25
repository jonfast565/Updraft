#include "updraft/agent/AccountKeeper.h"

#include "updraft/base/Text.h"

namespace updraft::agent {

AccountKeeper::AccountKeeper(io::Scheduler &scheduler, Host host, Make make) : m_scheduler(scheduler), m_host(std::move(host)), m_make(std::move(make)) {}

AccountKeeper::~AccountKeeper()
{
    *m_alive = false;
    m_cancel = true;
    if (m_worker.joinable()) m_worker.join();
}

void AccountKeeper::abandon(const std::string &saved, const std::function<void(const std::string &)> &interrupted)
{
    for (const std::string &id : base::Text::split(saved, ',')) if (!id.empty()) interrupted(id);
}

std::string AccountKeeper::add(const std::string &id, const fleet::AccountChange &c)
{
    if (m_waiting.size() >= kMostWaiting) return "too-many";
    m_waiting.push_back({id, c});
    remember();
    next();
    return {};
}

void AccountKeeper::next()
{
    if (m_running || m_waiting.empty()) return;
    if (m_worker.joinable()) m_worker.join();   // the last one has already posted its answer
    m_running = true;
    m_worker = std::thread([this, alive = m_alive, change = m_waiting.front().change] {
        const AccountSystem::Outcome o = AccountSystem::carryOut(*m_make([this] { return m_cancel.load(); }), change);
        m_scheduler.post([this, alive, o] {
            if (!*alive) return;
            const std::string id = m_waiting.front().id;
            m_waiting.pop_front();
            m_running = false;
            remember();
            m_host.result(id, o);
            next();
        });
    });
}

void AccountKeeper::remember() const
{
    std::string ids;
    for (const Waiting &w : m_waiting) ids += (ids.empty() ? "" : ",") + w.id;
    m_host.save(ids);
}

} // namespace updraft::agent
