// base::LocalTime across daylight-saving changes. The zone is set before anything reads it, so this is its own program.
#include "updraft/base/LocalTime.h"

#include <QtTest>

#include <cstdlib>
#include <ctime>

using namespace updraft::base;

class TstBaseLocalTime : public QObject {
    Q_OBJECT
    static TimePoint utc(const char *iso) { return *Time::parseIso(iso); }

private slots:
    void plainConversions()
    {
        // winter: CET = UTC+1, summer: CEST = UTC+2
        QCOMPARE(LocalTime::toUtc({2026, 12, 20, 2, 0, 0}), utc("2026-12-20T01:00:00Z"));
        QCOMPARE(LocalTime::toUtc({2026, 7, 1, 12, 0, 0}), utc("2026-07-01T10:00:00Z"));
        QCOMPARE(LocalTime::fromUtc(utc("2026-07-01T10:00:00Z")), (LocalDateTime{2026, 7, 1, 12, 0, 0}));
        QCOMPARE((LocalDateTime{2026, 12, 20}.weekday()), 7);   // a Sunday
        QCOMPARE((LocalDateTime{2026, 12, 21}.weekday()), 1);
        QCOMPARE(LocalTime::addDays({2026, 12, 31, 3, 0, 0}, 1), (LocalDateTime{2027, 1, 1, 3, 0, 0}));
    }
    void gapMovesForward()
    {
        const LocalDateTime gap{2026, 3, 29, 2, 30, 0};
        QVERIFY(!LocalTime::exists(gap));
        const TimePoint t = LocalTime::toUtc(gap);
        QVERIFY(t >= LocalTime::toUtc({2026, 3, 29, 3, 0, 0}) && t <= LocalTime::toUtc({2026, 3, 29, 3, 30, 0}));
    }
    void repeatedHourIsTheFirst()
    {
        const LocalDateTime twice{2026, 10, 25, 2, 30, 0};
        QVERIFY(LocalTime::exists(twice));
        QCOMPARE(LocalTime::toUtc(twice), utc("2026-10-25T00:30:00Z"));   // 02:30 CEST, not 02:30 CET
    }
    void parse()
    {
        QCOMPARE(*LocalTime::parse("2026-12-20T02:00"), utc("2026-12-20T01:00:00Z"));
        QCOMPARE(*LocalTime::parse("2026-12-20 02:00:30+01:00"), utc("2026-12-20T01:00:30Z"));
        QCOMPARE(*LocalTime::parse("2026-12-20T02:00:00Z"), utc("2026-12-20T02:00:00Z"));
        QCOMPARE(*LocalTime::parse("2026-12-20T02:00+0100"), utc("2026-12-20T01:00:00Z"));
        for (const char *bad : {"20 December", "2026-12-20", "2026-12-20T25:00", "2026-02-30T01:00", "2026-12-20T02:00Zx", "soon"})
            QVERIFY2(!LocalTime::parse(bad), bad);
    }
};

int main(int argc, char **argv)
{
    setenv("TZ", "Europe/Berlin", 1);
    tzset();
    TstBaseLocalTime t;
    return QTest::qExec(&t, argc, argv);
}
#include "tst_base_localtime.moc"
