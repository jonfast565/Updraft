// +--------------------------------------------------------------------------------------------------+
// | File:        TabInfo.h                                                                           |
// | Description: On a classic Mac, the Appearance Manager's record for one tab's icon and name.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Dialogs.h>
#include <Events.h>
#include <Windows.h>

namespace updraft::macos9::platinum
{

struct TabInfo
{
    short version;
    short icon;
    Str255 name;
};

} // namespace updraft::macos9::platinum
