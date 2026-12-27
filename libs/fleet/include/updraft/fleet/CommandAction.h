// +--------------------------------------------------------------------------------------------------+
// | File:        CommandAction.h                                                                     |
// | Description: What a command tells a machine to do.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/Netboot.h"
#include "updraft/fleet/Packages.h"
#include "updraft/fleet/Wake.h"

namespace updraft::fleet
{

enum class CommandAction
{
    CheckNow,
    Pause,
    Resume,
    Install,
    Rollback,
    RunScript,
    Fetch,
    Netboot,
    Packages,
    Vm,
    Job,
    Desktop,
    Macro,
    Terminal,
    Restart,
    Collect,
    Wake,
    Uninstall,
    Message,
    LocalAccount,
    Manage
};

} // namespace updraft::fleet
