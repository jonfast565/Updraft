#include "PathMonitor.h"

#include "updraft/io/Metered.h"

#include <Network/Network.h>
#include <dispatch/dispatch.h>
#include <atomic>

namespace updraft::io
{

PathMonitor::PathMonitor()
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

} // namespace updraft::io
