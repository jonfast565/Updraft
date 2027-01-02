#include "updraft/legacy/Keeper.h"

#include <algorithm>
#include <iterator>

namespace updraft::legacy
{

bool Keeper::opens(bool runs, Mark mark, std::int64_t now)
{
    if (now < m_last) // some systems' clocks start again after weeks
    {
        m_ran = m_ran == kNone ? kNone : now;
        m_gone = m_gone == kNone ? kNone : now;
    }

    m_last = now;

    if (runs)
    {
        saw(now);
        return false;
    }

    m_ran = kNone;

    if (m_gone == kNone)
    {
        m_gone = now;
    }

    if ((m_seen && mark == Mark::None) || now - m_gone < patience(mark))
    {
        return false;
    }

    m_gone = now;
    ++m_tries;
    return true;
}

void Keeper::saw(std::int64_t now)
{
    m_seen = true;
    m_gone = kNone;
    m_ran = m_ran == kNone ? now : m_ran;

    if (now - m_ran >= kSettled)
    {
        m_tries = 0;
    }
}

std::int64_t Keeper::patience(Mark mark) const
{
    static constexpr std::int64_t kPauses[] = { 0, 60, 5 * 60, 15 * 60 };
    const std::int64_t pause = kPauses[std::min<std::size_t>(std::size_t(m_tries), std::size(kPauses) - 1)];

    if (mark == Mark::Replacing)
    {
        return std::max(pause, kReplacing);
    }

    return m_seen ? pause : std::max(pause, kStarting);
}

} // namespace updraft::legacy
