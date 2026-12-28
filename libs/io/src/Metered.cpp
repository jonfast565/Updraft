#include "updraft/io/Metered.h"

#include "PathMonitor.h"

#ifdef __APPLE__
#include <Network/Network.h>
#include <dispatch/dispatch.h>
#include <atomic>
#endif
#if !(defined(__APPLE__)) && (defined(_WIN32))
#include <windows.h>
#include <netlistmgr.h>
#endif
#if !(defined(__APPLE__)) && !(defined(_WIN32)) && (defined(UPDRAFT_HAVE_SDBUS))
#include <systemd/sd-bus.h>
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

#ifdef __APPLE__
Metered::State Metered::state()
{
    static PathMonitor monitor;

    return monitor.state();
}

#endif
#if !(defined(__APPLE__)) && (defined(_WIN32))
// Untested: INetworkCostManager on a COM apartment of this call's own.
Metered::State Metered::state()
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool mine = SUCCEEDED(init); // RPC_E_CHANGED_MODE: the thread has COM already, use it
    State state = State::Unknown;

    INetworkCostManager* mgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_INetworkCostManager,
                                   reinterpret_cast<void**>(&mgr))))
    {
        DWORD cost = 0;
        if (SUCCEEDED(mgr->GetCost(&cost, nullptr)))
        {
            state = fromWindowsCost(cost);
        }

        mgr->Release();
    }

    if (mine)
    {
        CoUninitialize();
    }

    return state;
}

#endif
#if !(defined(__APPLE__)) && !(defined(_WIN32)) && (defined(UPDRAFT_HAVE_SDBUS))
// Untested: NetworkManager's own summary of the default connection, one property read on the system bus.
Metered::State Metered::state()
{
    sd_bus* bus = nullptr;

    if (sd_bus_open_system(&bus) < 0)
    {
        return State::Unknown;
    }

    sd_bus_error err = SD_BUS_ERROR_NULL;
    uint32_t v = 0;
    const int result =
        sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager",
                                    "org.freedesktop.NetworkManager", "Metered", &err, 'u', &v);

    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return result < 0 ? State::Unknown : fromNetworkManager(v);
}

#endif
#if !(defined(__APPLE__)) && !(defined(_WIN32)) && !(defined(UPDRAFT_HAVE_SDBUS))
Metered::State Metered::state()
{
    return State::Unknown;
}

#endif

} // namespace updraft::io
