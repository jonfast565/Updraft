// +--------------------------------------------------------------------------------------------------+
// | File:        WorkQueue.h                                                                         |
// | Description: Slow work (password hashing, calls to an identity provider) off the server's        |
// |              thread: a fixed number of workers, a bounded queue, and at most `perKey` jobs       |
// |              waiting for one address (`perSite` for the site around it), so a stranger can       |
// |              neither exhaust memory nor hold up other requests.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/base/ThreadHandle.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::accounts
{

// Slow work (password hashing, calls to an identity provider) off the server's thread: a fixed number of workers, a
// bounded queue, and at most `perKey` jobs waiting for one address (`perSite` for the site around it), so a stranger
// can neither exhaust memory nor hold up other requests. `reserved` places are kept for people the server knows
// already, who also go first.
class UPDRAFT_ACCOUNTS_EXPORT WorkQueue
{
public:
    struct Limits
    {
        std::size_t threads = 1;
        std::size_t queued = 16;
        std::size_t perKey = 4;
        std::size_t perSite = 8;
        std::size_t reserved = 0;
    };

    explicit WorkQueue(Limits limits);
    ~WorkQueue(); // drops what is waiting, waits for what is running
    WorkQueue(const WorkQueue&) = delete;
    WorkQueue& operator=(const WorkQueue&) = delete;

    struct From
    {
        std::string key; // an address; for someone known, their device or account
        std::string site = {};
        bool known = false;
    };

    bool post(const From& from, std::function<void()> job); // false: too much is waiting

    const std::atomic<bool>& stopping() const { return m_stop; }

private:
    struct Item
    {
        From from;
        std::function<void()> job;
    };

    std::vector<std::string> keysOf(const From& from) const;
    void run();
    void release(const From& from); // one of its jobs is done; with the lock held

    Limits m_limits;
    std::atomic<bool> m_stop{ false };
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::deque<Item> m_items;
    std::map<std::string, std::size_t> m_pending; // waiting or running, by key
    std::list<base::ThreadHandle> m_workers;
};

} // namespace updraft::accounts
