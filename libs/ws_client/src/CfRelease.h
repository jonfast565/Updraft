// +--------------------------------------------------------------------------------------------------+
// | File:        CfRelease.h                                                                         |
// | Description: On a Mac, the deleter that releases the Core Foundation objects used by the         |
// |              WebSocket client.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Security/Security.h>

namespace updraft::ws
{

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

} // namespace updraft::ws
