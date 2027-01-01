#include "DeviceJobs.h"

#include <chrono>
#include <utility>

namespace updraft::desk
{

void DeviceJobs::add(std::function<void()> job)
{
    {
        const std::lock_guard lock(m_lock);

        if (m_over)
        {
            return;
        }

        m_waiting.push_back(std::move(job));

        if (!m_thread.started())
        {
            const auto work = [this]
            {
                run();
            };

            m_thread.start(work);
        }
    }

    m_thread.wakeUp();
}

void DeviceJobs::stop()
{
    {
        const std::lock_guard lock(m_lock);

        m_over = true;
        m_waiting.clear();
    }

    m_thread.stop();
}

void DeviceJobs::run()
{
    while (m_thread.waitForWake(std::chrono::seconds(1)))
    {
        for (;;)
        {
            std::function<void()> next;

            {
                const std::lock_guard lock(m_lock);

                if (m_waiting.empty())
                {
                    break;
                }

                next = std::move(m_waiting.front());
                m_waiting.pop_front();
            }

            next();
        }
    }
}

} // namespace updraft::desk
