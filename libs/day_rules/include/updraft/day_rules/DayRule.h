// +--------------------------------------------------------------------------------------------------+
// | File:        DayRule.h                                                                           |
// | Description: Days and times in words: "every weekday at 09:00 and 17:00", "the last business day |
// |              at 6pm", "the 7th and 21st, but the 7th and 18th in December, at 03:00".            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/day_rules/Export.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

class MonthDays;

// Days and times in words: "every weekday at 09:00 and 17:00", "the last business day at 6pm", "the 7th and 21st, but
// the 7th and 18th in December, at 03:00". The language for days is that of BasicBudget (services/schedule_rule.h
// there); times of day are added here. docs/schedule-rules.md has the whole grammar, and each of its rules is a
// function of the same name in DayRule.cpp. What the grammar doesn't produce is refused, with the word it stopped at.
class UPDRAFT_DAY_RULES_EXPORT DayRule
{
public:
    using Day = std::chrono::sys_days; // a date on somebody's wall: no time zone
    enum class Kind
    {
        MonthDays,
        NthWeekday,
        BusinessDays,
        Weekly,
        Daily
    };
    enum class Shift
    {
        None,
        Before,
        After,
        Nearest,
        Skip
    };
    static constexpr std::size_t kMaxText = 300; // bytes
    static constexpr int kMostCount = 366;       // of anything: weeks between two, days "later"

    struct Days
    {
        Kind kind = Kind::MonthDays;
        std::vector<int>
            nths; // MonthDays: 1 to 31, 0 = the start date's; the others 1 to 5 or 23; negative counts from the end
        std::uint16_t weekdays = 0; // bit 1 = Monday .. 7; Weekly with none is the start date's
        std::uint16_t months = 0;   // bit 1 = January .. 12: only in these, when any
        int step = 0;               // Weekly: every so many weeks (0: the part's); Daily: every so many days
        std::vector<int> later;     // the same days again so many days later
    };

    struct Part
    {
        std::vector<Days> days;
        std::vector<Days> without;
        std::vector<int> times; // minutes after midnight, ascending, each once
        int everyMonths = 1;
        int everyWeeks = 1;
        std::uint16_t inMonths = 0;
        std::uint16_t exceptMonths = 0;
        Shift shift = Shift::None;
    };

    static DayRule parse(std::string_view text);

    bool valid() const { return m_error.empty() && !m_parts.empty(); }

    const std::string& error() const { return m_error; } // for a person to read, "" = it reads

    const std::vector<Part>& parts() const { return m_parts; }

    bool countsFromStart() const; // "every other", "monthly": another start date gives other days

    // The days of one part from `from` to `to`, ascending, each once, none before `start`.
    std::vector<Day> days(const Part& part, Day start, Day from, Day to) const;

private:
    // The month that "every other month" counts from.
    static std::chrono::year_month firstMonth(const MonthDays& picked, const Part& part, Day start);
    static int monthsLater(const Part& part);                // the farthest a day can be from the month that has it
    static std::optional<Day> shifted(Day day, Shift shift); // off a weekend; nullopt = left out
    static std::vector<Day> daysOf(const MonthDays& picked, const Part& part, std::chrono::year_month month);

    std::vector<Part> m_parts;
    std::string m_error;
};

} // namespace updraft::fleet
