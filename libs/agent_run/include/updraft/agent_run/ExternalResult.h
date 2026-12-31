// +--------------------------------------------------------------------------------------------------+
// | File:        ExternalResult.h                                                                    |
// | Description: How installing a vendor's software went: exit code, restart needed, or the app that |
// |              must close.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"

#include <string>

namespace updraft::agent
{

struct UPDRAFT_AGENT_RUN_EXPORT ExternalResult
{
    bool ok = false;
    bool rebootRequired = false;
    bool uninstalled = false; // an earlier version was removed before this one ran
    int exitCode = -1;
    std::string error;
    // disk images: where the application is now, and its bundle identifier
    std::string application;
    std::string identifier;
    std::string inUse; // the application that has to be closed first; nothing was changed ("" = none)
};

} // namespace updraft::agent
