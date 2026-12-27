// +--------------------------------------------------------------------------------------------------+
// | File:        Phase.h                                                                             |
// | Description: The steps of the agent's self-update hand-off, each written to disk first so that a |
// |              crash can be resumed.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/swap/Export.h"

namespace updraft::selfswap
{

enum class Phase
{
    Planned,
    Waiting,
    Installing,
    Starting,
    Committed,
    RollingBack,
    RolledBack,
    Failed
};

} // namespace updraft::selfswap
