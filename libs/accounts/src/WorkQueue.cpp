#include "updraft/accounts/WorkQueue.h"

#include <algorithm>

namespace updraft::accounts
{

WorkQueue::WorkQueue(Limits limits)
    : m_limits(limits)
{
    for (std::size_t i = 0; i < limits.threads; ++i)
    {
        m_threads.emplace_back(
            [this]
            {
                run();
            });
    }
}

WorkQueue::~WorkQueue()
{
    {
        std::lock_guard g(m_lock);
        m_stop = true;
    }

    m_wake.notify_all();

    for (std::thread& t : m_threads)
    {
        t.join();
    }
}

std::vector<std::string> WorkQueue::keysOf(const From& from) const
{
    if (from.known)
    {
        return { "known " + from.key };
    }

    if (from.site.empty() || from.site == from.key)
    {
        return { from.key };
    }

    return { from.key, "site " + from.site };
}

bool WorkQueue::post(const From& from, std::function<void()> job)
{
    {
        std::lock_guard g(m_lock);

        const std::size_t room =
            from.known ? m_limits.queued : m_limits.queued - std::min(m_limits.queued, m_limits.reserved);
        if (m_stop || m_items.size() >= room)
        {
            return false;
        }

        const auto keys = keysOf(from);

        for (std::size_t i = 0; i < keys.size(); ++i)
        {
            const auto p = m_pending.find(keys[i]);
            if (p != m_pending.end() && p->second >= (i == 0 ? m_limits.perKey : m_limits.perSite))
            {
                return false;
            }
        }

        for (const std::string& k : keys)
        {
            ++m_pending[k];
        }

        const auto firstStranger = std::find_if(m_items.begin(), m_items.end(),
                                                [](const Item& i)
                                                {
                                                    return !i.from.known;
                                                });
        m_items.insert(from.known ? firstStranger : m_items.end(), Item
        {
            from,
            std::move(job)
        });
    }

    m_wake.notify_one();
    return true;
}

void WorkQueue::run()
{
    std::unique_lock l(m_lock);
    for (;;)
    {
        m_wake.wait(l,
                    [this]
                    {
                        return m_stop || !m_items.empty();
                    });

        if (m_stop)
        {
            return;
        }

        Item item = std::move(m_items.front());
        m_items.pop_front();
        l.unlock();
        item.job();
        item.job = nullptr; // what it holds goes before the lock is taken again
        l.lock();

        for (const std::string& k : keysOf(item.from))
        {
            if (const auto p = m_pending.find(k); p != m_pending.end() && --p->second == 0)
            {
                m_pending.erase(p);
            }
        }
    }
}

} // namespace updraft::accounts
