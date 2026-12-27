// +--------------------------------------------------------------------------------------------------+
// | File:        Has.h                                                                               |
// | Description: Tells whether a list of strings contains one.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace updraft::agent
{

struct Has
{
    static bool item(const std::vector<std::string>& v, const std::string& x)
    {
        return std::ranges::find(v, x) != v.end();
    }
};

} // namespace updraft::agent
