#include "SlowLink.h"

#include "updraft/desk/Frame.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

using namespace updraft;
using namespace updraft::desk;

void SlowLink::send(std::string message)
{
    m_counter.bytes += message.size();
    ++m_counter.messages;

    const std::lock_guard lock(m_lock);
    const auto now = Clock::now();

    m_free = std::max(m_free, now) + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(
                                         m_rate > 0 ? double(message.size()) * 8 / m_rate : 0));
    m_queued += message.size();
    m_line.push_back({ m_free, m_free + m_wait, std::move(message) });
    m_wake.notify_all();
}

void SlowLink::stop()
{
    {
        const std::lock_guard lock(m_lock);

        m_over = true;
    }

    m_wake.notify_all();

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

void SlowLink::run()
{
    std::unique_lock lock(m_lock);
    while (!m_over)
    {
        if (m_line.empty())
        {
            m_wake.wait(lock);
            continue;
        }

        if (const auto there = m_line.front().there; Clock::now() < there)
        {
            m_wake.wait_until(lock, there);
            continue;
        }

        std::string message = std::move(m_line.front().message);

        m_queued -= message.size();
        m_line.pop_front();
        lock.unlock();
        m_to->send(std::move(message));
        lock.lock();
    }
}
