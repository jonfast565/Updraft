// +--------------------------------------------------------------------------------------------------+
// | File:        Sleep.h                                                                             |
// | Description: co_await Sleep(scheduler, 500ms): resumes from the scheduler after the delay.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Scheduler.h"

#include <chrono>
#include <coroutine>

namespace updraft::io
{

// co_await Sleep(scheduler, 500ms): resumes from the scheduler after the delay. Destroyed while waiting (its
// coroutine was destroyed), it cancels the timer.
class UPDRAFT_IO_EXPORT Sleep
{
public:
    Sleep(Scheduler& s, std::chrono::milliseconds delay)
        : m_s(s),
          m_delay(delay)
    {}

    ~Sleep();
    Sleep(const Sleep&) = delete;
    Sleep& operator=(const Sleep&) = delete;

    bool await_ready() const noexcept { return false; }

    void await_suspend(std::coroutine_handle<> h);

    void await_resume() const noexcept {}

private:
    Scheduler& m_s;
    std::chrono::milliseconds m_delay;
    Scheduler::TimerId m_timer = 0;
};

} // namespace updraft::io
