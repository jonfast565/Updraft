#include "updraft/io/ScopedScheduler.h"

namespace updraft::io
{

ScopedScheduler::~ScopedScheduler()
{
    m_state->alive = false;

    for (TimerId t : m_state->timers)
    {
        m_inner.cancel(t);
    }
}

void ScopedScheduler::post(Callback cb)
{
    auto callback = [state = m_state, cb = std::move(cb)]
    {
        if (state->alive)
        {
            cb();
        }
    };

    m_inner.post(std::move(callback));
}

Scheduler::TimerId ScopedScheduler::after(std::chrono::milliseconds delay, Callback cb)
{
    // the id is only known once after() returns; the callback finds it through this shared slot
    auto id = std::make_shared<TimerId>(0);

    auto callback = [state = m_state, id, cb = std::move(cb)]
    {
        if (!state->alive)
        {
            return;
        }

        state->timers.erase(*id);
        cb();
    };

    const TimerId after = m_inner.after(delay, std::move(callback));
    *id = after;

    m_state->timers.insert(after);
    return after;
}

void ScopedScheduler::cancel(TimerId timer)
{
    if (m_state->timers.erase(timer))
    {
        m_inner.cancel(timer);
    }
}

} // namespace updraft::io
