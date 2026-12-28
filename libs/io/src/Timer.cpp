#include "updraft/io/Timer.h"

#include <algorithm>

namespace updraft::io
{

void Timer::start(std::chrono::milliseconds interval)
{
    stop();
    m_interval = std::max(interval, std::chrono::milliseconds(0));

    const auto callback = [this]
    {
        fire();
    };

    m_id = m_scheduler.after(m_interval, callback);
}

void Timer::stop()
{
    if (m_id == 0)
    {
        return;
    }

    m_scheduler.cancel(m_id);
    m_id = 0;
}

// The callback may stop, restart or (through its owner) destroy this timer: nothing is touched after it returns.
void Timer::fire()
{
    m_id = 0;

    if (m_repeating)
    {
        const auto callback = [this]
        {
            fire();
        };

        m_id = m_scheduler.after(m_interval, callback);
    }

    if (m_callback)
    {
        m_callback();
    }
}

} // namespace updraft::io
