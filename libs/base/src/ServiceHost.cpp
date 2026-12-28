#include "updraft/base/ServiceHost.h"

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
bool ServiceHost::begin(std::function<void()> stop, std::string* err)
{
    Scm::s_stop = std::move(stop);

    auto result = Scm::s_started.get_future();

    const auto work = []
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
    };

    std::thread(work).detach();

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

#else
bool ServiceHost::begin(std::function<void()>, std::string* err)
{
    if (err)
    {
        *err = "--service is for the Windows Service Control Manager";
    }

    return false;
}

void ServiceHost::end(int) {}
#endif

} // namespace updraft::base
