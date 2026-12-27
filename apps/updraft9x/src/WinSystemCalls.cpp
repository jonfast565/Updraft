#include "WinSystemCalls.h"

#include "Restoring.h"
#include "SystemDll.h"

#include <winsvc.h>

namespace updraft::win9x
{

bool WinSystemCalls::load()
{
    const auto find = [](auto*& f, const char* name)
    {
        return SystemDll::find(f, Restoring::kAdvapi, name);
    };

    return find(manager, "OpenSCManagerA") && find(open, "OpenServiceA") && find(ask, "QueryServiceStatus") &&
           find(config, "QueryServiceConfigA") && find(change, "ChangeServiceConfigA") &&
           find(tell, "ControlService") && find(start, "StartServiceA") && find(close, "CloseServiceHandle");
}

} // namespace updraft::win9x
