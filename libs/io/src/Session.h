// +--------------------------------------------------------------------------------------------------+
// | File:        Session.h                                                                           |
// | Description: Windows: a WinHTTP handle that closes itself.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <winhttp.h>

namespace updraft::io
{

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

} // namespace updraft::io
