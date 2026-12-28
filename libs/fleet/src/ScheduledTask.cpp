#include "updraft/fleet/ScheduledTask.h"

namespace updraft::fleet
{

using base::TimePoint;

std::optional<TimePoint> ScheduledTask::due(TimePoint now) const
{
    const auto slot = paused ? std::nullopt : schedule.slot(now, issued);

    return slot && (!last || *slot > *last) ? slot : std::nullopt;
}

bool ScheduledTask::over(TimePoint now) const
{
    const auto slot = schedule.slot(now, issued);

    return !(slot && (!last || *slot > *last)) && !schedule.next(now, issued);
}

} // namespace updraft::fleet
