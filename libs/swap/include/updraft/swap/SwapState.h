// +--------------------------------------------------------------------------------------------------+
// | File:        SwapState.h                                                                         |
// | Description: How far an agent self-update got, with the helper's process, its error and what was |
// |              installed.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/swap/Export.h"
#include "updraft/swap/Phase.h"
#include "updraft/uds/InstallLogEntry.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::selfswap
{

struct UPDRAFT_SWAP_EXPORT SwapState
{
    Phase phase = Phase::Planned;
    std::int64_t helperPid = 0;
    std::string error;
    InstallLog installLog; // what the new version installed (the agent records it on `committed`)
    std::vector<std::string> warnings;

    base::Json toJson() const;
    static SwapState fromJson(const base::Json& o);
};

} // namespace updraft::selfswap
