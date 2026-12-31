// +--------------------------------------------------------------------------------------------------+
// | File:        Span.h                                                                              |
// | Description: One choice of interval or wait in the schedule form, in minutes and in words.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QDateTime>

namespace updraft::fleet_ui
{

struct Span
{
    int minutes;
    const char* text;
};

} // namespace updraft::fleet_ui
