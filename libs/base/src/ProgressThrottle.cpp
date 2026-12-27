#include "updraft/base/ProgressThrottle.h"

#include "updraft/base/ProgressClock.h"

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

ProgressThrottle::ProgressThrottle(int intervalMs, ProgressClock::Now now)
    : m_interval(intervalMs),
      m_now(now ? std::move(now) : ProgressClock::steadyNow())
{}

bool ProgressThrottle::due(bool force)
{
    const std::int64_t now = m_now();

    if (!force && m_last >= 0 && now - m_last < m_interval)
    {
        return false;
    }

    m_last = now;
    return true;
}

} // namespace updraft::base
