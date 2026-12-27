// +--------------------------------------------------------------------------------------------------+
// | File:        RunResult.h                                                                         |
// | Description: What a script run came to: success or the failing line, rollback, what was          |
// |              installed and what is left to do.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/InstallLogEntry.h"
#include "updraft/uds/RollbackReport.h"
#include "updraft/uds_runtime/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_RUNTIME_EXPORT RunResult
{
    bool ok = false;
    bool cancelled = false;
    bool crashed = false;        // injected crash fired (journal left behind)
    bool quit = false;           // script ended with Quit
    bool rebootRequired = false; // a locked file could only be replaced/removed after a restart (or RebootRequired ran)
    std::string error;
    std::string errorFile;
    int errorLine = 0;
    bool rolledBack = false;
    RollbackReport rollback;
    int opsExecuted = 0;
    int journalRows = 0;   // rows written (for crash-point sweeps)
    InstallLog installLog; // what the run installed (persist it on success)
    std::vector<std::string> warnings;
    // Steps only the user can finish, offered after a successful run (the wizard shows a button, silent runs log
    // them): "default-apps <ms-settings URL>" = choose this program as the default in Windows Settings.
    std::vector<std::string> followUps;
};

} // namespace updraft::uds
