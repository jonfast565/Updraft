#include "updraft/agent/PostureRunner.h"

namespace updraft::agent {

PostureRunner::PostureRunner(io::Scheduler &scheduler, std::function<void()> ready, Collect collect)
    : m_scheduler(scheduler), m_ready(std::move(ready)), m_collect(collect ? std::move(collect) : Collect(&PostureCollector::collect))
{
}

PostureRunner::~PostureRunner()
{
    *m_alive = false;
    m_cancel = true;
    if (m_worker.joinable()) m_worker.join();
}

bool PostureRunner::refresh(base::TimePoint now)
{
    if (m_running) return false;
    if (m_collectedAt && now >= *m_collectedAt && now - *m_collectedAt < kEvery) return true;
    start();
    return false;
}

void PostureRunner::start()
{
    if (m_worker.joinable()) m_worker.join();   // the last one has already posted its answer
    m_running = true;
    m_worker = std::thread([this, alive = m_alive] {
        Posture p = m_collect([this] { return m_cancel.load(); });
        m_scheduler.post([this, alive, p = std::move(p)] {
            if (!*alive) return;
            m_running = false;
            m_last = p;
            m_collectedAt = base::Time::now();
            m_ready();
        });
    });
}

} // namespace updraft::agent
