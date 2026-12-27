// +--------------------------------------------------------------------------------------------------+
// | File:        ScopedScheduler.h                                                                   |
// | Description: A Scheduler that hands work to another one, and drops all of it when destroyed:     |
// |              pending timers are cancelled and posts not yet run become no-ops.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Scheduler.h"

#include <atomic>
#include <memory>
#include <set>

namespace updraft::io
{

// A Scheduler that hands work to another one, and drops all of it when destroyed: pending timers are cancelled and
// posts not yet run become no-ops. An object that is given a shared scheduler keeps one of these as its first member,
// so nothing it scheduled runs after it is gone. post() may be called from any thread, like the inner scheduler's.
class UPDRAFT_IO_EXPORT ScopedScheduler : public Scheduler
{
public:
    explicit ScopedScheduler(Scheduler& inner)
        : m_inner(inner),
          m_state(std::make_shared<State>())
    {}

    ~ScopedScheduler() override;
    ScopedScheduler(const ScopedScheduler&) = delete;
    ScopedScheduler& operator=(const ScopedScheduler&) = delete;
    void post(Callback cb) override;
    TimerId after(std::chrono::milliseconds delay, Callback cb) override;
    void cancel(TimerId timer) override;

private:
    struct State
    {
        std::atomic<bool> alive{ true };
        std::set<TimerId> timers; // the scheduler's thread only
    };

    Scheduler& m_inner;
    std::shared_ptr<State> m_state;
};

} // namespace updraft::io
