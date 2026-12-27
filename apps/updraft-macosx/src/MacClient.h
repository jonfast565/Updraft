// +--------------------------------------------------------------------------------------------------+
// | File:        MacClient.h                                                                         |
// | Description: One run of updraft-client: only one at a time, from a folder that only root can     |
// |              change, and what it found is written down for the window.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// One run of updraft-client: only one at a time, from a folder that only root can change, and what it found is written
// down for the window.
class MacClient
{
public:
    using Words = std::vector<std::string>;

    static int run(const Words& words);

private:
    static constexpr int kBusy = 3;

    static int lock(const std::string& folder);
    static int work(const Words& words, const std::string& folder);
};
