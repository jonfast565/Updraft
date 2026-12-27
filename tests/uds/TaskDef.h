// +--------------------------------------------------------------------------------------------------+
// | File:        TaskDef.h                                                                           |
// | Description: A scheduled task as the reference implementation takes it, apart from the real one. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/TaskDef.h"

#include <string>

namespace reference
{

struct TaskDef
{
    std::string name;
    std::string command;
    std::string args;
    std::string trigger = std::string("logon"); // logon | boot | daily
    std::string at = std::string("03:00");      // HH:MM, daily only
    bool user = true;                           // per-user (no admin) instead of system-wide
};

} // namespace reference
