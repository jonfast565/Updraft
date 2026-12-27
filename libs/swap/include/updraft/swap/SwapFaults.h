// +--------------------------------------------------------------------------------------------------+
// | File:        SwapFaults.h                                                                        |
// | Description: Test hooks: stop right after a phase has been recorded (as if the helper died       |
// |              there), or fault the install itself.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/swap/Export.h"
#include "updraft/swap/Phase.h"

#include <optional>

namespace updraft::selfswap
{

// Test hooks: stop right after a phase has been recorded (as if the helper died there), or fault the install itself.
struct UPDRAFT_SWAP_EXPORT SwapFaults
{
    std::optional<Phase> dieAfterRecording;
    int installCrashAtOp = -1;
    int installFailAtOp = -1;
};

} // namespace updraft::selfswap
