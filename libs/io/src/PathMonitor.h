// +--------------------------------------------------------------------------------------------------+
// | File:        PathMonitor.h                                                                       |
// | Description: One path monitor for the process, on its own queue; the newest path's answer is     |
// |              kept.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Metered.h"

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

#ifdef __APPLE__
// One path monitor for the process, on its own queue; the newest path's answer is kept.
class PathMonitor
{
public:
    PathMonitor();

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

#endif

} // namespace updraft::io
