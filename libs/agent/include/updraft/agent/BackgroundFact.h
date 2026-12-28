// +--------------------------------------------------------------------------------------------------+
// | File:        BackgroundFact.h                                                                    |
// | Description: Something slow found out now and then on a worker thread, with the last answer      |
// |              kept.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Something slow the agent finds out on a worker thread now and then, with the last answer kept in memory: a restart,
// which may have changed it, asks again. For the scheduler's thread only, but for the collection itself.

#include "updraft/base/Time.h"
#include "updraft/io/Scheduler.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <thread>

namespace updraft::agent
{

template <class T>
class BackgroundFact
{
public:
    using Cancelled = std::function<bool()>;
    using Collect = std::function<T(const Cancelled& cancelled)>;

    // `ready` is called on the scheduler's thread each time a collection ends.
    BackgroundFact(io::Scheduler& scheduler, std::chrono::seconds every, std::function<void()> ready, Collect collect)
        : m_scheduler(scheduler),
          m_every(every),
          m_ready(std::move(ready)),
          m_collect(std::move(collect))
    {}

    ~BackgroundFact()
    {
        *m_alive = false;

        m_cancel = true; // stops a tool that is running

        if (m_worker.joinable())
        {
            m_worker.join();
        }
    }

    BackgroundFact(const BackgroundFact&) = delete;
    BackgroundFact& operator=(const BackgroundFact&) = delete;

    // Whether there is a recent answer; if not, one is being collected and `ready` follows.
    bool refresh(base::TimePoint now)
    {
        if (m_running)
        {
            return false;
        }

        if (m_collectedAt && now >= *m_collectedAt && now - *m_collectedAt < m_every)
        {
            return true;
        }

        start();
        return false;
    }

    const std::optional<T>& last() const { return m_last; }

    bool running() const { return m_running; }

    void forget() { m_collectedAt.reset(); } // it is known to have changed: the next refresh() asks again

private:
    void start()
    {
        if (m_worker.joinable())
        {
            m_worker.join(); // the last one has already posted its answer
        }

        m_running = true;

        auto work = [this, alive = m_alive]
        {
            const auto isCancelled = [this]
            {
                return m_cancel.load();
            };

            T found = m_collect(isCancelled);

            auto path = [this, alive, found = std::move(found)]
            {
                if (!*alive)
                {
                    return;
                }

                m_running = false;
                m_last = found;
                m_collectedAt = base::Time::now();
                m_ready();
            };

            m_scheduler.post(std::move(path));
        };

        m_worker = std::thread(std::move(work));
    }

    io::Scheduler& m_scheduler;
    std::chrono::seconds m_every;
    std::function<void()> m_ready;
    Collect m_collect;
    std::optional<T> m_last;
    std::optional<base::TimePoint> m_collectedAt;
    bool m_running = false;
    std::atomic<bool> m_cancel{ false };
    std::thread m_worker;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::agent
