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
    return std::any_of(kTimes.begin(), kTimes.end(),
                       [&](const char* o)
                       {
                           return p.isSet(o);
                       });
}

std::optional<TaskSchedule> TimesOption::read(const base::CommandLine& p, base::TimePoint now, std::string* why)
{
    const auto refuse = [&](const char* text)
    {
        *why = text;
        return std::nullopt;
    };

    const bool words = p.isSet("when");

    if (int(p.isSet("at")) + int(p.isSet("every")) + int(words) != 1)
    {
        return refuse("say when it runs with one of --at, --every and --when");
    }

    if (p.isSet("from") && !words)
    {
        return refuse("--from goes with --when");
    }

    if (words && p.isSet("on"))
    {
        return refuse("--on goes with --at: --when names its days itself");
    }

    const std::string at = p.value("at");
    const bool once = base::Text::contains(at, "T");

    if (once && (p.isSet("on") || p.isSet("until")))
    {
        return refuse("a script that runs once has no --on and no --until");
    }

    if (!once && !p.isSet("until"))
    {
        return refuse("--until DATE is needed: nothing that was approved runs for ever");
    }

    if (p.isSet("every") && (p.isSet("on") || p.isSet("catch-up")))
    {
        return refuse("--on goes with --at, and --catch-up with --at or --when");
    }

    Json o = Json()
                 .set("name", p.value("name"))
                 .set("kind", p.isSet("every") ? "every"
                              : words          ? "rule"
                              : once           ? "once"
                                               : "daily");
    const auto number = [&](const char* option, const char* key)
    {
        std::int64_t n = 0;
        if (p.isSet(option))
        {
            o.set(key, base::Text::toInt64(p.value(option), &n) ? n : -1);
        }
    };

    if (p.isSet("at"))
    {
        o.set("at", at);
    }

    if (words)
    {
        o.set("rule", p.value("when"))
            .set("from", p.isSet("from") ? p.value("from") : fleet::RuleTimes::writeDay(fleet::RuleTimes::dayOf(now)));
    }

    number("every", "minutes");
    number("catch-up", "window_minutes");

    if (p.isSet("on"))
    {
        Json days = Json::Array{};

        for (const std::string& d : base::Text::split(p.value("on"), ','))
        {
            days.push(d);
        }

        o.set("days", std::move(days));
    }

    if (p.isSet("until"))
    { // that day is still in
        const auto day =
            p.value("until").size() == 10 ? base::LocalTime::parse(p.value("until") + "T00:00") : std::nullopt;

        if (!day)
        {
            return refuse("--until must be a date like 2027-01-31");
        }

        o.set("until",
              base::Time::toIso(base::LocalTime::toUtc(base::LocalTime::addDays(base::LocalTime::fromUtc(*day), 1))));
    }

    TaskSchedule s;

    if (!TaskSchedule::read(o, now, &s, why))
    {
        return std::nullopt;
    }

    return s;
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

void MessageOption::add(base::CommandLine* p)
{
    p->add({ "title", "text", "push message: its title (at most 80 characters)", "" })
        .add({ "text", "text", "push message: what it says (at most 500 characters)", "" })
        .add({ "urgent", "", "push message: a window that stays until somebody closes it", "" });
}

bool MessageOption::read(const base::CommandLine& p, fleet::UserMessage* out, std::string* why)
{
    *out = { p.value("title"), p.value("text"), p.isSet("urgent") };
    *why = fleet::UserMessage::titleProblem(out->title);

    if (!why->empty())
    {
        *why = "--title: " + *why;
        return false;
    }

    *why = fleet::UserMessage::textProblem(out->text);

    if (!why->empty())
    {
        *why = "--text: " + *why;
    }

    return why->empty();
}
