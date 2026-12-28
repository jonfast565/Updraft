/* Tries updinput.exe (input16/) on Windows 95 as the client would use it, and as nobody should: each line says what was done and "ok" or "FAIL".
     testinput.exe C:\PATH\UPDINPUT.EXE           starts it, tries it, and leaves without a word while Shift and the mouse's button are down
     testinput.exe C:\PATH\UPDINPUT.EXE after     a few seconds later: nothing is down any more, and it is gone */
#include "../input16/input16.h"
#include <stdio.h>
#include <windows.h>

static int failed;

static void check(const char* what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failed |= !ok;
}

static HWND helper(void)
{
    return FindWindowA(INPUT16_CLASS, NULL);
}

static LRESULT say(UINT what, WPARAM w, LPARAM l)
{
    return SendMessageA(helper(), what, w, l);
}

static void pump(int milliseconds)
{
    const DWORD began = GetTickCount();
    MSG message;
    while (GetTickCount() - began < (DWORD)milliseconds)
    {
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
        {
            DispatchMessageA(&message);
        }

        Sleep(10);
    }
}

static int down(int key)
{
    return GetAsyncKeyState(key) < 0;
}

static int start(const char* program)
{
    int i;

    if (WinExec(program, SW_HIDE) < 32)
    {
        return 0;
    }

    for (i = 0; i < 50 && !helper(); ++i)
    {
        pump(100);
    }

    return helper() != NULL;
}

static void refusals(LPARAM own)
{
    POINT before;
    POINT after;

    GetCursorPos(&before);
    check("nothing before it was told for whom",
          say(INPUT16_MOUSE, 0x8001, 0) == 0 && say(INPUT16_KEY, VK_SHIFT, 0x2a) == 0);
    check("nor for another version", say(INPUT16_SERVE, INPUT16_VERSION + 1, own) == 0);
    check("nor for a window that is not there", say(INPUT16_SERVE, INPUT16_VERSION, 1) == 0);
    GetCursorPos(&after);
    check("and nothing happened", before.x == after.x && before.y == after.y && !down(VK_SHIFT));
    check("it serves this window", say(INPUT16_SERVE, INPUT16_VERSION, own) == INPUT16_THERE);
    check("only what is known of the mouse", !say(INPUT16_MOUSE, 1, 0) && !say(INPUT16_MOUSE, 0, 0) &&
                                                 !say(INPUT16_MOUSE, 6, 0) && !say(INPUT16_MOUSE, 0x20, 0) &&
                                                 !say(INPUT16_MOUSE, 0x8003, 0));
    check("a button has no place", !say(INPUT16_MOUSE, 2, 5));
    check("no key that is none, or the mouse's", !say(INPUT16_KEY, 0, 0) && !say(INPUT16_KEY, 1, 0) &&
                                                     !say(INPUT16_KEY, 2, 0) && !say(INPUT16_KEY, 4, 0) &&
                                                     !say(INPUT16_KEY, 0xff, 0));
    check("no other flags, no larger scan code", !say(INPUT16_KEY, 0x210, 0x2a) && !say(INPUT16_KEY, 0x4010, 0x2a) &&
                                                     !say(INPUT16_KEY, VK_SHIFT, 0x100) &&
                                                     !say(INPUT16_KEY, VK_SHIFT, 0x1002a));
}

static void corners(void)
{
    const int right = GetSystemMetrics(SM_CXSCREEN) - 1;
    const int bottom = GetSystemMetrics(SM_CYSCREEN) - 1;
    POINT point;
    POINT otherPoint;

    check("the mouse moves", say(INPUT16_MOUSE, 0x8001, 0) == 1);
    pump(200);
    GetCursorPos(&point);
    say(INPUT16_MOUSE, 0x8001, MAKELPARAM(0xffff, 0xffff));
    pump(200);
    GetCursorPos(&otherPoint);
    check("to the first and the last point",
          point.x == 0 && point.y == 0 && otherPoint.x == right && otherPoint.y == bottom);
}

int main(int argc, char** argv)
{
    HWND own;

    if (argc < 2)
    {
        return 2;
    }

    if (argc > 2)
    {
        check("nothing is down", !down(VK_SHIFT) && !down(VK_LBUTTON));
        check("it is gone", !helper());
        return failed;
    }

    own = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, GetModuleHandleA(NULL), NULL);
    check("it starts", start(argv[1]));
    refusals((LPARAM)own & 0xffff);
    corners();
    say(INPUT16_KEY, VK_SHIFT, 0x2a);
    pump(200);
    check("a key goes down", down(VK_SHIFT));
    say(INPUT16_KEY, VK_SHIFT | INPUT16_UP, 0x2a);
    pump(200);
    check("and up", !down(VK_SHIFT));
    say(INPUT16_KEY, VK_SHIFT, 0x2a);
    SendMessageA(helper(), WM_CLOSE, 0, 0);
    pump(1000);
    check("closed, it lets go and is gone", !down(VK_SHIFT) && !helper());
    check("it starts again",
          start(argv[1]) && say(INPUT16_SERVE, INPUT16_VERSION, (LPARAM)own & 0xffff) == INPUT16_THERE);
    WinExec(argv[1], SW_HIDE);
    pump(500);
    check("there is only one", helper() && !FindWindowExA(NULL, helper(), INPUT16_CLASS, NULL));
    say(INPUT16_MOUSE, 0x8001, MAKELPARAM(0x8000, 0xfff0));
    say(INPUT16_KEY, VK_SHIFT, 0x2a);
    say(INPUT16_MOUSE, 2, 0);
    pump(200);
    check("Shift and the button are down", down(VK_SHIFT) && down(VK_LBUTTON));
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), (UINT)failed);
    return failed;
}
