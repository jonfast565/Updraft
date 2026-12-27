// +--------------------------------------------------------------------------------------------------+
// | File:        FaultInjection.h                                                                    |
// | Description: Test/diagnostic hooks: prove that every op can be rolled back or recovered.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// Test/diagnostic hooks: prove that every op can be rolled back or recovered.
struct UPDRAFT_UDS_RUNTIME_EXPORT FaultInjection
{
    int failAtOp = -1;               // op k runs, then reports a failure (normal rollback path)
    int crashAtOp = -1;              // "power loss" at op k: no rollback, the journal is left behind
    bool crashBeforeExecute = false; // with crashAtOp: die after the journal row is written, before the op runs
    std::vector<std::string>
        // simulate files that are locked (running executables): they can be renamed but not overwritten or deleted
        busyPaths;
    int crashAtRow =
        -1; // die right after journal row k (0-based, counted over the whole run) is written, before its effect
};

} // namespace updraft::uds
