#include "updraft/base/ServiceHost.h"

#ifdef _WIN32
#include <windows.h>

#include <chrono>
#include <future>
#include <thread>

namespace updraft::base
{

namespace
{

// The SCM calls back through plain functions, so the one service this process runs lives here.
class Scm
{
public:
    static void report(DWORD state, DWORD waitHintMs = 0, DWORD exitCode = NO_ERROR)
    {
        s_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
        s_status.dwCurrentState = state;
        s_status.dwControlsAccepted =
            state == SERVICE_START_PENDING ? 0 : (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN);
        s_status.dwWaitHint = waitHintMs;
        s_status.dwWin32ExitCode = exitCode;

        if (s_handle)
        {
            SetServiceStatus(s_handle, &s_status);
        }
    }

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

    static void WINAPI main(DWORD, LPWSTR*)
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

    static void started(bool ok)
    {
        if (s_startedSet)
        {
            return;
        }

        s_startedSet = true;
        s_started.set_value(ok);
    }

    static inline SERVICE_STATUS_HANDLE s_handle = nullptr;
    static inline SERVICE_STATUS s_status{};
    static inline std::promise<bool> s_started;
    static inline bool s_startedSet = false;
    static inline std::function<void()> s_stop;
};

} // namespace

bool ServiceHost::begin(std::function<void()> stop, std::string* err)
{
    Scm::s_stop = std::move(stop);
    auto result = Scm::s_started.get_future();
    std::thread(
        []
        {
            wchar_t empty[] = L"";
            const SERVICE_TABLE_ENTRYW table[] =
            {
                {
                    empty,
                    Scm::main
                },
                {
                    nullptr,
                    nullptr
                }
            };

            if (!StartServiceCtrlDispatcherW(table))
            {
                Scm::started(false);
            }
        })
        .detach();

    if (result.wait_for(std::chrono::seconds(10)) != std::future_status::ready || !result.get())
    {
        if (err)
        {
            *err = "not started by the Service Control Manager (run without --service for a console session)";
        }

        return false;
    }

    return true;
}

void ServiceHost::end(int exitCode)
{
    Scm::report(SERVICE_STOPPED, 0, exitCode == 0 ? NO_ERROR : ERROR_SERVICE_SPECIFIC_ERROR);
}

} // namespace updraft::base
#else
namespace updraft::base
{

bool ServiceHost::begin(std::function<void()>, std::string* err)
{
    if (err)
    {
        *err = "--service is for the Windows Service Control Manager";
    }

    return false;
}

void ServiceHost::end(int) {}

} // namespace updraft::base
#endif
