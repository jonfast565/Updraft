#pragma once
#include "updraft/core/Export.h"

#include <QString>

#include <functional>

namespace updraft {

// One progress tracker for every place that shows an installation's progress (agent, tray, main window, wizard,
// command-line tools), so they all agree on the fraction, the elapsed time and the time left.
//  - The fraction it reports never goes backwards.
//  - The time left is only given once there is something to go on (some time and some progress). It uses the
//    average rate over the whole run, so bursts do not make it jump and a stall makes it grow. A seed (how long
//    earlier runs took) counts for less and less as real progress comes in.
class UPDRAFT_CORE_EXPORT ProgressClock {
public:
    using Now = std::function<qint64()>;   // milliseconds, monotonic; injectable for tests
    explicit ProgressClock(Now now = {});

    void restart();
    void seedTotalSeconds(double seconds);     // e.g. the median of earlier installs; <= 0 clears it
    double update(double fraction);            // returns the fraction to show
    double fraction() const { return m_fraction; }
    qint64 elapsedMs() const;
    double remainingSeconds() const;           // < 0 while unknown
    QString timeText() const;                  // "0:14 elapsed · about 0:30 left"

private:
    Now m_now;
    qint64 m_start = 0;
    double m_fraction = 0;
    double m_seed = -1;
    double m_total = -1;                       // estimate of the whole run, in seconds
};

// Limits how often progress is passed on (a database write and an IPC broadcast in the agent): at most one update
// per interval, except the first one and forced ones (a new phase, the end).
class UPDRAFT_CORE_EXPORT ProgressThrottle {
public:
    explicit ProgressThrottle(int intervalMs = 200, ProgressClock::Now now = {});
    bool due(bool force = false);
    void reset() { m_last = -1; }

private:
    int m_interval;
    ProgressClock::Now m_now;
    qint64 m_last = -1;
};

// A progress bar for command-line tools, on stderr:
//  - on a terminal it is redrawn in place: [#########.........]  45%  0:14 elapsed · about 0:30 left  Installing…
//  - elsewhere (logs, CI, pipes) it prints nothing, so scripted output does not change; UPDRAFT_PROGRESS=lines
//    prints one line per 10% and per new stage instead, and UPDRAFT_PROGRESS=off turns it off on a terminal too.
class UPDRAFT_CORE_EXPORT ConsoleProgress {
public:
    enum class Mode { Off, Redraw, Lines };
    explicit ConsoleProgress(Mode mode = autoMode(), ProgressClock::Now now = {});
    ~ConsoleProgress();                                   // ends the bar's line
    static Mode autoMode();
    Mode mode() const { return m_mode; }
    void seedTotalSeconds(double s) { m_clock.seedTotalSeconds(s); }
    void update(double fraction, const QString &stage);
    void finish();                                        // draws 100% and ends the line (once)
    // Prints a whole line (to stdout) above the bar, so log output and the bar do not overwrite each other.
    void note(const QString &line);
    QString lastText() const { return m_last; }           // for tests

private:
    QString render(double f, const QString &stage) const;
    void emitLine(const QString &s, bool redraw);
    Mode m_mode;
    ProgressClock m_clock;
    ProgressThrottle m_throttle;
    QString m_stage, m_last;
    int m_lastDecile = -1;
    qsizetype m_drawn = 0;   // characters on the bar's line, to pad over
    bool m_open = false, m_finished = false;
};

UPDRAFT_CORE_EXPORT QString formatDuration(double seconds);                 // 0:07, 12:05, 1:02:03
UPDRAFT_CORE_EXPORT QString textProgressBar(double fraction, int width = 30); // [#########.........]  45%

} // namespace updraft
