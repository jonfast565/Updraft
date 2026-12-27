// +--------------------------------------------------------------------------------------------------+
// | File:        Step.h                                                                              |
// | Description: Where the work of the moment stands in all of it: the second of five packages, of   |
// |              which it is the part from 45 to 55 percent.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <cstdio>

namespace updraft::legacy
{

// Where the work of the moment stands in all of it: the second of five packages, of which it is the part from 45 to 55
// percent.
struct UPDRAFT_LEGACY_EXPORT Step
{
    int number = 1;
    int of = 1;
    int from = 0;
    int to = 100;
};

} // namespace updraft::legacy
