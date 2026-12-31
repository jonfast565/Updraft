// +--------------------------------------------------------------------------------------------------+
// | File:        TimeSample.h                                                                        |
// | Description: A figure and when it was so.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QDateTime>

namespace updraft::fleet_ui
{

// A figure and when it was so.
struct TimeSample
{
    QDateTime when;
    double value = 0;
};

} // namespace updraft::fleet_ui
