#include "updraft/desk/LocalHold.h"

namespace updraft::desk
{

void LocalHold::set(bool on, Clock::time_point now)
{
    const std::lock_guard lock(m_lock);

    if (!on)
    {
        m_out = false;
        m_until = m_since = {};
        m_escapes = 0;
        return;
    }

    if (m_out)
    {
        return;
    }

    if (!held(now))
    {
        m_since = now;
    }

    m_until = now + kLapse;
}

bool LocalHold::on(Clock::time_point now) const
{
    const std::lock_guard lock(m_lock);

    return held(now);
}

Clock::time_point LocalHold::since() const
{
    const std::lock_guard lock(m_lock);

    return m_since;
}

// The release of a key that was down before goes through, or it would stay down for the programs there.
LocalHold::Answer LocalHold::key(std::uint32_t code, bool escape, bool down, Clock::time_point now)
{
    const std::lock_guard lock(m_lock);

    if (!down)
    {
        return m_swallowed.erase(code) > 0 ? Answer::Swallowed : Answer::Passes;
    }

    if (!held(now))
    {
        m_swallowed.erase(code);
        return Answer::Passes;
    }

    const bool first = m_swallowed.insert(code).second; // not a key that repeats because it is held

    if (!escape)
    {
        m_escapes = 0;
    }

    if (!escape || !first)
    {
        return Answer::Swallowed;
    }

    if (m_escapes == 0 || now - m_firstEscape > kOutWithin)
    {
        m_escapes = 0;
        m_firstEscape = now;
    }

    if (++m_escapes < kOutPresses)
    {
        return Answer::Swallowed;
    }

    m_out = true;
    m_escapes = 0;
    m_until = m_since = {};
    return Answer::Out;
}

} // namespace updraft::desk
