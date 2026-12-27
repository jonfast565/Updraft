// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceHost.h                                                                       |
// | Description: Running under the Windows Service Control Manager.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <functional>
#include <string>

namespace updraft::base
{

// Running under the Windows Service Control Manager. The program's own loop stays on the main thread; the SCM's
// dispatcher runs on a helper thread, since StartServiceCtrlDispatcher blocks until the service stops. Elsewhere
// begin() always fails: services there are plain processes that systemd or launchd start.
class UPDRAFT_BASE_EXPORT ServiceHost
{
public:
    // Reports "running" to the SCM; a STOP or SHUTDOWN control later calls `stop`, from the dispatcher's thread.
    // False (with *err) when the SCM did not start this process.
    static bool begin(std::function<void()> stop, std::string* err);
    static void end(int exitCode); // reports "stopped"; call after the loop returned
};

} // namespace updraft::base
