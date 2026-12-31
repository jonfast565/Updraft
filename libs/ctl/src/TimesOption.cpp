#include "TimesOption.h"

#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <array>

using namespace updraft;
using base::Json;
using fleet::TaskSchedule;

namespace
{

constexpr std::array<const char*, 6> kTimes{ "at", "on", "every", "when", "from", "catch-up" };

}

void TimesOption::add(base::CommandLine* p)
{
    p->add(
         {
             "at", "time",
             "push run-script: run it by itself at this time of the machine's day (03:00, with --until, its last day), or once (2026-12-31T03:00)",
             ""
         })
        .add({ "on", "days", "push run-script with --at: only on these days (mon,wed,fri)", "" })
        .add(
        {
            "every", "minutes",
            "push run-script: run it by itself every so many minutes (15 to 10080), with --until, its last day", ""
        })
        .add(
            {
                "when", "rule",
                "push run-script: run it by itself on days in words, with their times (\"every other Friday at 09:00\", \"the last business day at 6pm\"), with --until, its last day",
                ""
            })
        .add(
            {
                "from", "date",
                "push run-script with --when: the date that \"every other\" and \"every 3 months\" count from (default today)",
                ""
            })
        .add(
            {
                "catch-up", "minutes",
                "push run-script with --at or --when: a machine that was off then still runs it this long after (default 120)",
                ""
            });
}

bool TimesOption::wanted(const base::CommandLine& p)
{
    const auto isSet = [&](const char* o)
    {
        return p.isSet(o);
    };

    return std::ranges::any_of(kTimes, isSet);
}

const char* TimesOption::conflict(const base::CommandLine& line)
{
    const bool words = line.isSet("when");

    if (int(line.isSet("at")) + int(line.isSet("every")) + int(words) != 1)
    {
        return "say when it runs with one of --at, --every and --when";
    }

    if (line.isSet("from") && !words)
    {
        return "--from goes with --when";
    }

    if (words && line.isSet("on"))
    {
        return "--on goes with --at: --when names its days itself";
    }

    const bool once = base::Text::contains(line.value("at"), "T");

    if (once && (line.isSet("on") || line.isSet("until")))
    {
        return "a script that runs once has no --on and no --until";
    }

    if (!once && !line.isSet("until"))
    {
        return "--until DATE is needed: nothing that was approved runs for ever";
    }

    if (line.isSet("every") && (line.isSet("on") || line.isSet("catch-up")))
    {
        return "--on goes with --at, and --catch-up with --at or --when";
    }

    return "";
}

Json TimesOption::listOf(const std::string& text)
{
    Json list = Json::Array{};

    for (const std::string& one : base::Text::split(text, ','))
    {
        list.push(one);
    }

    return list;
}

Json TimesOption::toJson(const base::CommandLine& line, base::TimePoint now)
{
    const bool words = line.isSet("when");
    const std::string at = line.value("at");
    const bool once = base::Text::contains(at, "T");
    Json json = Json()
                    .set("name", line.value("name"))
                    .set("kind", line.isSet("every") ? "every"
                                 : words             ? "rule"
                                 : once              ? "once"
                                                     : "daily");

    const auto number = [&](const char* option, const char* key)
    {
        std::int64_t given = 0;
        if (line.isSet(option))
        {
            json.set(key, base::Text::toInt64(line.value(option), &given) ? given : -1);
        }
    };

    if (line.isSet("at"))
    {
        json.set("at", at);
    }

    if (words)
    {
        json.set("rule", line.value("when"))
            .set("from",
                 line.isSet("from") ? line.value("from") : fleet::RuleTimes::writeDay(fleet::RuleTimes::dayOf(now)));
    }

    number("every", "minutes");
    number("catch-up", "window_minutes");

    if (line.isSet("on"))
    {
        json.set("days", listOf(line.value("on")));
    }

    return json;
}

std::optional<TaskSchedule> TimesOption::read(const base::CommandLine& line, base::TimePoint now, std::string* why)
{
    if (const std::string problem = conflict(line); !problem.empty())
    {
        *why = problem;

        return std::nullopt;
    }

    Json json = toJson(line, now);

    if (line.isSet("until"))
    {
        // that day is still in
        const auto day =
            line.value("until").size() == 10 ? base::LocalTime::parse(line.value("until") + "T00:00") : std::nullopt;

        if (!day)
        {
            *why = "--until must be a date like 2027-01-31";

            return std::nullopt;
        }

        json.set("until", base::Time::toIso(
                              base::LocalTime::toUtc(base::LocalTime::addDays(base::LocalTime::fromUtc(*day), 1))));
    }

    TaskSchedule schedule;

    if (!TaskSchedule::read(json, now, &schedule, why))
    {
        return std::nullopt;
    }

    return schedule;
}

std::string TimesOption::nextRuns(const TaskSchedule& s, base::TimePoint issued, std::size_t most)
{
    std::string out;

    for (const auto at : s.upcoming(issued, issued, most))
    {
        out += "  " + base::LocalTime::text(at) + "\n";
    }

    return out;
}
