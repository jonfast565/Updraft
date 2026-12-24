#pragma once
#include <QDateTime>

namespace updraft::fleet_ui {

// A figure and when it was so.
struct TimeSample {
    QDateTime when;
    double value = 0;
};

} // namespace updraft::fleet_ui
