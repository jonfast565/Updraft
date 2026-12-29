// +--------------------------------------------------------------------------------------------------+
// | File:        Out.h                                                                               |
// | Description: The class Out                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// What the programs take from CRTDLL.DLL, which comes with Win32s and NT only.
#define _CRTIMP

#include <windows.h>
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

struct Out
{
    FILE* file;
    int count;

    void put(char c)
    {
        fputc(c, file);
        ++count;
    }

    void text(const char* s, int n, int width, bool leftSide, char pad);
};
