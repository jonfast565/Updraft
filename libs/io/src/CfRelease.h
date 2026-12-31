// +--------------------------------------------------------------------------------------------------+
// | File:        CfRelease.h                                                                         |
// | Description: Owns one CoreFoundation reference.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>

namespace updraft::io
{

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

} // namespace updraft::io
