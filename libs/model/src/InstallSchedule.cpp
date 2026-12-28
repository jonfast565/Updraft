#include "updraft/model/InstallSchedule.h"

#include "Clock.h"
#include "ScheduleRefusal.h"
#include "updraft/base/LocalTime.h"
#include "updraft/model/MaintenanceWindow.h"

#include <cctype>
#include <cmath>

namespace updraft
{

using base::LocalTime;
using base::TimePoint;

std::optional<TimePoint> InstallSchedule::parseTime(std::string_view text)
{
    return LocalTime::parse(text);
}

bool InstallSchedule::allows(TimePoint now) const
{
    if (notBefore && now < *notBefore)
    {
        return false;
    }

    return !slot.enabled || slot.contains(now);
}

TimePoint InstallSchedule::nextAllowed(TimePoint now) const
{
    TimePoint time = now;

    for (int i = 0; i < 4 && !allows(time); ++i)
    {
        if (notBefore && time < *notBefore)
        {
            time = *notBefore;
        }

        if (slot.enabled)
        {
            time = slot.nextStart(time);
        }
    }

    return time;
}

std::optional<MaintenanceWindow> InstallSchedule::slotFromJson(const base::Json& o, std::string* error)
{
    const auto at = Clock::parseHhMm(o["at"].asString());

    if (!at)
    {
        ScheduleRefusal::fail(error, "a weekly schedule needs \"at\" as HH:mm");
        return std::nullopt;
    }

    const int minutes = Clock::intOr(o["duration_minutes"], 120);

    if (minutes < 1 || minutes > 1439)
    {
        ScheduleRefusal::fail(error, "duration_minutes must be 1..1439");
        return std::nullopt;
    }

    base::Json json;

    json.set("start", Clock::hhMm(*at)).set("end", Clock::hhMm((*at + minutes) % 1440));

    if (o.contains("days"))
    {
        json.set("days", o["days"]);
    }

    std::string why;
    const auto window = MaintenanceWindow::fromJson(json, &why);

    if (!window)
    {
        const std::string from = "maintenance_window";
        if (const auto found = why.find(from); found != std::string::npos)
        {
            why.replace(found, from.size(), "schedule");
        }

        ScheduleRefusal::fail(error, why);
    }

    return window;
}

std::optional<InstallSchedule> InstallSchedule::fromJson(const base::Json& o, std::string* error)
{
    InstallSchedule schedule;

    if (o.contains("install_at"))
    {
        schedule.notBefore = parseTime(o["install_at"].asString());

        if (!schedule.notBefore)
        {
            ScheduleRefusal::fail(error,
                                  "install_at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z");
            return std::nullopt;
        }
    }

    if (o.contains("at") || o.contains("days") || o.contains("duration_minutes"))
    {
        const auto slot = slotFromJson(o, error);

        if (!slot)
        {
            return std::nullopt;
        }

        schedule.slot = *slot;
    }

    if (schedule.empty())
    {
        ScheduleRefusal::fail(error, "a schedule needs install_at or at");
        return std::nullopt;
    }

    return schedule;
}

} // namespace updraft
