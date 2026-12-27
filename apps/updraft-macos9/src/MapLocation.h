// +--------------------------------------------------------------------------------------------------+
// | File:        MapLocation.h                                                                       |
// | Description: Not in Retro68's own headers; from Inside Macintosh.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <Events.h>
#include <Processes.h>
#include <TextUtils.h>

// Not in Retro68's own headers; from Inside Macintosh.
struct MapLocation
{
    long latitude;
    long longitude;
    long gmtDelta;
};
