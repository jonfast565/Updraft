// +--------------------------------------------------------------------------------------------------+
// | File:        NetworkWatch.h                                                                      |
// | Description: Notices that this computer was asleep, or is in another network than a moment ago:  |
// |              then it's worth trying again at once what failed before.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <vector>

namespace updraft::agent
{

// Notices that this computer was asleep, or is in another network than a moment ago: then it's worth trying again at
// once what failed before.
class NetworkWatch
{
public:
    static constexpr std::chrono::seconds kEvery{ 30 };

    NetworkWatch(io::Scheduler& scheduler, std::function<void()> changed);

private:
    using Wall = std::chrono::system_clock; // goes on during sleep everywhere, unlike the steady one

    void look();
    static std::vector<std::uint32_t> addresses();

    std::function<void()> m_changed;
    std::vector<std::uint32_t> m_addresses;
    Wall::time_point m_last;
    io::Timer m_timer;
};

} // namespace updraft::agent
