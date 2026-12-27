// +--------------------------------------------------------------------------------------------------+
// | File:        TaskScheduleReader.h                                                                |
// | Description: Checks the fields of a task's schedule as it is read, and says why one is refused.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/TaskSchedule.h"

#include <array>
#include <cstdio>

namespace updraft::fleet
{

class TaskScheduleReader
{
public:
    static constexpr std::array<const char*, 7> kDays{ "mon", "tue", "wed", "thu", "fri", "sat", "sun" };

    static bool refuse(std::string* why, std::string text)
    {
        if (why)
        {
            *why = std::move(text);
        }

        return false;
    }

public:
    static bool known(const base::Json& o, TaskSchedule::Kind kind, std::string* why);

    static bool days(const base::Json& v, std::set<int>* out);

    static bool number(const base::Json& v, int* out);
};

} // namespace updraft::fleet
