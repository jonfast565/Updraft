// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsMetered.h                                                                    |
// | Description: Windows (untested): the Network List Manager's cost, on a COM apartment of the      |
// |              call's own.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Metered.h"

namespace updraft::io
{

// Windows (untested): the Network List Manager's cost, on a COM apartment of the call's own.
class WindowsMetered
{
public:
    static Metered::State state();
};

} // namespace updraft::io
