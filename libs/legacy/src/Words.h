// +--------------------------------------------------------------------------------------------------+
// | File:        Words.h                                                                             |
// | Description: Says whether a list holds a given text or number.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace updraft::legacy
{

class Words
{
public:
    static bool has(const std::vector<std::string>& list, const std::string& item)
    {
        return std::find(list.begin(), list.end(), item) != list.end();
    }

    static bool has(const std::vector<int>& list, int item)
    {
        return std::find(list.begin(), list.end(), item) != list.end();
    }
};

} // namespace updraft::legacy
