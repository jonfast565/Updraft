// +--------------------------------------------------------------------------------------------------+
// | File:        Scm.h                                                                               |
// | Description: The SCM calls back through plain functions, so the one service this process runs    |
// |              lives here.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <chrono>
#include <future>
#include <thread>
#endif
#include <functional>

namespace updraft::base
{

#ifdef _WIN32
// The SCM calls back through plain functions, so the one service this process runs lives here.
class Scm
{
public:
    static void report(DWORD state, DWORD waitHintMs = 0, DWORD exitCode = NO_ERROR);

    static DWORD WINAPI control(DWORD code, DWORD, LPVOID, LPVOID)
    {
        if (code == SERVICE_CONTROL_INTERROGATE)
        {
            return NO_ERROR;
        }

        if (code != SERVICE_CONTROL_STOP && code != SERVICE_CONTROL_SHUTDOWN)
        {
            return ERROR_CALL_NOT_IMPLEMENTED;
        }

        report(SERVICE_STOP_PENDING, 15000);

        if (s_stop)
        {
            s_stop();
        }

        return NO_ERROR;
    }

    static void WINAPI main(DWORD, LPWSTR*);

    static void started(bool ok);

    static inline SERVICE_STATUS_HANDLE s_handle = nullptr;
    static inline SERVICE_STATUS s_status{};
    static inline std::promise<bool> s_started;
    static inline bool s_startedSet = false;
    static inline std::function<void()> s_stop;
};

#endif

} // namespace updraft::base
