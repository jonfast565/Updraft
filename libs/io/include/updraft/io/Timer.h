// +--------------------------------------------------------------------------------------------------+
// | File:        Timer.h                                                                             |
// | Description: A restartable timer on a Scheduler, like a QTimer: start() (re)arms it, stop() and  |
// |              the destructor disarm it, so the callback never runs after either.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Scheduler.h"

#include <chrono>

namespace updraft::io
{

// A restartable timer on a Scheduler, like a QTimer: start() (re)arms it, stop() and the destructor disarm it, so the
// callback never runs after either. A repeating timer re-arms itself before each call. Scheduler thread only.
class UPDRAFT_IO_EXPORT Timer
{
public:
    explicit Timer(Scheduler& scheduler)
        : m_scheduler(scheduler)
    {}

    ~Timer() { stop(); }

    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;

    void setCallback(Scheduler::Callback cb) { m_callback = std::move(cb); }

    void setRepeating(bool repeating) { m_repeating = repeating; }

    void start(std::chrono::milliseconds interval);
    void stop();

    bool isActive() const { return m_id != 0; }

private:
    void fire();
    Scheduler& m_scheduler;
    Scheduler::Callback m_callback;
    std::chrono::milliseconds m_interval{ 0 };
    Scheduler::TimerId m_id = 0;
    bool m_repeating = false;
};

} // namespace updraft::io
