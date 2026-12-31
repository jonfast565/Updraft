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
    if (isCurrent())
    {
        return;
    }

    std::unique_lock lock(m_lock);

    if (m_thread.joinable())
    {
        std::thread ending = std::move(m_thread);

        m_isEnding = true;

        lock.unlock();
        ending.join();
        lock.lock();

        m_isEnding = false;
        m_id = std::thread::id();
        m_wake.notify_all();
        return;
    }

    const auto hasEnded = [this]
    {
        return !m_isEnding;
    };

    m_wake.wait(lock, hasEnded);
}

bool ThreadHandle::started() const
{
    const std::lock_guard lock(m_lock);

    return m_thread.joinable() || m_isEnding;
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
    const std::lock_guard lock(m_lock);

    if (m_thread.joinable()) // else somebody waits for it, and gets it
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
