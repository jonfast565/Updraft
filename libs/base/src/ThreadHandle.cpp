#include "updraft/base/ThreadHandle.h"

namespace updraft::base
{

void ThreadHandle::askToStop()
{
    {
        const std::lock_guard lock(m_lock); // or sleepFor() could miss it between looking and sleeping

        m_stop = true;
    }

    m_wake.notify_all();
}

void ThreadHandle::wait()
{
    if (!isCurrent() && started())
    {
        m_thread.join();
        m_id = std::thread::id();
    }
}

void ThreadHandle::stop()
{
    askToStop();
    wait();
}

void ThreadHandle::wakeUp()
{
    {
        const std::lock_guard lock(m_lock);

        m_woken = true;
    }

    m_wake.notify_all();
}

void ThreadHandle::letGo()
{
    if (started())
    {
        m_thread.detach();
    }
}

bool ThreadHandle::sleepFor(std::chrono::milliseconds time) const
{
    std::unique_lock lock(m_lock);

    const auto mustStop = [this]
    {
        return m_stop.load();
    };

    return !m_wake.wait_for(lock, time, mustStop);
}

bool ThreadHandle::waitForWake(std::chrono::milliseconds longest)
{
    std::unique_lock lock(m_lock);

    const auto isWoken = [this]
    {
        return m_stop || m_woken;
    };

    m_wake.wait_for(lock, longest, isWoken);
    m_woken = false;
    return !m_stop;
}

} // namespace updraft::base
