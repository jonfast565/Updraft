// +--------------------------------------------------------------------------------------------------+
// | File:        AlertButtons.h                                                                      |
// | Description: On a classic Mac, the Appearance Manager's record of an alert's button titles,      |
// |              defaults and filter.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Dialogs.h>
#include <Events.h>
#include <Windows.h>

namespace updraft::macos9::platinum
{

#pragma pack(push, 2) // as 68K Macs lay it out

struct AlertButtons
{
    Boolean movable;
    Boolean help;
    UniversalProcPtr filter;
    const unsigned char* yes;
    const unsigned char* no;
    const unsigned char* other;
    short standard;
    short cancel;
    unsigned short position;
};

#pragma pack(pop)

} // namespace updraft::macos9::platinum
