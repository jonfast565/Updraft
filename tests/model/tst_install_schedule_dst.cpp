// Local-time install schedules across daylight-saving changes. The zone is set before Qt starts, so this is its own program.
#include "updraft/model/InstallSchedule.h"

#include <ctime>
#include "Dates.h"
#include "JsonOps.h"
#include "Test.h"
#include "Utility.h"
#include <string>

using namespace updraft;

namespace
{

base::TimePoint S(const ::updraft::test::DateTime& t)
{
    return ::updraft::test::DateTime::toStd(t);
}

::updraft::test::DateTime Q(base::TimePoint t)
{
    return ::updraft::test::DateTime::fromStd(t);
}

base::Json J(const ::updraft::base::Json& o)
{
    return o;
}

}

class TstDst
{
public:
    void zoneIsApplied()
    {
        UPDRAFT_COMPARE(::updraft::test::DateTime::systemTimeZoneId(), std::string("Europe/Berlin"));
    }

    // 2026-03-29: clocks go from 02:00 to 03:00 (no 02:30 exists). 2026-10-25: from 03:00 back to 02:00 (02:30 happens twice).
    void aLocalTimeInTheGapIsNotLost()
    {
        const auto t = InstallSchedule::parseTime("2026-03-29T02:30");
        REQUIRE(t);
        // Qt resolves a missing local time forward: it must not be earlier than the gap and not later than 03:30
        REQUIRE_MESSAGE(
            (Q(*t) >= ::updraft::test::DateTime(::updraft::test::Date(2026, 3, 29), ::updraft::test::Time(3, 0)) &&
             Q(*t) <= ::updraft::test::DateTime(::updraft::test::Date(2026, 3, 29), ::updraft::test::Time(3, 30))),
            (Q(*t).toString(::updraft::test::DateTime::ISODate)).c_str());
        InstallSchedule s;
        s.notBefore = *t;
        REQUIRE(
            !s.allows(S(::updraft::test::DateTime(::updraft::test::Date(2026, 3, 29), ::updraft::test::Time(1, 59)))));
        REQUIRE(
            s.allows(S(::updraft::test::DateTime(::updraft::test::Date(2026, 3, 29), ::updraft::test::Time(3, 30)))));
    }

    void anAmbiguousLocalTimeUsesTheFirstOccurrence()
    {
        const auto t = InstallSchedule::parseTime("2026-10-25T02:30");
        REQUIRE(t);
        UPDRAFT_COMPARE(Q(*t).toUTC(),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 10, 25), ::updraft::test::Time(0, 30),
                                                  ::updraft::test::DateTime::UTC)); // 02:30 CEST (UTC+2), not 02:30 CET
    }

    void aWeeklySlotInTheGapStillOpens()
    {
        std::string why;
        const auto s = InstallSchedule::fromJson(
            J(::updraft::test::JsonOps::object(
            {
                { "days", ::updraft::test::JsonOps::array({ "sun" }) },
                { "at", "02:30" },
                { "duration_minutes", 60 }
            })),
            &why);
        REQUIRE_MESSAGE(s, why.c_str());
        const ::updraft::test::DateTime sat(::updraft::test::Date(2026, 3, 28), ::updraft::test::Time(12, 0));
        const ::updraft::test::DateTime next = Q(s->nextAllowed(S(sat)));
        UPDRAFT_COMPARE(next.date(), ::updraft::test::Date(2026, 3, 29));
        UPDRAFT_COMPARE(next.time(),
                        ::updraft::test::Time(3, 0)); // 02:30 does not exist that day: the first minute that does
        REQUIRE(s->allows(S(next)));
    }

    void aWeeklySlotOnTheRepeatedHourOpensOnce()
    {
        std::string why;
        const auto s = InstallSchedule::fromJson(
            J(::updraft::test::JsonOps::object(
            {
                { "days", ::updraft::test::JsonOps::array({ "sun" }) },
                { "at", "02:30" },
                { "duration_minutes", 30 }
            })),
            &why);
        const ::updraft::test::DateTime next = Q(s->nextAllowed(
            S(::updraft::test::DateTime(::updraft::test::Date(2026, 10, 24), ::updraft::test::Time(12, 0)))));
        UPDRAFT_COMPARE(next.date(), ::updraft::test::Date(2026, 10, 25));
        REQUIRE(next.isValid());
        // after the slot has passed it is next Sunday, not the repeated hour an hour later
        const ::updraft::test::DateTime after = Q(s->nextAllowed(
            S(::updraft::test::DateTime(::updraft::test::Date(2026, 10, 25), ::updraft::test::Time(5, 0)))));
        UPDRAFT_COMPARE(after.date(), ::updraft::test::Date(2026, 11, 1));
    }
};

UPDRAFT_CASE(TstDst, zoneIsApplied)
UPDRAFT_CASE(TstDst, aLocalTimeInTheGapIsNotLost)
UPDRAFT_CASE(TstDst, anAmbiguousLocalTimeUsesTheFirstOccurrence)
UPDRAFT_CASE(TstDst, aWeeklySlotInTheGapStillOpens)
UPDRAFT_CASE(TstDst, aWeeklySlotOnTheRepeatedHourOpensOnce)

int main(int argc, char** argv)
{
    ::updraft::test::Env::set("TZ", "Europe/Berlin");
    tzset();
    return ::updraft::test::Main::run(argc, argv);
}
