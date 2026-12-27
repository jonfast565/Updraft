#include "WinServicesCalls.h"

#include "../src/SystemDll.h"

#include <winsvc.h>

namespace updraft::win9x
{

bool WinServicesCalls::load()
{
    const auto find = [](auto*& f, const char* name)
    {
        return SystemDll::find(f, "advapi32.dll", name);
    };

    return find(manager, "OpenSCManagerA") && find(open, "OpenServiceA") && find(ask, "QueryServiceStatus") &&
           find(tell, "ControlService") && find(start, "StartServiceA") && find(close, "CloseServiceHandle") &&
           find(list, "EnumServicesStatusA");
}

} // namespace updraft::win9x
