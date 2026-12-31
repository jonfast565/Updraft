#include "updraft/io/Metered.h"
#if defined(_WIN32)
#include "system/WindowsMetered.h"
#elif defined(__APPLE__)
#include "PathMonitor.h"
#elif defined(UPDRAFT_HAVE_SDBUS)
#include "system/BusMetered.h"
#endif

namespace updraft::io
{

Metered::State Metered::fromApplePath(bool expensive, bool constrained)
{
    return expensive || constrained ? State::Metered : State::NotMetered;
}

Metered::State Metered::fromWindowsCost(unsigned long flags)
{
    // NLM_CONNECTION_COST_UNKNOWN 0, _UNRESTRICTED 1, _FIXED 2, _VARIABLE 4
    if (flags == 0)
    {
        return State::Unknown;
    }

    return flags & (0x2 | 0x4) ? State::Metered : State::NotMetered;
}

Metered::State Metered::fromNetworkManager(unsigned v)
{
    if (v == 1 || v == 3)
    {
        return State::Metered;
    }

    if (v == 2 || v == 4)
    {
        return State::NotMetered;
    }

    return State::Unknown;
}

Metered::State Metered::state()
{
#if defined(_WIN32)
    return WindowsMetered::state();
#elif defined(__APPLE__)
    static PathMonitor monitor;

    return monitor.state();
#elif defined(UPDRAFT_HAVE_SDBUS)
    return BusMetered::state();
#else
    return State::Unknown;
#endif
}

} // namespace updraft::io
