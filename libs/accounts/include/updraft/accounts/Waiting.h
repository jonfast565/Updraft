// +--------------------------------------------------------------------------------------------------+
// | File:        Waiting.h                                                                           |
// | Description: Things that strangers can begin and that wait for their next step, in memory and    |
// |              bounded.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace updraft::accounts
{

// Things that strangers can begin and that wait for their next step, in memory and bounded. None is refused for want of
// room: an address, a site, and when all is full whoever holds the most, lose their own oldest instead. T has
// `network`, `site` and `until`. Not thread-safe.
template <class T>
class Waiting
{
public:
    struct Limits
    {
        std::size_t perNetwork;
        std::size_t perSite;
        std::size_t most;
    };

    explicit Waiting(Limits l)
        : m_limits(l)
    {}

    std::vector<T> dropOver(std::int64_t now)
    {
        auto ids = [now](const T& e)
        {
            return e.until <= now;
        };

        return drop(std::move(ids));
    }

    // What had to go for it.
    std::vector<T> keep(const std::string& key, T one, std::int64_t now)
    {
        std::vector<T> gone = dropOver(now);
        std::map<std::string, std::size_t> bySite;
        std::size_t network = 0;

        for (const auto& [k, e] : m_items)
        {
            ++bySite[e.what.site];
            network += e.what.network == one.network;
        }

        const auto isBefore = [](const auto& a, const auto& b)
        {
            return a.second < b.second;
        };

        const auto most = std::ranges::max_element(bySite, isBefore);
        if (network >= m_limits.perNetwork)
        {
            const auto isSameNetwork = [&](const T& e)
            {
                return e.network == one.network;
            };

            dropOldest(isSameNetwork, &gone);
        }
        else if (bySite[one.site] >= m_limits.perSite)
        {
            const auto isSameSite = [&](const T& e)
            {
                return e.site == one.site;
            };

            dropOldest(isSameSite, &gone);
        }
        else if (m_items.size() >= m_limits.most)
        {
            auto isOfSite = [site = most->first](const T& e)
            {
                return e.site == site;
            };

            dropOldest(std::move(isOfSite), &gone);
        }

        m_items.insert_or_assign(key, Item
        {
            std::move(one),
            ++m_order
        });
        return gone;
    }

    T* find(const std::string& key, std::int64_t now) // null: unknown, or over
    {
        const auto it = m_items.find(key);

        return it == m_items.end() || it->second.what.until <= now ? nullptr : &it->second.what;
    }

    std::string keyOf(const std::function<bool(const T&)>& is) const
    {
        for (const auto& [k, e] : m_items)
        {
            if (is(e.what))
            {
                return k;
            }
        }

        return {};
    }

    void erase(const std::string& key) { m_items.erase(key); }

    std::size_t size() const { return m_items.size(); }

private:
    struct Item
    {
        T what;
        std::uint64_t order;
    }; // of beginning; several may begin in one second

    std::vector<T> drop(const std::function<bool(const T&)>& of)
    {
        std::vector<T> gone;

        for (auto it = m_items.begin(); it != m_items.end();)
        {
            if (!of(it->second.what))
            {
                ++it;
                continue;
            }

            gone.push_back(std::move(it->second.what));
            it = m_items.erase(it);
        }

        return gone;
    }

    void dropOldest(const std::function<bool(const T&)>& of, std::vector<T>* gone)
    {
        auto oldest = m_items.end();

        for (auto it = m_items.begin(); it != m_items.end(); ++it)
        {
            if (of(it->second.what) && (oldest == m_items.end() || it->second.order < oldest->second.order))
            {
                oldest = it;
            }
        }

        if (oldest == m_items.end())
        {
            return;
        }

        gone->push_back(std::move(oldest->second.what));
        m_items.erase(oldest);
    }

    Limits m_limits;
    std::uint64_t m_order = 0;
    std::map<std::string, Item> m_items;
};

} // namespace updraft::accounts
