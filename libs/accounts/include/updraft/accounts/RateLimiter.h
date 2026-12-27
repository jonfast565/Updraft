// +--------------------------------------------------------------------------------------------------+
// | File:        RateLimiter.h                                                                       |
// | Description: Token buckets by name, in memory and bounded: names come from strangers.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <string>

namespace updraft::accounts
{

// Token buckets by name, in memory and bounded: names come from strangers. A bucket refills steadily, so nothing it
// limits is ever shut out for good. Not thread-safe.
class UPDRAFT_ACCOUNTS_EXPORT RateLimiter
{
public:
    using Clock = std::function<std::chrono::milliseconds()>; // monotonic

    struct Rule
    {
        double burst;                // tries at once
        std::chrono::seconds refill; // one more after this long
    };

    explicit RateLimiter(Clock clock = {}, std::size_t maxBuckets = 20000);

    bool take(const std::string& key, const Rule& rule);
    void giveBack(const std::string& key, const Rule& rule);
    std::chrono::seconds wait(const std::string& key, const Rule& rule); // until a take() would work

    std::size_t size() const { return m_buckets.size(); }

private:
    struct Bucket
    {
        double left = 0;
        double burst = 0;
        std::chrono::milliseconds at{ 0 };
    };

    Bucket& refilled(const std::string& key, const Rule& rule);
    void makeRoom();

    Clock m_clock;
    std::size_t m_max;
    std::map<std::string, Bucket> m_buckets;
};

} // namespace updraft::accounts
