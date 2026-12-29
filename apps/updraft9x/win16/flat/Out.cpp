#include "Out.h"

// What the programs take from CRTDLL.DLL, which comes with Win32s and NT only.
#define _CRTIMP

#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

void Out::text(const char* s, int n, int width, bool leftSide, char pad)
{
    for (int i = n; i < width && !leftSide; ++i)
    {
        put(pad);
    }

    for (int i = 0; i < n; ++i)
    {
        put(s[i]);
    }

    for (int i = n; i < width && leftSide; ++i)
    {
        put(' ');
    }
}
