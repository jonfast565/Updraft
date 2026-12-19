#pragma once
#include <functional>
#include <string>

// Windows Service Control Manager integration for updraftd (compiled only with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows).
// The event loop stays on the main thread; the SCM dispatcher runs on a helper thread because StartServiceCtrlDispatcher
// blocks until the service stops. STOP / SHUTDOWN controls call `stop`, which must be safe from any thread.
class ServiceWin {
public:
    static bool begin(std::function<void()> stop, std::string *err);   // false (with *err) when the SCM did not start us
    static void end(int exitCode);                                     // call after the event loop returned
};
