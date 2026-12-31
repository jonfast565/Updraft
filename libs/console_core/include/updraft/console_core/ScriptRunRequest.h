// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptRunRequest.h                                                                  |
// | Description: A script as it was when Run was pressed, and who it is for.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet_forms/PushPlanner.h"

namespace updraft::fleet_ui
{

// A script as it was when Run was pressed, and who it is for. The confirmation shows it and the signature covers it:
// typing on in the editor changes neither.
struct ScriptRunRequest
{
    fleet::Script script;
    PushTarget target;
    int validMinutes = 60;
    QString name;      // the file's, for people
    bool named = true; // false: `name` only says which one it is, it is no file's name
    std::optional<fleet::TaskSchedule>
        schedule{}; // when it runs by itself; the confirmation asks, and starts from this
};

} // namespace updraft::fleet_ui
