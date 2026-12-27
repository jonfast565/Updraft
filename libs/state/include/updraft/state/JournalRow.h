// +--------------------------------------------------------------------------------------------------+
// | File:        JournalRow.h                                                                        |
// | Description: One write-ahead journal row: an installer instruction and how to undo it.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/state/Export.h"

#include <string>

namespace updraft
{

// One write-ahead journal row: an installer instruction and how to undo it.
struct UPDRAFT_STATE_EXPORT JournalRow
{
    int jobId = 0;
    int seq = 0;
    std::string op;
    std::string argsJson;
    std::string undoJson; // JSON array of undo actions, applied in reverse order
    std::string status;   // pending | done | undone | irreversible
};

} // namespace updraft
