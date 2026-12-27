// +--------------------------------------------------------------------------------------------------+
// | File:        Send.h                                                                              |
// | Description: One signed command of a ring and the machines it names.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Export.h"

#include <string>
#include <vector>

namespace updraft::rollout
{

// One signed command of a ring and the machines it names. Unconfirmed until the server is known to have it.
struct UPDRAFT_ROLLOUT_EXPORT Send
{
    std::string command;
    std::vector<std::string> machines;
    bool confirmed = false;
};

} // namespace updraft::rollout
