// +--------------------------------------------------------------------------------------------------+
// | File:        CommandChange.h                                                                     |
// | Description: A script or an OS packages job, rolled out as one signed command per ring.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/rollout/Export.h"

namespace updraft::rollout
{

// A script or an OS packages job, rolled out as one signed command per ring.
struct UPDRAFT_ROLLOUT_EXPORT CommandChange
{
    fleet::Command command; // only action, script and packages are used
    int validForMinutes = 24 * 60;

    static bool allowed(fleet::CommandAction a)
    {
        return a == fleet::CommandAction::RunScript || a == fleet::CommandAction::Packages;
    }
};

} // namespace updraft::rollout
