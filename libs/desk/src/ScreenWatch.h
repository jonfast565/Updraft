// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenWatch.h                                                                       |
// | Description: Whether the screen is still one that the session may show: not once it is locked or |
// |              its person has gone, unless the session may go on without anybody.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Desktop.h"
#include "updraft/desk/Frame.h"

namespace updraft::desk
{

// Whether the screen is still one that the session may show: not once it is locked or its person has gone, unless the
// session may go on without anybody. Lets go of everything when it isn't the person's desktop that is in front.
class ScreenWatch
{
public:
    ScreenWatch(Desktop& desktop, bool unattended)
        : m_desktop(desktop),
          m_unattended(unattended)
    {}

    void begin(Clock::time_point now) { m_knownAt = now; }

    // Why the session is over; "" = it goes on. `letGo`: the viewer went quiet.
    const char* look(bool letGo, Clock::time_point now);

private:
    const char* lookAlone(SessionState s, bool letGo, Clock::time_point now);

    Desktop& m_desktop;
    bool m_unattended;
    bool m_owesRelease = false; // once the desktop is back
    Clock::time_point m_knownAt{};
};

} // namespace updraft::desk
