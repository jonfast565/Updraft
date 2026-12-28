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
    const HDESK inputDesktop = OpenInputDesktop(0, FALSE, GENERIC_ALL);

    if (!inputDesktop)
    {
        return false;
    }

    std::wstring name = nameOf(inputDesktop);

    if (mine.m_desk && name == mine.m_name)
    {
        CloseDesktop(inputDesktop);
        return true;
    }

    if (!SetThreadDesktop(inputDesktop))
    {
        CloseDesktop(inputDesktop);
        return false;
    }

    if (mine.m_desk)
    {
        CloseDesktop(mine.m_desk);
    }

    mine.m_desk = inputDesktop;
    mine.m_name = std::move(name);
    return true;
}

bool InputDesktop::followed()
{
    const HDESK inputDesktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);

    if (!inputDesktop)
    {
        return false;
    }

    const std::wstring name = nameOf(inputDesktop);

    CloseDesktop(inputDesktop);
    return name == nameOf(GetThreadDesktop(GetCurrentThreadId()));
}

} // namespace updraft::desk
