#include "support/Env.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/ConsoleProgress.h"
#include "updraft/base/ProgressClock.h"
#include "updraft/base/ProgressText.h"
#include "updraft/base/ProgressThrottle.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>

using namespace updraft;

namespace old
{

std::string formatDuration(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0)
    {
        return std::string("--:--");
    }

    const std::int64_t result = std::int64_t(std::llround(seconds));

    if (result < 3600)
    {
        return ::updraft::base::Text::qtArg(
            ::updraft::base::Text::qtArg(std::string("%1:%2"), std::to_string(result / 60)),
            ::updraft::test::TextOps::formatNumber(result % 60, 2, 10, '0'));
    }

    return ::updraft::base::Text::qtArg(
        ::updraft::base::Text::qtArg(
            ::updraft::base::Text::qtArg(std::string("%1:%2:%3"), std::to_string(result / 3600)),
            ::updraft::test::TextOps::formatNumber((result % 3600) / 60, 2, 10, '0')),
        ::updraft::test::TextOps::formatNumber(result % 60, 2, 10, '0'));
}

std::string textProgressBar(double f, int width)
{
    f = std::isfinite(f) ? std::clamp(f, 0.0, 1.0) : 0.0;
    width = std::max(1, width);

    const int filled = int(std::floor(f * width));

    return ::updraft::base::Text::qtArg(
        ::updraft::test::TextOps::args(std::string("[%1%2] %3%"),
                                       { std::string(filled, '#'), std::string(width - filled, '.') }),
        ::updraft::test::TextOps::formatNumber(int(std::floor(f * 100)), 3));
}

} // namespace old

class TstProgress
{
    std::int64_t now = 0;

    ::updraft::base::ProgressClock::Now clock()
    {
        return [this]
        {
            return now;
        };
    }

public:
    // The std formatting replaced QString::arg; the old code is kept above as the reference.
    void formattingMatchesTheQtCode()
    {
        const double secs[] =
        {
            -1, 0, 0.4, 0.5, 1.5, 59.5, 60, 61, 599.6, 3599.4, 3599.5, 3600, 3661, 86399, 360000,
            std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()
        };

        for (double v : secs)
        {
            UPDRAFT_COMPARE(::updraft::base::ProgressText::duration(v), old::formatDuration(v));
        }

        const double fr[] =
        {
            -0.5, 0, 0.001, 0.05, 0.099, 0.1, 0.333, 0.5, 0.999, 1, 2, std::numeric_limits<double>::quiet_NaN()
        };

        for (double f : fr)
        {
            for (int w : { -3, 0, 1, 7, 20, 24, 30 })
            {
                UPDRAFT_COMPARE(::updraft::base::ProgressText::bar(f, w), old::textProgressBar(f, w));
            }
        }
    }

    // Eliding counts UTF-16 units, as QString did: a stage in Greek or with an emoji is cut at the same place.
    void elidesNonAsciiStagesByUtf16Units()
    {
        ::updraft::test::Env::set("COLUMNS", "60");
        now = 0;

        ::updraft::base::ConsoleProgress p(::updraft::base::ConsoleProgress::Mode::Off, clock());
        const std::string stage = std::string("Εγκατάσταση 😀 πακέτου με πολύ μακρύ όνομα που δεν χωράει");

        p.update(0.5, stage);

        const std::string lastText = p.lastText();

        ::updraft::test::Env::unset("COLUMNS"); // before the checks, so a failure here does not narrow the later cases
        UPDRAFT_COMPARE(::updraft::base::Text::utf16Length(lastText), std::size_t(59));
        REQUIRE(lastText.ends_with("…"));
        REQUIRE(::updraft::base::Text::contains(lastText, std::string("Εγκατάσταση")));
    }

    void neverGoesBackwards()
    {
        now = 0;

        ::updraft::base::ProgressClock c(clock());

        UPDRAFT_COMPARE(c.update(0.4), 0.4);
        UPDRAFT_COMPARE(c.update(0.2), 0.4);
        UPDRAFT_COMPARE(c.update(7.0), 1.0);
        UPDRAFT_COMPARE(c.update(std::numeric_limits<double>::quiet_NaN()), 1.0);
    }

    void timeLeftOnlyOnceThereIsSomethingToGoOn()
    {
        now = 0;

        ::updraft::base::ProgressClock c(clock());

        now = 500;
        c.update(0.5); // fast, but too early to say
        UPDRAFT_COMPARE(c.remainingSeconds(), -1.0);
        UPDRAFT_COMPARE(c.timeText(), std::string("0:01 elapsed"));
        now = 10000;
        c.update(0.01); // late, but too little progress... still the 0.5 from before
        REQUIRE(c.remainingSeconds() >= 0);
        now = 0;
        c.restart();
        now = 10000;
        c.update(0.02);
        UPDRAFT_COMPARE(c.remainingSeconds(), -1.0); // 2% is not enough
        now = 20000;
        c.update(0.25); // 20 s for 25%: 80 s in all, 60 s left
        UPDRAFT_COMPARE(c.remainingSeconds(), 60.0);
        UPDRAFT_COMPARE(c.timeText(), std::string("0:20 elapsed · about 1:00 left"));
        now = 40000;
        c.update(0.5); // still 80 s: smoothing keeps it
        UPDRAFT_COMPARE(c.remainingSeconds(), 40.0);
        c.update(1.0);
        UPDRAFT_COMPARE(c.remainingSeconds(), 0.0);
        UPDRAFT_COMPARE(c.timeText(), std::string("0:40 elapsed"));
    }

    void burstsDoNotJumpAndStallsGrow()
    {
        now = 0;

        ::updraft::base::ProgressClock c(clock());

        now = 10000;
        c.update(0.5); // 20 s in all: 10 s left
        UPDRAFT_COMPARE(c.remainingSeconds(), 10.0);
        now = 10200;
        c.update(0.6); // a burst: the estimate barely moves
        REQUIRE(std::abs(c.remainingSeconds() - 6.8) < 0.01);
        now = 30000;
        c.update(0.6); // stalled for 20 s: 50 s in all, 20 s left, never "almost done"
        UPDRAFT_COMPARE(c.remainingSeconds(), 20.0);
    }

    void seedFromEarlierRuns()
    {
        now = 0;

        ::updraft::base::ProgressClock c(clock());

        c.seedTotalSeconds(120);
        now = 1000;
        UPDRAFT_COMPARE(c.remainingSeconds(), 119.0); // no progress yet: the seed alone
        c.update(0.001);
        UPDRAFT_COMPARE(c.timeText(), std::string("0:01 elapsed · about 1:59 left"));
        now = 130000; // slower than the earlier runs and still no progress: say nothing
        UPDRAFT_COMPARE(c.remainingSeconds(), -1.0);
        UPDRAFT_COMPARE(c.timeText(), std::string("2:10 elapsed"));
    }

    void almostDoneOnlyNearTheEnd()
    {
        now = 0;

        ::updraft::base::ProgressClock c(clock());

        c.seedTotalSeconds(2); // earlier runs were quick
        now = 1500;
        c.update(0.6);
        now = 1800; // 0.2 s left by the seed, but only 60% through
        UPDRAFT_COMPARE(c.timeText(), std::string("0:02 elapsed"));
        c.update(0.95);
        UPDRAFT_COMPARE(c.timeText(), std::string("0:02 elapsed · almost done"));
    }

    void throttle()
    {
        now = 0;

        base::ProgressThrottle progressThrottle(200, clock());

        REQUIRE(progressThrottle.due()); // the first one always
        now = 100;
        REQUIRE(!progressThrottle.due());
        REQUIRE(progressThrottle.due(true)); // forced
        now = 250;
        REQUIRE(!progressThrottle.due());
        now = 300;
        REQUIRE(progressThrottle.due());
    }

    void consoleBar()
    {
        now = 0;

        ::updraft::base::ConsoleProgress off(::updraft::base::ConsoleProgress::Mode::Off, clock());

        off.update(0.5, "Installing");
        REQUIRE(off.lastText().starts_with("[############............]  50%  0:00 elapsed  Installing"));
        now = 0;

        ::updraft::base::ConsoleProgress c(::updraft::base::ConsoleProgress::Mode::Off, clock());

        now = 20000;
        c.update(0.25, "Copying files");
        UPDRAFT_COMPARE(c.lastText(),
                        std::string("[######..................]  25%  0:20 elapsed · about 1:00 left  Copying files"));
        c.update(0.1, {}); // keeps the stage and never goes back
        REQUIRE((::updraft::base::Text::contains(c.lastText(), " 25%") && c.lastText().ends_with("Copying files")));
        c.finish();
        REQUIRE(c.lastText().starts_with("[########################] 100%  0:20 elapsed"));
    }

    void formatting()
    {
        UPDRAFT_COMPARE(::updraft::base::ProgressText::duration(0), std::string("0:00"));
        UPDRAFT_COMPARE(::updraft::base::ProgressText::duration(7.4), std::string("0:07"));
        UPDRAFT_COMPARE(::updraft::base::ProgressText::duration(725), std::string("12:05"));
        UPDRAFT_COMPARE(::updraft::base::ProgressText::duration(3723), std::string("1:02:03"));
        UPDRAFT_COMPARE(::updraft::base::ProgressText::duration(-1), std::string("--:--"));
        UPDRAFT_COMPARE(::updraft::base::ProgressText::bar(0, 10), std::string("[..........]   0%"));
        UPDRAFT_COMPARE(::updraft::base::ProgressText::bar(0.456, 10), std::string("[####......]  45%"));
        UPDRAFT_COMPARE(::updraft::base::ProgressText::bar(1, 10), std::string("[##########] 100%"));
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
