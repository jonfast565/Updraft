#include "TimedBox.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <string>

namespace updraft::win9x
{

legacy::Host::Heard TimedBox::show(const std::string& title, const std::string& text, const std::string& yes,
                                   int seconds)
{
    using Heard = legacy::Host::Heard;

    s_late = false;
    s_title = title;

    const HWND window = clock();

    if (!window || !SetTimer(window, 1, UINT(seconds) * 1000, nullptr)) // the box's own loop brings it
    {
        return Heard::Nobody; // nobody may be there, and it would stand for ever
    }

    // With Yes and No alone it could not be closed from outside.
    const UINT buttons = yes.empty() ? MB_OK : MB_YESNOCANCEL | MB_DEFBUTTON2;
    const std::string all = yes.empty() ? text : text + "\r\n\r\n" + yes + "?";
    const int said =
        MessageBoxA(nullptr, all.c_str(), title.c_str(), buttons | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);

    KillTimer(window, 1);
    DestroyWindow(window);

    if (said == 0 || s_late)
    {
        return Heard::Nobody;
    }

    return said == IDYES ? Heard::Yes : Heard::Closed;
}

HWND TimedBox::clock()
{
    constexpr const char* kClass = "UpdraftClock";
    const HINSTANCE program = GetModuleHandleA(nullptr);
    WNDCLASSA kind = {};
    kind.lpfnWndProc = &TimedBox::heard;
    kind.hInstance = program;
    kind.lpszClassName = kClass;

    RegisterClassA(&kind); // it is there already from the second time on
    return CreateWindowA(kClass, "", 0, 0, 0, 0, 0, nullptr, nullptr, program, nullptr);
}

LRESULT CALLBACK TimedBox::heard(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_TIMER)
    {
        late();
        return 0;
    }

    return DefWindowProcA(window, message, w, l);
}

void TimedBox::late()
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
