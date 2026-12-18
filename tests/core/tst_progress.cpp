#include "updraft/core/Progress.h"

#include <QTest>

#include <algorithm>
#include <cmath>

using namespace updraft;

namespace old {
QString formatDuration(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0) return QStringLiteral("--:--");
    const qint64 s = qint64(std::llround(seconds));
    if (s < 3600) return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2:%3").arg(s / 3600).arg((s % 3600) / 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
}
QString textProgressBar(double f, int width)
{
    f = std::isfinite(f) ? std::clamp(f, 0.0, 1.0) : 0.0;
    width = std::max(1, width);
    const int filled = int(std::floor(f * width));
    return QStringLiteral("[%1%2] %3%").arg(QString(filled, u'#'), QString(width - filled, u'.')).arg(int(std::floor(f * 100)), 3);
}
} // namespace old

class TstProgress : public QObject {
    Q_OBJECT
    qint64 now = 0;
    ProgressClock::Now clock() { return [this] { return now; }; }

private slots:
    // The std formatting replaced QString::arg; the old code is kept above as the reference.
    void formattingMatchesTheQtCode()
    {
        const double secs[] = {-1, 0, 0.4, 0.5, 1.5, 59.5, 60, 61, 599.6, 3599.4, 3599.5, 3600, 3661, 86399, 360000, qQNaN(), qInf()};
        for (double v : secs) QCOMPARE(formatDuration(v), old::formatDuration(v));
        const double fr[] = {-0.5, 0, 0.001, 0.05, 0.099, 0.1, 0.333, 0.5, 0.999, 1, 2, qQNaN()};
        for (double f : fr) for (int w : {-3, 0, 1, 7, 20, 24, 30}) QCOMPARE(textProgressBar(f, w), old::textProgressBar(f, w));
    }

    // Eliding counts UTF-16 units, as QString did: a stage in Greek or with an emoji is cut at the same place.
    void elidesNonAsciiStagesByUtf16Units()
    {
        qputenv("COLUMNS", "60");
        now = 0;
        ConsoleProgress p(ConsoleProgress::Mode::Off, clock());
        const QString stage = QString::fromUtf8("Εγκατάσταση 😀 πακέτου με πολύ μακρύ όνομα που δεν χωράει");
        p.update(0.5, stage);
        const QString t = p.lastText();
        QCOMPARE(t.size(), 59);
        QVERIFY(t.endsWith(QChar(u'…')));
        QVERIFY(t.contains(QString::fromUtf8("Εγκατάσταση")));
        qunsetenv("COLUMNS");
    }

    void neverGoesBackwards()
    {
        now = 0;
        ProgressClock c(clock());
        QCOMPARE(c.update(0.4), 0.4);
        QCOMPARE(c.update(0.2), 0.4);
        QCOMPARE(c.update(7.0), 1.0);
        QCOMPARE(c.update(qQNaN()), 1.0);
    }

    void timeLeftOnlyOnceThereIsSomethingToGoOn()
    {
        now = 0;
        ProgressClock c(clock());
        now = 500;
        c.update(0.5);                          // fast, but too early to say
        QCOMPARE(c.remainingSeconds(), -1.0);
        QCOMPARE(c.timeText(), QStringLiteral("0:01 elapsed"));
        now = 10000;
        c.update(0.01);                         // late, but too little progress... still the 0.5 from before
        QVERIFY(c.remainingSeconds() >= 0);
        now = 0; c.restart();
        now = 10000;
        c.update(0.02);
        QCOMPARE(c.remainingSeconds(), -1.0);   // 2% is not enough
        now = 20000;
        c.update(0.25);                         // 20 s for 25%: 80 s in all, 60 s left
        QCOMPARE(c.remainingSeconds(), 60.0);
        QCOMPARE(c.timeText(), QStringLiteral("0:20 elapsed · about 1:00 left"));
        now = 40000;
        c.update(0.5);                          // still 80 s: smoothing keeps it
        QCOMPARE(c.remainingSeconds(), 40.0);
        c.update(1.0);
        QCOMPARE(c.remainingSeconds(), 0.0);
        QCOMPARE(c.timeText(), QStringLiteral("0:40 elapsed"));
    }

    void burstsDoNotJumpAndStallsGrow()
    {
        now = 0;
        ProgressClock c(clock());
        now = 10000; c.update(0.5);             // 20 s in all: 10 s left
        QCOMPARE(c.remainingSeconds(), 10.0);
        now = 10200; c.update(0.6);             // a burst: the estimate barely moves
        QVERIFY(qAbs(c.remainingSeconds() - 6.8) < 0.01);
        now = 30000; c.update(0.6);             // stalled for 20 s: 50 s in all, 20 s left, never "almost done"
        QCOMPARE(c.remainingSeconds(), 20.0);
    }

    void seedFromEarlierRuns()
    {
        now = 0;
        ProgressClock c(clock());
        c.seedTotalSeconds(120);
        now = 1000;
        QCOMPARE(c.remainingSeconds(), 119.0);  // no progress yet: the seed alone
        c.update(0.001);
        QCOMPARE(c.timeText(), QStringLiteral("0:01 elapsed · about 1:59 left"));
        now = 130000;                           // slower than the earlier runs and still no progress: say nothing
        QCOMPARE(c.remainingSeconds(), -1.0);
        QCOMPARE(c.timeText(), QStringLiteral("2:10 elapsed"));
    }

    void almostDoneOnlyNearTheEnd()
    {
        now = 0;
        ProgressClock c(clock());
        c.seedTotalSeconds(2);                  // earlier runs were quick
        now = 1500;
        c.update(0.6);
        now = 1800;                             // 0.2 s left by the seed, but only 60% through
        QCOMPARE(c.timeText(), QStringLiteral("0:02 elapsed"));
        c.update(0.95);
        QCOMPARE(c.timeText(), QStringLiteral("0:02 elapsed · almost done"));
    }

    void throttle()
    {
        now = 0;
        ProgressThrottle t(200, clock());
        QVERIFY(t.due());                        // the first one always
        now = 100;
        QVERIFY(!t.due());
        QVERIFY(t.due(true));                    // forced
        now = 250;
        QVERIFY(!t.due());
        now = 300;
        QVERIFY(t.due());
    }

    void consoleBar()
    {
        now = 0;
        ConsoleProgress off(ConsoleProgress::Mode::Off, clock());
        off.update(0.5, "Installing");
        QVERIFY(off.lastText().startsWith("[############............]  50%  0:00 elapsed  Installing"));
        now = 0;
        ConsoleProgress c(ConsoleProgress::Mode::Off, clock());
        now = 20000;
        c.update(0.25, "Copying files");
        QCOMPARE(c.lastText(), QStringLiteral("[######..................]  25%  0:20 elapsed · about 1:00 left  Copying files"));
        c.update(0.1, {});                              // keeps the stage and never goes back
        QVERIFY(c.lastText().contains(" 25%") && c.lastText().endsWith("Copying files"));
        c.finish();
        QVERIFY(c.lastText().startsWith("[########################] 100%  0:20 elapsed"));
    }

    void formatting()
    {
        QCOMPARE(formatDuration(0), QStringLiteral("0:00"));
        QCOMPARE(formatDuration(7.4), QStringLiteral("0:07"));
        QCOMPARE(formatDuration(725), QStringLiteral("12:05"));
        QCOMPARE(formatDuration(3723), QStringLiteral("1:02:03"));
        QCOMPARE(formatDuration(-1), QStringLiteral("--:--"));
        QCOMPARE(textProgressBar(0, 10), QStringLiteral("[..........]   0%"));
        QCOMPARE(textProgressBar(0.456, 10), QStringLiteral("[####......]  45%"));
        QCOMPARE(textProgressBar(1, 10), QStringLiteral("[##########] 100%"));
    }
};

QTEST_MAIN(TstProgress)
#include "tst_progress.moc"
