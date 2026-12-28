#include "updraft/model/MaintenanceWindow.h"

#include "Clock.h"
#include "ScheduleRefusal.h"
#include "updraft/base/LocalDateTime.h"
#include "updraft/base/LocalTime.h"

#include <cctype>
#include <cmath>

namespace updraft
{

using base::LocalDateTime;
using base::LocalTime;
using base::TimePoint;

bool MaintenanceWindow::contains(TimePoint t) const
{
    if (!enabled || startMinute == endMinute)
    {
        return true;
    }

    const LocalDateTime time = LocalTime::fromUtc(t);
    const int minute = time.minuteOfDay();
    const int day = time.weekday();
    const int prevDay = day == 1 ? 7 : day - 1;

    auto dayOk = [&](int d)
    {
        return days.empty() || days.count(d) > 0;
    };

    if (startMinute < endMinute)
    {
        return minute >= startMinute && minute < endMinute && dayOk(day);
    }

    // crosses midnight: [start, 24:00) belongs to today's window, [00:00, end) to yesterday's
    if (minute >= startMinute)
    {
        return dayOk(day);
    }

    if (minute < endMinute)
    {
        return dayOk(prevDay);
    }

    return false;
}

TimePoint MaintenanceWindow::firstMinute(TimePoint candidate, TimePoint from) const
{
    using namespace std::chrono;

    // the start falls in a daylight-saving gap (02:30 does not exist that day) and was moved forward by the
    // length of the gap, which can be past the end of the window: use the first minute that does exist
    while (candidate - minutes(1) > from && contains(candidate - minutes(1)))
    {
        candidate -= minutes(1);
    }

    return candidate;
}

TimePoint MaintenanceWindow::nextStart(TimePoint from) const
{
    using namespace std::chrono;

    if (contains(from))
    {
        return from;
    }

    const LocalDateTime base = LocalTime::fromUtc(from);
    for (int d = 0; d <= 8; ++d)
    {
        LocalDateTime start = LocalTime::addDays(base, d);

        if (!days.empty() && !days.count(start.weekday()))
        {
            continue;
        }

        start.hour = startMinute / 60;
        start.minute = startMinute % 60;
        start.second = 0;

        TimePoint candidate = LocalTime::toUtc(start);

        if (!LocalTime::exists(start))
        {
            candidate = firstMinute(candidate, from);
        }

        if (candidate > from)
        {
            return candidate;
        }
    }

    return from + std::chrono::days(1); // unreachable for a valid window
}

std::optional<MaintenanceWindow> MaintenanceWindow::fromJson(const base::Json& o, std::string* error)
{
    if (o.size() == 0)
    {
        return MaintenanceWindow{};
    }

    MaintenanceWindow window;
    window.enabled = true;
    const auto start = Clock::parseHhMm(o["start"].asString());
    const auto end = Clock::parseHhMm(o["end"].asString());

    if (!start || !end)
    {
        ScheduleRefusal::fail(error, "maintenance_window needs start and end as HH:mm");
        return std::nullopt;
    }

    window.startMinute = *start;
    window.endMinute = *end;

    for (const base::Json& d : o["days"].array())
    {
        const int n = Clock::dayNumber(d.asString());

        if (!n)
        {
            ScheduleRefusal::fail(error, "unknown day '" + d.asString() + "' in maintenance_window");
            return std::nullopt;
        }

        window.days.insert(n);
    }

    return window;
}

} // namespace updraft
