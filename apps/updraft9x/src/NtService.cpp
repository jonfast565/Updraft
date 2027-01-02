#include "NtService.h"

#include "NtFeatures.h"
#include "NtServiceHandle.h"
#include "Services.h"
#include "SystemDll.h"

#include <iterator>

namespace updraft::win9x
{

namespace
{

constexpr char kName[] = "Updraft";
constexpr char kTitle[] = "Updraft updates";

}

std::string NtService::failure(const char* what)
{
    const DWORD lastError = GetLastError();

    if (lastError == ERROR_ACCESS_DENIED)
    {
        return "Only an administrator can do that";
    }

    if (lastError == ERROR_SERVICE_EXISTS)
    {
        return "The service is there already";
    }

    if (lastError == ERROR_SERVICE_DOES_NOT_EXIST)
    {
        return "There is no such service";
    }

    return std::string(what) + " (Windows error " + std::to_string(lastError) + ")";
}

bool NtService::there()
{
    return Services::get() != nullptr;
}

std::string NtService::install()
{
    const Services* services = Services::get();

    if (!services)
    {
        return "This Windows has no services";
    }

    char path[MAX_PATH] = {};

    GetModuleFileNameA(nullptr, path, sizeof path - 1);

    const std::string line = "\"" + std::string(path) + "\" service";
    const NtServiceHandle manager(*services, services->manager(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE));

    if (!manager)
    {
        return failure("Cannot reach Windows' services");
    }

    const NtServiceHandle service(*services,
                                  services->create(manager, kName, kTitle, SERVICE_START, SERVICE_WIN32_OWN_PROCESS,
                                                   SERVICE_AUTO_START, SERVICE_ERROR_NORMAL, line.c_str(), nullptr,
                                                   nullptr, nullptr, nullptr, nullptr));

    if (!service)
    {
        return failure("Cannot make the service");
    }

    keepRunning(service);
    return services->start(service, 0, nullptr) ? std::string() : failure("The service was made, but did not start");
}

// From Windows 2000 on Windows opens a service again that ended without being told to: at once, then after 5 and 15
// minutes, as legacy::Keeper does elsewhere.
void NtService::keepRunning(SC_HANDLE service)
{
    const auto change = SystemDll::find<decltype(::ChangeServiceConfig2A)>("advapi32.dll", "ChangeServiceConfig2A");

    if (!change)
    {
        return;
    }

    constexpr DWORD kMinute = 60 * 1000;
    constexpr DWORD kForgiven = 24 * 60 * 60; // seconds without trouble

    SC_ACTION steps[] =
    {
        {
            SC_ACTION_RESTART,
            1000
        },
        {
            SC_ACTION_RESTART,
            5 * kMinute
        },
        {
            SC_ACTION_RESTART,
            15 * kMinute
        }
    };

    SERVICE_FAILURE_ACTIONSA all = {};
    all.dwResetPeriod = kForgiven;
    all.cActions = DWORD(std::size(steps));
    all.lpsaActions = steps;

    change(service, SERVICE_CONFIG_FAILURE_ACTIONS, &all);
}

std::string NtService::remove()
{
    if (const std::string why = stop(); !why.empty())
    {
        return why;
    }

    const Services* services = Services::get();

    if (!services)
    {
        return "This Windows has no services";
    }

    const NtServiceHandle manager(*services, services->manager(nullptr, nullptr, SC_MANAGER_CONNECT));

    if (!manager)
    {
        return failure("Cannot reach Windows' services");
    }

    const NtServiceHandle service(*services, services->open(manager, kName, DELETE));

    if (!service)
    {
        return failure("Cannot open the service");
    }

    return services->erase(service) ? std::string() : failure("Cannot remove the service");
}

bool NtService::installed()
{
    const Services* services = Services::get();

    if (!services)
    {
        return false;
    }

    const NtServiceHandle manager(*services, services->manager(nullptr, nullptr, SC_MANAGER_CONNECT));
    const NtServiceHandle service(*services, manager ? services->open(manager, kName, SERVICE_INTERROGATE) : nullptr);

    return service != nullptr;
}

// Controls that it answers with "not running" say that it has ended.
bool NtService::ends(const Services& services, SC_HANDLE service)
{
    constexpr int kSeconds = 90; // it may be fetching something
    SERVICE_STATUS state = {};

    services.tell(service, SERVICE_CONTROL_STOP, &state);

    for (int i = 0; i < kSeconds * 4; ++i, Sleep(250))
    {
        if (!services.tell(service, SERVICE_CONTROL_INTERROGATE, &state) && GetLastError() == ERROR_SERVICE_NOT_ACTIVE)
        {
            return true;
        }
    }

    return false;
}

std::string NtService::stop()
{
    const Services* services = Services::get();

    if (!services || !installed())
    {
        return {};
    }

    const NtServiceHandle manager(*services, services->manager(nullptr, nullptr, SC_MANAGER_CONNECT));
    const NtServiceHandle service(
        *services, manager ? services->open(manager, kName, SERVICE_STOP | SERVICE_INTERROGATE) : nullptr);

    if (!service)
    {
        return failure("Cannot open the service");
    }

    return ends(*services, service) ? std::string() : "The service is still working. Try again in a while.";
}

std::string NtService::start()
{
    const Services* services = Services::get();

    if (!services)
    {
        return "This Windows has no services";
    }

    const NtServiceHandle manager(*services, services->manager(nullptr, nullptr, SC_MANAGER_CONNECT));
    const NtServiceHandle service(*services, manager ? services->open(manager, kName, SERVICE_START) : nullptr);

    if (!service)
    {
        return failure("Cannot open the service");
    }

    return services->start(service, 0, nullptr) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING
               ? std::string()
               : failure("The service did not start");
}

// Started by the service that ends, so it is waited for.
std::string NtService::restart()
{
    const Services* services = Services::get();

    if (!services)
    {
        return "This Windows has no services";
    }

    const NtServiceHandle manager(*services, services->manager(nullptr, nullptr, SC_MANAGER_CONNECT));

    if (!manager)
    {
        return failure("Cannot reach Windows' services");
    }

    const NtServiceHandle service(*services, services->open(manager, kName, SERVICE_START));

    if (!service)
    {
        return failure("Cannot open the service");
    }

    for (int i = 0; i < 60; ++i, Sleep(1000))
    {
        if (services->start(service, 0, nullptr))
        {
            return {};
        }

        if (GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)
        {
            break;
        }
    }

    return failure("The service did not start again");
}

FILETIME NtService::stamp()
{
    char path[MAX_PATH] = {};

    GetModuleFileNameA(nullptr, path, sizeof path - 1);

    WIN32_FIND_DATAA found = {};

    const HANDLE handle = FindFirstFileA(path, &found);
    if (handle != INVALID_HANDLE_VALUE)
    {
        FindClose(handle);
    }

    return found.ftLastWriteTime;
}

std::string NtService::serve(Work work)
{
    const Services* services = Services::get();

    if (!services)
    {
        return "This Windows has no services";
    }

    s_work = work;

    char name[] = "Updraft";
    const SERVICE_TABLE_ENTRYA table[] =
    {
        {
            name,
            &NtService::main
        },
        {
            nullptr,
            nullptr
        }
    };

    return services->serve(table) ? std::string() : "Windows starts this by itself: use service-install";
}

void NtService::report(DWORD state)
{
    SERVICE_STATUS s = {};
    s.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    s.dwCurrentState = state;
    s.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    s.dwWaitHint = state == SERVICE_STOP_PENDING ? 60 * 1000 : 0;

    Services::get()->report(s_status, &s);
}

void NtService::goOnAsNew()
{
    char path[MAX_PATH] = {};

    GetModuleFileNameA(nullptr, path, sizeof path - 1);

    std::string line = "\"" + std::string(path) + "\" service-restart";
    STARTUPINFOA how = {};
    how.cb = sizeof how;
    PROCESS_INFORMATION made = {};

    if (!CreateProcessA(path, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &how, &made))
    {
        return;
    }

    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
}

// On another thread than the work: it only leaves a note. An installer that runs is not cut off; Windows waits, or ends
// us, and the next start finds the install interrupted.
void WINAPI NtService::control(DWORD what)
{
    if (what != SERVICE_CONTROL_STOP && what != SERVICE_CONTROL_SHUTDOWN)
    {
        return report(SERVICE_RUNNING);
    }

    report(SERVICE_STOP_PENDING);
    SetEvent(s_stop);
}

void WINAPI NtService::main(DWORD, char**)
{
    s_stop = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    s_status = Services::get()->listen(kName, &NtService::control);

    if (!s_status || !s_stop)
    {
        return;
    }

    report(SERVICE_RUNNING);

    const FILETIME mine = stamp();

    const auto replaced = [&mine]
    {
        const FILETIME now = stamp();

        return CompareFileTime(&now, &mine) != 0;
    };

    const auto pause = [&replaced](DWORD time)
    {
        return WaitForSingleObject(s_stop, time) == WAIT_TIMEOUT && !replaced();
    };

    s_work(pause);

    if (replaced())
    {
        goOnAsNew();
    }

    report(SERVICE_STOPPED);
}

} // namespace updraft::win9x
