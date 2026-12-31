// +--------------------------------------------------------------------------------------------------+
// | File:        RestartStart.h                                                                      |
// | Description: Restarts of this machine that the fleet plans.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent/Restarter.h"

#include <memory>

namespace updraft::agent
{

class RestartKeeper;

// Restarts of this machine that the fleet plans.
class RestartStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<RestartKeeper>& part, const Restarter& restarter);
};

} // namespace updraft::agent
