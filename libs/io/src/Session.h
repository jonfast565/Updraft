// +--------------------------------------------------------------------------------------------------+
// | File:        Session.h                                                                           |
// | Description: Windows: a WinHTTP handle that closes itself.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef __APPLE__
#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>
#endif
#if !(defined(__APPLE__)) && (defined(_WIN32))
#include <windows.h>
#include <winhttp.h>
#endif

namespace updraft::io
{

#if !(defined(__APPLE__)) && (defined(_WIN32))
struct Session
{
    HINTERNET h = nullptr;

    ~Session()
    {
        if (h)
        {
            WinHttpCloseHandle(h);
        }
    }
};

#endif

} // namespace updraft::io
