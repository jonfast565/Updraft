// +--------------------------------------------------------------------------------------------------+
// | File:        ProgressText.h                                                                      |
// | Description: Durations and progress bars as text for a terminal.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>

namespace updraft::base
{

class UPDRAFT_BASE_EXPORT ProgressText
{
public:
    static std::string duration(double seconds);             // 0:07, 12:05, 1:02:03
    static std::string bar(double fraction, int width = 30); // [#########.........]  45%

private:
    static std::string twoDigits(long long v);
};

} // namespace updraft::base
