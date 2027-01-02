// +--------------------------------------------------------------------------------------------------+
// | File:        PoolNumber.h                                                                        |
// | Description: A number of a build pool's settings and its limits.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/PoolSettings.h"

#include <cmath>

namespace updraft::fleet
{

// A number of a build pool's settings and its limits.
struct PoolNumber
{
    const char* name;
    int PoolSettings::* to;
    int least;
    int most;
};

} // namespace updraft::fleet
