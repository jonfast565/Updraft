// +--------------------------------------------------------------------------------------------------+
// | File:        CfRelease.h                                                                         |
// | Description: On a Mac, the deleter that releases the Core Foundation objects used by the         |
// |              WebSocket client.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef __APPLE__
#include <Security/Security.h>
#endif
#if !(defined(__APPLE__)) && (defined(_WIN32))
#include <windows.h>
#include <wincrypt.h>
#endif

namespace updraft::ws
{

#ifdef __APPLE__
struct CfRelease
{
    void operator()(const void* p) const
    {
        if (p)
        {
            CFRelease(p);
        }
    }
};

#endif

} // namespace updraft::ws
