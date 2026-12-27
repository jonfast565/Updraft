// +--------------------------------------------------------------------------------------------------+
// | File:        TaskDef.h                                                                           |
// | Description: A scheduled task a script creates, run at logon, at boot or daily.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <string>

namespace updraft::uds
{

struct UPDRAFT_UDS_RUNTIME_EXPORT TaskDef
{
    std::string name;
    std::string command;
    std::string args;
    std::string trigger = "logon"; // logon | boot | daily
    std::string at = "03:00";      // HH:MM, daily only
    bool user = true;              // per-user (no admin) instead of system-wide
};

} // namespace updraft::uds
