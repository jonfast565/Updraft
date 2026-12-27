#include "Services.h"

#include "SystemDll.h"

namespace updraft::win9x
{

bool Services::load()
{
    const auto find = [](auto*& f, const char* name)
    {
        return SystemDll::find(f, "advapi32.dll", name);
    };

    return find(manager, "OpenSCManagerA") && find(create, "CreateServiceA") && find(open, "OpenServiceA") &&
           find(start, "StartServiceA") && find(tell, "ControlService") && find(erase, "DeleteService") &&
           find(close, "CloseServiceHandle") && find(serve, "StartServiceCtrlDispatcherA") &&
           find(listen, "RegisterServiceCtrlHandlerA") && find(report, "SetServiceStatus");
}

} // namespace updraft::win9x
