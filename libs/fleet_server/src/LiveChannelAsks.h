// +--------------------------------------------------------------------------------------------------+
// | File:        LiveChannelAsks.h                                                                   |
// | Description: The machines that keep no line open and ask every few seconds instead, as the       |
// |              clients for old systems do: when each did last, and how long it is to wait.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"

#include <chrono>
#include <map>
#include <string>

// The machines that keep no line open and ask every few seconds instead, as the clients for old systems do: when each
// did last, and how long it is to wait. Used under the server's lock.
class LiveChannelAsks
{
public:
    using TimePoint = updraft::base::TimePoint;

    std::chrono::seconds take(const std::string& machine, TimePoint now); // until it may ask again
    bool has(const std::string& machine, TimePoint now) const;            // it asked as it was told to

private:
    static constexpr std::size_t kASecond = 25; // requests, of all of them together
    static constexpr std::chrono::seconds kOften{ 2 };
    static constexpr std::chrono::seconds kSeldom{ 60 };
    static constexpr std::chrono::seconds kGone{ 11 * 60 }; // a slow machine asks every five minutes

    struct Ask
    {
        TimePoint at;
        std::chrono::seconds before{ 0 }; // the time since the one before
    };

    void clear(TimePoint now); // those that are gone

    std::map<std::string, Ask> m_last;
    TimePoint m_cleared{};
};
