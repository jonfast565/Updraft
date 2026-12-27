// +--------------------------------------------------------------------------------------------------+
// | File:        TaskJson.h                                                                          |
// | Description: Writes a scheduled task as JSON and reads it back.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/ScheduledTask.h"

namespace updraft::fleet
{

class TaskJson
{
public:
    static base::Json write(const ScheduledTask& t);

    static std::optional<ScheduledTask> read(const base::Json& o);
};

} // namespace updraft::fleet
