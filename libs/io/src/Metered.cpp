#include "updraft/io/Metered.h"

#ifdef __APPLE__
#include <Network/Network.h>
#include <dispatch/dispatch.h>

#include <atomic>
#elif defined(_WIN32)
#include <windows.h>
#include <netlistmgr.h>
#elif defined(UPDRAFT_HAVE_SDBUS)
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
namespace
{

// One path monitor for the process, on its own queue; the newest path's answer is kept.
class PathMonitor
{
public:
    PathMonitor()
        : m_queue(dispatch_queue_create("updraft.metered", DISPATCH_QUEUE_SERIAL)),
          m_monitor(nw_path_monitor_create()),
          m_first(dispatch_semaphore_create(0))
    {
        nw_path_monitor_set_queue(m_monitor, m_queue);
        nw_path_monitor_set_update_handler(m_monitor, ^(nw_path_t path) {
          m_state = Metered::fromApplePath(nw_path_is_expensive(path), nw_path_is_constrained(path));

          if (!m_signalled.exchange(true))
          {
              dispatch_semaphore_signal(m_first);
          }
        });
        nw_path_monitor_start(m_monitor);
    }

    ~PathMonitor()
    {
        nw_path_monitor_cancel(m_monitor);
        nw_release(m_monitor);
        dispatch_release(m_first);
        dispatch_release(m_queue);
    }

    PathMonitor(const PathMonitor&) = delete;
    PathMonitor& operator=(const PathMonitor&) = delete;

    Metered::State state()
    {
        if (!m_signalled)
        {
            dispatch_semaphore_wait(m_first, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)); // the first path
        }

        return m_state;
    }

private:
    dispatch_queue_t m_queue;
    nw_path_monitor_t m_monitor;
    dispatch_semaphore_t m_first;
    std::atomic<bool> m_signalled = false;
    std::atomic<Metered::State> m_state = Metered::State::Unknown;
};

} // namespace

Metered::State Metered::state()
{
    static PathMonitor monitor;
    return monitor.state();
}

#elif defined(_WIN32)
// Untested: INetworkCostManager on a COM apartment of this call's own.
Metered::State Metered::state()
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool mine = SUCCEEDED(init); // RPC_E_CHANGED_MODE: the thread has COM already, use it
    State s = State::Unknown;

    INetworkCostManager* mgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_INetworkCostManager,
                                   reinterpret_cast<void**>(&mgr))))
    {
        DWORD cost = 0;
        if (SUCCEEDED(mgr->GetCost(&cost, nullptr)))
        {
            s = fromWindowsCost(cost);
        }

        mgr->Release();
    }

    if (mine)
    {
        CoUninitialize();
    }

    return s;
}

#elif defined(UPDRAFT_HAVE_SDBUS)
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
    const int r = sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager",
                                              "org.freedesktop.NetworkManager", "Metered", &err, 'u', &v);
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return r < 0 ? State::Unknown : fromNetworkManager(v);
}

#else
Metered::State Metered::state()
{
    return State::Unknown;
}
#endif

} // namespace updraft::io
