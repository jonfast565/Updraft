// +--------------------------------------------------------------------------------------------------+
// | File:        Period.h                                                                            |
// | Description: One choice of time in the send form, in minutes and in words.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet_ui
{

struct Period
{
    int minutes;
    const char* text;
};

} // namespace updraft::fleet_ui
