#include "InputDesktop.h"

#include "Com.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <cmath>
#include <cstring>
#include <string>

namespace updraft::desk
{

bool InputDesktop::follow()
{
    thread_local InputDesktop mine;
    const HDESK d = OpenInputDesktop(0, FALSE, GENERIC_ALL);

    if (!d)
    {
        return false;
    }

    std::wstring name = nameOf(d);

    if (mine.m_desk && name == mine.m_name)
    {
        CloseDesktop(d);
        return true;
    }

    if (!SetThreadDesktop(d))
    {
        CloseDesktop(d);
        return false;
    }

    if (mine.m_desk)
    {
        CloseDesktop(mine.m_desk);
    }

    mine.m_desk = d;
    mine.m_name = std::move(name);
    return true;
}

bool InputDesktop::followed()
{
    const HDESK d = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);

    if (!d)
    {
        return false;
    }

    const std::wstring name = nameOf(d);
    CloseDesktop(d);
    return name == nameOf(GetThreadDesktop(GetCurrentThreadId()));
}

} // namespace updraft::desk
