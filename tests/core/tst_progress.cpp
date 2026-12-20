#include "updraft/core/Progress.h"

#include "Test.h"
#include <QtCore>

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
    qint64 now = 0;
    ProgressClock::Now clock() { return [this] { return now; }; }

public:
    // The std formatting replaced QString::arg; the old code is kept above as the reference.
    void formattingMatchesTheQtCode()
    {
        const double secs[] = {-1, 0, 0.4, 0.5, 1.5, 59.5, 60, 61, 599.6, 3599.4, 3599.5, 3600, 3661, 86399, 360000, qQNaN(), qInf()};
        for (double v : secs) UPDRAFT_COMPARE(formatDuration(v), old::formatDuration(v));
        const double fr[] = {-0.5, 0, 0.001, 0.05, 0.099, 0.1, 0.333, 0.5, 0.999, 1, 2, qQNaN()};
        for (double f : fr) for (int w : {-3, 0, 1, 7, 20, 24, 30}) UPDRAFT_COMPARE(textProgressBar(f, w), old::textProgressBar(f, w));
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
        UPDRAFT_COMPARE(t.size(), 59);
        REQUIRE(t.endsWith(QChar(u'…')));
        REQUIRE(t.contains(QString::fromUtf8("Εγκατάσταση")));
        qunsetenv("COLUMNS");
    }

    void neverGoesBackwards()
    {
        now = 0;
        ProgressClock c(clock());
        UPDRAFT_COMPARE(c.update(0.4), 0.4);
        UPDRAFT_COMPARE(c.update(0.2), 0.4);
        UPDRAFT_COMPARE(c.update(7.0), 1.0);
        UPDRAFT_COMPARE(c.update(qQNaN()), 1.0);
    }

    void timeLeftOnlyOnceThereIsSomethingToGoOn()
    {
        now = 0;
        ProgressClock c(clock());
        now = 500;
        c.update(0.5);                          // fast, but too early to say
        UPDRAFT_COMPARE(c.remainingSeconds(), -1.0);
        UPDRAFT_COMPARE(c.timeText(), QStringLiteral("0:01 elapsed"));
        now = 10000;
        c.update(0.01);                         // late, but too little progress... still the 0.5 from before
        REQUIRE(c.remainingSeconds() >= 0);
        now = 0; c.restart();
        now = 10000;
        c.update(0.02);
        UPDRAFT_COMPARE(c.remainingSeconds(), -1.0);   // 2% is not enough
        now = 20000;
        c.update(0.25);                         // 20 s for 25%: 80 s in all, 60 s left
        UPDRAFT_COMPARE(c.remainingSeconds(), 60.0);
        UPDRAFT_COMPARE(c.timeText(), QStringLiteral("0:20 elapsed · about 1:00 left"));
        now = 40000;
        c.update(0.5);                          // still 80 s: smoothing keeps it
        UPDRAFT_COMPARE(c.remainingSeconds(), 40.0);
        c.update(1.0);
        UPDRAFT_COMPARE(c.remainingSeconds(), 0.0);
        UPDRAFT_COMPARE(c.timeText(), QStringLiteral("0:40 elapsed"));
    }

    void burstsDoNotJumpAndStallsGrow()
    {
        now = 0;
        ProgressClock c(clock());
        now = 10000; c.update(0.5);             // 20 s in all: 10 s left
        UPDRAFT_COMPARE(c.remainingSeconds(), 10.0);
        now = 10200; c.update(0.6);             // a burst: the estimate barely moves
        REQUIRE(qAbs(c.remainingSeconds() - 6.8) < 0.01);
        now = 30000; c.update(0.6);             // stalled for 20 s: 50 s in all, 20 s left, never "almost done"
        UPDRAFT_COMPARE(c.remainingSeconds(), 20.0);
    }

    void seedFromEarlierRuns()
    {
        now = 0;
        ProgressClock c(clock());
        c.seedTotalSeconds(120);
        now = 1000;
        UPDRAFT_COMPARE(c.remainingSeconds(), 119.0);  // no progress yet: the seed alone
        c.update(0.001);
        UPDRAFT_COMPARE(c.timeText(), QStringLiteral("0:01 elapsed · about 1:59 left"));
        now = 130000;                           // slower than the earlier runs and still no progress: say nothing
        UPDRAFT_COMPARE(c.remainingSeconds(), -1.0);
        UPDRAFT_COMPARE(c.timeText(), QStringLiteral("2:10 elapsed"));
    }

    void almostDoneOnlyNearTheEnd()
    {
        now = 0;
        ProgressClock c(clock());
        c.seedTotalSeconds(2);                  // earlier runs were quick
        now = 1500;
        c.update(0.6);
        now = 1800;                             // 0.2 s left by the seed, but only 60% through
        UPDRAFT_COMPARE(c.timeText(), QStringLiteral("0:02 elapsed"));
        c.update(0.95);
        UPDRAFT_COMPARE(c.timeText(), QStringLiteral("0:02 elapsed · almost done"));
    }

    void throttle()
    {
        now = 0;
        ProgressThrottle t(200, clock());
        REQUIRE(t.due());                        // the first one always
        now = 100;
        REQUIRE(!t.due());
        REQUIRE(t.due(true));                    // forced
        now = 250;
        REQUIRE(!t.due());
        now = 300;
        REQUIRE(t.due());
    }

    void consoleBar()
    {
        now = 0;
        ConsoleProgress off(ConsoleProgress::Mode::Off, clock());
        off.update(0.5, "Installing");
        REQUIRE(off.lastText().startsWith("[############............]  50%  0:00 elapsed  Installing"));
        now = 0;
        ConsoleProgress c(ConsoleProgress::Mode::Off, clock());
        now = 20000;
        c.update(0.25, "Copying files");
        UPDRAFT_COMPARE(c.lastText(), QStringLiteral("[######..................]  25%  0:20 elapsed · about 1:00 left  Copying files"));
        c.update(0.1, {});                              // keeps the stage and never goes back
        REQUIRE((c.lastText().contains(" 25%") && c.lastText().endsWith("Copying files")));
        c.finish();
        REQUIRE(c.lastText().startsWith("[########################] 100%  0:20 elapsed"));
    }

    void formatting()
    {
        UPDRAFT_COMPARE(formatDuration(0), QStringLiteral("0:00"));
        UPDRAFT_COMPARE(formatDuration(7.4), QStringLiteral("0:07"));
        UPDRAFT_COMPARE(formatDuration(725), QStringLiteral("12:05"));
        UPDRAFT_COMPARE(formatDuration(3723), QStringLiteral("1:02:03"));
        UPDRAFT_COMPARE(formatDuration(-1), QStringLiteral("--:--"));
        UPDRAFT_COMPARE(textProgressBar(0, 10), QStringLiteral("[..........]   0%"));
        UPDRAFT_COMPARE(textProgressBar(0.456, 10), QStringLiteral("[####......]  45%"));
        UPDRAFT_COMPARE(textProgressBar(1, 10), QStringLiteral("[##########] 100%"));
    }
};

UPDRAFT_CASE(TstProgress, formattingMatchesTheQtCode)
UPDRAFT_CASE(TstProgress, elidesNonAsciiStagesByUtf16Units)
UPDRAFT_CASE(TstProgress, neverGoesBackwards)
UPDRAFT_CASE(TstProgress, timeLeftOnlyOnceThereIsSomethingToGoOn)
UPDRAFT_CASE(TstProgress, burstsDoNotJumpAndStallsGrow)
UPDRAFT_CASE(TstProgress, seedFromEarlierRuns)
UPDRAFT_CASE(TstProgress, almostDoneOnlyNearTheEnd)
UPDRAFT_CASE(TstProgress, throttle)
UPDRAFT_CASE(TstProgress, consoleBar)
UPDRAFT_CASE(TstProgress, formatting)
