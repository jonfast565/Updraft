// +--------------------------------------------------------------------------------------------------+
// | File:        InputDesktop.h                                                                      |
// | Description: The desktop that is on the screen now, for the thread that asks: pictures and input |
// |              go to the one a thread is on.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <cmath>
#include <cstring>
#include <string>

namespace updraft::desk
{

// The desktop that is on the screen now, for the thread that asks: pictures and input go to the one a thread is on.
class InputDesktop
{
public:
    static bool follow();

    // Whether this thread is on the desktop at the screen.
    static bool followed();

    static std::wstring nameOf(HDESK d)
    {
        wchar_t name[64] = {};
        DWORD size = 0;

        return GetUserObjectInformationW(d, UOI_NAME, name, sizeof name, &size) ? std::wstring(name) : std::wstring();
    }

private:
    HDESK m_desk = nullptr; // a thread's last one stays open: it may not be closed while the thread is on it
    std::wstring m_name;
};

} // namespace updraft::desk
