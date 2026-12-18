// Local-time install schedules across daylight-saving changes. The zone is set before Qt starts, so this is its own program.
#include "updraft/model/InstallSchedule.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QTest>
#include <QTimeZone>
#include <ctime>

using namespace updraft;

class TstDst : public QObject {
    Q_OBJECT
private slots:
    void zoneIsApplied() { QCOMPARE(QTimeZone::systemTimeZoneId(), QByteArray("Europe/Berlin")); }

    // 2026-03-29: clocks go from 02:00 to 03:00 (no 02:30 exists). 2026-10-25: from 03:00 back to 02:00 (02:30 happens twice).
    void aLocalTimeInTheGapIsNotLost()
    {
        const auto t = InstallSchedule::parseTime("2026-03-29T02:30");
        QVERIFY(t && t->isValid());
        // Qt resolves a missing local time forward: it must not be earlier than the gap and not later than 03:30
        QVERIFY2(*t >= QDateTime(QDate(2026, 3, 29), QTime(3, 0)) && *t <= QDateTime(QDate(2026, 3, 29), QTime(3, 30)), qPrintable(t->toString(Qt::ISODate)));
        InstallSchedule s;
        s.notBefore = *t;
        QVERIFY(!s.allows(QDateTime(QDate(2026, 3, 29), QTime(1, 59))));
        QVERIFY(s.allows(QDateTime(QDate(2026, 3, 29), QTime(3, 30))));
    }
    void anAmbiguousLocalTimeUsesTheFirstOccurrence()
    {
        const auto t = InstallSchedule::parseTime("2026-10-25T02:30");
        QVERIFY(t && t->isValid());
        QCOMPARE(t->toUTC(), QDateTime(QDate(2026, 10, 25), QTime(0, 30), QTimeZone::UTC));   // 02:30 CEST (UTC+2), not 02:30 CET
    }
    void aWeeklySlotInTheGapStillOpens()
    {
        QString why;
        const auto s = InstallSchedule::fromJson(QJsonObject{{"days", QJsonArray{"sun"}}, {"at", "02:30"}, {"duration_minutes", 60}}, &why);
        QVERIFY2(s, qPrintable(why));
        const QDateTime sat(QDate(2026, 3, 28), QTime(12, 0));
        const QDateTime next = s->nextAllowed(sat);
        QCOMPARE(next.date(), QDate(2026, 3, 29));
        QCOMPARE(next.time(), QTime(3, 0));   // 02:30 does not exist that day: the first minute that does
        QVERIFY(s->allows(next));
    }
    void aWeeklySlotOnTheRepeatedHourOpensOnce()
    {
        QString why;
        const auto s = InstallSchedule::fromJson(QJsonObject{{"days", QJsonArray{"sun"}}, {"at", "02:30"}, {"duration_minutes", 30}}, &why);
        const QDateTime next = s->nextAllowed(QDateTime(QDate(2026, 10, 24), QTime(12, 0)));
        QCOMPARE(next.date(), QDate(2026, 10, 25));
        QVERIFY(next.isValid());
        // after the slot has passed it is next Sunday, not the repeated hour an hour later
        const QDateTime after = s->nextAllowed(QDateTime(QDate(2026, 10, 25), QTime(5, 0)));
        QCOMPARE(after.date(), QDate(2026, 11, 1));
    }
};

int main(int argc, char **argv)
{
    qputenv("TZ", "Europe/Berlin");
    tzset();
    QCoreApplication app(argc, argv);
    TstDst t;
    return QTest::qExec(&t, argc, argv);
}
#include "tst_install_schedule_dst.moc"
