#include "updraft/accounts/WorkQueue.h"

#include <algorithm>

namespace updraft::accounts
{

WorkQueue::WorkQueue(Limits limits)
    : m_limits(limits)
{
    for (std::size_t i = 0; i < limits.threads; ++i)
    {
        const auto runJobs = [this]
        {
            run();
        };

        m_workers.emplace_back().start(runJobs);
    }
}

WorkQueue::~WorkQueue()
{
    {
        std::lock_guard guard(m_lock);

        m_stop = true;
    }

    m_wake.notify_all();

    for (base::ThreadHandle& worker : m_workers)
    {
        worker.wait();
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
        std::lock_guard guard(m_lock);

        const std::size_t room =
            from.known ? m_limits.queued : m_limits.queued - std::min(m_limits.queued, m_limits.reserved);
        if (m_stop || m_items.size() >= room)
        {
            return false;
        }

        const auto keys = keysOf(from);

        for (std::size_t i = 0; i < keys.size(); ++i)
        {
            const auto found = m_pending.find(keys[i]);
            if (found != m_pending.end() && found->second >= (i == 0 ? m_limits.perKey : m_limits.perSite))
            {
                return false;
            }
        }

        for (const std::string& k : keys)
        {
            ++m_pending[k];
        }

        const auto matches = [](const Item& i)
        {
            return !i.from.known;
        };

        const auto firstStranger = std::ranges::find_if(m_items, matches);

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
    std::unique_lock guard(m_lock);
    for (;;)
    {
        const auto isDue = [this]
        {
            return m_stop || !m_items.empty();
        };

        m_wake.wait(guard, isDue);

        if (m_stop)
        {
            return;
        }

        Item item = std::move(m_items.front());

        m_items.pop_front();
        guard.unlock();
        item.job();
        item.job = nullptr; // what it holds goes before the lock is taken again
        guard.lock();

        release(item.from);
    }
}

void WorkQueue::release(const From& from)
{
    for (const std::string& key : keysOf(from))
    {
        if (const auto found = m_pending.find(key); found != m_pending.end() && --found->second == 0)
        {
            m_pending.erase(found);
        }
    }
}

} // namespace updraft::accounts
