#include "ScreenWatch.h"

#include <utility>

namespace updraft::desk
{

const char* ScreenWatch::look(bool letGo, Clock::time_point now)
{
    const SessionState s = m_desktop.sessionState();

    if (m_unattended)
    {
        return lookAlone(s, letGo, now);
    }

    const bool back = s == SessionState::Active && std::exchange(m_owesRelease, false);

    if (s == SessionState::Secure)
    {
        m_owesRelease = true; // the system's own prompt: what was held is released behind it
    }

    if (letGo || back || s == SessionState::Secure)
    {
        m_desktop.releaseAll();
    }

    return s == SessionState::Active || s == SessionState::Secure ? "" : "locked";
}

// It is unknown for a moment while somebody signs in or out.
const char* ScreenWatch::lookAlone(SessionState s, bool letGo, Clock::time_point now)
{
    if (letGo)
    {
        m_desktop.releaseAll();
    }

    if (s != SessionState::Unknown)
    {
        m_knownAt = now;
    }

    return now - m_knownAt < std::chrono::seconds(5) ? "" : "session-moved";
}

} // namespace updraft::desk
