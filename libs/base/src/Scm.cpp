#include "Scm.h"

#ifdef _WIN32
#include <windows.h>
#include <chrono>
#include <future>
#include <thread>
#endif

namespace updraft::base
{

#ifdef _WIN32
void Scm::report(DWORD state, DWORD waitHintMs, DWORD exitCode)
{
    s_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    s_status.dwCurrentState = state;
    s_status.dwControlsAccepted = state == SERVICE_START_PENDING ? 0 : (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN);
    s_status.dwWaitHint = waitHintMs;
    s_status.dwWin32ExitCode = exitCode;

    if (s_handle)
    {
        SetServiceStatus(s_handle, &s_status);
    }
}

void WINAPI Scm::main(DWORD, LPWSTR*)
{
    s_handle = RegisterServiceCtrlHandlerExW(L"", control, nullptr); // the name is ignored for own-process services

    if (!s_handle)
    {
        return;
    }

    report(SERVICE_START_PENDING, 5000);
    report(SERVICE_RUNNING);
    started(true);
}

void Scm::started(bool ok)
{
    if (s_startedSet)
    {
        return;
    }

    s_startedSet = true;
    s_started.set_value(ok);
}

#endif

} // namespace updraft::base
