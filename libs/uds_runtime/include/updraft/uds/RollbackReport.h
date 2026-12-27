// +--------------------------------------------------------------------------------------------------+
// | File:        RollbackReport.h                                                                    |
// | Description: What undoing an install run achieved, and which steps could not be undone.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_RUNTIME_EXPORT RollbackReport
{
    bool ok = true; // every undo action applied
    int entriesUndone = 0;
    std::vector<std::string> warnings;
    std::vector<std::string> irreversible; // ops (Exec...) that cannot be undone and were left as they are
};

} // namespace updraft::uds
