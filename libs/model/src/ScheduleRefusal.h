// +--------------------------------------------------------------------------------------------------+
// | File:        ScheduleRefusal.h                                                                   |
// | Description: Turns down an install schedule with its reason.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cctype>
#include <cmath>
#include <string>

namespace updraft
{

class ScheduleRefusal
{
public:
    static bool fail(std::string* error, std::string why)
    {
        if (error)
        {
            *error = std::move(why);
        }

        return false;
    }
};

} // namespace updraft
