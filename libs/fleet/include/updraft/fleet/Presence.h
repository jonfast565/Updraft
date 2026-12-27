// +--------------------------------------------------------------------------------------------------+
// | File:        Presence.h                                                                          |
// | Description: Whether a machine has been heard from lately, a while ago or never.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/fleet/Export.h"

namespace updraft::fleet
{

enum class Presence
{
    Online,
    Stale,
    Offline,
    NeverSeen
};

} // namespace updraft::fleet
