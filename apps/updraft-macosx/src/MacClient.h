// +--------------------------------------------------------------------------------------------------+
// | File:        MacClient.h                                                                         |
// | Description: One run of updraft-client: only one at a time, from a folder that only root can     |
// |              change, and what it found is written down for the window.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::legacy
{

class Cli;
class Watch;

} // namespace updraft::legacy

// One run of updraft-client: only one at a time, from a folder that only root can change, and what it found is written
// down for the window.
class MacClient
{
public:
    using Words = std::vector<std::string>;

    static int run(const Words& words);

private:
    static constexpr int kBusy = 3;

    static int once(const Words& words, const std::string& folder);
    static int watch(const std::string& folder); // for launchd: checks every hour and when the fleet has something
    static bool isDue(updraft::legacy::Watch& watch, updraft::legacy::Cli& cli, const std::string& folder);
    static int work(const Words& words, const std::string& folder);
};
