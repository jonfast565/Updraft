// +--------------------------------------------------------------------------------------------------+
// | File:        TaskSchedule.h                                                                      |
// | Description: When a signed script runs again by itself, in the machine's own local time.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/LocalDateTime.h"
#include "updraft/base/Time.h"
#include "updraft/day_rules/RuleTimes.h"
#include "updraft/fleet/Export.h"

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// When a signed script runs again by itself, in the machine's own local time. It travels in the command beside the
// script.
//   {"name":"Clean up","kind":"daily","at":"03:00","days":["mon"],"window_minutes":120,"until":"2027-03-01T00:00:00Z"}
//   {"name":"Clean up","kind":"every","minutes":60,"until":"..."}      counted from when it was issued
//   {"name":"Clean up","kind":"once","at":"2026-12-31T03:00","window_minutes":120}
//   {"name":"Reports","kind":"rule","rule":"the last business day at
//   18:00","from":"2026-12-26","window_minutes":120,"until":"..."}
// A slot is one moment it is to run. A machine that was off then runs it when it is back, while the slot's window
// lasts; an "every" slot lasts until the next one.
struct UPDRAFT_FLEET_EXPORT TaskSchedule
{
    enum class Kind
    {
        Daily,
        Every,
        Once,
        Rule
    };
    static constexpr std::size_t kMaxName = 60;
    static constexpr int kLeastMinutes = 15;
    static constexpr int kMostMinutes = 7 * 24 * 60;
    static constexpr int kDefaultWindow = 120;
    static constexpr int kMostWindow = 1439;
    static constexpr int kMostDays = 366; // from issued to the last slot: nothing signed runs for ever

    std::string name;
    Kind kind = Kind::Daily;
    int atMinute = 3 * 60;              // Daily: minutes after midnight
    std::set<int> days;                 // Daily: 1 = Monday .. 7 = Sunday, empty = every day
    int everyMinutes = 60;              // Every
    base::LocalDateTime date;           // Once
    int windowMinutes = kDefaultWindow; // Daily, Once, Rule
    RuleTimes rule;                     // Rule: made with this `until`
    base::TimePoint until{};            // all but Once: no slot starts from here on

    static std::string nameProblem(std::string_view name); // for a person to read; "" = fine
    std::string problem(base::TimePoint issued) const;     // of the whole; "" = fine
    static bool read(const base::Json& o, base::TimePoint issued, TaskSchedule* out, std::string* why);
    static base::Json toJson(const TaskSchedule& s);

    // The start of the slot that `now` is in, and of the next one after `now`.
    std::optional<base::TimePoint> slot(base::TimePoint now, base::TimePoint issued) const;
    std::optional<base::TimePoint> next(base::TimePoint now, base::TimePoint issued) const;
    base::TimePoint over() const; // by then no machine, in whatever time zone, has a slot left
    std::vector<base::TimePoint> upcoming(base::TimePoint now, base::TimePoint issued,
                                          std::size_t most) const; // the next ones, ascending
    std::string describe() const; // "Mon, Tue at 03:00", "Every 6 hours", "Once, 2026-12-31 at 03:00"
    friend bool operator==(const TaskSchedule&, const TaskSchedule&) = default;

private:
    // What only that kind has, into this one.
    bool readDaily(const base::Json& o, std::string* why);
    bool readOnce(const base::Json& o, std::string* why);
    bool readRule(const base::Json& o, base::TimePoint issued, std::string* why); // needs `until`
    std::optional<base::TimePoint> ruleSlot(base::TimePoint now, base::TimePoint issued) const;
    std::optional<base::TimePoint> ruleNext(base::TimePoint now, base::TimePoint issued) const;
    std::optional<base::TimePoint> ruleNextOn(RuleTimes::Day day, base::TimePoint now, base::TimePoint issued) const;
    bool counts(base::TimePoint start, base::TimePoint issued) const;
    std::optional<base::TimePoint> startOn(const base::LocalDateTime& day) const;
};

} // namespace updraft::fleet
