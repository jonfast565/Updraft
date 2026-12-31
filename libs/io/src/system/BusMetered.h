// +--------------------------------------------------------------------------------------------------+
// | File:        BusMetered.h                                                                        |
// | Description: Linux with libsystemd (untested): NetworkManager's own summary of the default       |
// |              connection, one property on the system bus.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Metered.h"

namespace updraft::io
{

// Linux with libsystemd (untested): NetworkManager's own summary of the default connection, one property on the system
// bus.
class BusMetered
{
public:
    static Metered::State state();
};

} // namespace updraft::io
