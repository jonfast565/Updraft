#include "updraft/fleet/TaskSchedule.h"

#include "updraft/base/Text.h"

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

constexpr std::array<const char*, 7> kDays{ "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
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

bool refuse(std::string* why, std::string text)
{
    if (why)
    {
        *why = std::move(text);
    }

    return false;
}

class Written
{
public:
    static std::string clock(int minute)
    {
        char b[16];
        std::snprintf(b, sizeof b, "%02d:%02d", minute / 60 % 24, minute % 60);
        return b;
    }

    static std::string day(const LocalDateTime& d)
    {
        char b[40];
        std::snprintf(b, sizeof b, "%04d-%02d-%02d", d.year, d.month, d.day);
        return b;
    }

    // Two digits at `at`, or -1.
    static int two(std::string_view s, std::size_t at)
    {
        const auto digit = [&](std::size_t i)
        {
            return i < s.size() && s[i] >= '0' && s[i] <= '9' ? s[i] - '0' : -100;
        };

        return std::max(-1, digit(at) * 10 + digit(at + 1));
    }

    static std::optional<int> minuteOf(std::string_view s)
    {
        if (s.size() != 5 || s[2] != ':')
        {
            return std::nullopt;
        }

        const int h = two(s, 0), m = two(s, 3);
        return h < 0 || h > 23 || m < 0 || m > 59 ? std::nullopt : std::optional(h * 60 + m);
    }

    // "2026-12-31T03:00" and nothing longer: a moment with an offset would be another one on every machine's wall.
    static std::optional<LocalDateTime> date(std::string_view s)
    {
        if (s.size() != 16)
        {
            return std::nullopt;
        }

        const auto t = base::Time::parseIso(std::string(s) + ":00Z"); // for impossible dates
        if (!t || base::Time::toIso(*t).substr(0, 16) != s)
        {
            return std::nullopt;
        }

        return LocalDateTime{ two(s, 0) * 100 + two(s, 2), two(s, 5), two(s, 8), two(s, 11), two(s, 14), 0 };
    }
};

class Reader
{
public:
    static bool known(const Json& o, TaskSchedule::Kind kind, std::string* why)
    {
        using K = TaskSchedule::Kind;

        for (const auto& [key, v] : o.object())
        {
            const bool ok = key == "name" || key == "kind" || (key == "until" && kind != K::Once) ||
                            (key == "minutes" && kind == K::Every) || (key == "days" && kind == K::Daily) ||
                            (key == "window_minutes" && kind != K::Every) ||
                            (key == "at" && (kind == K::Daily || kind == K::Once)) ||
                            ((key == "rule" || key == "from") && kind == K::Rule);
            if (!ok)
            {
                return refuse(why, "schedule: " + key + " does not belong there");
            }
        }

        return true;
    }

    static bool days(const Json& v, std::set<int>* out)
    {
        if (v.isNull())
        {
            return true;
        }

        if (!v.isArray() || v.size() == 0)
        {
            return false;
        }

        for (const Json& d : v.array())
        {
            const auto it = std::find(kDays.begin(), kDays.end(), d.asString());
            if (it == kDays.end() || !out->insert(int(it - kDays.begin()) + 1).second)
            {
                return false;
            }
        }

        return true;
    }

    static bool number(const Json& v, int* out)
    {
        const auto n = v.integer();

        if (!n || *n < 0 || *n > 1000000)
        {
            return false;
        }

        *out = int(*n);
        return true;
    }
};

} // namespace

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

    const bool plain = std::all_of(name.begin(), name.end(),
                                   [](char c)
                                   {
                                       return static_cast<unsigned char>(c) >= 0x20 && c != 0x7f;
                                   });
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

bool TaskSchedule::read(const Json& o, TimePoint issued, TaskSchedule* out, std::string* why)
{
    if (!o.isObject())
    {
        return refuse(why, "schedule must be an object");
    }

    const auto kind = std::find_if(std::begin(kKinds), std::end(kKinds),
                                   [&](const auto& k)
                                   {
                                       return o["kind"].asString() == k.second;
                                   });

    if (kind == std::end(kKinds))
    {
        return refuse(why, "schedule.kind must be daily, every, once or rule");
    }

    TaskSchedule s;
    s.kind = kind->first;

    if (!Reader::known(o, s.kind, why))
    {
        return false;
    }

    s.name = o["name"].asString();

    if (s.kind != Kind::Once)
    {
        const auto until = base::Time::parseIso(o["until"].asString());

        if (!until)
        {
            return refuse(why, "schedule.until must be an ISO date");
        }

        s.until = *until;
    }

    if (o.contains("window_minutes") && !Reader::number(o["window_minutes"], &s.windowMinutes))
    {
        return refuse(why, "schedule.window_minutes must be a number of minutes");
    }

    if (s.kind == Kind::Every && !Reader::number(o["minutes"], &s.everyMinutes))
    {
        return refuse(why, "schedule.minutes must be a number of minutes");
    }

    if (s.kind == Kind::Daily)
    {
        const auto at = Written::minuteOf(o["at"].asString());

        if (!at)
        {
            return refuse(why, "schedule.at must be a time like 03:00");
        }

        s.atMinute = *at;

        if (!Reader::days(o["days"], &s.days))
        {
            return refuse(why, "schedule.days must be a list of mon, tue, wed, thu, fri, sat and sun, each once");
        }
    }

    if (s.kind == Kind::Once)
    {
        const auto date = Written::date(o["at"].asString());

        if (!date)
        {
            return refuse(why, "schedule.at must be a local date and time like 2026-12-31T03:00");
        }

        s.date = *date;
    }

    if (s.kind == Kind::Rule)
    {
        const auto from = RuleTimes::readDay(o["from"].asString());

        if (!from)
        {
            return refuse(why, "schedule.from must be a date like 2026-12-26");
        }

        s.rule = RuleTimes::make(o["rule"].asString(), *from, issued, s.until);

        if (s.rule.text() != o["rule"].asString())
        {
            return refuse(why, "schedule.rule must be text without spaces around it");
        }
    }

    if (std::string bad = s.problem(issued); !bad.empty())
    {
        return refuse(why, "schedule: " + bad);
    }

    *out = std::move(s);
    return true;
}

Json TaskSchedule::toJson(const TaskSchedule& s)
{
    const auto kind = std::find_if(std::begin(kKinds), std::end(kKinds),
                                   [&](const auto& k)
                                   {
                                       return s.kind == k.first;
                                   });
    Json o = Json().set("name", s.name).set("kind", kind->second);

    if (s.kind != Kind::Once)
    {
        o.set("until", base::Time::toIso(s.until));
    }

    if (s.kind == Kind::Every)
    {
        return o.set("minutes", s.everyMinutes);
    }

    o.set("window_minutes", s.windowMinutes);

    if (s.kind == Kind::Rule)
    {
        return o.set("rule", s.rule.text()).set("from", RuleTimes::writeDay(s.rule.start()));
    }

    if (s.kind == Kind::Once)
    {
        return o.set("at", Written::day(s.date) + "T" + Written::clock(s.date.minuteOfDay()));
    }

    o.set("at", Written::clock(s.atMinute));
    Json days = Json::Array{};

    for (const int d : s.days)
    {
        days.push(kDays[std::size_t(d - 1)]);
    }

    if (!s.days.empty())
    {
        o.set("days", std::move(days));
    }

    return o;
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

// The candidates are turned into moments before one is picked: where the clock changes, the order on the wall is not the order in time.
std::optional<TimePoint> TaskSchedule::ruleSlot(TimePoint now, TimePoint issued) const
{
    std::optional<TimePoint> found;

    for (int d = -2; d <= 1; ++d)
    {
        for (const TimePoint start : rule.startsOn(RuleTimes::dayOf(now) + std::chrono::days(d)))
        {
            if (counts(start, issued) && start <= now && now < start + minutes(windowMinutes) &&
                (!found || start > *found))
            {
                found = start;
            }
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

        const bool later = found.has_value(); // one more day than needed: the clock may change at midnight

        for (const TimePoint start : rule.startsOn(day))
        {
            if (start > now && counts(start, issued) && (!found || start < *found))
            {
                found = start;
            }
        }

        if (later)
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
        const bool day = everyMinutes % 1440 == 0, hour = everyMinutes % 60 == 0;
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

std::string TaskRun::id(std::string_view task, TimePoint slot)
{
    std::string at = base::Time::toIso(slot);
    std::erase_if(at,
                  [](char c)
                  {
                      return c == '-' || c == ':';
                  });
    return std::string(task) + "." + at;
}

std::string TaskRun::taskOf(std::string_view id)
{
    constexpr std::size_t kSlot = 17; // ".20261231T030000Z"

    if (id.size() <= kSlot)
    {
        return {};
    }

    const std::string_view tail = id.substr(id.size() - kSlot);
    for (std::size_t i = 0; i < kSlot; ++i)
    {
        const char c = tail[i];
        const bool ok = i == 0 ? c == '.' : i == 9 ? c == 'T' : i == 16 ? c == 'Z' : c >= '0' && c <= '9';
        if (!ok)
        {
            return {};
        }
    }

    return std::string(id.substr(0, id.size() - kSlot));
}

} // namespace updraft::fleet
