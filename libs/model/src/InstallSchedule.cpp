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
    TimePoint t = now;

    for (int i = 0; i < 4 && !allows(t); ++i)
    {
        if (notBefore && t < *notBefore)
        {
            t = *notBefore;
        }

        if (slot.enabled)
        {
            t = slot.nextStart(t);
        }
    }

    return t;
}

std::optional<InstallSchedule> InstallSchedule::fromJson(const base::Json& o, std::string* error)
{
    InstallSchedule s;

    if (o.contains("install_at"))
    {
        s.notBefore = parseTime(o["install_at"].asString());

        if (!s.notBefore)
        {
            ScheduleRefusal::fail(error,
                                  "install_at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z");
            return std::nullopt;
        }
    }

    if (o.contains("at") || o.contains("days") || o.contains("duration_minutes"))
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

        base::Json w;
        w.set("start", Clock::hhMm(*at)).set("end", Clock::hhMm((*at + minutes) % 1440));

        if (o.contains("days"))
        {
            w.set("days", o["days"]);
        }

        std::string why;
        const auto win = MaintenanceWindow::fromJson(w, &why);

        if (!win)
        {
            const std::string from = "maintenance_window";
            if (const auto at2 = why.find(from); at2 != std::string::npos)
            {
                why.replace(at2, from.size(), "schedule");
            }

            ScheduleRefusal::fail(error, why);
            return std::nullopt;
        }

        s.slot = *win;
    }

    if (s.empty())
    {
        ScheduleRefusal::fail(error, "a schedule needs install_at or at");
        return std::nullopt;
    }

    return s;
}

} // namespace updraft
