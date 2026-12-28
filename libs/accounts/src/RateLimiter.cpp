#include "updraft/accounts/RateLimiter.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace updraft::accounts
{

using std::chrono::milliseconds;

RateLimiter::RateLimiter(Clock clock, std::size_t maxBuckets)
    : m_clock(std::move(clock)),
      m_max(maxBuckets)
{
    if (!m_clock)
    {
        m_clock = []
        {
            return std::chrono::duration_cast<milliseconds>(std::chrono::steady_clock::now().time_since_epoch());
        };
    }
}

// Drops the fullest tenth: they hold the least history, so a flood of new names cannot push out one that is being
// guessed.
void RateLimiter::makeRoom()
{
    std::vector<std::pair<double, std::string>> byUse;

    for (const auto& [key, b] : m_buckets)
    {
        byUse.emplace_back(b.burst - b.left, key);
    }

    const std::size_t drop = std::max<std::size_t>(1, m_max / 10);

    std::nth_element(byUse.begin(), byUse.begin() + std::ptrdiff_t(drop - 1), byUse.end());

    for (std::size_t i = 0; i < drop; ++i)
    {
        m_buckets.erase(byUse[i].second);
    }
}

RateLimiter::Bucket& RateLimiter::refilled(const std::string& key, const Rule& rule)
{
    const milliseconds now = m_clock();
    auto it = m_buckets.find(key);

    if (it == m_buckets.end())
    {
        if (m_buckets.size() >= m_max)
        {
            makeRoom();
        }

        it = m_buckets.emplace(key, Bucket
        {
            rule.burst,
            rule.burst,
            now
        }).first;
    }

    Bucket& bucket = it->second;
    bucket.left = std::min(rule.burst,
                           bucket.left + double((now - bucket.at).count()) / double(milliseconds(rule.refill).count()));
    bucket.at = now;

    return bucket;
}

bool RateLimiter::take(const std::string& key, const Rule& rule)
{
    Bucket& bucket = refilled(key, rule);

    if (bucket.left < 1)
    {
        return false;
    }

    bucket.left -= 1;
    return true;
}

void RateLimiter::giveBack(const std::string& key, const Rule& rule)
{
    Bucket& bucket = refilled(key, rule);
    bucket.left = std::min(rule.burst, bucket.left + 1);
}

std::chrono::seconds RateLimiter::wait(const std::string& key, const Rule& rule)
{
    const Bucket& bucket = refilled(key, rule);

    return bucket.left >= 1
               ? std::chrono::seconds(0)
               : std::chrono::seconds(std::int64_t(std::ceil((1 - bucket.left) * double(rule.refill.count()))));
}

} // namespace updraft::accounts
