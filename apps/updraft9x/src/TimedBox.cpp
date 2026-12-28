#include "TimedBox.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <string>

namespace updraft::win9x
{

bool TimedBox::closed(const std::string& title, const std::string& text, int seconds)
{
    s_late = false;
    s_title = title;

    const UINT_PTR timer = SetTimer(nullptr, 0, UINT(seconds) * 1000, &TimedBox::late); // the box's own loop calls it

    if (!timer)
    {
        return false; // nobody may be there, and it would stand for ever
    }

    const int said =
        MessageBoxA(nullptr, text.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);

    KillTimer(nullptr, timer);
    return said == IDOK && !s_late;
}

void CALLBACK TimedBox::late(HWND, UINT, UINT_PTR, DWORD)
{
    const HWND box = FindWindowA(nullptr, s_title.c_str());
    DWORD process = 0;

    if (box)
    {
        GetWindowThreadProcessId(box, &process);
    }

    if (process != GetCurrentProcessId())
    {
        return;
    }

    s_late = true;
    PostMessageA(box, WM_CLOSE, 0, 0);
}

} // namespace updraft::win9x
