// +--------------------------------------------------------------------------------------------------+
// | File:        RunRules.h                                                                          |
// | Description: The rules for asking before a run.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_ui/Export.h"

namespace updraft::fleet_ui
{

// The rules for asking before a run.
class UPDRAFT_FLEET_UI_EXPORT RunRules
{
public:
    static constexpr int kMany = 20;

    // Everyone, or more than 20 machines: their number has to be typed in.
    static bool needsNumber(const PushTarget& t, int machines) { return t.all || machines > kMany; }
};

} // namespace updraft::fleet_ui
