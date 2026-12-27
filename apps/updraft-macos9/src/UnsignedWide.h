// +--------------------------------------------------------------------------------------------------+
// | File:        UnsignedWide.h                                                                      |
// | Description: On a classic Mac, the 64-bit number that the Microseconds call fills in.            |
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

struct UnsignedWide
{
    unsigned long hi;
    unsigned long lo;
};
