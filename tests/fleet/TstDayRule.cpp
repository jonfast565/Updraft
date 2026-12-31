#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/Test.h"
#include "support/Uuid.h"
#include "updraft/day_rules/DayRule.h"
#include "updraft/day_rules/RuleTimes.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

using namespace updraft;
using namespace updraft::fleet;
using namespace std::chrono;

// Days and times in words. The dates are those BasicBudget's own tests expect of the same language.
class TstDayRule
{
    using Day = DayRule::Day;

    static Day day(int y, unsigned m, unsigned d) { return sys_days(year(y) / month(m) / std::chrono::day(d)); }

    static std::string text(Day d)
    {
        const year_month_day x(d);
        char b[16];

        std::snprintf(b, sizeof b, "%02d-%02u-%02u", int(x.year()) % 100, unsigned(x.month()), unsigned(x.day()));
        return b;
    }

    // "26-12-07 26-12-21 ...": the first `count` days from `start` to the end of 2028. A rule without a time gets one.
    static std::string from(std::string rule, Day start, std::size_t count, Day to = day(2028, 12, 31))
    {
        if (rule.find(" at ") == std::string::npos)
        {
            rule += " at 09:00";
        }

        const DayRule dayRule = DayRule::parse(rule);

        REQUIRE_MESSAGE(dayRule.valid(), rule << ": " << dayRule.error());

        std::vector<Day> all;

        for (const auto& p : dayRule.parts())
        {
            for (const Day d : dayRule.days(p, start, start, to))
            {
                all.push_back(d);
            }
        }

        std::ranges::sort(all);
        all.erase(std::unique(all.begin(), all.end()), all.end());

        std::string out;

        for (std::size_t i = 0; i < std::min(count, all.size()); ++i)
        {
            out += (i ? " " : "") + text(all[i]);
        }

        return out;
    }

    static std::string on(const std::string& rule, std::size_t count)
    {
        return from(rule, day(2026, 12, 1), count);
    } // a Tuesday

    static std::string error(std::string_view rule) { return DayRule::parse(rule).error(); }

    static std::string times(const std::string& rule, std::size_t part = 0)
    {
        const DayRule dayRule = DayRule::parse(rule);

        REQUIRE_MESSAGE(dayRule.valid(), rule << ": " << dayRule.error());

        std::string out;

        for (const int t : dayRule.parts().at(part).times)
        {
            out += (out.empty() ? "" : " ") + std::to_string(t / 60) + ":" + std::to_string(t % 60);
        }

        return out;
    }

    static bool has(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

public:
    void readsPlainEnglish()
    {
        UPDRAFT_COMPARE(on("the 7th and 21st", 4), "26-12-07 26-12-21 27-01-07 27-01-21");
        UPDRAFT_COMPARE(on("the 7th and 21st except December; the 7th and 18th in December", 3),
                        "26-12-07 26-12-18 27-01-07");
        UPDRAFT_COMPARE(on("the first and third Friday", 3), "26-12-04 26-12-18 27-01-01");
        UPDRAFT_COMPARE(on("the last Friday of the month", 2), "26-12-25 27-01-29");
        UPDRAFT_COMPARE(on("the last business day", 2), "26-12-31 27-01-29");
        UPDRAFT_COMPARE(on("the 3rd business day", 2), "26-12-03 27-01-05");
        UPDRAFT_COMPARE(on("the 15th of January, April, July and October", 5),
                        "27-01-15 27-04-15 27-07-15 27-10-15 28-01-15");
        UPDRAFT_COMPARE(on("the 15th of March and the 30th of September", 2), "27-03-15 27-09-30");
        UPDRAFT_COMPARE(on("March 15 and September 30", 2), "27-03-15 27-09-30");
        UPDRAFT_COMPARE(on("every 3 months on the 10th", 3), "26-12-10 27-03-10 27-06-10");
        UPDRAFT_COMPARE(on("quarterly", 2), "26-12-01 27-03-01");
        UPDRAFT_COMPARE(on("the 7th and the last Friday", 2), "26-12-07 26-12-25");
        UPDRAFT_COMPARE(on("every friday except the last friday", 4), "26-12-04 26-12-11 26-12-18 27-01-01");
        UPDRAFT_COMPARE(on("every weekday", 5), "26-12-01 26-12-02 26-12-03 26-12-04 26-12-07");
        UPDRAFT_COMPARE(on("every 3 days", 3), "26-12-01 26-12-04 26-12-07");
        UPDRAFT_COMPARE(on("the second-to-last day", 1), "26-12-30");
        UPDRAFT_COMPARE(on("December 1st and 15th", 3), "26-12-01 26-12-15 27-12-01");
        UPDRAFT_COMPARE(on("the 7th and 21st, but the 7th and 18th in December", 3), "26-12-07 26-12-18 27-01-07");
        UPDRAFT_COMPARE(on("the 7th and 21st but not in December", 1), "27-01-07");
        UPDRAFT_COMPARE(from("the 31st", day(2028, 2, 1), 1), "28-02-29"); // past the month's end is its last day
        UPDRAFT_COMPARE(from("the 30th and 31st", day(2027, 2, 1), 2), "27-02-28 27-03-30");
    }

    void movesOffWeekends() // 1 May 2027 is a Saturday, 1 August a Sunday
    {
        const Day may = day(2027, 4, 15);
        const Day august = day(2027, 7, 15);

        for (const char* before :
        {
            "the 1st, or the Friday before if it falls on a weekend",
            "the 1st, but if that's a weekend the Friday before",
            "the 1st, moving to the previous weekday if it is on a weekend"
        })
        {
            UPDRAFT_COMPARE(from(before, may, 1), "27-04-30");
            UPDRAFT_COMPARE(from(before, august, 1), "27-07-30");
        }

        for (const char* after :
        {
            "the 1st, moved to the next business day if on a weekend",
            "the 1st, or the Monday after if it lands on a Saturday or Sunday"
        })
        {
            UPDRAFT_COMPARE(from(after, august, 1), "27-08-02");
        }

        UPDRAFT_COMPARE(from("the 1st, or the nearest weekday if it falls on a weekend", may, 1), "27-04-30");
        UPDRAFT_COMPARE(from("the 1st, or the nearest weekday if it falls on a weekend", august, 1), "27-08-02");
        UPDRAFT_COMPARE(from("the 1st, skipping weekends", may, 1), "27-06-01");
        UPDRAFT_COMPARE(from("the 1st, or the business day before if on a weekend", day(2027, 12, 1), 2),
                        "27-12-01 27-12-31"); // into the month before
    }

    void countsFromTheStart()
    {
        for (const char* same :
             {
                 "every other Friday", "every fortnight on Friday", "every second Friday", "every two weeks on Friday",
                 "Fridays fortnightly", "fortnightly on Friday", "every 2 weeks on Friday", "fridays every other week"
             })
        {
            UPDRAFT_COMPARE(on(same, 3), "26-12-04 26-12-18 27-01-01");
            CHECK(DayRule::parse(std::string(same) + " at 09:00").countsFromStart());
        }

        UPDRAFT_COMPARE(from("every other Friday", day(2026, 12, 12), 2), "26-12-18 27-01-01");
        UPDRAFT_COMPARE(from("every other month on the 1st", day(2026, 12, 15), 2), "27-01-01 27-03-01");
        UPDRAFT_COMPARE(from("every 3 months on the 10th", day(2026, 12, 15), 2), "27-01-10 27-04-10");
        UPDRAFT_COMPARE(from("every other Monday and Thursday", day(2026, 12, 2), 3), "26-12-03 26-12-14 26-12-17");
        UPDRAFT_COMPARE(on("every six months on the 1st", 2), "26-12-01 27-06-01");

        for (const char* plain :
             { "every weekday at 09:00", "the 7th at 09:00", "the last Friday at 09:00", "every day at 09:00" })
        {
            CHECK_MESSAGE(!DayRule::parse(plain).countsFromStart(), plain);
        }

        for (const char* counted : { "monthly at 09:00", "weekly at 09:00", "every 3 days at 09:00" })
        {
            CHECK_MESSAGE(DayRule::parse(counted).countsFromStart(), counted);
        }
    }

    void addsLaterDays()
    {
        UPDRAFT_COMPARE(on("the 7th and a fortnight later", 4), on("the 7th and 21st", 4));
        UPDRAFT_COMPARE(on("the 7th, a week later and two weeks later", 3), "26-12-07 26-12-14 26-12-21");
        UPDRAFT_COMPARE(on("the first Friday and a fortnight later", 2), "26-12-04 26-12-18");
        UPDRAFT_COMPARE(on("the 1st and the 15th and a fortnight later", 4), "26-12-01 26-12-15 26-12-29 27-01-01");
        UPDRAFT_COMPARE(on("the 20th and a fortnight later", 3), "26-12-20 27-01-03 27-01-20");
        UPDRAFT_COMPARE(on("the 7th and 60 days later", 3), "26-12-07 27-01-07 27-02-05");
        CHECK(has(on("the 7th and a fortnight later, or the Friday before if it falls on a weekend", 8), "27-02-19"));
    }

    void readsTimes()
    {
        UPDRAFT_COMPARE(times("every weekday at 09:00 and 17:00"), "9:0 17:0");
        UPDRAFT_COMPARE(times("every weekday at 5pm, 9 am, noon and midnight"), "0:0 9:0 12:0 17:0");
        UPDRAFT_COMPARE(times("every weekday at 12am & 12:30pm"), "0:0 12:30");
        UPDRAFT_COMPARE(times("every weekday at 09:00 and 9am"), "9:0");
        UPDRAFT_COMPARE(times("Every Friday at 03:00, except in December."), "3:0");
        UPDRAFT_COMPARE(times("the 1st at 6:15pm, or the Friday before if it falls on a weekend"), "18:15");
        UPDRAFT_COMPARE(times("the 1st, or the Friday before if it falls on a weekend, at 23:59"), "23:59");
        UPDRAFT_COMPARE(times("every Friday at 03:00; the 1st at noon", 1), "12:0");
        UPDRAFT_COMPARE(times("the 7th and 21st, but the 7th and 18th in December, at 03:00", 0),
                        "3:0"); // the only time is everybody's
        UPDRAFT_COMPARE(times("every Friday at 03:00 plus the 1st", 1), "3:0");
    }

    void saysWhatIsWrong()
    {
        CHECK(has(error("mid month"), "“mid”"));
        CHECK(error("twice a month").starts_with("Say which days"));
        CHECK(has(error("the 6th friday"), "at most five"));
        CHECK(has(error("the 40th"), "no day 40"));
        CHECK(has(error("the 1st, or if it falls on a weekend"), "where a weekend date goes"));
        CHECK(has(error("every 0 weeks"), "1 or more"));
        CHECK(has(error("the 7th and 0 days later"), "1 or more"));
        CHECK(error("in December").starts_with("Say which days"));
        CHECK(has(error("the 1st, but the 15th"), "which months"));
        CHECK(has(error("every second Monday of the month"), "two things"));
        UPDRAFT_COMPARE(
            error("due on the 7th"),
            "Didn't understand “due”: expected days, like “the 7th and 21st”, or how often, like “every other Friday”.");
        UPDRAFT_COMPARE(
            error("the 7th and fortnight"),
            "Didn't understand “fortnight” after “the 7th and”: expected a day, like “21st” or “the last Friday”, or “a fortnight later”.");
        UPDRAFT_COMPARE(error("the 1st, or the Friday before"),
                        "“the 1st, or the friday before” stops short: expected “if it falls on a weekend”.");
        UPDRAFT_COMPARE(error("the 7th and a fortnight"), "“the 7th and a fortnight” stops short: expected “later”.");
        UPDRAFT_COMPARE(error("the 7th"), "Say at what time, like “at 03:00”.");
        UPDRAFT_COMPARE(error("every weekday at 9"),
                        "Didn't understand “9” after “every weekday at”: expected a time, like “09:00” or “9am”.");
        CHECK(has(error("every weekday at 09:00 and Saturday at 12:00"), "“;”"));
        CHECK(has(error("the 1st at 09:00; the 2nd at 10:00; the 3rd"), "Some of its parts"));

        for (const char* bad :
        {
            "", "   ", "the 7th/21st at 09:00", "the 7th and 3 months later at 09:00", "the 7th the 21st at 09:00",
            "the 1st or 15th at 09:00", "the 31 st at 09:00", "the 7th at 09:00;", "the 7th and at 09:00",
            "every 3 days on Friday at 09:00", "every 2 weeks on the 10th at 09:00", "the 30th business day at 09:00",
            "the 1st, or the Friday before if it falls on Tuesday at 09:00", "every day at 24:00", "every day at 09:60",
            "every day at 13pm", "every day at 0am", "every day at 009:00", "every day at 9:0", "every day at 09:00:00",
            "every day at 09:00 at 10:00", "at 09:00", "every day\nat 09:00", "every day at\t09:00",
            "every day at 09:00\x1b", "every d\xc3\xa4y at 09:00", "every day at 09:00\xff", "every 367 days at 09:00",
            "every 99999999999999999999 days at 09:00", "the 1st and 60 weeks later at 09:00",
            "the 99999999999999999999th at 09:00"
        })
        {
            CHECK_MESSAGE(!error(bad).empty(), bad);
        }

        CHECK(!error("every day at 09:00" + std::string(300, ' ')).empty());
        CHECK(error("every day\xE2\x80\x94"
                    "at 09:00")
                  .empty());
    }

    void readsWhatTheGrammarHas()
    {
        for (const char* good :
             {
                 "the 1st and 15th of every month at 09:00.", "Every Friday; the 1st plus the 15th at 09:00",
                 "the first weekday of jan at 09:00", "every month on the 7th and 21st at 09:00", "monthly at 09:00",
                 "fridays at 09:00", "every other week on Friday at 09:00",
                 "the 1st, but if it falls on the weekend, then the business day after, at 09:00",
                 "2nd to last friday at 09:00", "the next to last day at 09:00",
                 "the last thursday of november at 09:00", "the twenty-first at 09:00", "the thirty first at 09:00",
                 "Tuesdays and thurs at 9:30"
             })
        {
            CHECK_MESSAGE(error(good).empty(), good << ": " << error(good));
        }
    }

    // docs/schedule-rules.md: the first column of its tables, what runs before "Refused" and what doesn't after it.
    void theDocsAreRight()
    {
        std::ifstream in(std::string(UPDRAFT_SOURCE_DIR) + "/docs/schedule-rules.md");

        REQUIRE(in.good());

        const auto now = sys_days(year(2026) / 12 / 1);
        int good = 0;
        int bad = 0;

        bool refused = false;
        for (std::string line; std::getline(in, line);)
        {
            refused = refused || line.starts_with("Refused");

            if (!line.starts_with("| `"))
            {
                continue;
            }

            const std::string rule = line.substr(3, line.find('`', 3) - 3);
            const std::string why = RuleTimes::make(rule, now, now, now + std::chrono::days(366)).problem();

            CHECK_MESSAGE(why.empty() != refused, rule << ": " << why);
            ++(refused ? bad : good);
        }

        CHECK((good >= 20 && bad >= 6));
    }
};

UPDRAFT_CASE(TstDayRule, readsPlainEnglish)
UPDRAFT_CASE(TstDayRule, movesOffWeekends)
UPDRAFT_CASE(TstDayRule, countsFromTheStart)
UPDRAFT_CASE(TstDayRule, addsLaterDays)
UPDRAFT_CASE(TstDayRule, readsTimes)
UPDRAFT_CASE(TstDayRule, saysWhatIsWrong)
UPDRAFT_CASE(TstDayRule, readsWhatTheGrammarHas)
UPDRAFT_CASE(TstDayRule, theDocsAreRight)
