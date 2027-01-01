#include "AnswerLimit.h"

#include <algorithm>

namespace updraft::discover
{

bool AnswerLimit::take(TimePoint now)
{
    const double seconds = m_last == TimePoint{} ? 0 : std::chrono::duration<double>(now - m_last).count();

    m_last = now;
    m_left = std::min(kBurst, m_left + seconds * kPerSecond);

    if (m_left < 1)
    {
        return false;
    }

    m_left -= 1;
    return true;
}

} // namespace updraft::discover
