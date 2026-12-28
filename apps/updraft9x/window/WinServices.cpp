#include "WinServices.h"

#include "Service.h"
#include "SystemDll.h"
#include "WinServicesCalls.h"

#include <winsvc.h>
#include <algorithm>

namespace updraft::win9x
{

namespace
{

std::string reason(DWORD error)
{
    if (error == ERROR_ACCESS_DENIED)
    {
        return "Only an administrator can restart it here.";
    }

    if (error == ERROR_SERVICE_DOES_NOT_EXIST)
    {
        return "There is no such service here.";
    }

    if (error == ERROR_DEPENDENT_SERVICES_RUNNING)
    {
        return "Other services need it, so an administrator has to do it.";
    }

    return "Windows did not allow it.";
}

}

std::vector<std::string> WinServices::names()
{
    constexpr DWORD kPart = 32 * 1024; // NT 3.x and XP take no more than 64 KB at once
    std::vector<std::string> out;
    const WinServicesCalls* calls = WinServicesCalls::get();
    const SC_HANDLE manager =
        calls ? calls->manager(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE) : nullptr;

    std::vector<ENUM_SERVICE_STATUSA> part(kPart / sizeof(ENUM_SERVICE_STATUSA));
    DWORD needed = 0;
    DWORD count = 0;
    DWORD next = 0;
    for (bool more = manager != nullptr; more;)
    {
        const bool all =
            calls->list(manager, SERVICE_WIN32, SERVICE_STATE_ALL, part.data(), kPart, &needed, &count, &next);

        more = !all && GetLastError() == ERROR_MORE_DATA && count > 0;

        for (DWORD i = 0; (all || more) && i < count; ++i)
        {
            out.emplace_back(part[i].lpServiceName);
        }
    }

    if (manager)
    {
        calls->close(manager);
    }

    std::sort(out.begin(), out.end());
    return out;
}

legacy::Program WinServices::about(const std::string& name)
{
    legacy::Program program;
    program.id = "service " + name;
    program.name = name;
    program.service = true;
    const Service service(name, SERVICE_QUERY_STATUS);

    if (!service)
    {
        return program.window = "Service", program.fixed = reason(service.error()), program;
    }

    const DWORD state = service.state();

    program.window = state == SERVICE_RUNNING   ? "Service, runs"
                     : state == SERVICE_STOPPED ? "Service, stopped"
                                                : "Service, busy";
    return program;
}

std::string WinServices::restart(const std::string& name)
{
    Service service(name, SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP);

    if (!service || !service.stop())
    {
        return reason(service.error());
    }

    if (!service.comesTo(SERVICE_STOPPED))
    {
        return "It did not stop in time.";
    }

    return service.start() && service.comesTo(SERVICE_RUNNING)
               ? ""
               : "It stopped, but did not start again. Tell an administrator.";
}

} // namespace updraft::win9x
