// +--------------------------------------------------------------------------------------------------+
// | File:        RuleTimes.h                                                                         |
// | Description: When a schedule in words (DayRule) runs, worked out once.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/day_rules/DayRule.h"
#include "updraft/day_rules/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// When a schedule in words (DayRule) runs, worked out once. What is accepted never depends on the time zone of whoever
// reads it: a machine that is carried to another one has to be able to read its schedules again. So there is a day to
// spare at both ends, and TaskSchedule leaves out what is too early or too late when it looks.
class UPDRAFT_DAY_RULES_EXPORT RuleTimes
{
public:
    using Day = DayRule::Day;
    static constexpr int kMostADay = 12;
    static constexpr int kLeastMinutes = 15; // between two runs
    static constexpr int kMostDaysOff = 366; // the start date from when it was signed

    RuleTimes() = default;
    // `start`: the date that "every other" counts from.
    static RuleTimes make(std::string_view rule, Day start, base::TimePoint issued, base::TimePoint until);

    const std::string& text() const { return m_text; }

    Day start() const { return m_start; }

    const std::string& problem() const { return m_problem; } // "" = fine

    std::string describe() const; // "Every other Friday at 09:00, counted from 2026-12-26"

    std::vector<Day> days() const;                        // ascending, each once
    std::vector<base::TimePoint> startsOn(Day day) const; // by this machine's clock, ascending
    friend bool operator==(const RuleTimes&, const RuleTimes&) = default;

    static std::optional<Day> readDay(std::string_view text); // "2026-12-26"
    static std::string writeDay(Day day);
    static Day dayOf(base::TimePoint t); // the date on this machine's wall

private:
    // small: old computers keep fifty of these schedules
    struct Part
    {
        // days since the start, minutes after midnight
        std::vector<std::uint16_t> days;
        std::vector<std::uint16_t> minutes;
        friend bool operator==(const Part&, const Part&) = default;
    };

    std::vector<int> minutesOn(int offset) const;
    std::string spacing() const;
    // Whether one of a day's times follows the run before it too soon; `before` moves on, in minutes since the start.
    static bool tooClose(int offset, const std::vector<int>& times, std::optional<int>* before);
    std::string m_text;
    std::string m_problem = "Say when it runs";
    Day m_start{};
    bool m_counts = false;
    std::vector<Part> m_parts;
};

} // namespace updraft::fleet
