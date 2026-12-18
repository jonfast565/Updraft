#include "updraft/core/Progress.h"

#include <QElapsedTimer>

#include <cstdio>
#ifdef Q_OS_WIN
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cmath>

namespace updraft {

namespace {
ProgressClock::Now steadyNow()
{
    return [] {
        static QElapsedTimer t = [] { QElapsedTimer e; e.start(); return e; }();
        return t.elapsed();
    };
}
// Width of the terminal stderr goes to (0 = unknown): a line wider than it wraps, and \r then redraws only the
// wrapped part, leaving a trail of lines.
int terminalColumns()
{
#ifdef Q_OS_WIN
    CONSOLE_SCREEN_BUFFER_INFO info;   // untested: Windows was never built
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_ERROR_HANDLE), &info)) return info.srWindow.Right - info.srWindow.Left + 1;
    return 0;
#else
    winsize ws{};
    return ::ioctl(fileno(stderr), TIOCGWINSZ, &ws) == 0 ? ws.ws_col : 0;
#endif
}

constexpr qint64 kMinElapsedMs = 1500;   // before this, or before kMinFraction, an estimate is noise
constexpr double kMinFraction = 0.03;
} // namespace

ProgressClock::ProgressClock(Now now) : m_now(now ? std::move(now) : steadyNow()) { restart(); }

void ProgressClock::restart()
{
    m_start = m_now();
    m_fraction = 0;
    m_total = -1;
}

void ProgressClock::seedTotalSeconds(double s) { m_seed = s > 0 ? s : -1; }

qint64 ProgressClock::elapsedMs() const { return std::max<qint64>(0, m_now() - m_start); }

double ProgressClock::update(double f)
{
    if (!std::isfinite(f)) return m_fraction;
    m_fraction = std::max(m_fraction, std::clamp(f, 0.0, 1.0));
    const qint64 ms = elapsedMs();
    if (ms >= kMinElapsedMs && m_fraction >= kMinFraction) {
        // the average rate over the whole run: steady through bursts, and a stall raises it as it should
        double total = (ms / 1000.0) / m_fraction;
        if (m_seed > 0) total = m_fraction * total + (1 - m_fraction) * m_seed;   // trust the seed less as we go
        m_total = total;
    }
    return m_fraction;
}

double ProgressClock::remainingSeconds() const
{
    if (m_fraction >= 1) return 0;
    const double elapsed = elapsedMs() / 1000.0;
    double total = m_total;
    if (total < 0 && m_seed > 0) total = m_seed < elapsed ? -1 : m_seed;   // already slower than earlier runs: no guess
    if (total < 0) return -1;
    return std::max(0.0, total - elapsed);
}

QString ProgressClock::timeText() const
{
    const QString elapsed = QStringLiteral("%1 elapsed").arg(formatDuration(elapsedMs() / 1000.0));
    if (m_fraction >= 1) return elapsed;
    const double left = remainingSeconds();
    if (left < 0) return elapsed;
    if (left < 1) return m_fraction >= 0.9 ? elapsed + QStringLiteral(" · almost done") : elapsed;   // not at 60% on a guess
    return elapsed + QStringLiteral(" · about %1 left").arg(formatDuration(left));
}

ProgressThrottle::ProgressThrottle(int intervalMs, ProgressClock::Now now)
    : m_interval(intervalMs), m_now(now ? std::move(now) : steadyNow())
{
}

bool ProgressThrottle::due(bool force)
{
    const qint64 t = m_now();
    if (!force && m_last >= 0 && t - m_last < m_interval) return false;
    m_last = t;
    return true;
}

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

ConsoleProgress::Mode ConsoleProgress::autoMode()
{
    const QString env = qEnvironmentVariable("UPDRAFT_PROGRESS").toLower();
    if (env == u"off" || env == u"0") return Mode::Off;
    if (env == u"lines") return Mode::Lines;
#ifdef Q_OS_WIN
    const bool tty = _isatty(_fileno(stderr)) != 0;
#else
    const bool tty = ::isatty(fileno(stderr)) != 0;
#endif
    return tty || env == u"bar" ? Mode::Redraw : Mode::Off;
}

ConsoleProgress::ConsoleProgress(Mode mode, ProgressClock::Now now) : m_mode(mode), m_clock(now), m_throttle(100, now) {}

ConsoleProgress::~ConsoleProgress()
{
    if (m_open) std::fputc('\n', stderr);
}

QString ConsoleProgress::render(double f, const QString &stage) const
{
    QString s = textProgressBar(f, 24) + QStringLiteral("  ") + m_clock.timeText();
    if (!stage.isEmpty()) s += QStringLiteral("  ") + stage;
    int width = qEnvironmentVariableIntValue("COLUMNS");
    if (width <= 0) width = terminalColumns();
    if (width < 40) width = 80;
    if (s.size() > width - 1) s = s.left(width - 2) + QChar(u'…');
    return s;
}

void ConsoleProgress::emitLine(const QString &s, bool redraw)
{
    m_last = s;
    const QByteArray b = s.toLocal8Bit();
    if (redraw) {
        // back to the start and pad over what was there: no escape codes, so every console (Windows too) shows it
        const QByteArray pad(std::max<qsizetype>(0, m_drawn - s.size()), ' ');
        std::fputc('\r', stderr);
        std::fwrite(b.constData(), 1, size_t(b.size()), stderr);
        std::fwrite(pad.constData(), 1, size_t(pad.size()), stderr);
        m_drawn = s.size();
        m_open = true;
    } else {
        std::fwrite(b.constData(), 1, size_t(b.size()), stderr);
        std::fputc('\n', stderr);
    }
    std::fflush(stderr);
}

void ConsoleProgress::update(double fraction, const QString &stage)
{
    if (m_finished) return;
    const double f = m_clock.update(fraction);
    const bool newStage = !stage.isEmpty() && stage != m_stage;
    if (!stage.isEmpty()) m_stage = stage;
    if (m_mode == Mode::Redraw) {
        if (m_throttle.due(newStage)) emitLine(render(f, m_stage), true);
        else m_last = render(f, m_stage);
    } else if (m_mode == Mode::Lines) {
        const int decile = int(f * 10);
        if (decile != m_lastDecile || newStage) {
            m_lastDecile = decile;
            emitLine(render(f, m_stage), false);
        }
    } else {
        m_last = render(f, m_stage);
    }
}

void ConsoleProgress::note(const QString &line)
{
    const QByteArray b = line.toLocal8Bit();
    if (m_open) {
        std::fputc('\r', stderr);
        const QByteArray blank(m_drawn, ' ');
        std::fwrite(blank.constData(), 1, size_t(blank.size()), stderr);
        std::fputc('\r', stderr);
        std::fflush(stderr);
    }
    std::fwrite(b.constData(), 1, size_t(b.size()), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    if (m_open && !m_last.isEmpty()) {
        const QByteArray l = m_last.toLocal8Bit();
        std::fwrite(l.constData(), 1, size_t(l.size()), stderr);
        std::fflush(stderr);
    }
}

void ConsoleProgress::finish()
{
    if (m_finished) return;
    m_clock.update(1.0);
    const QString s = render(1.0, m_stage);
    if (m_mode == Mode::Redraw) { emitLine(s, true); std::fputc('\n', stderr); m_open = false; }
    else if (m_mode == Mode::Lines && m_lastDecile != 10) emitLine(s, false);
    else m_last = s;
    m_finished = true;
}

} // namespace updraft
