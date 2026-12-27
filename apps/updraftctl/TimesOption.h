// +--------------------------------------------------------------------------------------------------+
// | File:        TimesOption.h                                                                       |
// | Description: When a pushed script runs by itself: --at 03:00 [--on mon,fri] --until 2027-01-31,  |
// |              --every MINUTES --until DATE, or --at 2026-12-31T03:00 for once, or --when "the     |
// |              last business day at 18:00" [--from DATE] --until DATE (docs/schedule-rules.md);    |
// |              with --name, and --catch-up MINUTES for machines that were off.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/TaskSchedule.h"
#include "updraft/fleet/UserMessage.h"

#include <optional>
#include <string>

// When a pushed script runs by itself: --at 03:00 [--on mon,fri] --until 2027-01-31, --every MINUTES --until DATE, or
// --at 2026-12-31T03:00 for once, or --when "the last business day at 18:00" [--from DATE] --until DATE
// (docs/schedule-rules.md); with --name, and --catch-up MINUTES for machines that were off. All in the machines' own
// time.
class TimesOption
{
public:
    static void add(updraft::base::CommandLine* p); // without --until, which PackagesOption has
    static bool wanted(const updraft::base::CommandLine& p);
    // The next runs, one a line, as wall-clock times: every machine goes by its own clock.
    static std::string nextRuns(const updraft::fleet::TaskSchedule& s, updraft::base::TimePoint issued,
                                std::size_t most);
    static std::optional<updraft::fleet::TaskSchedule> read(const updraft::base::CommandLine& line,
                                                            updraft::base::TimePoint now, std::string* why);

private:
    static const char* conflict(const updraft::base::CommandLine& line); // which options don't go together, or ""
    // As TaskSchedule reads it, still without --until.
    static updraft::base::Json toJson(const updraft::base::CommandLine& line, updraft::base::TimePoint now);
    static updraft::base::Json listOf(const std::string& text); // of what is between the commas
};
