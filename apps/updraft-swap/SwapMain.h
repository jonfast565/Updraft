// +--------------------------------------------------------------------------------------------------+
// | File:        SwapMain.h                                                                          |
// | Description: The command line of updraft-swap: names the folder of the swap, and says how it     |
// |              ended.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// The command line of updraft-swap: names the folder of the swap, and says how it ended.
class SwapMain
{
public:
    // 0: the new version is in place, 1: the old one was put back, 3: neither, 2: wrong command line
    static int run(const std::vector<std::string>& args);
};
