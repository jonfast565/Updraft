// +--------------------------------------------------------------------------------------------------+
// | File:        RunText.h                                                                           |
// | Description: Turns the standard strings of runs and scripts into Qt's.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>

#include <string>

namespace updraft::fleet_ui
{

class RunText
{
public:
    static QString q(const std::string& s) { return QString::fromStdString(s); }
};

} // namespace updraft::fleet_ui
