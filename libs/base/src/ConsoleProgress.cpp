#include "updraft/base/ConsoleProgress.h"

#include "updraft/base/ProgressClock.h"
#include "updraft/base/ProgressText.h"
#include "updraft/base/Text.h"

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

void ConsoleProgress::put(std::FILE* f, const std::string& s)
{
    std::fwrite(s.data(), 1, s.size(), f);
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
    std::string text = ProgressText::bar(f, 24) + "  " + m_clock.timeText();

    if (!stage.empty())
    {
        text += "  " + stage;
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

    const std::u16string wide = Text::toUtf16(text);
    if (wide.size() > size_t(width - 1))
    {
        text = Text::fromUtf16(std::u16string_view(wide).substr(0, size_t(width - 2))) + "…";
    }

    return text;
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

    const double updated = m_clock.update(fraction);
    const bool newStage = !stage.empty() && stage != m_stage;

    if (!stage.empty())
    {
        m_stage = stage;
    }

    if (m_mode == Mode::Redraw)
    {
        if (m_throttle.due(newStage))
        {
            emitLine(render(updated, m_stage), true);
        }
        else
        {
            m_last = render(updated, m_stage);
        }
    }
    else if (m_mode == Mode::Lines)
    {
        const int decile = int(updated * 10);
        if (decile != m_lastDecile || newStage)
        {
            m_lastDecile = decile;
            emitLine(render(updated, m_stage), false);
        }
    }
    else
    {
        m_last = render(updated, m_stage);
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

    const std::string rendered = render(1.0, m_stage);
    if (m_mode == Mode::Redraw)
    {
        emitLine(rendered, true);
        std::fputc('\n', stderr);
        m_open = false;
    }
    else if (m_mode == Mode::Lines && m_lastDecile != 10)
    {
        emitLine(rendered, false);
    }
    else
    {
        m_last = rendered;
    }

    m_finished = true;
}

} // namespace updraft::base
