// +--------------------------------------------------------------------------------------------------+
// | File:        Termination.h                                                                       |
// | Description: Waiting for the request to stop (SIGINT / SIGTERM, or Ctrl+C / close on Windows),   |
// |              for servers without a GUI loop.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"

namespace updraft::io
{

// Waiting for the request to stop (SIGINT / SIGTERM, or Ctrl+C / close on Windows), for servers without a GUI loop.
// Call block() first thing in main(), before any thread starts, so the signals reach wait() and no other thread.
class UPDRAFT_IO_EXPORT Termination
{
public:
    static void block();
    static int wait();     // the signal that arrived
    static void request(); // wakes wait() from any thread, as a stop signal would (a Windows service's STOP)
};

} // namespace updraft::io
