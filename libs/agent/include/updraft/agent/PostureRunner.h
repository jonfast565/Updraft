#pragma once
// Collects the security posture on a worker thread, rarely (it is slow and changes little), and keeps the last answer in
// memory: a restart, which may have changed it, asks again. Engine thread only, but for the collection itself.

#include "updraft/agent/Export.h"
#include "updraft/agent/PostureCollector.h"
#include "updraft/io/Scheduler.h"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <thread>

namespace updraft::agent {

class UPDRAFT_AGENT_EXPORT PostureRunner {
public:
    using Collect = std::function<Posture(const PostureCollector::Cancelled &cancelled)>;
    static constexpr std::chrono::hours kEvery{6};

    // `ready` is called on the scheduler's thread each time a collection ends.
    PostureRunner(io::Scheduler &scheduler, std::function<void()> ready, Collect collect);
    ~PostureRunner();   // stops a tool that is running
    PostureRunner(const PostureRunner &) = delete;
    PostureRunner &operator=(const PostureRunner &) = delete;

    // Whether there is a recent answer; if not, one is being collected and `ready` follows.
    bool refresh(base::TimePoint now);
    base::Json facts(base::TimePoint now) const { return m_last ? m_last->toJson(now) : base::Json(base::Json::Object{}); }

private:
    void start();

    io::Scheduler &m_scheduler;
    std::function<void()> m_ready;
    Collect m_collect;
    std::optional<Posture> m_last;
    std::optional<base::TimePoint> m_collectedAt;
    bool m_running = false;
    std::atomic<bool> m_cancel{false};
    std::thread m_worker;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::agent
