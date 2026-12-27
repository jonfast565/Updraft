// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleProgress.h                                                                   |
// | Description: A progress bar for command-line tools, on stderr: - on a terminal it is redrawn in  |
// |              place: [#########.........] 45% 0:14 elapsed · about 0:30 left Installing… -        |
// |              elsewhere (logs, CI, pipes) it prints nothing, so scripted output does not change;  |
// |              UPDRAFT_PROGRESS=lines prints one line per 10% and per new stage instead, and       |
// |              UPDRAFT_PROGRESS=off turns it off on a terminal too.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"
#include "updraft/base/ProgressClock.h"
#include "updraft/base/ProgressThrottle.h"

#include <cstdio>
#include <string>

namespace updraft::base
{

// A progress bar for command-line tools, on stderr:
//  - on a terminal it is redrawn in place: [#########.........]  45%  0:14 elapsed · about 0:30 left  Installing…
//  - elsewhere (logs, CI, pipes) it prints nothing, so scripted output does not change; UPDRAFT_PROGRESS=lines
//    prints one line per 10% and per new stage instead, and UPDRAFT_PROGRESS=off turns it off on a terminal too.
// Text is UTF-8; widths are counted in UTF-16 units, as before.
class UPDRAFT_BASE_EXPORT ConsoleProgress
{
public:
    enum class Mode
    {
        Off,
        Redraw,
        Lines
    };
    explicit ConsoleProgress(Mode mode = autoMode(), ProgressClock::Now now = {});
    ~ConsoleProgress(); // ends the bar's line
    ConsoleProgress(const ConsoleProgress&) = delete;
    ConsoleProgress& operator=(const ConsoleProgress&) = delete;
    static Mode autoMode();

    Mode mode() const { return m_mode; }

    void seedTotalSeconds(double s) { m_clock.seedTotalSeconds(s); }

    void update(double fraction, const std::string& stage);
    void finish(); // draws 100% and ends the line (once)
    // Prints a whole line (to stdout) above the bar, so log output and the bar do not overwrite each other.
    void note(const std::string& line);

    const std::string& lastText() const { return m_last; } // for tests

private:
    static void put(std::FILE* f, const std::string& s);

    std::string render(double f, const std::string& stage) const;
    void emitLine(const std::string& s, bool redraw);
    static int terminalColumns();
    Mode m_mode;
    ProgressClock m_clock;
    ProgressThrottle m_throttle;
    std::string m_stage;
    std::string m_last;
    int m_lastDecile = -1;
    std::size_t m_drawn = 0; // UTF-16 units on the bar's line, to pad over
    bool m_open = false;
    bool m_finished = false;
};

} // namespace updraft::base
