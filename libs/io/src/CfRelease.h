// +--------------------------------------------------------------------------------------------------+
// | File:        CfRelease.h                                                                         |
// | Description: Owns one CoreFoundation reference.                                                  |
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

#ifdef __APPLE__
// Owns one CoreFoundation reference.
struct CfRelease
{
    void operator()(CFTypeRef r) const
    {
        if (r)
        {
            CFRelease(r);
        }
    }
};

#endif

} // namespace updraft::io
