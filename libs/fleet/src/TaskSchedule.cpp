#include "updraft/fleet/TaskSchedule.h"

#include "TaskScheduleReader.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "Written.h"

#include <algorithm>
#include <array>
#include <cstdio>

namespace updraft::fleet
{

using base::Json;
using base::LocalDateTime;
using base::LocalTime;
using base::Text;
using base::TimePoint;
using std::chrono::minutes;

namespace
{

constexpr std::pair<TaskSchedule::Kind, const char*> kKinds[] =
{
    {
        TaskSchedule::Kind::Daily,
        "daily"
    },
    {
        TaskSchedule::Kind::Every,
        "every"
    },
    {
        TaskSchedule::Kind::Once,
        "once"
    },
    {
        TaskSchedule::Kind::Rule,
        "rule"
    }
};

}

std::string TaskSchedule::nameProblem(std::string_view name)
{
    if (Text::trimmed(name).empty())
    {
        return "Give it a name";
    }

    if (Text::utf16Length(name) > kMaxName)
    {
        return "A name can have at most 60 characters";
    }

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) >= 0x20 && c != 0x7f;
    };

    const bool plain = std::all_of(name.begin(), name.end(), matches);
    return plain && Text::sanitizeUtf8(name) == name ? std::string() : "The name must be one line of plain text";
}

std::string TaskSchedule::problem(TimePoint issued) const
{
    const TimePoint latest = issued + std::chrono::days(kMostDays);

    if (std::string bad = nameProblem(name); !bad.empty())
    {
        return bad;
    }

    if (kind == Kind::Every && (everyMinutes < kLeastMinutes || everyMinutes > kMostMinutes))
    {
        return "It can run every 15 minutes to every 7 days";
    }

    if (kind != Kind::Every && (windowMinutes < 1 || windowMinutes > kMostWindow))
    {
        return "The time to catch up must be 1 minute to 23:59 hours";
    }

    if (kind == Kind::Once)
    {
        const TimePoint last = over();
        return last <= issued                         ? "That date has passed"
               : last > latest + std::chrono::days(2) ? "It can be planned at most 366 days ahead"
                                                      : std::string();
    }

    if (until <= issued)
    {
        return "Its last day has passed";
    }

    if (until > latest)
    {
        return "It can run for at most 366 days";
    }

    return kind == Kind::Rule ? rule.problem() : std::string();
}

bool TaskSchedule::readDaily(const Json& o, std::string* why)
{
    const auto at = Written::minuteOf(o["at"].asString());

    if (!at)
    {
        return TaskScheduleReader::refuse(why, "schedule.at must be a time like 03:00");
    }

    atMinute = *at;

    if (!TaskScheduleReader::days(o["days"], &days))
    {
        return TaskScheduleReader::refuse(
            why, "schedule.days must be a list of mon, tue, wed, thu, fri, sat and sun, each once");
    }

    return true;
}

bool TaskSchedule::readOnce(const Json& o, std::string* why)
{
    const auto at = Written::date(o["at"].asString());

    if (!at)
    {
        return TaskScheduleReader::refuse(why, "schedule.at must be a local date and time like 2026-12-31T03:00");
    }

    date = *at;
    return true;
}

bool TaskSchedule::readRule(const Json& o, TimePoint issued, std::string* why)
{
    const auto from = RuleTimes::readDay(o["from"].asString());

    if (!from)
    {
        return TaskScheduleReader::refuse(why, "schedule.from must be a date like 2026-12-26");
    }

    rule = RuleTimes::make(o["rule"].asString(), *from, issued, until);

    if (rule.text() != o["rule"].asString())
    {
        return TaskScheduleReader::refuse(why, "schedule.rule must be text without spaces around it");
    }

    return true;
}

bool TaskSchedule::read(const Json& o, TimePoint issued, TaskSchedule* out, std::string* why)
{
    if (!o.isObject())
    {
        return TaskScheduleReader::refuse(why, "schedule must be an object");
    }

    const auto matches = [&](const auto& k)
    {
        return o["kind"].asString() == k.second;
    };

    const auto kind = std::find_if(std::begin(kKinds), std::end(kKinds), matches);

    if (kind == std::end(kKinds))
    {
        return TaskScheduleReader::refuse(why, "schedule.kind must be daily, every, once or rule");
    }

    TaskSchedule schedule;
    schedule.kind = kind->first;

    if (!TaskScheduleReader::known(o, schedule.kind, why))
    {
        return false;
    }

    schedule.name = o["name"].asString();

    if (schedule.kind != Kind::Once)
    {
        const auto until = base::Time::parseIso(o["until"].asString());

        if (!until)
        {
            return TaskScheduleReader::refuse(why, "schedule.until must be an ISO date");
        }

        schedule.until = *until;
    }

    if (o.contains("window_minutes") && !TaskScheduleReader::number(o["window_minutes"], &schedule.windowMinutes))
    {
        return TaskScheduleReader::refuse(why, "schedule.window_minutes must be a number of minutes");
    }

    if (schedule.kind == Kind::Every && !TaskScheduleReader::number(o["minutes"], &schedule.everyMinutes))
    {
        return TaskScheduleReader::refuse(why, "schedule.minutes must be a number of minutes");
    }

    if (schedule.kind == Kind::Daily && !schedule.readDaily(o, why))
    {
        return false;
    }

    if (schedule.kind == Kind::Once && !schedule.readOnce(o, why))
    {
        return false;
    }

    if (schedule.kind == Kind::Rule && !schedule.readRule(o, issued, why))
    {
        return false;
    }

    if (std::string bad = schedule.problem(issued); !bad.empty())
    {
        return TaskScheduleReader::refuse(why, "schedule: " + bad);
    }

    *out = std::move(schedule);
    return true;
}

Json TaskSchedule::toJson(const TaskSchedule& s)
{
    const auto kind = std::find_if(std::begin(kKinds), std::end(kKinds),
                                   [&](const auto& k)
                                   {
                                       return s.kind == k.first;
                                   });
    Json json = Json().set("name", s.name).set("kind", kind->second);

    if (s.kind != Kind::Once)
    {
        json.set("until", base::Time::toIso(s.until));
    }

    if (s.kind == Kind::Every)
    {
        return json.set("minutes", s.everyMinutes);
    }

    json.set("window_minutes", s.windowMinutes);

    if (s.kind == Kind::Rule)
    {
        return json.set("rule", s.rule.text()).set("from", RuleTimes::writeDay(s.rule.start()));
    }

    if (s.kind == Kind::Once)
    {
        return json.set("at", Written::day(s.date) + "T" + Written::clock(s.date.minuteOfDay()));
    }

    json.set("at", Written::clock(s.atMinute));
    Json days = Json::Array{};

    for (const int d : s.days)
    {
        days.push(TaskScheduleReader::kDays[std::size_t(d - 1)]);
    }

    if (!s.days.empty())
    {
        json.set("days", std::move(days));
    }

    return json;
}

bool TaskSchedule::counts(TimePoint start, TimePoint issued) const
{
    return start >= issued && (kind == Kind::Once || start < until);
}

std::optional<TimePoint> TaskSchedule::startOn(const LocalDateTime& day) const
{
    if (!days.empty() && !days.count(day.weekday()))
    {
        return std::nullopt;
    }

    LocalDateTime at = day;
    at.hour = atMinute / 60;
    at.minute = atMinute % 60;
    at.second = 0;
    return LocalTime::toUtc(at);
}

// The candidates are turned into moments before one is picked: where the clock changes, the order on the wall is not
// the order in time.
std::optional<TimePoint> TaskSchedule::ruleSlot(TimePoint now, TimePoint issued) const
{
    std::vector<TimePoint> starts;

    for (int d = -2; d <= 1; ++d)
    {
        const std::vector<TimePoint> ofDay = rule.startsOn(RuleTimes::dayOf(now) + std::chrono::days(d));
        starts.insert(starts.end(), ofDay.begin(), ofDay.end());
    }

    std::optional<TimePoint> found;

    for (const TimePoint start : starts)
    {
        if (counts(start, issued) && start <= now && now < start + minutes(windowMinutes) && (!found || start > *found))
        {
            found = start;
        }
    }

    return found;
}

std::optional<TimePoint> TaskSchedule::ruleNextOn(RuleTimes::Day day, TimePoint now, TimePoint issued) const
{
    std::optional<TimePoint> found;

    for (const TimePoint start : rule.startsOn(day))
    {
        if (start > now && counts(start, issued) && (!found || start < *found))
        {
            found = start;
        }
    }

    return found;
}

std::optional<TimePoint> TaskSchedule::ruleNext(TimePoint now, TimePoint issued) const
{
    std::optional<TimePoint> found;

    const RuleTimes::Day today = RuleTimes::dayOf(std::max(now, issued));
    for (const RuleTimes::Day day : rule.days())
    {
        if (day + std::chrono::days(1) < today)
        {
            continue;
        }

        const bool isLast = found.has_value(); // one more day than needed: the clock may change at midnight

        const auto start = ruleNextOn(day, now, issued);
        if (start && (!found || *start < *found))
        {
            found = start;
        }

        if (isLast)
        {
            break;
        }
    }

    return found;
}

std::vector<TimePoint> TaskSchedule::upcoming(TimePoint now, TimePoint issued, std::size_t most) const
{
    std::vector<TimePoint> out;

    for (auto at = next(now, issued); at && out.size() < most; at = next(*at, issued))
    {
        out.push_back(*at);
    }

    return out;
}

std::optional<TimePoint> TaskSchedule::slot(TimePoint now, TimePoint issued) const
{
    if (kind == Kind::Rule)
    {
        return ruleSlot(now, issued);
    }

    std::optional<TimePoint> found;
    const auto inside = [&](TimePoint start)
    {
        return counts(start, issued) && start <= now && now < start + minutes(windowMinutes);
    };

    if (kind == Kind::Once)
    {
        const TimePoint start = LocalTime::toUtc(date);
        return inside(start) ? std::optional(start) : std::nullopt;
    }

    if (kind == Kind::Every)
    {
        const auto k = (now - issued) / minutes(everyMinutes);
        const TimePoint start = issued + k * minutes(everyMinutes);
        return k >= 1 && start < until ? std::optional(start) : std::nullopt;
    }

    for (int d = -1; d <= 0; ++d)
    {
        if (const auto start = startOn(LocalTime::addDays(LocalTime::fromUtc(now), d)); start && inside(*start))
        {
            found = start;
        }
    }

    return found;
}

std::optional<TimePoint> TaskSchedule::next(TimePoint now, TimePoint issued) const
{
    if (kind == Kind::Rule)
    {
        return ruleNext(now, issued);
    }

    const TimePoint from = std::max(now, issued);

    if (kind == Kind::Once)
    {
        const TimePoint start = LocalTime::toUtc(date);
        return start > now && counts(start, issued) ? std::optional(start) : std::nullopt;
    }

    if (kind == Kind::Every)
    {
        const TimePoint start = issued + ((from - issued) / minutes(everyMinutes) + 1) * minutes(everyMinutes);
        return start < until ? std::optional(start) : std::nullopt;
    }

    for (int d = 0; d <= 8; ++d)
    {
        if (const auto start = startOn(LocalTime::addDays(LocalTime::fromUtc(from), d));
            start && *start > now && *start >= issued)
        {
            return *start < until ? start : std::nullopt;
        }
    }

    return std::nullopt;
}

TimePoint TaskSchedule::over() const
{
    if (kind != Kind::Once)
    {
        return until + minutes(kind == Kind::Every ? everyMinutes : windowMinutes);
    }

    const auto utc = base::Time::parseIso(Written::day(date) + "T" + Written::clock(date.minuteOfDay()) + ":00Z");
    return utc.value_or(TimePoint{}) + std::chrono::hours(12) +
           minutes(windowMinutes); // the last zone to get there is 12 hours behind UTC
}

std::string TaskSchedule::describe() const
{
    if (kind == Kind::Once)
    {
        return "Once, " + Written::day(date) + " at " + Written::clock(date.minuteOfDay());
    }

    if (kind == Kind::Every)
    {
        const bool day = everyMinutes % 1440 == 0;
        const bool hour = everyMinutes % 60 == 0;
        const int n = day ? everyMinutes / 1440 : hour ? everyMinutes / 60 : everyMinutes;
        const std::string unit = day ? "day" : hour ? "hour" : "minute";
        return n == 1 ? "Every " + unit : "Every " + std::to_string(n) + " " + unit + "s";
    }

    if (kind == Kind::Rule)
    {
        return rule.describe();
    }

    static constexpr std::array<const char*, 7> kShown{ "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun" };
    std::string on;

    for (const int d : days)
    {
        on += (on.empty() ? "" : ", ") + std::string(kShown[std::size_t(d - 1)]);
    }

    return (on.empty() || days.size() == 7 ? "Every day" : on) + " at " + Written::clock(atMinute);
}

} // namespace updraft::fleet
