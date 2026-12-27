#include "Open.h"

#include <winsvc.h>

namespace updraft::win9x
{

Open::~Open()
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

bool Open::comesTo(DWORD wanted) const
{
    constexpr int kPatience = 300; // tenths of a second
    SERVICE_STATUS s = {};
    for (int i = 0; i < kPatience; ++i, Sleep(100))
    {
        if (status(&s) && s.dwCurrentState == wanted)
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::win9x
