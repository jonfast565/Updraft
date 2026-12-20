// Local-time install schedules across daylight-saving changes. The zone is set before Qt starts, so this is its own program.
#include "updraft/model/InstallSchedule.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include "QtPump.h"
#include <QtCore>
#include <QTimeZone>
#include <ctime>

using namespace updraft;

namespace {
base::TimePoint S(const QDateTime &t) { return QtTime::toStd(t); }
QDateTime Q(base::TimePoint t) { return QtTime::fromStd(t); }
base::Json J(const QJsonObject &o) { return QtJson::fromQt(o); }
}

class TstDst : public QObject {
public:
    void zoneIsApplied() { UPDRAFT_COMPARE(QTimeZone::systemTimeZoneId(), QByteArray("Europe/Berlin")); }

    // 2026-03-29: clocks go from 02:00 to 03:00 (no 02:30 exists). 2026-10-25: from 03:00 back to 02:00 (02:30 happens twice).
    void aLocalTimeInTheGapIsNotLost()
    {
        const auto t = InstallSchedule::parseTime("2026-03-29T02:30");
        REQUIRE(t);
        // Qt resolves a missing local time forward: it must not be earlier than the gap and not later than 03:30
        REQUIRE_MESSAGE((Q(*t) >= QDateTime(QDate(2026, 3, 29), QTime(3, 0)) && Q(*t) <= QDateTime(QDate(2026, 3, 29), QTime(3, 30))), qPrintable(Q(*t).toString(Qt::ISODate)));
        InstallSchedule s;
        s.notBefore = *t;
        REQUIRE(!s.allows(S(QDateTime(QDate(2026, 3, 29), QTime(1, 59)))));
        REQUIRE(s.allows(S(QDateTime(QDate(2026, 3, 29), QTime(3, 30)))));
    }
    void anAmbiguousLocalTimeUsesTheFirstOccurrence()
    {
        const auto t = InstallSchedule::parseTime("2026-10-25T02:30");
        REQUIRE(t);
        UPDRAFT_COMPARE(Q(*t).toUTC(), QDateTime(QDate(2026, 10, 25), QTime(0, 30), QTimeZone::UTC));   // 02:30 CEST (UTC+2), not 02:30 CET
    }
    void aWeeklySlotInTheGapStillOpens()
    {
        std::string why;
        const auto s = InstallSchedule::fromJson(J(QJsonObject{{"days", QJsonArray{"sun"}}, {"at", "02:30"}, {"duration_minutes", 60}}), &why);
        REQUIRE_MESSAGE(s, why.c_str());
        const QDateTime sat(QDate(2026, 3, 28), QTime(12, 0));
        const QDateTime next = Q(s->nextAllowed(S(sat)));
        UPDRAFT_COMPARE(next.date(), QDate(2026, 3, 29));
        UPDRAFT_COMPARE(next.time(), QTime(3, 0));   // 02:30 does not exist that day: the first minute that does
        REQUIRE(s->allows(S(next)));
    }
    void aWeeklySlotOnTheRepeatedHourOpensOnce()
    {
        std::string why;
        const auto s = InstallSchedule::fromJson(J(QJsonObject{{"days", QJsonArray{"sun"}}, {"at", "02:30"}, {"duration_minutes", 30}}), &why);
        const QDateTime next = Q(s->nextAllowed(S(QDateTime(QDate(2026, 10, 24), QTime(12, 0)))));
        UPDRAFT_COMPARE(next.date(), QDate(2026, 10, 25));
        REQUIRE(next.isValid());
        // after the slot has passed it is next Sunday, not the repeated hour an hour later
        const QDateTime after = Q(s->nextAllowed(S(QDateTime(QDate(2026, 10, 25), QTime(5, 0)))));
        UPDRAFT_COMPARE(after.date(), QDate(2026, 11, 1));
    }
};

UPDRAFT_CASE(TstDst, zoneIsApplied)
UPDRAFT_CASE(TstDst, aLocalTimeInTheGapIsNotLost)
UPDRAFT_CASE(TstDst, anAmbiguousLocalTimeUsesTheFirstOccurrence)
UPDRAFT_CASE(TstDst, aWeeklySlotInTheGapStillOpens)
UPDRAFT_CASE(TstDst, aWeeklySlotOnTheRepeatedHourOpensOnce)


int main(int argc, char **argv)
{
    qputenv("TZ", "Europe/Berlin");
    tzset();
    QCoreApplication app(argc, argv);
    ::updraft::test::QtPump::install();
    return ::updraft::test::Main::run(argc, argv);
}
