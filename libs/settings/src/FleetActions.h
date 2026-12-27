// +--------------------------------------------------------------------------------------------------+
// | File:        FleetActions.h                                                                      |
// | Description: Tells the settings changes that lock a setting against the fleet or give it back    |
// |              from those that write a value.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/settings/SettingsEdit.h"

namespace updraft::settings
{

class FleetActions
{
    using Do = SettingsEdit::Do;

public:
    static bool aboutFleet(Do what) { return what == Do::Keep || what == Do::GiveBack; }
};

} // namespace updraft::settings
