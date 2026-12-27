#include "Service.h"

#include <windows.h>
#include <winsvc.h>

namespace updraft::win9x
{

Service::~Service()
{
    if (m_service)
    {
        m_c->close(m_service);
    }

    if (m_manager)
    {
        m_c->close(m_manager);
    }
}

bool Service::stop()
{
    SERVICE_STATUS s = {};
    if (m_c->tell(m_service, SERVICE_CONTROL_STOP, &s))
    {
        return true;
    }

    m_error = GetLastError();
    return m_error == ERROR_SERVICE_NOT_ACTIVE;
}

bool Service::comesTo(DWORD wanted) const
{
    constexpr int kPatience = 100; // tenths of a second
    for (int i = 0; i < kPatience; ++i, Sleep(100))
    {
        if (state() == wanted)
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::win9x
