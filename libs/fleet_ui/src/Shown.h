// +--------------------------------------------------------------------------------------------------+
// | File:        Shown.h                                                                             |
// | Description: A security fact the console shows: its name in reports, its label and whether only  |
// |              Macs have it.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet_ui
{

struct Shown
{
    const char* fact;
    const char* name;
    bool macOnly;
};

} // namespace updraft::fleet_ui
