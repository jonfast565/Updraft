// +--------------------------------------------------------------------------------------------------+
// | File:        Freer.h                                                                             |
// | Description: Windows: frees a string that WinHTTP allocated with GlobalAlloc when it goes out of |
// |              scope.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstdlib>
#include <winhttp.h>

namespace updraft::win9x
{

struct Freer
{
    wchar_t* p = nullptr;

    ~Freer()
    {
        if (p)
        {
            GlobalFree(p);
        }
    }
};

} // namespace updraft::win9x
