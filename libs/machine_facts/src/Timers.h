// +--------------------------------------------------------------------------------------------------+
// | File:        Timers.h                                                                            |
// | Description: Linux: the systemd timers with which apt updates on its own.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::agent
{

struct Timers
{
    static std::vector<std::string> apt() { return { "apt-daily.timer", "apt-daily-upgrade.timer" }; }
};

} // namespace updraft::agent
