/* A stand-in for a vendor's 16-bit installer, for Windows 3.1: setup16.exe [/FILE=path] [/CODE=n] [/SLEEP=seconds] */
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static const char* after(const char* line, const char* name)
{
    const char* at = strstr(line, name);

    return at ? at + strlen(name) : NULL;
}

static void waitFor(DWORD time)
{
    const DWORD began = GetTickCount();
    MSG message;

    while (GetTickCount() - began < time)
    {
        if (PeekMessage(&message, 0, 0, 0, PM_REMOVE))
        {
            DispatchMessage(&message);
        }
    }
}

int PASCAL WinMain(HINSTANCE self, HINSTANCE before, LPSTR arguments, int show)
{
    char line[128];
    char path[80];
    const char* found;

    lstrcpyn(line, arguments, sizeof line);
    found = after(line, "/SLEEP=");

    if (found)
    {
        waitFor(1000UL * (unsigned)atoi(found));
    }

    found = after(line, "/FILE=");

    if (found)
    {
        int file;

        lstrcpyn(path, found, sizeof path);
        path[strcspn(path, " ")] = 0;
        file = _lcreat(path, 0);
        _lwrite(file, "installed by setup16\r\n", 22);
        _lclose(file);
    }

    found = after(line, "/CODE=");
    return found ? atoi(found) : 0;
}
