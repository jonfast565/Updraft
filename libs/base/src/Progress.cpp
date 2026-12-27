#include "updraft/base/Progress.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace updraft::base
{

namespace
{

constexpr std::int64_t kMinElapsedMs = 1500; // before this, or before kMinFraction, an estimate is noise
constexpr double kMinFraction = 0.03;

std::string twoDigits(long long v)
{
    return (v < 10 ? "0" : "") + std::to_string(v);
}

void put(std::FILE* f, const std::string& s)
{
    std::fwrite(s.data(), 1, s.size(), f);
}

} // namespace

ProgressClock::Now ProgressClock::steadyNow()
{
    return []
    {
        static const auto start = std::chrono::steady_clock::now();
        return std::int64_t(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    };
}

ProgressClock::ProgressClock(Now now)
    : m_now(now ? std::move(now) : steadyNow())
{
    restart();
}

void ProgressClock::restart()
{
    m_start = m_now();
    m_fraction = 0;
    m_total = -1;
}

void ProgressClock::seedTotalSeconds(double s)
{
    m_seed = s > 0 ? s : -1;
}

std::int64_t ProgressClock::elapsedMs() const
{
    return std::max<std::int64_t>(0, m_now() - m_start);
}

double ProgressClock::update(double f)
{
    if (!std::isfinite(f))
    {
        return m_fraction;
    }

    m_fraction = std::max(m_fraction, std::clamp(f, 0.0, 1.0));

    const std::int64_t ms = elapsedMs();
    if (ms >= kMinElapsedMs && m_fraction >= kMinFraction)
    {
        // the average rate over the whole run: steady through bursts, and a stall raises it as it should
        double total = (double(ms) / 1000.0) / m_fraction;

        if (m_seed > 0)
        {
            total = m_fraction * total + (1 - m_fraction) * m_seed; // trust the seed less as we go
        }

        m_total = total;
    }

    return m_fraction;
}

double ProgressClock::remainingSeconds() const
{
    if (m_fraction >= 1)
    {
        return 0;
    }

    const double elapsed = double(elapsedMs()) / 1000.0;
    double total = m_total;

    if (total < 0 && m_seed > 0)
    {
        total = m_seed < elapsed ? -1 : m_seed; // already slower than earlier runs: no guess
    }

    if (total < 0)
    {
        return -1;
    }

    return std::max(0.0, total - elapsed);
}

std::string ProgressClock::timeText() const
{
    const std::string elapsed = ProgressText::duration(double(elapsedMs()) / 1000.0) + " elapsed";

    if (m_fraction >= 1)
    {
        return elapsed;
    }

    const double left = remainingSeconds();

    if (left < 0)
    {
        return elapsed;
    }

    if (left < 1)
    {
        return m_fraction >= 0.9 ? elapsed + " · almost done" : elapsed; // not at 60% on a guess
    }

    return elapsed + " · about " + ProgressText::duration(left) + " left";
}

ProgressThrottle::ProgressThrottle(int intervalMs, ProgressClock::Now now)
    : m_interval(intervalMs),
      m_now(now ? std::move(now) : ProgressClock::steadyNow())
{}

bool ProgressThrottle::due(bool force)
{
    const std::int64_t t = m_now();

    if (!force && m_last >= 0 && t - m_last < m_interval)
    {
        return false;
    }

    m_last = t;
    return true;
}

std::string ProgressText::duration(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0)
    {
        return "--:--";
    }

    const long long s = std::llround(seconds);

    if (s < 3600)
    {
        return std::to_string(s / 60) + ":" + twoDigits(s % 60);
    }

    return std::to_string(s / 3600) + ":" + twoDigits((s % 3600) / 60) + ":" + twoDigits(s % 60);
}

std::string ProgressText::bar(double f, int width)
{
    f = std::isfinite(f) ? std::clamp(f, 0.0, 1.0) : 0.0;
    width = std::max(1, width);
    const int filled = int(std::floor(f * width));
    std::string pct = std::to_string(int(std::floor(f * 100)));
    pct.insert(0, pct.size() < 3 ? 3 - pct.size() : 0, ' ');
    return "[" + std::string(size_t(filled), '#') + std::string(size_t(width - filled), '.') + "] " + pct + "%";
}

// Width of the terminal stderr goes to (0 = unknown): a line wider than it wraps, and \r then redraws only the
// wrapped part, leaving a trail of lines.
int ConsoleProgress::terminalColumns()
{
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info; // untested: Windows was never built
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_ERROR_HANDLE), &info))
    {
        return info.srWindow.Right - info.srWindow.Left + 1;
    }

    return 0;
#else
    winsize ws{};
    return ::ioctl(fileno(stderr), TIOCGWINSZ, &ws) == 0 ? ws.ws_col : 0;
#endif
}

ConsoleProgress::Mode ConsoleProgress::autoMode()
{
    const char* raw = std::getenv("UPDRAFT_PROGRESS");
    const std::string env = Text::lower(raw ? raw : "");

    if (env == "off" || env == "0")
    {
        return Mode::Off;
    }

    if (env == "lines")
    {
        return Mode::Lines;
    }

#ifdef _WIN32
    const bool tty = _isatty(_fileno(stderr)) != 0;
#else
    const bool tty = ::isatty(fileno(stderr)) != 0;
#endif
    return tty || env == "bar" ? Mode::Redraw : Mode::Off;
}

ConsoleProgress::ConsoleProgress(Mode mode, ProgressClock::Now now)
    : m_mode(mode),
      m_clock(now),
      m_throttle(100, now)
{}

ConsoleProgress::~ConsoleProgress()
{
    if (m_open)
    {
        std::fputc('\n', stderr);
    }
}

std::string ConsoleProgress::render(double f, const std::string& stage) const
{
    std::string s = ProgressText::bar(f, 24) + "  " + m_clock.timeText();

    if (!stage.empty())
    {
        s += "  " + stage;
    }

    const char* cols = std::getenv("COLUMNS");
    int width = cols ? std::atoi(cols) : 0;

    if (width <= 0)
    {
        width = terminalColumns();
    }

    if (width < 40)
    {
        width = 80;
    }

    const std::u16string u = Text::toUtf16(s);
    if (u.size() > size_t(width - 1))
    {
        s = Text::fromUtf16(std::u16string_view(u).substr(0, size_t(width - 2))) + "…";
    }

    return s;
}

void ConsoleProgress::emitLine(const std::string& s, bool redraw)
{
    m_last = s;

    if (redraw)
    {
        // back to the start and pad over what was there: no escape codes, so every console (Windows too) shows it
        const std::size_t len = Text::utf16Length(s);
        std::fputc('\r', stderr);
        put(stderr, s);
        put(stderr, std::string(m_drawn > len ? m_drawn - len : 0, ' '));
        m_drawn = len;
        m_open = true;
    }
    else
    {
        put(stderr, s);
        std::fputc('\n', stderr);
    }

    std::fflush(stderr);
}

void ConsoleProgress::update(double fraction, const std::string& stage)
{
    if (m_finished)
    {
        return;
    }

    const double f = m_clock.update(fraction);
    const bool newStage = !stage.empty() && stage != m_stage;

    if (!stage.empty())
    {
        m_stage = stage;
    }

    if (m_mode == Mode::Redraw)
    {
        if (m_throttle.due(newStage))
        {
            emitLine(render(f, m_stage), true);
        }
        else
        {
            m_last = render(f, m_stage);
        }
    }
    else if (m_mode == Mode::Lines)
    {
        const int decile = int(f * 10);
        if (decile != m_lastDecile || newStage)
        {
            m_lastDecile = decile;
            emitLine(render(f, m_stage), false);
        }
    }
    else
    {
        m_last = render(f, m_stage);
    }
}

void ConsoleProgress::note(const std::string& line)
{
    if (m_open)
    {
        std::fputc('\r', stderr);
        put(stderr, std::string(m_drawn, ' '));
        std::fputc('\r', stderr);
        std::fflush(stderr);
    }

    put(stdout, line);
    std::fputc('\n', stdout);
    std::fflush(stdout);

    if (m_open && !m_last.empty())
    {
        put(stderr, m_last);
        std::fflush(stderr);
    }
}

void ConsoleProgress::finish()
{
    if (m_finished)
    {
        return;
    }

    m_clock.update(1.0);

    const std::string s = render(1.0, m_stage);
    if (m_mode == Mode::Redraw)
    {
        emitLine(s, true);
        std::fputc('\n', stderr);
        m_open = false;
    }
    else if (m_mode == Mode::Lines && m_lastDecile != 10)
    {
        emitLine(s, false);
    }
    else
    {
        m_last = s;
    }

    m_finished = true;
}

} // namespace updraft::base
