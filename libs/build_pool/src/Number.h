// +--------------------------------------------------------------------------------------------------+
// | File:        Number.h                                                                            |
// | Description: The class Number                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/build_pool/PoolSettings.h"

#include <cmath>

namespace updraft::build_pool
{

struct Number
{
    const char* name;
    int PoolSettings::* to;
    int least;
    int most;
};

} // namespace updraft::build_pool
