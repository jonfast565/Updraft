#pragma once
#include <QString>

// Windows Service Control Manager integration for updraftd (compiled only with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows).
// The Qt event loop stays on the main thread; the SCM dispatcher runs on a helper thread because StartServiceCtrlDispatcher
// blocks until the service stops. STOP / SHUTDOWN controls quit the event loop.
bool beginWindowsService(QString *err);        // false (with *err) when the process was not started by the SCM
void endWindowsService(int exitCode);          // call after the event loop returned
