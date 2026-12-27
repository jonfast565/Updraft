#include "updraft/model/InstallSchedule.h"

#include "updraft/base/LocalTime.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace updraft
{

using base::LocalDateTime;
using base::LocalTime;
using base::TimePoint;

namespace
{

class Clock
{
public:
    // "HH:mm" -> minutes after midnight
    static std::optional<int> parseHhMm(std::string_view s)
    {
        if (s.size() != 5 || s[2] != ':')
        {
            return std::nullopt;
        }

        for (int i : { 0, 1, 3, 4 })
        {
            if (!std::isdigit(static_cast<unsigned char>(s[i])))
            {
                return std::nullopt;
            }
        }

        const int h = (s[0] - '0') * 10 + (s[1] - '0'), m = (s[3] - '0') * 10 + (s[4] - '0');

        if (h > 23 || m > 59)
        {
            return std::nullopt;
        }

        return h * 60 + m;
    }

    static std::string hhMm(int minutes)
    {
        char b[8];
        std::snprintf(b, sizeof b, "%02d:%02d", minutes / 60, minutes % 60);
        return b;
    }

    // "mon".."sun" (only the first three letters count, any case) -> 1..7
    static int dayNumber(const std::string& name)
    {
        static const std::array<const char*, 7> names = { "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
        std::string k = name.substr(0, 3);

        for (char& c : k)
        {
            c = char(std::tolower(static_cast<unsigned char>(c)));
        }

        const auto it = std::find_if(names.begin(), names.end(),
                                     [&](const char* n)
                                     {
                                         return k == n;
                                     });
        return it == names.end() ? 0 : int(it - names.begin()) + 1;
    }

    // A number with an integral value, else `def`.
    static int intOr(const base::Json& v, int def)
    {
        if (!v.isNumber())
        {
            return def;
        }

        const double d = v.asNumber();
        return d == std::floor(d) && std::fabs(d) < 2147483648.0 ? int(d) : def;
    }
};

bool fail(std::string* error, std::string why)
{
    if (error)
    {
        *error = std::move(why);
    }

    return false;
}

} // namespace

bool MaintenanceWindow::contains(TimePoint t) const
{
    if (!enabled || startMinute == endMinute)
    {
        return true;
    }

    const LocalDateTime l = LocalTime::fromUtc(t);
    const int m = l.minuteOfDay();
    const int day = l.weekday();
    const int prevDay = day == 1 ? 7 : day - 1;
    auto dayOk = [&](int d)
    {
        return days.empty() || days.count(d) > 0;
    };

    if (startMinute < endMinute)
    {
        return m >= startMinute && m < endMinute && dayOk(day);
    }

    // crosses midnight: [start, 24:00) belongs to today's window, [00:00, end) to yesterday's
    if (m >= startMinute)
    {
        return dayOk(day);
    }

    if (m < endMinute)
    {
        return dayOk(prevDay);
    }

    return false;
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
            // the start falls in a daylight-saving gap (02:30 does not exist that day) and was moved forward by the
            // length of the gap, which can be past the end of the window: use the first minute that does exist
            while (candidate - minutes(1) > from && contains(candidate - minutes(1)))
            {
                candidate -= minutes(1);
            }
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

    MaintenanceWindow w;
    w.enabled = true;
    const auto start = Clock::parseHhMm(o["start"].asString()), end = Clock::parseHhMm(o["end"].asString());

    if (!start || !end)
    {
        fail(error, "maintenance_window needs start and end as HH:mm");
        return std::nullopt;
    }

    w.startMinute = *start;
    w.endMinute = *end;

    for (const base::Json& d : o["days"].array())
    {
        const int n = Clock::dayNumber(d.asString());

        if (!n)
        {
            fail(error, "unknown day '" + d.asString() + "' in maintenance_window");
            return std::nullopt;
        }

        w.days.insert(n);
    }

    return w;
}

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
            fail(error, "install_at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z");
            return std::nullopt;
        }
    }

    if (o.contains("at") || o.contains("days") || o.contains("duration_minutes"))
    {
        const auto at = Clock::parseHhMm(o["at"].asString());

        if (!at)
        {
            fail(error, "a weekly schedule needs \"at\" as HH:mm");
            return std::nullopt;
        }

        const int minutes = Clock::intOr(o["duration_minutes"], 120);

        if (minutes < 1 || minutes > 1439)
        {
            fail(error, "duration_minutes must be 1..1439");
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

            fail(error, why);
            return std::nullopt;
        }

        s.slot = *win;
    }

    if (s.empty())
    {
        fail(error, "a schedule needs install_at or at");
        return std::nullopt;
    }

    return s;
}

} // namespace updraft
