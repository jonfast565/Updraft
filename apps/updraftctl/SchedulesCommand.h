// +--------------------------------------------------------------------------------------------------+
// | File:        SchedulesCommand.h                                                                  |
// | Description: updraftctl fleet schedules: the scripts that run by themselves, with where they     |
// |              stand.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <string>
#include <vector>

// updraftctl fleet schedules: the scripts that run by themselves, with where they stand.
class SchedulesCommand
{
public:
    static int run(const std::vector<std::string>& args); // after "schedules"

private:
    static std::string line(const updraft::base::Json& schedule);
    static std::string machines(const updraft::base::Json& counts);
};
